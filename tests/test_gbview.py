"""src/engine/gbview.c against tools/gbdaxwall.py: Champions of Krynn's 3D
view as the game draws it.

The Python is the reference (checked against DOS screenshots). The C must
draw the same 88 x 88 pixels for every square and facing of every
Champions map with its wall sets, when the machine has the game; and on
synthetic archives, so the comparison runs without it. The game data is
never committed.
"""
import os
import struct
import subprocess
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))

import ecl                                                     # noqa: E402
import gbdaxwall                                               # noqa: E402
import gbgeo                                                   # noqa: E402

ROOT = os.path.join(os.path.dirname(__file__), "..")
SRC = [os.path.join(ROOT, "src", "engine", "gbview.c"),
       os.path.join(ROOT, "src", "engine", "gbdax.c"),
       os.path.join(ROOT, "tests", "gbview_host.c")]
COK = os.path.expanduser(
    "~/.local/share/Steam/steamapps/common/Dungeons & Dragons Krynn Series/"
    "games/Champions of Krynn/GAME/COK")


@pytest.fixture(scope="module")
def cbin(tmp_path_factory):
    exe = str(tmp_path_factory.mktemp("gbview") / "gbview_host")
    subprocess.run(["cc", "-O2", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                    "-o", exe] + SRC, check=True)
    return exe


def c_views(cbin, folder, geo, gmap, sets, ats, sky=11, hour=12):
    args = [cbin, folder, str(geo), str(gmap), sets, ats[0], str(sky),
            str(hour)] + ats[1:]
    out = subprocess.run(args, check=True, capture_output=True,
                         text=True).stdout.split()
    assert not out[0].startswith("ERR"), out
    return [[int(c, 16) for c in line] for line in out]


def py_view(folder, geo, gmap, sets, at, sky=11, hour=12):
    with open(os.path.join(folder, "GEO%d.DAX" % geo), "rb") as f:
        m = gbgeo.GbMap.from_gen1_block(ecl.dax_blocks(f.read())[gmap])
    ws = gbdaxwall.WallSets(folder, geo)
    for i, b in enumerate(int(v) for v in sets.split(",")):
        if b != 255 and ws.defs[i] is None:
            ws.load(i + 1, b)
    x, y, f = at.split(",")
    px = gbdaxwall.View(m, ws, sky=sky).draw(int(x), int(y), "NESW".index(f) * 2,
                                            ws._dax("SKY.DAX"), hour)
    return [c for row in px for c in row]


# --- synthetic archives ---------------------------------------------------

def dax(blocks):
    """A DAX archive of literal runs only."""
    table, body = b"", b""
    for bid, data in blocks.items():
        packed = b""
        for p in range(0, len(data), 128):
            chunk = data[p:p + 128]
            packed += bytes([len(chunk) - 1]) + chunk
        table += struct.pack("<BIHH", bid, len(body), len(data), len(packed))
        body += packed
    return struct.pack("<H", len(table)) + table + body


def tile_block(n, seed):
    px = bytearray()
    for i in range(n):
        for k in range(32):
            hi, lo = (seed + i + k) % 16, (seed * 3 + i * 5 + k) % 16
            px.append(hi << 4 | lo)
    return struct.pack("<HHHHB", 8, 1, 0, 0, n) + bytes(8) + bytes(px)


def picture(h, w8, seed):
    px = bytes(((seed + i) % 16) << 4 | ((seed + 7 * i) % 16)
               for i in range(h * w8 * 4))
    return struct.pack("<HHHHB", h, w8, 0, 0, 1) + bytes(8) + px


