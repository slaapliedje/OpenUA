"""tools/gbdaaart.py: the Amiga pictures (.DAA) as the engine's picture
libraries, a DOS picture kept where the Amiga has none."""
import os
import random
import struct
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
sys.path.insert(0, os.path.dirname(__file__))

import gbdaaart                                                    # noqa: E402
import gbdaxart                                                    # noqa: E402
from test_gbdaa import PAL, archive6, picture_block, rand_rows     # noqa: E402
from test_gbdaxart import block as dos_block, dax                  # noqa: E402
import art_convert                                                 # noqa: E402


def entries(d):
    n = struct.unpack_from(">H", d, 8)[0]
    o = struct.unpack_from(">%dI" % (n + 1), d, 16)
    return [d[o[i]:o[i + 1]] for i in range(n)]


def unpack_rows(body, w, h):
    out, p = [], 0
    for _ in range(h):
        row = bytearray()
        while len(row) < w:
            c = body[p]
            p += 1
            if c < 128:
                row += body[p:p + c + 1]
                p += c + 1
            elif c > 128:
                row += bytes([body[p]]) * (257 - c)
                p += 1
        out.append(list(row))
    return out


def library_ids(lib):
    tab = entries(lib)[0]
    n = struct.unpack_from(">H", tab, 0)[0]
    return [struct.unpack_from(">HH", tab, 2 + 4 * k) for k in range(n)]


def folders(tmp_path, dos, ami, dkk=False):
    d, a = tmp_path / "dos", tmp_path / "ami"
    d.mkdir()
    a.mkdir()
    for name, data in dos.items():
        (d / name).write_bytes(data)
    for name, data in ami.items():
        (a / name).write_bytes(data)
    if dkk:
        (d / "DKK.CFG").write_bytes(b"")
    return str(d), str(a)


def test_pictures_by_id_amiga_first_dos_kept(tmp_path):
    rng = random.Random(1)
    a1 = [(1, rand_rows(rng, 6, 24)), (1, rand_rows(rng, 6, 24))]
    a2 = [(1, rand_rows(rng, 6, 24))]
    # The Amiga splits over other files: DOS PIC1 lists 5 and 9, PIC2 lists
    # 9 and 4; the Amiga has 9 in PIC1, 5 in PIC2 and no 4.
    ami = {"PIC1.DAA": archive6([(9, picture_block(a1))]),
           "pic2.daa": archive6([(5, picture_block(a2))])}
    drnd = random.Random(2)
    dos = {"PIC1.DAX": dax([(5, dos_block(drnd, [(8, 16)])), (9, dos_block(drnd, [(8, 16)]))]),
           "PIC2.DAX": dax([(9, dos_block(drnd, [(8, 16)])), (4, dos_block(drnd, [(8, 16)]))])}
    d, a = folders(tmp_path, dos, ami)
    done = gbdaaart.build_all(d, a, str(tmp_path))
    assert ("PICG.CTL", 2, 0) in done and ("PICH.CTL", 1, 1) in done
    g = (tmp_path / "PICG.CTL").read_bytes()
    assert [i for i, _ in library_ids(g)] == [5, 9]
    pic9 = entries(entries(g)[2])
    flags, start, count = struct.unpack_from(">HHH", pic9[0], 0)
    assert (start, count) == (gbdaaart.PIC_BASE, 32)
    assert [tuple(pic9[0][8 + 3 * i:11 + 3 * i]) for i in range(32)] == PAL
    assert len(pic9) == 1 + len(a1)
    for (_, rows), e in zip(a1, pic9[1:]):
        h, w = struct.unpack_from(">H", e, 0)[0], 8 * e[6]
        assert e[7] == 0xc2
        assert unpack_rows(e[8:], w, h) == [[gbdaaart.PIC_BASE + v for v in r] for r in rows]
    h = (tmp_path / "PICH.CTL").read_bytes()
    assert [i for i, _ in library_ids(h)] == [9, 4]
    # 4 is DOS's own, built as gbdaxart builds it
    assert entries(h)[2] == gbdaxart.picture(dict(gbdaxart.archive_blocks(
        [os.path.join(d, "PIC2.DAX")]))[4])


