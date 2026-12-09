"""src/engine/gbdaxart.c against tools/gbdaxart.py: Champions' and Death
Knights' pictures (.DAX) as the GLIB picture libraries the engine draws.

The Python is the reference. The C, assembled as the engine assembles a
library (the head, then each picture), must write the same bytes on
synthetic blocks (still and animated pictures, sprites' three frames, a big
picture's plain frame, rows that test every packing rule) and on every PIC,
SPRIT and BIGPIC archive of the two games when the machine has them. The
game data is never committed.
"""
import glob
import os
import random
import struct
import subprocess
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))

import ecl                                                     # noqa: E402
import gbdaxart                                                # noqa: E402
import art_convert                                             # noqa: E402

ROOT = os.path.join(os.path.dirname(__file__), "..")
SRC = [os.path.join(ROOT, "src", "engine", "gbdaxart.c"),
       os.path.join(ROOT, "src", "engine", "gbdax.c"),
       os.path.join(ROOT, "tests", "gbdaxart_host.c")]
KRYNN = os.path.expanduser(
    "~/.local/share/Steam/steamapps/common/Dungeons & Dragons Krynn Series/games")
GAMES = [os.path.join(KRYNN, "Champions of Krynn", "GAME", "COK"),
         os.path.join(KRYNN, "Death Knights of Krynn", "GAME", "DKK")]


@pytest.fixture(scope="module")
def cbin(tmp_path_factory):
    exe = str(tmp_path_factory.mktemp("gbdaxart") / "gbdaxart_host")
    subprocess.run(["cc", "-O2", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                    "-o", exe] + SRC, check=True)
    return exe


def c_build(cbin, out, shift, files):
    r = subprocess.run([cbin, str(out), str(shift)] + [str(f) for f in files],
                       check=True, capture_output=True, text=True).stdout.strip()
    assert not r.startswith("ERR"), r
    return out.read_bytes()


def dax(blocks):
    toc, body = bytearray(), bytearray()
    for bid, data in blocks:
        packed = b"".join(bytes([len(data[i:i + 128]) - 1]) + data[i:i + 128]
                          for i in range(0, len(data), 128))
        toc += struct.pack("<BIHH", bid, len(body), len(data), len(packed))
        body += packed
    return struct.pack("<H", len(toc)) + bytes(toc) + bytes(body)


