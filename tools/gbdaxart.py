"""gbdaxart.py — Champions' and Death Knights' pictures (.DAX) as the picture
libraries FRUA's engine draws (ADR-0026: the games' own files, read as they
are kept).

THE BLOCKS. Every block of PIC*.DAX (the 88x88 event pictures) and SPRIT*.DAX
(the approaching monsters) is

    u8      frames
    then per frame:
      u32   delay           the animation's timing for the frame (0: still)
      u16   height          the standard 17-byte frame header
      u16   width / 8         (docs/dax-format.md 4a; that document read
      u16   x, y              these blocks 5 bytes early and called them an
      u8    items             unsolved "complex" variant)
      u8[8] (not used here)
      pixels                height * width / 2 bytes, 4 bits a pixel, the
                            high nibble first, indices into the EGA palette

which accounts for every PIC and SPRIT block of both games to the byte. A
sprite has three frames, the monster near, middle and far, x and y placing
each in 8-pixel units. Read as the games load them (the Curse engine's
load_pic_final, as COAB's ovr030.cs reimplements it; Greybox's
dax-complex-subframe.md has the same): in a PIC block every frame after the
first is stored XORed with the first, all its bytes but the last (that
loop's bound, kept); a SPRIT block is loaded "masked": colour 0 is
transparent and colour 13 (light magenta, the figures' outline and shadow)
is drawn as colour 0, black.

THE LIBRARY written is a Mac GLIB in the shape the Dark Queen's converted
PICA.CTL has (tools/art_convert.py): an id table, then per picture a nested
"TILE" library whose entry 0 is the palette (type 8: the 16 EGA colours at
CLUT 32..47) and whose further entries are the frames, run-coded a row at a
time (method 18, type 2, art_convert.packbits_row) with pixel = 32 + index.

    python3 tools/gbdaxart.py PIC1.DAX [PIC2.DAX ...] -o PICA.CTL
    python3 tools/gbdaxart.py BIGPIC?.DAX --shift 128 -o BIGPIC.CTL
    python3 tools/gbdaxart.py SPRIT?.DAX --sprite -o SPRIT.CTL

A SPRITE (--sprite) is written as the Dark Queen's converted SPRIT.CTL has
them: the colours at CLUT 176..191, each frame transparent where the pixel is
EGA 0 (method 23, type 7) and placed by its x and y.

A COMBAT FLOOR (--combat TEMPLATE) is DUNGCOM.DAX's or WILDCOM.DAX's one
block, a 24 x 24 tile set (the 17-byte header, items = the tile count, 4
bits a pixel), written as a set of FRUA's DungCom/WildCom: TEMPLATE is
FRUA's own set of that kind (a TILE library: entry 0 the palette, CLUT
32..255, then 24 x 24 tiles, raw, a byte a pixel), copied whole with the
16 EGA colours put at CLUT 144..159 and tile k's pixels replaced by 144 +
index, for every tile the block has. FRUA's floor tiles never use
144..159 (it is where FRUA draws its MONSTERS' icons, which the games'
own replace, --icons), so FRUA's tiles past the block's keep their
colours, and a block of no tiles gives FRUA's set with the EGA colours
for the icons. The orders agree: Death Knights'
25 DUNGCOM and 38 WILDCOM tiles are FRUA's first 25 and 38 (FRUA, after
the Dark Queen, adds a cursor; a table and a chair), and so are
Champions' 25 DUNGCOM tiles. Champions' WILDCOM is laid out otherwise
(dead trees, red-brown mounds, a diagonal river), and so is its terrain
table: its fight loads WILDCOM's first 33 tiles from slot 0 and RANDCOM's
six from slot 34 (GAME.OVR 0xf1c3), and the engine plays its fight on its
own terrain table and field builder (gbdaxmon.py cok_terrain). So its
floor is WILDCOM's tiles 0..33 as they are (COK_WILD; 33 is never loaded
in DOS, and no Champions field uses it) and RANDCOM's at 34..39
(COK_RAND), cok_wild_set.

A DUNGEON floor goes over FRUA's WILDCOM set, not its DungCom one
(dungeon_set): FRUA's DungCom set 1 has 26 tiles, and both games' dungeon
fights name tiles past them. Their builder (Death Knights' GAME.OVR
0xc606, Champions' 0xe1d0..; COAB SetupDungeonFloor) is FRUA's l3540
pass for pass but for a last one FRUA dropped, a table on a square whose
map byte (plane 2) has bit 0x40 and chairs beside it, terrain entries 26
and 27. Champions loads RANDCOM's six at 34..39 in every fight (GAME.OVR
0xf1c3), and its table and chair are RANDCOM's first two; Death Knights'
entries name tiles 38 and 39, which it never loads in a dungeon (DUNGCOM
is 25 tiles), and FRUA's wilderness set has its own table and chair
there, drawn on grass. So Champions' dungeon floor is DUNGCOM's 25 tiles
then RANDCOM's at 34..39; Death Knights' is DUNGCOM's, with FRUA's table
and chair put on its floor (tile 22) wherever they show FRUA's grass
(tile 37, the one they were drawn over; dkk_furniture). That picture is
this port's choice: what DOS draws there was never loaded.

    python3 tools/gbdaxart.py DUNGCOM.DAX --dungeon WILDSET1.CTL [--cok-rand RANDCOM.DAX] -o DUNG1124.CTL

    python3 tools/gbdaxart.py DUNGCOM.DAX --combat SET1.CTL -o DUNG1124.CTL
    python3 tools/gbdaxart.py WILDCOM.DAX --combat SET1.CTL --cok-rand RANDCOM.DAX -o WILD1124.CTL

THE MONSTERS' COMBAT ICONS (--icons) are CPIC<n>.DAX: a block is one plain
frame (the 17-byte header, items 1, 4 bits a pixel), 24 or 48 pixels each
way (Death Knights' block 0 is 40 wide, two are 25 rows), block n the
monster ready and n + 128 attacking, as the games load them (COAB
chead_cbody_comspr_icon: LoadIcons(block, block + 0x80); the picture is
LOAD_MONSTER's third operand, an NPC's its monster number). FRUA's CPIC.CTL
is the same pair of ids in one flat TILE library, so the blocks go into
one as FRUA's has them: entry 0 the id table, entry 1 the palette, then
per block a raw frame (type 5, a byte a pixel), 255 (the transparent key)
where the game masks colour 0 and 144 + index elsewhere. FRUA never
installs that palette: a fight's colours are its floor set's, CLUT
32..255 (FRUA's icons are drawn in 144..255 of it), and the games' floors
(combat_set) hold the 16 EGA colours at 144..159, so the icons are drawn
there and entry 1 says the same.

    python3 tools/gbdaxart.py CPIC1.DAX --icons -o CPIC.CTL

The game data is the user's own; nothing here ships any.
"""
import struct
import sys

