"""The Amiga Gold Box art (.DAA): Champions and Death Knights of Krynn.

The Amiga releases ship their pictures as .DAA beside DOS-style .DAX for
everything else. The art is redrawn for the Amiga's 32 colours, not the
EGA pictures converted, so it is the better source on a 256-colour machine.
Read from the WHDLoad releases (data/1990); nothing here ships any data.

Container: the DOS DAX, big-endian. Word 0 is where the data starts, then
the table, in one of two shapes:
  9-byte entries: id, offset (4), unpacked size (2), packed size (2). Each
     block is packed with the DOS run length (n < 128 copies n + 1 bytes,
     otherwise one byte repeats 256 - n times). Every archive but these:
  6-byte entries: id, offset (5). No sizes; a block runs to the next
     offset. Packed with ILBM ByteRun1 (one byte repeats 257 - n times,
     128 does nothing): PIC and SPRIT. The DOS rule unpacks these to
     near-misses that look right at the top and shear further down.

A PICTURE (PIC, SPRIT; 6-byte entries) has a header of 87 bytes (95 in
Death Knights): [1..8] height, width in bytes, x, y (words); [10] frames;
[11..74] 32 colours, Amiga RGB4 words (0..15 are the EGA set, 16..31 the
picture's own); then each frame's packed size. Frame i follows at
header + i * (size + 1): five bitplanes, one after another, each row padded
to an even byte count, then the frame's delay byte. A frame after the first
is XORed with the first, except in Death Knights' sprites (the 95-byte
header in SPRIT*.DAA), whose frames are stored whole.

An IMAGE (the rest; 9-byte entries) has a 9-byte header: height, width in
bytes, x, y (words), item count. Then 32 colours as above, except in the
8X8D wall tiles. The items lie side by side as ONE strip whose rows are
(items * width + 1) & ~1 bytes, plane after plane, sometimes followed by
two spare bytes. Five planes, but Champions' 8X8D tiles have four planes
and no palette (EGA, 13 the see-through colour, as in DOS); Death Knights'
8x8d tiles have five planes and an all-zero palette, and use colours 0 and
16..31, which are BACK1's (16 the see-through colour).

Not archives: pointers.daa and globals.daa (another layout, not read).
Not read: block 201 of Champions' 8X8D0/8X8D1 does not unpack to its listed
size by either rule.

    python3 tools/gbdaa.py FILE.DAA [-o SHEET.png]
"""
import struct
import sys


class DaaError(ValueError):
    pass


def unpack_ilbm(src):
    """ILBM ByteRun1."""
    out = bytearray()
    p = 0
    while p < len(src):
        c = src[p]
        p += 1
        if c < 0x80:
            out += src[p:p + c + 1]
            p += c + 1
        elif c > 0x80:
            out += src[p:p + 1] * (257 - c)
            p += 1
    return bytes(out)


def unpack_dos(src):
    """The DOS DAX run length (ecl.dax_blocks')."""
    out = bytearray()
    p = 0
    while p < len(src):
        c = src[p]
        p += 1
        if c < 0x80:
            out += src[p:p + c + 1]
            p += c + 1
        else:
            out += src[p:p + 1] * (256 - c)
            p += 1
    return bytes(out)