def test_death_knights_one_library(tmp_path):
    rng = random.Random(3)
    ami = {"PIC1.DAA": archive6([(1, picture_block([(1, rand_rows(rng, 6, 24))]))]),
           "PIC2.DAA": archive6([(2, picture_block([(1, rand_rows(rng, 6, 24))]))])}
    drnd = random.Random(4)
    dos = {"PIC1.DAX": dax([(2, dos_block(drnd, [(8, 16)]))]),
           "PIC3.DAX": dax([(1, dos_block(drnd, [(8, 16)]))])}
    d, a = folders(tmp_path, dos, ami, dkk=True)
    assert gbdaaart.build_all(d, a, str(tmp_path)) == [("PICG.CTL", 2, 0)]
    assert [i for i, _ in library_ids((tmp_path / "PICG.CTL").read_bytes())] == [2, 1]


def sprite_rows(rng, clear):
    rows = rand_rows(rng, 6, 24)
    rows[0][:6] = [clear] * 6
    return rows


@pytest.mark.parametrize("head,clear", [(87, 13), (95, 16)])
def test_sprites_see_through(tmp_path, head, clear):
    rng = random.Random(head)
    frames = [(1, sprite_rows(rng, clear)), (1, sprite_rows(rng, clear))]
    blk = picture_block(frames, head=head, xor=head == 87)
    assert gbdaaart.sprite_clear(blk) == clear
    lib = entries(gbdaaart.picture(blk, sprite=True))
    assert struct.unpack_from(">HHH", lib[0], 0)[1:] == (gbdaaart.SPRITE_BASE, 32)
    for (_, rows), e in zip(frames, lib[1:]):
        assert e[7] == 0xc7
        px, mask = art_convert.m23_decode(e[8:], 24, 6, False)[:2]
        flat = [v for r in rows for v in r]
        assert list(mask) == [0 if v == clear else 1 for v in flat]
        assert [p for p, m in zip(px, mask) if m] == \
            [gbdaaart.SPRITE_BASE + v for v in flat if v != clear]


def test_big_picture_from_an_image(tmp_path):
    from test_gbdaa import archive9, rgb4, to_planes
    rng = random.Random(5)
    rows = rand_rows(rng, 4, 16)
    raw = struct.pack(">HHHHB", 4, 2, 0, 0, 1) + rgb4(PAL) + to_planes(rows, 5, 2, 4)
    ami = {"BIGPIC1.DAA": archive9([(112, raw)])}
    dos = {"BIGPIC1.DAX": dax([(112, dos_block(random.Random(6), [(8, 16)], plain=True))])}
    d, a = folders(tmp_path, dos, ami)
    assert gbdaaart.build_all(d, a, str(tmp_path)) == [("BIGPIC.CTL", 1, 0)]
    lib = (tmp_path / "BIGPIC.CTL").read_bytes()
    assert [i for i, _ in library_ids(lib)] == [240]
    pic = entries(entries(lib)[1])
    assert unpack_rows(pic[1][8:], 16, 4) == [[32 + v for v in r] for r in rows]


def test_trailer_only_with_amiga_pictures(tmp_path):
    """A library holding an Amiga picture ends in TRAILER past its declared
    size (the engine rebuilds one without it); one of DOS pictures alone
    is gbdaxart's, unmarked."""
    rng = random.Random(7)
    ami = {"PIC1.DAA": archive6([(1, picture_block([(1, rand_rows(rng, 6, 24))]))])}
    drnd = random.Random(8)
    dos = {"PIC1.DAX": dax([(1, dos_block(drnd, [(8, 16)]))]),
           "PIC2.DAX": dax([(3, dos_block(drnd, [(8, 16)]))])}
    d, a = folders(tmp_path, dos, ami)
    gbdaaart.build_all(d, a, str(tmp_path))
    g, h = (tmp_path / "PICG.CTL").read_bytes(), (tmp_path / "PICH.CTL").read_bytes()
    for lib, marked in ((g, True), (h, False)):
        size = struct.unpack_from(">I", lib, 4)[0]
        assert lib[size:] == (gbdaaart.TRAILER if marked else b"")