import art_convert
import ecl

EGA = ((0, 0, 0), (0, 0, 170), (0, 170, 0), (0, 170, 170), (170, 0, 0),
       (170, 0, 170), (170, 85, 0), (170, 170, 170), (85, 85, 85),
       (85, 85, 255), (85, 255, 85), (85, 255, 255), (255, 85, 85),
       (255, 85, 255), (255, 255, 85), (255, 255, 255))
BASE = 32                   # the CLUT entry EGA colour 0 goes to
SPRITE_BASE = 176           # ... in a sprite, drawn over the 3D view (the
                            # range the Dark Queen's converted SPRIT.CTL uses)


class DaxArtError(ValueError):
    pass


def frames(block, xor=False):
    """[(delay, height, width, x, y, [index per pixel, row-major])]. A block
    that is one plain frame (a big picture: the 17-byte header, no frame
    count) is read as such. With `xor` (a PIC block) the frames after the
    first are undone against it."""
    if not block:
        raise DaxArtError("an empty block")
    if len(block) >= 17:
        h, w8, x, y = struct.unpack_from("<HHHH", block, 0)
        if block[8] == 1 and h and w8 and len(block) == 17 + h * w8 * 4:
            px = []
            for b in block[17:]:
                px += (b >> 4, b & 15)
            return [(0, h, 8 * w8, x, y, px)]
    out, p, first = [], 1, None
    for _ in range(block[0]):
        if p + 21 > len(block):
            raise DaxArtError("a frame header runs past the block")
        delay, = struct.unpack_from("<I", block, p)
        h, w8, x, y = struct.unpack_from("<HHHH", block, p + 4)
        items = block[p + 12]
        p += 21
        w = 8 * w8
        n = h * w // 2 * max(items, 1)
        if items != 1 or not (h and w) or p + n > len(block):
            raise DaxArtError("not a frame this reads (%dx%d, %d items)" % (w, h, items))
        raw = bytearray(block[p:p + n])
        if xor and first is None:
            first = bytes(raw)
        elif xor:
            for i in range(min(n, len(first)) - 1):
                raw[i] ^= first[i]
        px = []
        for b in raw:
            px += (b >> 4, b & 15)
        out.append((delay, h, w, x, y, px))
        p += n
    if p != len(block):
        raise DaxArtError("%d bytes after the frames" % (len(block) - p))
    return out


