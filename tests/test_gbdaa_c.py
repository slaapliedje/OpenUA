"""src/engine/gbdaa.c against tools/gbdaa.py and tools/gbdaaart.py: the
Amiga Gold Box art read a block at a time and written as the engine's
picture libraries, byte for byte, on synthetic archives (both table
shapes, both packings, pictures, sprites of both headers, a big picture)
and on every real PIC, SPRIT and BIGPIC archive when GBDAA_DIR names
unpacked WHDLoad data folders (os.pathsep between them). The game data is
never committed.
"""
import glob
import os
import random
import struct
import subprocess
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
sys.path.insert(0, os.path.dirname(__file__))

import gbdaa                                                       # noqa: E402
import gbdaaart                                                    # noqa: E402
from test_gbdaa import (PAL, archive6, archive9, picture_block,    # noqa: E402
                        rand_rows, rgb4, to_planes)

ROOT = os.path.join(os.path.dirname(__file__), "..")
SRC = [os.path.join(ROOT, "src", "engine", "gbdaa.c"),
       os.path.join(ROOT, "tests", "gbdaa_host.c")]


@pytest.fixture(scope="module")
def cbin(tmp_path_factory):
    exe = str(tmp_path_factory.mktemp("gbdaa") / "gbdaa_host")
    subprocess.run(["cc", "-O2", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                    "-o", exe] + SRC, check=True)
    return exe


def c_blocks(cbin, tmp_path, data):
    f, d = tmp_path / "a.daa", tmp_path / "blk"
    d.mkdir(exist_ok=True)
    for old in d.iterdir():
        old.unlink()
    f.write_bytes(data)
    r = subprocess.run([cbin, "blocks", str(f), str(d)], check=True,
                       capture_output=True, text=True).stdout.strip()
    assert not r.startswith("ERR"), r
    return {int(p.name): p.read_bytes() for p in d.iterdir()}


def c_conv(cbin, tmp_path, kind, block):
    f, o = tmp_path / "b.bin", tmp_path / "o.bin"
    f.write_bytes(block)
    r = subprocess.run([cbin, kind, str(f), str(o)], check=True,
                       capture_output=True, text=True).stdout.strip()
    return None if r.startswith("ERR") else o.read_bytes()


def py_conv(kind, block):
    try:
        if kind == "big":
            return gbdaaart.bigpicture(block)
        return gbdaaart.picture(block, kind == "sprite")
    except (gbdaa.DaaError, gbdaaart.DaaArtError):
        return None


def test_both_tables_and_packings(cbin, tmp_path):
    rng = random.Random(1)
    raws = [(i, bytes(rng.choice((0, 0, 0, 7, rng.randrange(256)))
                      for _ in range(rng.randrange(1, 900)))) for i in (3, 9, 200)]
    raws.append((9, b"second 9, left out"))
    for make in (archive6, archive9):
        data = make(raws)
        assert c_blocks(cbin, tmp_path, data) == gbdaa.blocks(data)[0]


def test_bad_dos_block_left_out(cbin, tmp_path):
    good = bytes(range(40))
    data = bytearray(archive9([(1, good), (2, good)]))
    struct.pack_into(">H", data, 2 + 9 + 5, len(good) + 1)
    assert c_blocks(cbin, tmp_path, bytes(data)) == gbdaa.blocks(bytes(data))[0]


@pytest.mark.parametrize("kind,head,xor", [("pic", 87, True), ("pic", 95, True),
                                           ("sprite", 87, True), ("sprite", 95, False)])
def test_pictures(cbin, tmp_path, kind, head, xor):
    rng = random.Random(head + xor)
    # long flat runs and noise: every packing rule, and both sprite cases
    flat = [[13 if head == 87 else 16] * 40 + [5] * 2 + [rng.randrange(32) for _ in range(270)]
            + [13 if head == 87 else 16] * 8 for _ in range(4)]
    frames = [(2, flat), (3, rand_rows(rng, 4, 320)), (1, flat)]
    block = bytearray(picture_block(frames, h=4, w8=40, head=head, xor=xor))
    struct.pack_into(">HH", block, 5, 3, 1)         # a sprite's x and y
    block = bytes(block)
    want = py_conv(kind, block)
    assert want is not None
    assert c_conv(cbin, tmp_path, kind, block) == want


@pytest.mark.parametrize("spare", [0, 2])
def test_bigpicture(cbin, tmp_path, spare):
    rng = random.Random(spare)
    h, w8 = 5, 11
    rows = rand_rows(rng, h, 8 * w8)
    stride = (w8 + 1) & ~1
    block = (struct.pack(">HHHHB", h, w8, 0, 0, 1) + rgb4(PAL)
             + to_planes(rows, 5, stride, h) + bytes(spare))
    assert c_conv(cbin, tmp_path, "big", block) == py_conv("big", block)


def test_not_pictures(cbin, tmp_path):
    for kind in ("pic", "sprite", "big"):
        assert c_conv(cbin, tmp_path, kind, bytes(20)) is None
    # a strip of several items is no big picture
    block = struct.pack(">HHHHB", 2, 1, 0, 0, 2) + rgb4(PAL) + to_planes(
        [[1] * 16, [2] * 16], 5, 2, 2)
    assert c_conv(cbin, tmp_path, "big", block) is None
    assert py_conv("big", block) is None


REAL = [d for d in os.environ.get("GBDAA_DIR", "").split(os.pathsep) if d]


@pytest.mark.skipif(not REAL, reason="GBDAA_DIR not set (game data is not committed)")
def test_every_real_picture(cbin, tmp_path):
    seen = 0
    for d in REAL:
        for f in sorted(glob.glob(os.path.join(d, "*"))):
            base = os.path.basename(f).upper()
            kind = ("big" if base.startswith("BIGPIC") else "sprite"
                    if base.startswith("SPRIT") else "pic" if base.startswith("PIC") else None)
            if kind is None or not base.endswith(".DAA"):
                continue
            data = open(f, "rb").read()
            blocks = c_blocks(cbin, tmp_path, data)
            assert blocks == gbdaa.blocks(data)[0], f
            for bid, b in sorted(blocks.items()):
                assert c_conv(cbin, tmp_path, kind, b) == py_conv(kind, b), (f, bid)
                seen += 1
    assert seen