# --- fights: floors and icons ------------------------------------------------

from test_gbdaa import archive9, rgb4, to_planes                   # noqa: E402
from test_gbdaxart import template as frua_set, tile_block         # noqa: E402
import gbdaa                                                       # noqa: E402

# Own colours no step from any EGA colour: every gun 2, 3, 7, 8, 12 or 13.
OWN = [(17 * a, 17 * b, 17 * c) for a, b, c in
       [(2, 3, 7), (3, 7, 8), (7, 8, 12), (8, 12, 13), (12, 13, 2), (13, 2, 3),
        (2, 8, 13), (3, 12, 2), (7, 13, 3), (8, 2, 7), (12, 3, 8), (13, 7, 12),
        (2, 2, 2), (13, 13, 13), (7, 7, 7), (3, 3, 12)]]
# Champions: its EGA half first, a step off in places (44e for 55f)
COK_PAL = [tuple(max(0, v - 17) if v == 85 else v for v in c) for c in gbdaa.EGA] + OWN
# Death Knights: its own half first, the EGA one after, out of order
DKK_PAL = OWN + [gbdaa.EGA[(k * 5) % 16] for k in range(16)]


def image_block(pal, items, h, w8):
    stride = (len(items) * w8 + 1) & ~1
    strip = [sum((it[y] for it in items), []) for y in range(h)]
    return (struct.pack(">HHHHB", h, w8, 0, 0, len(items)) + rgb4(pal)
            + to_planes(strip, 5, stride, h))


@pytest.mark.parametrize("pal,ega_first", [(COK_PAL, True), (DKK_PAL, False)])
def test_combat_slots(pal, ega_first):
    slots = gbdaaart.combat_slots(pal)
    for i, s in enumerate(slots):
        own = (i >= 16) == ega_first
        if own:
            assert s == 160 + i % 16
        else:
            assert 144 <= s < 160 and gbdaaart.near_ega(pal[i]) == s - 144


def test_combat_slots_refuse_two_own_colours_on_one_entry():
    with pytest.raises(gbdaaart.DaaArtError):
        gbdaaart.combat_slots(OWN + OWN[1:] + OWN[:1])


@pytest.mark.parametrize("pal", [COK_PAL, DKK_PAL])
def test_floor_tiles_and_colours(pal):
    rng = random.Random(len(pal) + pal[0][0])
    items = [rand_rows(rng, 24, 24) for _ in range(5)]
    t = frua_set(rng, 5, 2)
    out = gbdaaart.combat_set(image_block(pal, items, 24, 3), t)
    ents = art_convert.parse(out)
    slots = gbdaaart.combat_slots(pal)
    p = ents["offsets"][0]
    for k in range(5):
        e = ents["offsets"][k + 1]
        assert out[e + 8:e + 8 + 576] == bytes(slots[v] for r in items[k] for v in r)
    for k in (5, 6):                            # FRUA's tiles past the block's
        e = ents["offsets"][k + 1]
        assert out[e:ents["offsets"][k + 2]] == t[e:ents["offsets"][k + 2]]
    clut = {32 + i: tuple(out[p + 8 + 3 * i:p + 11 + 3 * i]) for i in range(224)}
    for e in range(16):
        assert clut[144 + e] == gbdaa.EGA[e]
    for i, c in enumerate(pal):
        if slots[i] >= 160:
            assert clut[slots[i]] == c
    assert clut[176] == tuple(t[p + 8 + 3 * 144:p + 11 + 3 * 144])   # untouched