def _glib(entries, tag, id_table=0):
    """A Mac GLIB of `entries` (bytes each)."""
    off, offs = 16 + 4 * (len(entries) + 1), []
    for e in entries:
        offs.append(off)
        off += len(e)
    offs.append(off)
    return (b"GLIB" + struct.pack(">IH", off, len(entries))
            + bytes([0, id_table]) + tag
            + struct.pack(">%dI" % len(offs), *offs) + b"".join(entries))


def palette_entry(base=BASE):
    """Type 8: flags 5 (start and count given, no cycle ranges), CLUT
    base..base + 15."""
    return (struct.pack(">HHH", 5, base, len(EGA)) + bytes([0, 0xc8])
            + b"".join(bytes(c) for c in EGA))


def frame_entry(h, w, px):
    """Method 18 (type 2), rows packed one at a time, even-padded."""
    body = b"".join(art_convert.packbits_row(bytes(BASE + v for v in px[y * w:(y + 1) * w]))
                    for y in range(h))
    if len(body) % 2:
        body += b"\x00"
    return struct.pack(">Hhh", h, 0, 0) + bytes([w // 8, 0xc2]) + body


def sprite_entry(h, w, x, y, px):
    """Method 23 (type 7): transparent where the pixel is EGA 0, 13 drawn as
    0, placed by the frame's x and y, 8-pixel units, as the offsets -8y,
    -8x (the Dark Queen's SPRIT.CTL places its frames the same way),
    even-padded."""
    body = art_convert.m23_encode(bytes(SPRITE_BASE + (0 if v == 13 else v) for v in px),
                                  bytes(1 if v else 0 for v in px), w, h, False)
    if len(body) % 2:
        body += b"\x00"
    return struct.pack(">Hhh", h, -8 * y, -8 * x) + bytes([w // 8, 0xc7]) + body


def picture(block, sprite=False):
    """One picture (or sprite: SPRIT*.DAX): its nested TILE library."""
    if sprite:
        ents = [palette_entry(SPRITE_BASE)] + [sprite_entry(h, w, x, y, px)
                                               for _, h, w, x, y, px in frames(block)]
    else:
        ents = [palette_entry()] + [frame_entry(h, w, px)
                                    for _, h, w, _, _, px in frames(block, True)]
    return _glib(ents, b"TILE")


def library(blocks, shift=0, sprite=False):
    """[(id, block)] -> the picture library, in that order, each id `shift`
    higher (the big pictures, 112.., go to FRUA's 240..)."""
    table = struct.pack(">H", len(blocks)) + b"".join(
        struct.pack(">HH", i + shift, k + 1) for k, (i, _) in enumerate(blocks))
    return _glib([table] + [picture(b, sprite) for _, b in blocks], b"GLIB", 1)


COMBAT_BASE = 144           # a fight's EGA colours: floor tiles and icons
ICON_BASE = COMBAT_BASE
ICON_CLEAR = 255            # FRUA's transparent pixel in a combat icon


def icon_entry(block):
    """One CPIC block as a raw type-5 frame (the docstring)."""
    if len(block) < 17:
        raise DaxArtError("an empty block")
    h, w8 = struct.unpack_from("<HH", block, 0)
    if block[8] != 1 or not (h and w8) or len(block) != 17 + h * w8 * 4:
        raise DaxArtError("not an icon block")
    px = bytearray()
    for b in block[17:]:
        for v in (b >> 4, b & 15):
            px.append(ICON_CLEAR if v == 0 else ICON_BASE + v)
    return struct.pack(">Hhh", h, 0, 0) + bytes([w8, 0xc5]) + bytes(px)


def icon_library(blocks):
    """[(id, block)] -> FRUA's CPIC.CTL shape, the blocks it reads in order."""
    ents, ids = [], []
    for i, b in blocks:
        try:
            ents.append(icon_entry(b))
        except DaxArtError:
            continue
        ids.append(i)
    table = struct.pack(">H", len(ids)) + b"".join(
        struct.pack(">HH", i, k + 2) for k, i in enumerate(ids))
    return _glib([table, palette_entry(ICON_BASE)] + ents, b"TILE", 1)


TILE = 24                   # a combat tile's side


# Champions' wilderness floor (the docstring): WILDCOM's tiles 0..33 as
# they are, then RANDCOM's six at 34..39; None keeps FRUA's tile.
COK_WILD = tuple(range(34)) + (None,) * 6
COK_RAND = (None,) * 34 + tuple(range(6))


def combat_set(block, template, order=None):
    """A DUNGCOM/WILDCOM block over FRUA's set of that kind (the docstring).
    With `order`, FRUA's tile k takes the block's tile order[k] (None keeps
    FRUA's); without, tile k takes tile k for every tile the block has."""
    if len(block) < 17:
        raise DaxArtError("an empty block")
    h, w8 = struct.unpack_from("<HH", block, 0)
    n = block[8]
    if h != TILE or w8 != TILE // 8 or len(block) != 17 + n * TILE * TILE // 2:
        raise DaxArtError("not a block of 24 x 24 tiles")
    if order is None:
        order = range(n)
    elif any(j is not None and not 0 <= j < n for j in order):
        raise DaxArtError("the order names a tile the block lacks")
    t = art_convert.parse(template)
    if t["magic"] != art_convert.GLIB or t["count"] < len(order) + 1:
        raise DaxArtError("the template has too few tiles")
    out = bytearray(template)
    pal = t["offsets"][0]
    start, cnt = struct.unpack_from(">HH", template, pal + 2)
    if (template[pal + 7] & 15 != 8 or start > COMBAT_BASE
            or start + cnt < COMBAT_BASE + 16):
        raise DaxArtError("the template's entry 0 is not its palette")
    for i, c in enumerate(EGA):
        q = pal + 8 + 3 * (COMBAT_BASE + i - start)
        out[q:q + 3] = bytes(c)
    for k, j in enumerate(order):
        if j is None:
            continue
        e = t["offsets"][k + 1]
        if (t["offsets"][k + 2] - e < 8 + TILE * TILE
                or struct.unpack_from(">H", template, e)[0] != TILE
                or template[e + 6] != TILE // 8 or template[e + 7] & 15 != 0):
            raise DaxArtError("template tile %d is not a raw 24 x 24 tile" % k)
        src = block[17 + j * TILE * TILE // 2:]
        for i in range(TILE * TILE):
            b = src[i >> 1]
            out[e + 8 + i] = COMBAT_BASE + (b & 15 if i & 1 else b >> 4)
    return bytes(out)


def cok_wild_set(wild, rand, template):
    """Champions' wilderness floor: its WILDCOM block (COK_WILD), then its
    RANDCOM block (COK_RAND), over FRUA's wilderness set."""
    return combat_set(rand, combat_set(wild, template, COK_WILD), COK_RAND)


# Death Knights' table and chair (its terrain entries 26 and 27), and the
# tiles they are put on: FRUA's grass under them, and the dungeon's floor.
FURNITURE = (38, 39)
GRASS = 37
FLOOR = 22


def dkk_furniture(glib):
    """FRUA's table and chair (tiles 38, 39 of its wilderness set) on the
    floor: each pixel that is FRUA's grass tile's there becomes the floor
    tile's (the docstring)."""
    t = art_convert.parse(glib)
    if t["magic"] != art_convert.GLIB or t["count"] < max(FURNITURE) + 2:
        raise DaxArtError("the set has too few tiles")
    off = t["offsets"]
    for k in FURNITURE + (GRASS, FLOOR):
        e = off[k + 1]
        if (off[k + 2] - e < 8 + TILE * TILE
                or struct.unpack_from(">H", glib, e)[0] != TILE
                or glib[e + 6] != TILE // 8 or glib[e + 7] & 15 != 0):
            raise DaxArtError("tile %d is not a raw 24 x 24 tile" % k)
    out = bytearray(glib)
    g, f = off[GRASS + 1] + 8, off[FLOOR + 1] + 8
    for k in FURNITURE:
        e = off[k + 1] + 8
        for i in range(TILE * TILE):
            if out[e + i] == out[g + i]:
                out[e + i] = out[f + i]
    return bytes(out)


def dungeon_set(dung, template, rand=None):
    """A dungeon floor over FRUA's wilderness set (the docstring):
    DUNGCOM's tiles, then Champions' RANDCOM at 34..39, or Death Knights'
    table and chair on its floor."""
    out = combat_set(dung, template)
    return combat_set(rand, out, COK_RAND) if rand is not None else dkk_furniture(out)


def archive_blocks(paths):
    """The blocks of the archives in their order, an id seen before left out
    (the engine's order: each archive read once, front to back)."""
    out, seen = [], set()
    for path in paths:
        d = open(path, "rb").read()
        toc = struct.unpack_from("<H", d, 0)[0]
        blocks = ecl.dax_blocks(d)
        for k in range(toc // 9):
            bid = d[2 + 9 * k]
            if bid not in seen:
                seen.add(bid)
                out.append((bid, blocks[bid]))
    return out


def main(argv):
    if "-o" not in argv:
        print(__doc__)
        return 2
    out = argv[argv.index("-o") + 1]
    if "--combat" in argv:
        with open(argv[argv.index("--combat") + 1], "rb") as fh:
            tmpl = fh.read()
        with open(argv[0], "rb") as fh:
            blk = ecl.dax_blocks(fh.read())[1]
        if "--cok-rand" in argv:
            with open(argv[argv.index("--cok-rand") + 1], "rb") as fh:
                rand = ecl.dax_blocks(fh.read())[1]
            data = cok_wild_set(blk, rand, tmpl)
        else:
            data = combat_set(blk, tmpl)
        with open(out, "wb") as fh:
            fh.write(data)
        print("%s: %d tiles" % (out, blk[8]))
        return 0
    if "--dungeon" in argv:
        with open(argv[argv.index("--dungeon") + 1], "rb") as fh:
            tmpl = fh.read()
        with open(argv[0], "rb") as fh:
            blk = ecl.dax_blocks(fh.read())[1]
        rand = None
        if "--cok-rand" in argv:
            with open(argv[argv.index("--cok-rand") + 1], "rb") as fh:
                rand = ecl.dax_blocks(fh.read())[1]
        with open(out, "wb") as fh:
            fh.write(dungeon_set(blk, tmpl, rand))
        print("%s: %d tiles" % (out, blk[8]))
        return 0
    if "--icons" in argv:
        with open(argv[0], "rb") as fh:
            blocks = sorted(ecl.dax_blocks(fh.read()).items())
        with open(out, "wb") as fh:
            fh.write(icon_library(blocks))
        print("%s: %d blocks" % (out, len(blocks)))
        return 0
    shift = int(argv[argv.index("--shift") + 1]) if "--shift" in argv else 0
    blocks = archive_blocks([a for a in argv[:argv.index("-o")]
                             if a.upper().endswith(".DAX")])
    with open(out, "wb") as fh:
        fh.write(library(blocks, shift, "--sprite" in argv))
    print("%s: %d pictures" % (out, len(blocks)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
