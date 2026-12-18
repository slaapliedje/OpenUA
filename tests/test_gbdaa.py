"""tools/gbdaa.py: the Amiga Gold Box .DAA art, on synthetic archives.

Each test builds the archive from known pixels the way the Amiga files are
laid out (tools/gbdaa.py's docstring) and reads them back. The game data is
never committed; GBDAA_DIR names unpacked WHDLoad data folders (os.pathsep
between them) to also read every real archive.
"""
import glob
import os
import random
import struct
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))

import gbdaa                                                   # noqa: E402


def pack_literal(raw):
    """Literal runs only: valid for both rules."""
    out = bytearray()
    for i in range(0, len(raw), 128):
        chunk = raw[i:i + 128]
        out += bytes([len(chunk) - 1]) + chunk
    return bytes(out)


def pack_runs(raw, ilbm):
    """Runs of three or more as repeats, by the given rule."""
    out, lit, i = bytearray(), bytearray(), 0
    top = 128 if ilbm else 128      # repeats per code: 257-129 / 256-128
    while i < len(raw):
        j = i
        while j < len(raw) and raw[j] == raw[i] and j - i < top:
            j += 1
        if j - i >= 3:
            if lit:
                out += pack_literal(bytes(lit))
                lit = bytearray()
            n = j - i
            out += bytes([257 - n if ilbm else 256 - n, raw[i]])
            i = j
        else:
            lit.append(raw[i])
            i += 1
    if lit:
        out += pack_literal(bytes(lit))
    return bytes(out)


