"""gbdaaart.py — Champions' and Death Knights' AMIGA pictures (.DAA) as the
picture libraries the engine draws, in place of the DOS ones gbdaxart.py
makes from .DAX.

The Amiga releases redraw the art in 32 colours a picture (gbdaa.py reads
the format). The libraries written have gbdaxart.py's shape and names, so a
design folder holding them uses them as they are (the engine builds its own
only for a library that is missing):

    PICG.CTL ..   the event pictures. Champions: one library per DOS file,
                  PIC<n>.DAX -> PIC<G+n-1>, the ids that DOS file lists, as
                  the engine numbers them by the running script's ECL file.
                  Death Knights: every PIC<n>.DAX into PICG.
    BIGPIC.CTL    the big pictures, id + 128 (FRUA's 240..).
    SPRIT.CTL     the approaching monsters.

THE IDS ARE THE GAME'S OWN on both machines: the Amiga splits the pictures
over fewer files (Champions' two, Death Knights' two), but a picture number
names the same picture in every file of either release; compared frame 0
against frame 0, 67 of Champions' 73 DOS PIC entries correlate above 0.9 with
the Amiga picture of the same number, and the rest are the same scene
redrawn (a sky behind a statue, a different pose). A DOS id the Amiga
lacks keeps its DOS picture in the same library (Death Knights' sprite 72).

A PICTURE's colours go to CLUT 32..63 (type-8 entry, the picture's 32), its
frames run-coded a row at a time (method 18, type 2) with pixel = 32 + index.
FRUA's own pictures span 32..255, so nothing else is drawn there while one
shows. Animation timing is not carried (gbdaxart.py does not carry DOS's
either).

A library holding any Amiga picture ends in the 4 bytes "Amga" past its
declared size (TRAILER): the engine (src/engine/gbdaa.c, which builds the
same libraries itself when the design has the .DAA files) takes a library
without them for one it built from DOS alone, and builds it again.

A SPRITE's colours go to CLUT 176..207 (FRUA's own sprites use 176..255),
each frame transparent where the Amiga leaves it see-through (method 23,
type 7): colour 13 in Champions (the same magenta DOS masks), colour 16 in
Death Knights (whose sprites carry 32 colours of their own; the header is
the 95-byte one). Amiga sprite frames are whole 88 x 88 pictures, placed at
the block's x and y.

A FIGHT is drawn in its floor set's palette (CLUT 32..255; FRUA never
installs the icon library's), and every combat archive of one game shares
one 32-colour palette: the icons (CPIC), the floors (DUNGCOM, WILDCOM,
RANDCOM) and the combat sprites. Half of it is the EGA set, a step off in
places (Champions' brights are 44e where EGA has 55f), and goes to the EGA
colours the DOS floors already hold at CLUT 144..159; the other half is
the game's own sixteen (Champions' 16..31, Death Knights' 0..15), at
CLUT 160..175 by index (OWN_BASE + index % 16), which FRUA's monster
icons would use but a Gold Box fight draws none of (combat_slots).

    DUNG1125.CTL  the dungeon floor, as gbdaxart.dungeon_set makes set 124
    WILD1125.CTL  the wilderness floor (Champions' RANDCOM at 34..39 in
                  both), as set 124, over FRUA's wilderness set 1. Another
                  number because the engine uses a set it finds as it is.
    CPIC.CTL      the monster icons (Champions: CPIC<n>.DAX -> CPI<C+n-1>,
                  per area file, as its areas reuse the ids): the DOS
                  archive's ids, each the Amiga block of the same id in the
                  same file when it has one, DOS's otherwise, raw type-5
                  frames (255 see-through: Champions' colour 0, Death
                  Knights' 16), ending in TRAILER when any is the Amiga's.

    python3 tools/gbdaaart.py DOS_GAME_DIR AMIGA_DATA_DIR OUT_DIR [--floor WILDSET1.CTL]

WILDSET1.CTL is FRUA's wilderness set 1 (gbdaxart.py's template); without
it no floor is written. DOS_GAME_DIR is the DOS game's folder (its PIC/BIGPIC/SPRIT .DAX list the
ids and supply any picture the Amiga lacks); OUT_DIR is the design folder,
normally the same. The game data is the user's own; nothing here ships any.
"""
import os
import struct
import sys

import art_convert
import ecl
import gbdaa
import gbdaxart

PIC_BASE = 32
SPRITE_BASE = 176
PIC_LETTER = "G"            # boot.c GBS_DAX_PIC_LETTER
TRAILER = b"Amga"           # gbdaa.h GBDAA_TRAILER


class DaaArtError(ValueError):
    pass


def palette_entry(cols, base):
    """Type 8: flags 5 (start and count given, no cycle ranges)."""
    return (struct.pack(">HHH", 5, base, len(cols)) + bytes([0, 0xc8])
            + b"".join(bytes(c) for c in cols))