def block(rnd, sizes, plain=False):
    """Frames of (h, w); pixel rows mixing long runs, pairs and noise."""
    def pixels(h, w):
        out = bytearray()
        for _ in range(h):
            row = []
            while len(row) < w:
                kind = rnd.randrange(4)
                v = rnd.randrange(16)
                row += [v] * (rnd.randrange(3, 200) if kind == 0 else
                              2 if kind == 1 else 1)
            row = row[:w]
            out += bytes(row[i] << 4 | row[i + 1] for i in range(0, w, 2))
        return bytes(out)
    if plain:
        h, w = sizes[0]
        return struct.pack("<HHHHB", h, w // 8, 0, 0, 1) + bytes(8) + pixels(h, w)
    b = bytearray([len(sizes)])
    for h, w in sizes:
        b += struct.pack("<IHHHHB", rnd.randrange(30), h, w // 8, 1, 2, 1) + bytes(8)
        b += pixels(h, w)
    return bytes(b)


def test_frames_read_back():
    rnd = random.Random(1)
    b = block(rnd, [(88, 88), (65, 40)])
    fr = gbdaxart.frames(b)
    assert [(h, w) for _, h, w, _, _, _ in fr] == [(88, 88), (65, 40)]
    big = block(rnd, [(120, 304)], plain=True)
    assert [(h, w) for _, h, w, _, _, _ in gbdaxart.frames(big)] == [(120, 304)]
    with pytest.raises(gbdaxart.DaxArtError):
        gbdaxart.frames(b + b"\0")


def test_synthetic_libraries_match_reference(cbin, tmp_path):
    rnd = random.Random(1991)
    blocks = [(6, block(rnd, [(88, 88)])),
              (24, block(rnd, [(88, 88), (88, 88), (88, 88)])),
              (33, block(rnd, [(88, 56), (73, 32), (57, 24)])),
              (113, block(rnd, [(120, 304)], plain=True))]
    f = tmp_path / "T.DAX"
    f.write_bytes(dax(blocks))
    for shift in (0, 128):
        want = gbdaxart.library(blocks, shift)
        assert c_build(cbin, tmp_path / "OUT.CTL", shift, [f]) == want
    assert (c_build(cbin, tmp_path / "OUT.CTL", -1, [f])
            == gbdaxart.library(blocks, 0, sprite=True))
    # and the rows decode back to the pixels, 32 + index
    lib = art_convert.parse(gbdaxart.library(blocks))
    pic = art_convert.parse(lib["entries"][2])
    ent = pic["entries"][1]
    h, w = struct.unpack(">H", ent[:2])[0], ent[6] * 8
    px = gbdaxart.frames(dict(blocks)[24])[0][5]
    lin = art_convert.rle_decode(ent[8:], w * h)
    assert list(lin) == [32 + v for v in px]


def test_pic_frames_after_the_first_are_xored_with_it():
    """frames(xor=True): frame k > 0 is its bytes XOR frame 0's, all but the
    last byte (load_pic_final's bound)."""
    rnd = random.Random(3)
    b = bytearray(block(rnd, [(8, 16), (8, 16)]))
    f0, f1 = 1 + 21, 1 + 21 + 64 + 21
    want = bytes(rnd.randrange(256) for _ in range(64))
    for i in range(64):
        b[f1 + i] = want[i] ^ b[f0 + i] if i < 63 else want[i]
    got = gbdaxart.frames(bytes(b), xor=True)[1][5]
    assert got == [n for c in want for n in (c >> 4, c & 15)]
    assert gbdaxart.frames(bytes(b))[1][5] != got


@pytest.mark.skipif(not os.path.isdir(GAMES[1]), reason="the games are not on this machine")
@pytest.mark.parametrize("kind,shift", [("PIC", 0), ("BIGPIC", 128), ("SPRIT", -1)])
def test_real_libraries_match_reference(cbin, tmp_path, kind, shift):
    for game in GAMES:
        files = sorted(glob.glob(os.path.join(game, kind + "?.DAX")))
        if not files:
            continue
        want = gbdaxart.library(gbdaxart.archive_blocks(files), max(shift, 0),
                                sprite=shift < 0)
        assert c_build(cbin, tmp_path / "OUT.CTL", shift, files) == want, (game, kind)


def test_sprite_frames_decode_transparent():
    """A sprite frame decodes (art_convert.m23_decode, the linear layout)
    to SPRITE_BASE + index where the index is not 0 (13 as 0, black),
    nothing where it is, and sits at -8y, -8x."""
    rnd = random.Random(7)
    b = block(rnd, [(88, 56), (73, 32), (57, 24)])
    lib = art_convert.parse(gbdaxart.library([(33, b)], sprite=True))
    pic = art_convert.parse(lib["entries"][1])
    assert struct.unpack(">HHH", pic["entries"][0][:6]) == (5, 176, 16)
    for ent, (_, h, w, x, y, px) in zip(pic["entries"][1:], gbdaxart.frames(b)):
        assert struct.unpack(">Hhh", ent[:6]) == (h, -8 * y, -8 * x)
        assert ent[6] * 8 == w and ent[7] == 0xc7
        got, mask, _ = art_convert.m23_decode(ent[8:], w, h, False)
        assert list(mask) == [1 if v else 0 for v in px]
        assert [g for g, m in zip(got, mask) if m] == [176 + (0 if v == 13 else v)
                                                       for v in px if v]


# --- combat floors -----------------------------------------------------------

FRUA = os.path.join(ROOT, "data", "work", "gamedata")


def template(rnd, ntiles, extra):
    """A TILE library like FRUA's DungCom/WildCom sets: the palette (CLUT
    32..255), then `ntiles + extra` raw 24 x 24 tiles over 0..63."""
    pal = struct.pack(">HHH", 1, 32, 224) + bytes([0, 0xc8]) + bytes(
        rnd.randrange(256) for _ in range(224 * 3))
    tiles = [struct.pack(">Hhh", 24, 0, 0) + bytes([3, 0xc0])
             + bytes(rnd.randrange(64) for _ in range(576))
             for _ in range(ntiles + extra)]
    return gbdaxart._glib([pal] + tiles, b"TILE")


def tile_block(rnd, n):
    return struct.pack("<HHHHB", 24, 3, 0, 0, n) + bytes(8) + bytes(
        rnd.randrange(256) for _ in range(n * 288))


def c_combat(cbin, tmp_path, block, tmpl, rand=None):
    (tmp_path / "C.DAX").write_bytes(dax([(1, block)]))
    (tmp_path / "T.CTL").write_bytes(tmpl)
    if rand is not None:
        (tmp_path / "R.DAX").write_bytes(dax([(1, rand)]))
    r = subprocess.run([cbin, str(tmp_path / "O.CTL"), "combat",
                        str(tmp_path / "C.DAX"), str(tmp_path / "T.CTL")]
                       + ([str(tmp_path / "R.DAX")] if rand is not None else []),
                       check=True, capture_output=True, text=True).stdout.strip()
    assert not r.startswith("ERR"), r
    return (tmp_path / "O.CTL").read_bytes()


def test_synthetic_combat_sets_match_reference(cbin, tmp_path):
    rnd = random.Random(11)
    for n, extra in ((25, 1), (38, 2), (3, 0), (0, 3)):
        b, t = tile_block(rnd, n), template(rnd, n, extra)
        assert c_combat(cbin, tmp_path, b, t) == gbdaxart.combat_set(b, t), n
    b, t = tile_block(rnd, 35), template(rnd, 40, 0)       # Champions' wild
    r = tile_block(rnd, 6)
    assert (c_combat(cbin, tmp_path, b, t, rand=r)
            == gbdaxart.cok_wild_set(b, r, t))


def test_combat_set_in_an_order():
    """With an order, FRUA's tile k is the block's tile order[k]; None keeps
    FRUA's tile, and an order naming a tile the block lacks is refused."""
    rnd = random.Random(8)
    b, t = tile_block(rnd, 3), template(rnd, 4, 0)
    out = art_convert.parse(gbdaxart.combat_set(b, t, (2, 0, None, 2)))
    src = art_convert.parse(t)
    for k, j in ((0, 2), (1, 0), (3, 2)):
        px = [n for c in b[17 + 288 * j:17 + 288 * (j + 1)] for n in (c >> 4, c & 15)]
        assert list(out["entries"][1 + k][8:]) == [144 + v for v in px]
    assert out["entries"][3] == src["entries"][3]
    with pytest.raises(gbdaxart.DaxArtError):
        gbdaxart.combat_set(b, t, (0, 3))
    assert len(gbdaxart.COK_WILD) == len(gbdaxart.COK_RAND) == 40


def test_cok_wild_set_lays_both_blocks():
    """Champions' floor: WILDCOM's tile k at k for k < 34, RANDCOM's tile
    k - 34 at 34..39, every tile the game's."""
    rnd = random.Random(12)
    b, r, t = tile_block(rnd, 35), tile_block(rnd, 6), template(rnd, 40, 0)
    out = art_convert.parse(gbdaxart.cok_wild_set(b, r, t))

    def px(blk, j):
        return [144 + n for c in blk[17 + 288 * j:17 + 288 * (j + 1)]
                for n in (c >> 4, c & 15)]
    for k in range(40):
        want = px(b, k) if k < 34 else px(r, k - 34)
        assert list(out["entries"][1 + k][8:]) == want, k


def test_c_refuses_an_order_past_the_block(cbin, tmp_path):
    """Champions' order names tile 33: a block of 33 tiles is refused, as
    the reference refuses it."""
    rnd = random.Random(9)
    b, t, rb = tile_block(rnd, 33), template(rnd, 40, 0), tile_block(rnd, 6)
    with pytest.raises(gbdaxart.DaxArtError):
        gbdaxart.combat_set(b, t, gbdaxart.COK_WILD)
    (tmp_path / "C.DAX").write_bytes(dax([(1, b)]))
    (tmp_path / "T.CTL").write_bytes(t)
    (tmp_path / "R.DAX").write_bytes(dax([(1, rb)]))
    r = subprocess.run([cbin, str(tmp_path / "O.CTL"), "combat",
                        str(tmp_path / "C.DAX"), str(tmp_path / "T.CTL"),
                        str(tmp_path / "R.DAX")],
                       check=True, capture_output=True, text=True).stdout.strip()
    assert r.startswith("ERR"), r


def test_combat_set_tiles_and_colours():
    """The block's tiles are 144 + index, the EGA colours at 144..159; the
    rest of the palette and FRUA's later tiles are as they were."""
    rnd = random.Random(5)
    b, t = tile_block(rnd, 4), template(rnd, 4, 1)
    out = art_convert.parse(gbdaxart.combat_set(b, t))
    src = art_convert.parse(t)
    q = 8 + 3 * (144 - 32)
    assert out["entries"][0][q:q + 48] == b"".join(bytes(c) for c in gbdaxart.EGA)
    assert out["entries"][0][:q] == src["entries"][0][:q]
    assert out["entries"][0][q + 48:] == src["entries"][0][q + 48:]
    for k in range(4):
        px = [n for c in b[17 + 288 * k:17 + 288 * (k + 1)] for n in (c >> 4, c & 15)]
        assert list(out["entries"][1 + k][8:]) == [144 + v for v in px]
    assert out["entries"][5] == src["entries"][5]


@pytest.mark.skipif(not os.path.isdir(GAMES[1])
                    or not os.path.exists(os.path.join(FRUA, "DUNGCOM.CTL")),
                    reason="the games are not on this machine")
def test_real_combat_sets_match_reference(cbin, tmp_path):
    for kind, game in (("DUNGCOM", GAMES[0]), ("DUNGCOM", GAMES[1]),
                       ("WILDCOM", GAMES[1]), ("WILDCOM", GAMES[0])):
        lib = art_convert.parse(open(os.path.join(FRUA, kind + ".CTL"), "rb").read())
        t = lib["entries"][1]
        with open(os.path.join(game, kind + ".DAX"), "rb") as f:
            b = ecl.dax_blocks(f.read())[1]
        cok = kind == "WILDCOM" and game == GAMES[0]
        rpath = os.path.join(game, "RANDCOM.DAX")
        if cok:
            with open(rpath, "rb") as f:
                want = gbdaxart.cok_wild_set(b, ecl.dax_blocks(f.read())[1], t)
        else:
            want = gbdaxart.combat_set(b, t)
        (tmp_path / "C.DAX").write_bytes(open(os.path.join(game, kind + ".DAX"), "rb").read())
        (tmp_path / "T.CTL").write_bytes(t)
        r = subprocess.run([cbin, str(tmp_path / "O.CTL"), "combat",
                            str(tmp_path / "C.DAX"), str(tmp_path / "T.CTL")]
                           + ([rpath] if cok else []),
                           check=True, capture_output=True, text=True).stdout.strip()
        assert not r.startswith("ERR"), r
        assert (tmp_path / "O.CTL").read_bytes() == want, (kind, game)


def c_dungeon(cbin, tmp_path, block, tmpl, rand=None):
    (tmp_path / "C.DAX").write_bytes(dax([(1, block)]))
    (tmp_path / "T.CTL").write_bytes(tmpl)
    if rand is not None:
        (tmp_path / "R.DAX").write_bytes(dax([(1, rand)]))
    return subprocess.run([cbin, str(tmp_path / "O.CTL"), "dungeon",
                           str(tmp_path / "C.DAX"), str(tmp_path / "T.CTL")]
                          + ([str(tmp_path / "R.DAX")] if rand is not None else []),
                          check=True, capture_output=True, text=True).stdout.strip()


def test_synthetic_dungeon_sets_match_reference(cbin, tmp_path):
    rnd = random.Random(21)
    b, t, r = tile_block(rnd, 25), template(rnd, 40, 0), tile_block(rnd, 6)
    for rand in (None, r):
        out = c_dungeon(cbin, tmp_path, b, t, rand)
        assert not out.startswith("ERR"), out
        assert ((tmp_path / "O.CTL").read_bytes()
                == gbdaxart.dungeon_set(b, t, rand)), rand is None


def test_dkk_furniture_goes_on_the_floor():
    """Death Knights': DUNGCOM's tiles at 0..24, and the table and chair
    take the floor tile's pixel exactly where they show the grass tile's;
    Champions': RANDCOM's six at 34..39 and nothing else moved."""
    rnd = random.Random(22)
    b, t, r = tile_block(rnd, 25), template(rnd, 40, 0), tile_block(rnd, 6)
    src = art_convert.parse(t)["entries"]
    grass = src[1 + 37][8:]
    for k in (38, 39):          # half the pixels are grass
        e = bytearray(src[1 + k])
        for i in range(0, 576, 2):
            e[8 + i] = grass[i]
        src[1 + k] = bytes(e)
    t = gbdaxart._glib(src, b"TILE")
    out = art_convert.parse(gbdaxart.dungeon_set(b, t))["entries"]
    floor = out[1 + 22][8:]

    def px(blk, j):
        return [144 + n for c in blk[17 + 288 * j:17 + 288 * (j + 1)]
                for n in (c >> 4, c & 15)]
    assert list(floor) == px(b, 22)
    for k in (38, 39):
        want = [floor[i] if src[1 + k][8 + i] == grass[i] else src[1 + k][8 + i]
                for i in range(576)]
        assert list(out[1 + k][8:]) == want
        assert any(out[1 + k][8 + i] != floor[i] for i in range(1, 576, 2))
    assert out[1 + 37] == src[1 + 37] and out[1 + 30] == src[1 + 30]
    cok = art_convert.parse(gbdaxart.dungeon_set(b, t, r))["entries"]
    for k in range(40):
        want = px(b, k) if k < 25 else px(r, k - 34) if k >= 34 else list(src[1 + k][8:])
        assert list(cok[1 + k][8:]) == want, k


def test_dkk_furniture_refuses_a_short_set(cbin, tmp_path):
    """FRUA's DungCom set has 26 tiles: no table and chair to put down."""
    rnd = random.Random(23)
    b, t = tile_block(rnd, 25), template(rnd, 26, 0)
    with pytest.raises(gbdaxart.DaxArtError):
        gbdaxart.dungeon_set(b, t)
    assert c_dungeon(cbin, tmp_path, b, t).startswith("ERR")


@pytest.mark.skipif(not os.path.isdir(GAMES[1])
                    or not os.path.exists(os.path.join(FRUA, "WILDCOM.CTL")),
                    reason="the games are not on this machine")
def test_real_dungeon_sets_match_reference(cbin, tmp_path):
    t = art_convert.parse(open(os.path.join(FRUA, "WILDCOM.CTL"), "rb").read())["entries"][1]
    for game in GAMES:
        with open(os.path.join(game, "DUNGCOM.DAX"), "rb") as f:
            b = ecl.dax_blocks(f.read())[1]
        rpath = os.path.join(game, "RANDCOM.DAX")
        rand = None
        if os.path.exists(rpath):
            with open(rpath, "rb") as f:
                rand = ecl.dax_blocks(f.read())[1]
        out = c_dungeon(cbin, tmp_path, b, t, rand)
        assert not out.startswith("ERR"), out
        assert (tmp_path / "O.CTL").read_bytes() == gbdaxart.dungeon_set(b, t, rand), game


def icon_block(rnd, h, w8):
    return struct.pack("<HHHHB", h, w8, 0, 0, 1) + bytes(8) + bytes(
        rnd.choice((0, 0, rnd.randrange(256))) for _ in range(h * w8 * 4))


def c_icons(cbin, tmp_path, data):
    (tmp_path / "I.DAX").write_bytes(data)
    r = subprocess.run([cbin, str(tmp_path / "O.CTL"), "icons", str(tmp_path / "I.DAX")],
                       check=True, capture_output=True, text=True).stdout.strip()
    assert not r.startswith("ERR"), r
    return (tmp_path / "O.CTL").read_bytes()


def test_synthetic_icon_libraries_match_reference(cbin, tmp_path):
    """Every shape the games have (24 or 48 a side, 40 wide, 25 rows), a
    block that is no icon left out of both."""
    rnd = random.Random(3)
    blocks = [(0, icon_block(rnd, 24, 5)), (1, icon_block(rnd, 24, 3)),
              (2, icon_block(rnd, 48, 6)), (11, icon_block(rnd, 48, 3)),
              (45, icon_block(rnd, 25, 3)), (60, b"\x01" + bytes(40)),
              (128, icon_block(rnd, 24, 5)), (129, icon_block(rnd, 24, 3))]
    assert c_icons(cbin, tmp_path, dax(blocks)) == gbdaxart.icon_library(blocks)


def test_icon_library_is_frua_cpic_shaped():
    """A flat TILE library with an id table (the block ids as they are), the
    palette at 144..159 (the floor set's), then a raw frame per block: 255
    where EGA 0 is, 144 + index elsewhere."""
    rnd = random.Random(8)
    b = icon_block(rnd, 24, 3)
    lib = art_convert.parse(gbdaxart.icon_library([(7, b), (135, b)]))
    assert lib["tag"] == b"TILE" and lib["id_table"] == 1 and lib["count"] == 4
    t = lib["entries"][0]
    assert struct.unpack(">HHHHH", t) == (2, 7, 2, 135, 3)
    assert struct.unpack_from(">HHH", lib["entries"][1]) == (5, 144, 16)
    e = lib["entries"][2]
    assert struct.unpack_from(">Hhh", e) == (24, 0, 0) and e[6:8] == bytes([3, 0xc5])
    px = [n for c in b[17:] for n in (c >> 4, c & 15)]
    assert list(e[8:]) == [255 if v == 0 else 144 + v for v in px]


@pytest.mark.skipif(not os.path.isdir(GAMES[1]), reason="the games are not on this machine")
def test_real_icon_libraries_match_reference(cbin, tmp_path):
    files = sorted(glob.glob(os.path.join(GAMES[0], "CPIC?.DAX"))) + \
        [os.path.join(GAMES[1], "CPIC1.DAX")]
    for f in files:
        data = open(f, "rb").read()
        want = gbdaxart.icon_library(sorted(ecl.dax_blocks(data).items()))
        assert c_icons(cbin, tmp_path, data) == want, f
        assert art_convert.parse(want)["count"] > 40, f


def test_combat_set_needs_the_palette_to_reach_159(cbin, tmp_path):
    """The template's palette must hold 144..159: to 159 it is a set, one
    short is refused by both."""
    rnd = random.Random(9)
    b = tile_block(rnd, 2)
    for cnt, ok in ((128, True), (127, False)):
        pal = struct.pack(">HHH", 1, 32, cnt) + bytes([0, 0xc8]) + bytes(3 * cnt)
        tiles = [struct.pack(">Hhh", 24, 0, 0) + bytes([3, 0xc0]) + bytes(576)
                 for _ in range(3)]
        t = gbdaxart._glib([pal] + tiles, b"TILE")
        (tmp_path / "C.DAX").write_bytes(dax([(1, b)]))
        (tmp_path / "T.CTL").write_bytes(t)
        r = subprocess.run([cbin, str(tmp_path / "O.CTL"), "combat",
                            str(tmp_path / "C.DAX"), str(tmp_path / "T.CTL")],
                           check=True, capture_output=True, text=True).stdout.strip()
        if ok:
            assert not r.startswith("ERR") and \
                (tmp_path / "O.CTL").read_bytes() == gbdaxart.combat_set(b, t)
        else:
            assert r.startswith("ERR")
            with pytest.raises(gbdaxart.DaxArtError):
                gbdaxart.combat_set(b, t)
