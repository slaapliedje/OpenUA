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

    python3 tools/gbdaaart.py DOS_GAME_DIR AMIGA_DATA_DIR OUT_DIR

DOS_GAME_DIR is the DOS game's folder (its PIC/BIGPIC/SPRIT .DAX list the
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
    if len(argv) != 3:
        print(__doc__)
        return 2
    for name, na, nd in build_all(*argv):
        print("%s: %d Amiga, %d DOS" % (name, na, nd))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