def blocks(data):
    """A .DAA archive -> ({id: unpacked bytes}, table entry size 9 or 6).
    An id listed twice gives its first block; a 9-byte block that does not
    unpack to its listed size is left out."""
    if len(data) < 2:
        raise DaaError("not a DAA archive")
    base, = struct.unpack_from(">H", data, 0)
    if base < 2 or base > len(data):
        raise DaaError("not a DAA archive")
    out = {}
    if (base - 2) % 9 == 0:
        ents = [struct.unpack_from(">BIHH", data, 2 + 9 * i)
                for i in range((base - 2) // 9)]
        if sum(e[3] for e in ents) == len(data) - base:
            for bid, off, raw, comp in ents:
                b = unpack_dos(data[base + off:base + off + comp])
                if len(b) == raw:
                    out.setdefault(bid, b)
            return out, 9
    if (base - 2) % 6:
        raise DaaError("not a DAA archive")
    ents = [(data[2 + 6 * i], int.from_bytes(data[3 + 6 * i:8 + 6 * i], "big"))
            for i in range((base - 2) // 6)]
    ends = sorted(set(o for _, o in ents)) + [len(data) - base]
    for bid, off in ents:
        end = min((e for e in ends if e > off), default=None)
        if end is None:
            raise DaaError("block %d starts past the end" % bid)
        out.setdefault(bid, unpack_ilbm(data[base + off:base + end]))
    return out, 6


def colours(block, at):
    """32 Amiga RGB4 words -> [(r, g, b)] 0..255."""
    return [(((c >> 8) & 15) * 17, ((c >> 4) & 15) * 17, (c & 15) * 17)
            for c in struct.unpack_from(">32H", block, at)]


def _planes(data, at, h, wbytes, stride, nplanes, x0=0):
    rows = []
    for y in range(h):
        row = []
        for xb in range(x0, x0 + wbytes):
            bs = [data[at + (p * h + y) * stride + xb] for p in range(nplanes)]
            for bit in range(7, -1, -1):
                c = 0
                for p in range(nplanes):
                    if bs[p] >> bit & 1:
                        c |= 1 << p
                row.append(c)
        rows.append(row)
    return rows


def picture(block, sprite=False):
    """A PIC/SPRIT block -> (colours, [(delay, rows of indices)]).
    `sprite`: the block is from SPRIT*.DAA."""
    if len(block) < 87:
        raise DaaError("a picture block of %d bytes" % len(block))
    h, w8 = struct.unpack_from(">HH", block, 1)
    n = block[10]
    stride = (w8 + 1) & ~1
    size = 5 * h * stride
    head = len(block) - n * (size + 1)
    if not n or head not in (87, 95):
        raise DaaError("not a picture (%d x %d, %d frames, %d bytes)"
                       % (8 * w8, h, n, len(block)))
    first = block[head:head + size]
    frames = []
    for i in range(n):
        at = head + i * (size + 1)
        raw = bytearray(block[at:at + size])
        if i and not (sprite and head == 95):
            for j, b in enumerate(first):
                raw[j] ^= b
        frames.append((block[at + size], _planes(raw, 0, h, w8, stride, 5)))
    return colours(block, 11), frames


def image(block):
    """An image block -> (colours or None, [rows of indices per item])."""
    if len(block) < 9:
        raise DaaError("an image block of %d bytes" % len(block))
    h, w8 = struct.unpack_from(">HH", block, 0)
    n = max(block[8], 1)
    stride = (n * w8 + 1) & ~1
    for nplanes, pal in ((5, True), (4, False)):
        at = 9 + (64 if pal else 0)
        if len(block) - at - nplanes * h * stride in (0, 2):
            return (colours(block, 9) if pal else None,
                    [_planes(block, at, h, w8, stride, nplanes, i * w8)
                     for i in range(n)])
    raise DaaError("not an image (%d x %d, %d items, %d bytes)"
                   % (8 * w8, h, n, len(block)))


def all_images(data, sprite=False):
    """Every picture frame or image item of an archive, in id order:
    [(id, colours or None, rows)]. `sprite`: the archive is SPRIT*.DAA."""
    bl, kind = blocks(data)
    out = []
    for bid in sorted(bl):
        if kind == 6:
            pal, frames = picture(bl[bid], sprite)
            out += [(bid, pal, rows) for _, rows in frames]
        else:
            pal, items = image(bl[bid])
            out += [(bid, pal, rows) for rows in items]
    return out


EGA = ((0, 0, 0), (0, 0, 170), (0, 170, 0), (0, 170, 170), (170, 0, 0),
       (170, 0, 170), (170, 85, 0), (170, 170, 170), (85, 85, 85),
       (85, 85, 255), (85, 255, 85), (85, 255, 255), (255, 85, 85),
       (255, 85, 255), (255, 255, 85), (255, 255, 255))


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("daa")
    ap.add_argument("-o", "--sheet", help="write every image to one PNG")
    a = ap.parse_args(argv)
    import os
    ims = all_images(open(a.daa, "rb").read(),
                     os.path.basename(a.daa).upper().startswith("SPRIT"))
    for bid, pal, rows in ims:
        print("block %3d  %3d x %3d  %s" % (bid, len(rows[0]), len(rows),
                                            "own colours" if pal else "no colours"))
    if a.sheet:
        from PIL import Image
        tiles = []
        for _, pal, rows in ims:
            pal = pal or list(EGA) * 2
            im = Image.new("RGB", (len(rows[0]), len(rows)))
            im.putdata([pal[c] for r in rows for c in r])
            tiles.append(im)
        width, x, y, rh, pos = 1200, 0, 0, 0, []
        for t in tiles:
            if x + t.width > width:
                x, y, rh = 0, y + rh + 2, 0
            pos.append((x, y))
            x, rh = x + t.width + 2, max(rh, t.height)
        sheet = Image.new("RGB", (width, y + rh), (40, 40, 40))
        for t, p in zip(tiles, pos):
            sheet.paste(t, p)
        sheet.save(a.sheet)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
