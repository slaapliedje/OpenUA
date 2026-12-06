#!/usr/bin/env python3
"""gbdaxwall.py — the 3D view of Champions of Krynn and Death Knights of Krynn
drawn as the games draw it: the reference for the engine's native draw
(ADR-0026: the games' own files, read as they are kept).

The first-generation Gold Box engine (Pool of Radiance through Death Knights)
has no wall pictures. Its 3D window is an 11 x 11 grid of 8 x 8 tiles
(88 x 88 pixels), and the walls are laid into it a tile at a time:

    8X8D<a>.DAX    tiles, a DAX picture block of `items` 8x8 frames (the
                   17-byte header: height 8, width 1, items n; 4 bits a
                   pixel, colour 13 transparent). A wall set's block holds
                   70 tiles, ids 0x2E..0x73 as the WALLDEF numbers them;
                   block 203 (0xcb) holds ids 1..0x2D shared by every set,
                   block 202 (0xca) the area map's symbols 0x100..0x127.
    WALLDEF<a>.DAX for each wall SET a 780-byte block: 5 wall types x 156
                   tile ids, the tiles of that type at each view position.
                   A WALLDEF block of 2 or 3 x 780 fills sets n, n+1, ...,
                   and their tiles are 8X8D blocks id*10+1, id*10+2, ...
    GEO<a>.DAX     the map (tools/gbgeo.py): per edge a wall slot 1..15,
                   set (slot-1)/5 and type (slot-1)%5.

LOAD_PIECES a, b, c loads WALLDEF block a into set 1, b into 2, c into 3
(255: none). The tile ids are absolute: a wall type mixes the shared
tiles (1..0x2D) with those of every set in its group (0x2E.., 0x74..,
0xBA..), and a tile's set is its id's range. A group loaded into set 2
or 3 has its ids past 0x2D shifted by that set's start less set 1's.

The view is drawn far to near over a sky/ground backdrop: at two squares
ahead the front walls of the row (offset 0), its joins (9) and its side
walls (1, 2); at one square ahead the next row's fronts (3) and sides
(4, 5); at the party's square the nearest (6, 7, 8). Each offset is a
rectangle of tiles at a fixed place in the grid, read off the WALLDEF block
at a fixed index (`IDX`, `COLS`, `ROWS`, the Curse engine's tables at
seg600:0ADA..0AEE). The door flags do not change the drawing; a wall
type's tiles are what they are (Throtl's gate, slot 1 of WALLDEF1 block 1,
is an open archway in its own tiles, a plain wall in FRUA's).

The source is COAB (simeonpilgrim/coab, a C# reimplementation of Curse of
the Azure Bonds): ovr031.cs Draw3dWorld/Far/Mid/Near and
draw_3D_8x8_titles, ovr038.cs Load8x8D/Put8x8Symbol, GeoBlock.cs WallDefs,
Gbl.cs symbol_set_fix. Checked against DOS Champions in Throtl.

    python3 tools/gbdaxwall.py COKRAW.DSN --geo 1 --map 32 --walldef 1 \
        --at 7,15,N -o view.png [--scale 3]

DEATH KNIGHTS (a design holding DKK.CFG) lays its tiles out otherwise
(GAME.OVR, read for this; the drawing itself, 0x39c31, is the same):

    8X8D<f>.DAX    a wall block holds 256 tiles (header items 0xff), tile
                   id n is frame n: every id 1..255 comes from symbol set
                   0 (Put8x8Symbol 0x3d912: the first set whose limit,
                   DS:0x4404 = 255,115,185,255,300, is >= the id, less
                   DS:0x43fa = 0,46,116,186,256), ids 256..300 from set 4.
    WALLDEF<f>.DAX a block is THREE sets (2340 bytes), all 15 wall slots,
                   ids as stored (LoadWalldef 0x3a8xx computes the shift
                   and never uses it).
    the file       by block, not area (Load8x8D 0x3d74e): 1->1, 2->4,
                   3/4->2, 5/6->3, 7->5, else the area.

LOAD_PIECES' first operand loads set 0 (LOAD_PIECES 0x164c); its third
loads set 3, whose tiles no wall id can reach. The backdrop (0x39b01):
sky rows 0..43, rows 44..45 in DS:0xc070 (0 under EGA, the mode the
DOS runs use, DKK.CFG 'E'), ground 8 (EGA; VGA takes it from cells
0xc059/0xc05f), the sky colour DS:0x696[cell 0x4bfe] when the
descriptor is below 0x80 and [0x4bfd] above (the reverse of Champions),
and below 0x80 SKYGRND.DAX block 2 (88 x 88) over all of it, then from
hour 14 block 1 (88 x 44, the night sky), both unmasked (the draw's
fourth argument, 0x39bf1, is 0; DOS shows block 1's colour 13).

The game data is the user's own; nothing here ships any.
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ecl            # noqa: E402
import gbgeo          # noqa: E402
from gbdaxart import EGA  # noqa: E402

SET_FIX = (0x01, 0x2E, 0x74, 0xBA, 0x100)   # Gbl.cs symbol_set_fix
IDX = (0, 2, 6, 10, 22, 38, 54, 110, 132, 154)
COLS = (1, 1, 1, 3, 2, 2, 7, 2, 2, 1)
ROWS = (2, 4, 4, 4, 8, 8, 8, 11, 11, 2)
# Column_A..J, Row_A..J (ovr031.cs)
COL = dict(A=5, B=4, C=6, D=4, E=2, F=7, G=2, H=0, I=9, J=5)
ROW = dict(A=4, B=3, C=3, D=3, E=1, F=1, G=1, H=0, I=0, J=4)
DX = (0, 1, 1, 1, 0, -1, -1, -1)
DY = (-1, -1, 0, 1, 1, 1, 0, -1)
TRANSPARENT = 13
DKK_FILE = {1: 1, 2: 4, 3: 2, 4: 2, 5: 3, 6: 3, 7: 5}   # Load8x8D 0x3d74e


class WallError(ValueError):
    pass


def tiles(block):
    """A 8X8D block -> [64 EGA indices, or None for transparent, per tile]."""
    h, w8, _x, _y = struct.unpack_from("<HHHH", block, 0)
    n = block[8]
    size = h * w8 * 4
    if n == 0xff and len(block) == 17 + 256 * size:
        n = 256                       # Death Knights' wall blocks
    if h != 8 or w8 != 1 or len(block) != 17 + n * size:
        raise WallError("not an 8x8 tile block (%dx%d, %d items, %d bytes)"
                        % (8 * w8, h, n, len(block)))
    out = []
    for i in range(n):
        px = []
        for b in block[17 + i * size:17 + (i + 1) * size]:
            px += (b >> 4, b & 15)
        out.append([None if c == TRANSPARENT else c for c in px])
    return out


class WallSets:
    """The three wall sets (and the shared tile sets 0 and 4) as
    LOAD_PIECES leaves them."""

    dkk = False                                 # Death Knights' layout

    def __init__(self, folder, area):
        self.folder, self.area = folder, area
        self.defs = [None, None, None]          # [5][156] tile ids per set
        self.sym = [None] * 5                   # tile lists per symbol set
        self.dkk = os.path.exists(os.path.join(folder, "DKK.CFG"))
        if self.dkk:
            return
        shared = self._dax("8X8D%d.DAX" % area) or {}
        if 203 not in shared:                   # Champions keeps them in 1
            shared = self._dax("8X8D1.DAX") or {}
        if 203 in shared:
            self.sym[0] = tiles(shared[203])
        if 202 in shared:
            self.sym[4] = tiles(shared[202])

    def _dax(self, name):
        for n in (name, name.lower()):
            p = os.path.join(self.folder, n)
            if os.path.exists(p):
                with open(p, "rb") as f:
                    return ecl.dax_blocks(f.read())
        return None

    def load_dkk(self, block_id):
        """Death Knights' LoadWalldef(0, block_id): three sets, ids as
        they are, and the block's 256 tiles as symbol set 0."""
        f = DKK_FILE.get(block_id, self.area)
        defs = (self._dax("WALLDEF%d.DAX" % f) or {}).get(block_id)
        if not defs or len(defs) % 780 or len(defs) // 780 > 3:
            raise WallError("no WALLDEF%d block %d" % (f, block_id))
        for b in range(len(defs) // 780):
            raw = defs[b * 780:(b + 1) * 780]
            self.defs[b] = [list(raw[t * 156:(t + 1) * 156])
                            for t in range(5)]
        dax = self._dax("8X8D%d.DAX" % f) or {}
        if block_id not in dax:
            raise WallError("no 8X8D%d block %d" % (f, block_id))
        self.sym[0] = tiles(dax[block_id])

    def load(self, symbol_set, block_id):
        """LoadWalldef(symbol_set, block_id), ovr031.cs."""
        if self.dkk:
            if symbol_set == 1:                 # LOAD_PIECES' first operand
                self.load_dkk(block_id)
            return
        if not 1 <= symbol_set <= 3:
            return
        defs = (self._dax("WALLDEF%d.DAX" % self.area) or {}).get(block_id)
        if not defs or len(defs) % 780 or len(defs) // 780 + symbol_set > 4:
            raise WallError("no WALLDEF%d block %d for set %d"
                            % (self.area, block_id, symbol_set))
        count = len(defs) // 780
        shift = SET_FIX[symbol_set] - SET_FIX[1]   # WallDefBlock.Offset
        dax = self._dax("8X8D%d.DAX" % self.area) or {}
        for b in range(count):
            s = symbol_set + b
            raw = defs[b * 780:(b + 1) * 780]
            self.defs[s - 1] = [[v + shift if v >= 0x2D else v
                                 for v in raw[t * 156:(t + 1) * 156]]
                                for t in range(5)]
            tid = block_id * 10 + b + 1 if count > 1 else block_id
            if tid not in dax:
                raise WallError("no 8X8D%d block %d" % (self.area, tid))
            self.sym[s] = tiles(dax[tid])

    def tile(self, set_index, wall_type, i):
        """The tile id at index i of a wall type."""
        return self.defs[set_index][wall_type][i]


class View:
    """Draw3dWorld for one square, into a 88 x 88 grid of EGA indices."""

    def __init__(self, gmap, sets, sky=11, ground=8):
        self.m, self.sets = gmap, sets
        self.sky = sky
        self.px = [[sky] * 88 for _ in range(44)] + [[0] * 88 for _ in range(2)] \
            + [[ground] * 88 for _ in range(42)]

    def overlay(self, block, row, col, clear=TRANSPARENT):
        """OverlayBounded(block, row, col): a masked DAX picture at grid
        (row, col) of the 3D window, colour 13 (or `clear`) transparent."""
        h, w8 = struct.unpack_from("<HHHH", block, 0)[:2]
        px = []
        for b in block[17:17 + h * w8 * 4]:
            px += (b >> 4, b & 15)
        w = 8 * w8
        for yy in range(h):
            for xx in range(w):
                y, x, c = row * 8 + yy, col * 8 + xx, px[yy * w + xx]
                if c != clear and 0 <= y < 88 and 0 <= x < 88:
                    self.px[y][x] = c

    def backdrop(self, sky_blocks, d, outdoor, hour):
        """Draw3dWorldBackground after its colour blocks: by day outdoors
        the sun (251) and, facing north, the skyline (250); then the
        ground (252). Grid rows/cols here are the 3D window's (COAB's
        less 2)."""
        if sky_blocks is None:
            return
        if self.sets.dkk:                       # 0x39b01
            if outdoor and 2 in sky_blocks:
                self.overlay(sky_blocks[2], 0, 0, clear=None)
                if hour >= 14 and 1 in sky_blocks:
                    self.overlay(sky_blocks[1], 0, 0, clear=None)
            return
        if outdoor and self.sky == 11:
            sun = sky_blocks.get(251)
            if sun and 1 <= hour <= 5:
                if d == 2:
                    self.overlay(sun, 5 - hour, 7)
                elif d == 4 and hour > 2:
                    self.overlay(sun, 5 - hour, hour - 3)
            elif sun and 13 <= hour <= 18:
                if d == 6:
                    self.overlay(sun, hour - 13, 0)
                elif d == 4 and hour >= 16:
                    self.overlay(sun, hour - 13, hour - 8)
            if d == 0 and 250 in sky_blocks:
                self.overlay(sky_blocks[250], 0, 0)
        if 252 in sky_blocks:
            self.overlay(sky_blocks[252], 5, 0)

    def wall(self, d, y, x):
        """getMap_wall_type: the slot on edge d (0 N, 2 E, 4 S, 6 W)."""
        x &= 15
        y &= 15
        return self.m.slots[y][x][d // 2]

    def put(self, sym_id, row, col):
        """One tile at grid (row, col), 0..10: Put8x8Symbol, whose symbol
        set is the id's range (one wall type mixes the sets' tiles)."""
        if not (0 <= row <= 10 and 0 <= col <= 10) or sym_id <= 0:
            return
        if self.sets.dkk:                       # 0x3d912
            ss, local = (0, sym_id) if sym_id <= 255 else (4, sym_id - 256)
            ts = self.sets.sym[ss]
            if ts is not None and local < len(ts):
                self.blit(ts[local], row, col)
            return
        ss = sum(1 for f in SET_FIX[1:] if sym_id >= f)
        ts, local = self.sets.sym[ss], sym_id - SET_FIX[ss]
        if ts is None or local >= len(ts):
            return
        self.blit(ts[local], row, col)

    def blit(self, t, row, col):
        for yy in range(8):
            for xx in range(8):
                c = t[yy * 8 + xx]
                if c is not None:
                    self.px[row * 8 + yy][col * 8 + xx] = c

    def titles(self, off, slot, row0, col0):
        """draw_3D_8x8_titles."""
        if not slot:
            return
        i = IDX[off]
        ws, typ = (slot - 1) // 5, (slot - 1) % 5
        if self.sets.defs[ws] is None:
            return
        for r in range(row0, row0 + ROWS[off]):
            for c in range(col0, col0 + COLS[off]):
                self.put(self.sets.tile(ws, typ, i), r, c)
                i += 1

    def draw(self, x, y, d, sky_blocks=None, hour=12):
        self.backdrop(sky_blocks, d, self.m.backdrop[y & 15][x & 15] < 0x80,
                      hour)
        left, right = (d + 6) % 8, (d + 2) % 8
        behind = (d + 4) % 8
        px, py = x + 2 * DX[d], y + 2 * DY[d]
        for step in (2, 1, 0):
            (self.far, self.mid, self.near)[2 - step](d, left, right, px, py)
            px += DX[behind]
            py += DY[behind]
        return self.px

    def far(self, d, left, right, x0, y0):
        for side, sgn, other in ((left, -1, right), (right, 1, left)):
            x, y, col, last = x0, y0, 0, 0
            for _ in range(4):
                v = self.wall(d, y, x)
                if v:
                    if last:
                        self.titles(9, last, ROW['J'], COL['J'] + col - sgn)
                    last = v
                    self.titles(0, v, ROW['A'], COL['A'] + col)
                else:
                    if last and self.wall(side, y - DY[side], x - DX[side]):
                        self.titles(9, last, ROW['J'], COL['J'] + col - sgn)
                    last = 0
                col += 2 * sgn
                x += DX[side]
                y += DY[side]
        for side, off, key, sgn in ((left, 1, 'B', -1), (right, 2, 'C', 1)):
            x, y, col = x0, y0, 0
            for k in range(3):
                v = self.wall(side, y, x)
                if v:
                    self.titles(off, v, ROW[key],
                                COL[key] + col + (0 if k == 0 else sgn))
                col += 2 * sgn
                x += DX[side]
                y += DY[side]

    def mid(self, d, left, right, x0, y0):
        x, y = x0 + 2 * DX[left], y0 + 2 * DY[left]
        c = -6
        for _ in range(3):
            self.titles(3, self.wall(d, y, x), ROW['D'], COL['D'] + c)
            self.titles(4, self.wall(left, y, x), ROW['E'], COL['E'] + c)
            c += 3
            x += DX[right]
            y += DY[right]
        x, y = x0 + 2 * DX[right], y0 + 2 * DY[right]
        c = 6
        for _ in range(3):
            self.titles(3, self.wall(d, y, x), ROW['D'], COL['D'] + c)
            self.titles(5, self.wall(right, y, x), ROW['F'], COL['F'] + c)
            c -= 3
            x += DX[left]
            y += DY[left]

    def near(self, d, left, right, x0, y0):
        x, y = x0 + DX[left], y0 + DY[left]
        c = -7
        for _ in range(2):
            self.titles(6, self.wall(d, y, x), ROW['G'], COL['G'] + c)
            self.titles(7, self.wall(left, y, x), ROW['H'], COL['H'] + c)
            c += 7
            x += DX[right]
            y += DY[right]
        x, y = x0 + DX[right], y0 + DY[right]
        c = 7
        for _ in range(2):
            self.titles(6, self.wall(d, y, x), ROW['G'], COL['G'] + c)
            self.titles(8, self.wall(right, y, x), ROW['I'], COL['I'] + c)
            c -= 7
            x += DX[left]
            y += DY[left]


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("folder")
    ap.add_argument("--geo", type=int, default=1, help="game area (GEO<a>.DAX)")
    ap.add_argument("--map", type=int, required=True, help="GEO block id")
    ap.add_argument("--walldef", default="1",
                    help="LOAD_PIECES operands, e.g. 1,2,255")
    ap.add_argument("--at", required=True, help="x,y,facing (N/E/S/W)")
    ap.add_argument("--sky", type=int, default=11,
                    help="sky colour (EGA; 11 day, 0 night)")
    ap.add_argument("--hour", type=int, default=12)
    ap.add_argument("--scale", type=int, default=1)
    ap.add_argument("-o", "--out", required=True)
    a = ap.parse_args(argv)
    with open(os.path.join(a.folder, "GEO%d.DAX" % a.geo), "rb") as f:
        gmap = gbgeo.GbMap.from_gen1_block(ecl.dax_blocks(f.read())[a.map])
    sets = WallSets(a.folder, a.geo)
    for i, b in enumerate(int(v) for v in a.walldef.split(",")):
        if b != 255 and sets.defs[i] is None:
            sets.load(i + 1, b)
    xs, ys, fs = a.at.split(",")
    sky = sets._dax("SKYGRND.DAX" if sets.dkk else "SKY.DAX")
    px = View(gmap, sets, sky=a.sky).draw(int(xs), int(ys),
                                          "NESW".index(fs.upper()) * 2,
                                          sky, a.hour)
    from PIL import Image
    img = Image.new("RGB", (88, 88))
    img.putdata([EGA[c] for row in px for c in row])
    if a.scale > 1:
        img = img.resize((88 * a.scale, 88 * a.scale), Image.NEAREST)
    img.save(a.out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