def test_floor_needs_the_palette_to_reach_175():
    rng = random.Random(3)
    t = bytearray(frua_set(rng, 2, 0))
    p = art_convert.parse(bytes(t))["offsets"][0]
    struct.pack_into(">H", t, p + 4, 175 - 32)          # 32..174
    with pytest.raises(gbdaaart.DaaArtError):
        gbdaaart.combat_set(image_block(DKK_PAL, [rand_rows(rng, 24, 24)] * 2, 24, 3),
                            bytes(t))


def test_death_knights_wilderness_is_its_first_38_tiles():
    rng = random.Random(45)
    items = [rand_rows(rng, 24, 24) for _ in range(45)]
    t = frua_set(rng, 40, 0)
    out = gbdaaart.wild_set(image_block(DKK_PAL, items, 24, 3), t)
    ents = art_convert.parse(out)["offsets"]
    for k in (38, 39):                          # FRUA's table and chair stay
        assert out[ents[k + 1]:ents[k + 2]] == t[ents[k + 1]:ents[k + 2]]
    assert out[ents[38]:ents[39]] != t[ents[38]:ents[39]]


@pytest.mark.parametrize("pal,clear", [(COK_PAL, 0), (DKK_PAL, 16)])
def test_icon_see_through(pal, clear):
    rng = random.Random(clear)
    rows = rand_rows(rng, 24, 48)
    ent = gbdaaart.icon_entry(image_block(pal, [rows], 24, 6))
    h, _, _ = struct.unpack_from(">Hhh", ent, 0)
    assert (h, ent[6], ent[7]) == (24, 6, 0xc5)
    slots = gbdaaart.combat_slots(pal)
    assert ent[8:] == bytes(255 if v == clear else slots[v] for r in rows for v in r)


def test_icon_library_amiga_by_id_dos_kept():
    from test_gbdaxart import icon_block as dos_icon
    rng = random.Random(9)
    dos = [(i, dos_icon(rng, 24, 3)) for i in (3, 7, 131, 135)]
    ami = {7: image_block(DKK_PAL, [rand_rows(rng, 24, 24)], 24, 3),
           135: image_block(DKK_PAL, [rand_rows(rng, 24, 24)], 24, 3),
           9: image_block(DKK_PAL, [rand_rows(rng, 24, 24)], 24, 3)}
    lib, na = gbdaaart.icon_library(dos, ami)
    assert na == 2 and lib.endswith(gbdaaart.TRAILER)
    ents = entries(lib[:-4])
    tab = ents[0]
    assert [struct.unpack_from(">HH", tab, 2 + 4 * k) for k in range(4)] == \
        [(3, 2), (7, 3), (131, 4), (135, 5)]
    assert ents[2] == gbdaxart.icon_entry(dos[0][1])
    assert ents[3] == gbdaaart.icon_entry(ami[7])
    assert ents[4] == gbdaxart.icon_entry(dos[2][1])
    lib, na = gbdaaart.icon_library(dos, {})
    assert na == 0 and lib == gbdaxart.icon_library(dos)


def test_champions_icons_by_area_file(tmp_path):
    from test_gbdaxart import icon_block as dos_icon
    rng = random.Random(2)
    a1 = image_block(COK_PAL, [rand_rows(rng, 24, 24)], 24, 3)
    a2 = image_block(COK_PAL, [rand_rows(rng, 24, 24)], 24, 3)
    d, a = folders(tmp_path,
                   {"CPIC1.DAX": dax([(5, dos_icon(rng, 24, 3))]),
                    "CPIC2.DAX": dax([(5, dos_icon(rng, 24, 3))])},
                   {"CPIC1.DAA": archive9([(5, a1)]), "cpic2.daa": archive9([(5, a2)])})
    got = {name: (data, na) for name, data, na in gbdaaart.build_icons(d, a)}
    assert set(got) == {"CPIC.CTL", "CPID.CTL"}
    assert entries(got["CPIC.CTL"][0][:-4])[2] == gbdaaart.icon_entry(a1)
    assert entries(got["CPID.CTL"][0][:-4])[2] == gbdaaart.icon_entry(a2)