def to_planes(rows, nplanes, stride, h):
    """rows of indices (one item or a strip) -> plane-after-plane bytes."""
    out = bytearray(nplanes * h * stride)
    for y, row in enumerate(rows):
        for x, c in enumerate(row):
            for p in range(nplanes):
                if c >> p & 1:
                    out[(p * h + y) * stride + x // 8] |= 0x80 >> (x % 8)
    return bytes(out)


def rgb4(cols):
    return b"".join(struct.pack(">H", (r // 17) << 8 | (g // 17) << 4 | b // 17)
                    for r, g, b in cols)


PAL = [(17 * (i % 16), 17 * ((i * 3) % 16), 17 * ((i * 7) % 16)) for i in range(32)]


def archive6(blocks):
    """6-byte table, ILBM-packed blocks."""
    head, body = bytearray(), bytearray()
    for bid, raw in blocks:
        head += bytes([bid]) + len(body).to_bytes(5, "big")
        body += pack_runs(raw, ilbm=True)
    return struct.pack(">H", 2 + len(head)) + bytes(head) + bytes(body)


def archive9(blocks):
    """9-byte table, DOS-packed blocks."""
    head, body = bytearray(), bytearray()
    for bid, raw in blocks:
        packed = pack_runs(raw, ilbm=False)
        head += struct.pack(">BIHH", bid, len(body), len(raw), len(packed))
        body += packed
    return struct.pack(">H", 2 + len(head)) + bytes(head) + bytes(body)


def picture_block(frames, h=6, w8=3, head=87, xor=True):
    stride = (w8 + 1) & ~1
    size = 5 * h * stride
    hdr = bytearray(head)
    struct.pack_into(">HHHH", hdr, 1, h, w8, 0, 0)
    hdr[10] = len(frames)
    hdr[11:75] = rgb4(PAL)
    first = None
    body = bytearray()
    for delay, rows in frames:
        raw = bytearray(to_planes(rows, 5, stride, h))
        if first is None:
            first = bytes(raw)
        elif xor:
            for j, b in enumerate(first):
                raw[j] ^= b
        body += raw + bytes([delay])
    return bytes(hdr) + bytes(body)


def rand_rows(rng, h, w, top=32):
    return [[rng.randrange(top) for _ in range(w)] for _ in range(h)]


@pytest.mark.parametrize("head", [87, 95])
def test_picture_frames_and_xor(head):
    rng = random.Random(head)
    frames = [(3, rand_rows(rng, 6, 24)), (5, rand_rows(rng, 6, 24)),
              (9, [[0] * 24 for _ in range(6)])]
    data = archive6([(7, picture_block(frames, head=head))])
    bl, kind = gbdaa.blocks(data)
    assert kind == 6 and list(bl) == [7]
    pal, got = gbdaa.picture(bl[7])
    assert pal == PAL
    assert got == frames


@pytest.mark.parametrize("head,xored", [(87, True), (95, False)])
def test_sprite_frames(head, xored):
    """Champions' sprites XOR their frames with the first as pictures do;
    Death Knights' (the 95-byte header) store each frame whole."""
    rng = random.Random(head + 1)
    frames = [(1, rand_rows(rng, 6, 24)), (1, rand_rows(rng, 6, 24))]
    bl, _ = gbdaa.blocks(archive6([(2, picture_block(frames, head=head, xor=xored))]))
    assert gbdaa.picture(bl[2], sprite=True)[1] == frames
    if not xored:
        assert gbdaa.picture(bl[2])[1] != frames      # a picture would undo it


def test_ilbm_rule_is_not_the_dos_rule():
    raw = bytes(10) + b"\x01\x02" + b"\xff" * 40
    assert gbdaa.unpack_ilbm(pack_runs(raw, ilbm=True)) == raw
    assert gbdaa.unpack_dos(pack_runs(raw, ilbm=False)) == raw
    assert gbdaa.unpack_dos(pack_runs(raw, ilbm=True)) != raw


@pytest.mark.parametrize("n,w8,spare", [(1, 11, 0), (6, 3, 2), (25, 3, 2), (1, 6, 0)])
def test_image_strip(n, w8, spare):
    rng = random.Random(n * 100 + w8)
    h = 5
    items = [rand_rows(rng, h, 8 * w8) for _ in range(n)]
    strip = [sum((it[y] for it in items), []) for y in range(h)]
    stride = (n * w8 + 1) & ~1
    block = (struct.pack(">HHHHB", h, w8, 0, 0, n) + rgb4(PAL)
             + to_planes(strip, 5, stride, h) + bytes(spare))
    bl, kind = gbdaa.blocks(archive9([(1, block)]))
    assert kind == 9
    pal, got = gbdaa.image(bl[1])
    assert pal == PAL and got == items


def test_wall_tiles_four_planes_no_colours():
    rng = random.Random(4)
    n, h = 70, 8
    items = [rand_rows(rng, h, 8, 16) for _ in range(n)]
    strip = [sum((it[y] for it in items), []) for y in range(h)]
    block = struct.pack(">HHHHB", h, 1, 0, 0, n) + to_planes(strip, 4, n, h)
    pal, got = gbdaa.image(block)
    assert pal is None and got == items


def test_bad_block_left_out():
    good = struct.pack(">HHHHB", 1, 2, 0, 0, 1) + rgb4(PAL) + bytes(10)
    data = bytearray(archive9([(1, good), (2, good)]))
    # Make block 2 claim one more unpacked byte than it holds.
    base = struct.unpack_from(">H", data)[0]
    struct.pack_into(">H", data, 2 + 9 + 5, len(good) + 1)
    bl, _ = gbdaa.blocks(bytes(data))
    assert list(bl) == [1]


def test_not_an_archive():
    with pytest.raises(gbdaa.DaaError):
        gbdaa.blocks(b"\x00")
    with pytest.raises(gbdaa.DaaError):
        gbdaa.picture(bytes(20))


REAL = [d for d in os.environ.get("GBDAA_DIR", "").split(os.pathsep) if d]


@pytest.mark.skipif(not REAL, reason="GBDAA_DIR not set (game data is not committed)")
def test_every_real_archive_reads():
    files = [f for d in REAL for f in glob.glob(os.path.join(d, "*"))
             if f.lower().endswith(".daa")
             and os.path.basename(f).lower() not in ("pointers.daa", "globals.daa")]
    assert files
    for f in files:
        gbdaa.all_images(open(f, "rb").read())