@pytest.fixture(scope="module")
def synth(tmp_path_factory):
    d = tmp_path_factory.mktemp("cok")
    planes = bytearray(1024)
    for i in range(256):                      # walls with every slot
        planes[i] = ((i * 7) % 16) << 4 | ((i * 11) % 16)
        planes[256 + i] = ((i * 13) % 16) << 4 | ((i * 3) % 16)
        planes[512 + i] = 0x40 if i % 3 else 0x90
    (d / "GEO1.DAX").write_bytes(dax({5: b"\x00\x04" + bytes(planes)}))
    defs = bytes((i * 37 + 0x2E) % 0xB9 + 1 for i in range(780 * 2))
    defs3 = bytes((i * 29) % 0x73 + 1 for i in range(780))
    (d / "WALLDEF1.DAX").write_bytes(dax({1: defs, 4: defs3}))
    (d / "8X8D1.DAX").write_bytes(dax({11: tile_block(70, 1),
                                        12: tile_block(70, 2),
                                        4: tile_block(70, 3),
                                        203: tile_block(45, 4),
                                        202: tile_block(38, 5)}))
    (d / "SKY.DAX").write_bytes(dax({250: picture(16, 11, 6),
                                     251: picture(24, 3, 7),
                                     252: picture(48, 11, 8)}))
    return str(d)


def test_synthetic_views_match_the_reference(cbin, synth):
    ats = ["%d,%d,%s" % (x, y, f) for x in (0, 5, 15) for y in (0, 9, 15)
           for f in "NESW"]
    for sky, hour in ((11, 3), (11, 15), (11, 17), (0, 12)):
        got = c_views(cbin, synth, 1, 5, "1,4,255", ats, sky, hour)
        for at, view in zip(ats, got):
            assert view == py_view(synth, 1, 5, "1,4,255", at, sky, hour), \
                (at, sky, hour)


def test_a_group_loaded_into_set_2_is_shifted(cbin, synth):
    # WALLDEF block 4 alone into set 2 moves its ids past 0x2D by 0x46
    ats = ["7,7,N", "7,7,E", "3,12,S"]
    got = c_views(cbin, synth, 1, 5, "255,4,255", ats)
    for at, view in zip(ats, got):
        assert view == py_view(synth, 1, 5, "255,4,255", at)


# --- the game, when the machine has it ------------------------------------

def cok_maps():
    """(geo, map, LOAD_PIECES) for every Champions map a set fits."""
    out = []
    if not os.path.isdir(COK):
        return out
    for geo in (1, 2, 3):
        with open(os.path.join(COK, "GEO%d.DAX" % geo), "rb") as f:
            maps = sorted(ecl.dax_blocks(f.read()))
        with open(os.path.join(COK, "WALLDEF%d.DAX" % geo), "rb") as f:
            defs = sorted(ecl.dax_blocks(f.read()))
        for gm in maps:
            out.append((geo, gm, "%d,255,255" % defs[0]))
    return out


@pytest.mark.skipif(not os.path.isdir(COK), reason="no Champions of Krynn here")
def test_every_champions_map_matches_the_reference(cbin):
    ats = ["%d,%d,%s" % (x, y, f) for x in range(0, 16, 3)
           for y in range(1, 16, 4) for f in "NESW"]
    for geo, gm, sets in cok_maps():
        got = c_views(cbin, COK, geo, gm, sets, ats, 0, 0)
        for at, view in zip(ats, got):
            assert view == py_view(COK, geo, gm, sets, at, 0, 0), (geo, gm, at)


@pytest.mark.skipif(not os.path.isdir(COK), reason="no Champions of Krynn here")
def test_throtl_gate(cbin):
    """Throtl (GEO1 map 32, LOAD_PIECES 1,2,255) at 7,15 facing north: the
    open archway DOS draws, its top a band of sky between the pillars."""
    view = c_views(cbin, COK, 1, 32, "1,2,255", ["7,15,N"], 0, 0)[0]
    assert view == py_view(COK, 1, 32, "1,2,255", "7,15,N", 0, 0)
    row = view[10 * 88:11 * 88]
    assert row[44] == 0 and row[2] != 0 and row[85] != 0