def frame_entry(rows, base=PIC_BASE):
    h, w = len(rows), len(rows[0])
    body = b"".join(art_convert.packbits_row(bytes(base + v for v in r))
                    for r in rows)
    if len(body) % 2:
        body += b"\x00"
    return struct.pack(">Hhh", h, 0, 0) + bytes([w // 8, 0xc2]) + body


def sprite_clear(block):
    """The see-through colour of a SPRIT block (the docstring)."""
    return 16 if len(block) - _frames_bytes(block) == 95 else 13


def _frames_bytes(block):
    h, w8 = struct.unpack_from(">HH", block, 1)
    return block[10] * (5 * h * ((w8 + 1) & ~1) + 1)


def sprite_entry(rows, x, y, clear, base=SPRITE_BASE):
    h, w = len(rows), len(rows[0])
    flat = [v for r in rows for v in r]
    body = art_convert.m23_encode(bytes(base + (0 if v == clear else v) for v in flat),
                                  bytes(0 if v == clear else 1 for v in flat),
                                  w, h, False)
    if len(body) % 2:
        body += b"\x00"
    return struct.pack(">Hhh", h, -8 * y, -8 * x) + bytes([w // 8, 0xc7]) + body


def picture(block, sprite=False):
    """An Amiga PIC/SPRIT block -> its nested TILE library."""
    cols, frames = gbdaa.picture(block, sprite)
    if sprite:
        x, y = struct.unpack_from(">HH", block, 5)
        clear = sprite_clear(block)
        ents = [palette_entry(cols, SPRITE_BASE)] + [
            sprite_entry(rows, x, y, clear) for _, rows in frames]
    else:
        ents = [palette_entry(cols, PIC_BASE)] + [frame_entry(rows)
                                                  for _, rows in frames]
    return gbdaxart._glib(ents, b"TILE")


def bigpicture(block):
    """An Amiga BIGPIC block (an image of one item) -> its TILE library."""
    cols, items = gbdaa.image(block)
    if cols is None or len(items) != 1:
        raise DaaArtError("not a big picture")
    return gbdaxart._glib([palette_entry(cols, PIC_BASE), frame_entry(items[0])],
                          b"TILE")


def library(entries, shift=0):
    """[(id, nested TILE library bytes)] -> the picture library."""
    table = struct.pack(">H", len(entries)) + b"".join(
        struct.pack(">HH", i + shift, k + 1) for k, (i, _) in enumerate(entries))
    return gbdaxart._glib([table] + [e for _, e in entries], b"GLIB", 1)


def amiga_blocks(amiga_dir, kind):
    """{id: block} over every <kind><n>.DAA, first file first."""
    names = {f.upper(): f for f in os.listdir(amiga_dir)}
    out = {}
    for n in range(1, 10):
        f = names.get("%s%d.DAA" % (kind, n))
        if f is None:
            continue
        with open(os.path.join(amiga_dir, f), "rb") as fh:
            bl, _ = gbdaa.blocks(fh.read())
        for k in sorted(bl):
            out.setdefault(k, bl[k])
    return out


def _dos_files(dos_dir, kind):
    names = {f.upper(): f for f in os.listdir(dos_dir)}
    return [(n, os.path.join(dos_dir, names["%s%d.DAX" % (kind, n)]))
            for n in range(1, 10) if "%s%d.DAX" % (kind, n) in names]


def build(dos_dir, amiga_dir, kind, paths, shift=0):
    """One library: the DOS archives' ids in the engine's order (gbdaxart
    archive_blocks), each from the Amiga when it has it. -> (bytes,
    amiga count, dos count)."""
    ami = amiga_blocks(amiga_dir, kind)
    sprite = kind == "SPRIT"
    out, na, nd = [], 0, 0
    for bid, dblock in gbdaxart.archive_blocks(paths):
        ent = None
        if bid in ami:
            try:
                ent = bigpicture(ami[bid]) if kind == "BIGPIC" else picture(ami[bid], sprite)
                na += 1
            except (gbdaa.DaaError, DaaArtError):
                ent = None
        if ent is None:
            try:
                ent = gbdaxart.picture(dblock, sprite) if kind != "BIGPIC" else \
                    gbdaxart.picture(dblock)
            except gbdaxart.DaxArtError:
                continue
            nd += 1
        out.append((bid, ent))
    return library(out, shift) + (TRAILER if na else b""), na, nd


COMBAT_BASE = gbdaxart.COMBAT_BASE     # the EGA half: 144..159
OWN_BASE = 160                          # the game's own sixteen: 160..175
AMIGA_COMBAT_SET = 125                  # boot.c GBS1_COMBAT_SET_AMIGA
TILE = gbdaxart.TILE


def near_ega(c):
    """The EGA colour within a step of `c` on every gun, or None."""
    for e, q in enumerate(gbdaa.EGA):
        if all(abs(a - b) <= 17 for a, b in zip(c, q)):
            return e
    return None


def combat_slots(cols):
    """A combat palette's 32 colours -> their CLUT entries (the docstring)."""
    slots, own = [], {}
    for i, c in enumerate(cols):
        e = near_ega(c)
        if e is not None:
            slots.append(COMBAT_BASE + e)
            continue
        s = OWN_BASE + (i & 15)
        if own.setdefault(s, c) != c:
            raise DaaArtError("two of the game's own colours share entry %d" % s)
        slots.append(s)
    return slots


def combat_set(block, template, order=None):
    """An Amiga DUNGCOM/WILDCOM/RANDCOM block over FRUA's set (gbdaxart
    combat_set's rules), in the block's own colours: the EGA ones at
    144..159, the game's own at 160..175."""
    cols, items = gbdaa.image(block)
    h, w8 = struct.unpack_from(">HH", block, 0)
    if cols is None or h != TILE or w8 != TILE // 8:
        raise DaaArtError("not a block of 24 x 24 tiles")
    n = len(items)
    slots = combat_slots(cols)
    if order is None:
        order = range(n)
    elif any(j is not None and not 0 <= j < n for j in order):
        raise DaaArtError("the order names a tile the block lacks")
    t = art_convert.parse(template)
    if t["magic"] != art_convert.GLIB or t["count"] < len(order) + 1:
        raise DaaArtError("the template has too few tiles")
    out = bytearray(template)
    pal = t["offsets"][0]
    start, cnt = struct.unpack_from(">HH", template, pal + 2)
    if (template[pal + 7] & 15 != 8 or start > COMBAT_BASE
            or start + cnt < OWN_BASE + 16):
        raise DaaArtError("the template's entry 0 is not its palette")
    for i, c in enumerate(gbdaa.EGA):
        q = pal + 8 + 3 * (COMBAT_BASE + i - start)
        out[q:q + 3] = bytes(c)
    for i, c in enumerate(cols):
        if slots[i] >= OWN_BASE:
            q = pal + 8 + 3 * (slots[i] - start)
            out[q:q + 3] = bytes(c)
    for k, j in enumerate(order):
        if j is None:
            continue
        e = t["offsets"][k + 1]
        if (t["offsets"][k + 2] - e < 8 + TILE * TILE
                or struct.unpack_from(">H", template, e)[0] != TILE
                or template[e + 6] != TILE // 8 or template[e + 7] & 15 != 0):
            raise DaaArtError("template tile %d is not a raw 24 x 24 tile" % k)
        out[e + 8:e + 8 + TILE * TILE] = bytes(slots[v] for r in items[j] for v in r)
    return bytes(out)


# Death Knights' wilderness: the first 38 tiles, as many as DOS's WILDCOM
# holds (the Amiga's has 45); FRUA's 38 and 39 stay, its table and chair.
DKK_WILD = tuple(range(38))


def wild_set(wild, template, rand=None):
    """The wilderness floor: Champions' WILDCOM (gbdaxart.COK_WILD) then
    its RANDCOM; Death Knights' first 38 tiles (DKK_WILD)."""
    if rand is None:
        return combat_set(wild, template, DKK_WILD)
    return combat_set(rand, combat_set(wild, template, gbdaxart.COK_WILD),
                      gbdaxart.COK_RAND)


def dungeon_set(dung, template, rand=None):
    """The dungeon floor (gbdaxart.dungeon_set): DUNGCOM's tiles, then
    Champions' RANDCOM at 34..39, or Death Knights' table and chair."""
    out = combat_set(dung, template)
    return (combat_set(rand, out, gbdaxart.COK_RAND) if rand is not None
            else gbdaxart.dkk_furniture(out))


def icon_clear(cols):
    """The see-through colour of a game's icons: 0 where colour 1 is EGA
    blue (Champions: its EGA half first), else 16 (Death Knights)."""
    return 0 if near_ega(cols[1]) == 1 else 16


def icon_entry(block):
    """An Amiga CPIC block as a raw type-5 frame (gbdaxart.icon_entry's)."""
    cols, items = gbdaa.image(block)
    if cols is None or len(items) != 1:
        raise DaaArtError("not an icon block")
    h, w8 = struct.unpack_from(">HH", block, 0)
    slots, clear = combat_slots(cols), icon_clear(cols)
    px = bytes(gbdaxart.ICON_CLEAR if v == clear else slots[v]
               for r in items[0] for v in r)
    return struct.pack(">Hhh", h, 0, 0) + bytes([w8, 0xc5]) + px


def icon_library(dos, ami):
    """[(id, DOS block)] and {id: Amiga block} -> the icon library: the DOS
    ids in that order, each the Amiga's when it has it (gbdaxart
    icon_library's shape), and TRAILER past it when any is."""
    ents, ids, na = [], [], 0
    for i, b in dos:
        ent = None
        if i in ami:
            try:
                ent = icon_entry(ami[i])
                na += 1
            except (gbdaa.DaaError, DaaArtError):
                ent = None
        if ent is None:
            try:
                ent = gbdaxart.icon_entry(b)
            except gbdaxart.DaxArtError:
                continue
        ents.append(ent)
        ids.append(i)
    table = struct.pack(">H", len(ids)) + b"".join(
        struct.pack(">HH", i, k + 2) for k, i in enumerate(ids))
    lib = gbdaxart._glib([table, gbdaxart.palette_entry(gbdaxart.ICON_BASE)] + ents,
                         b"TILE", 1)
    return lib + (TRAILER if na else b""), na


def amiga_file(amiga_dir, name):
    """One .DAA by name, any case: {id: block}, or None."""
    names = {f.upper(): f for f in os.listdir(amiga_dir)}
    f = names.get(name.upper())
    if f is None:
        return None
    with open(os.path.join(amiga_dir, f), "rb") as fh:
        return gbdaa.blocks(fh.read())[0]


def _dax_ordered(path):
    """A DOS archive's blocks in id order, as gbs_dax_icons reads them."""
    bl = ecl.dax_blocks(open(path, "rb").read())
    return [(i, bl[i]) for i in sorted(bl)]


def build_floors(dos_dir, amiga_dir, template):
    """{file name: bytes} for the Amiga floors, as far as the archives are
    there."""
    cok = not os.path.exists(os.path.join(dos_dir, "DKK.CFG"))
    rand = amiga_file(amiga_dir, "RANDCOM.DAA") if cok else None
    rand = rand.get(1) if rand else None
    if cok and rand is None:
        return {}
    out = {}
    for name, kind in (("DUNG1%d.CTL", "DUNGCOM"), ("WILD1%d.CTL", "WILDCOM")):
        bl = amiga_file(amiga_dir, kind + ".DAA")
        if not bl or 1 not in bl:
            continue
        fn = dungeon_set if kind == "DUNGCOM" else wild_set
        out[name % AMIGA_COMBAT_SET] = fn(bl[1], template, rand)
    return out


def build_icons(dos_dir, amiga_dir):
    """[(file name, bytes, amiga count)] for the icon libraries."""
    out = []
    for n, path in _dos_files(dos_dir, "CPIC"):
        ami = amiga_file(amiga_dir, "CPIC%d.DAA" % n) or {}
        data, na = icon_library(_dax_ordered(path), ami)
        out.append(("CPI%s.CTL" % chr(ord("C") + n - 1), data, na))
    return out


def build_all(dos_dir, amiga_dir, out_dir):
    """Every library; -> [(file name, amiga count, dos count)]."""
    perfile = not os.path.exists(os.path.join(dos_dir, "DKK.CFG"))
    jobs = []
    pics = _dos_files(dos_dir, "PIC")
    if perfile:
        for n, p in pics:
            jobs.append(("PIC%s.CTL" % chr(ord(PIC_LETTER) + n - 1), "PIC", [p], 0))
    elif pics:
        jobs.append(("PIC%s.CTL" % PIC_LETTER, "PIC", [p for _, p in pics], 0))
    big = _dos_files(dos_dir, "BIGPIC")
    if big:
        jobs.append(("BIGPIC.CTL", "BIGPIC", [p for _, p in big], 128))
    spr = _dos_files(dos_dir, "SPRIT")
    if spr:
        jobs.append(("SPRIT.CTL", "SPRIT", [p for _, p in spr], 0))
    done = []
    for name, kind, paths, shift in jobs:
        data, na, nd = build(dos_dir, amiga_dir, kind, paths, shift)
        with open(os.path.join(out_dir, name), "wb") as fh:
            fh.write(data)
        done.append((name, na, nd))
    return done


def main(argv):
    template = None
    if "--floor" in argv:
        k = argv.index("--floor")
        template = open(argv[k + 1], "rb").read()
        argv = argv[:k] + argv[k + 2:]
    if len(argv) != 3:
        print(__doc__)
        return 2
    dos_dir, amiga_dir, out_dir = argv
    for name, na, nd in build_all(dos_dir, amiga_dir, out_dir):
        print("%s: %d Amiga, %d DOS" % (name, na, nd))
    for name, data, na in build_icons(dos_dir, amiga_dir):
        with open(os.path.join(out_dir, name), "wb") as fh:
            fh.write(data)
        print("%s: %d Amiga icons" % (name, na))
    if template is not None:
        for name, data in build_floors(dos_dir, amiga_dir, template).items():
            with open(os.path.join(out_dir, name), "wb") as fh:
                fh.write(data)
            print("%s: the Amiga floor" % name)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
