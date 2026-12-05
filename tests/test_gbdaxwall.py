"""tools/gbdaxwall.py on synthetic sets and maps (no game data)."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
import gbdaxwall as g  # noqa: E402


class FakeMap:
    """16 x 16, every edge open but those given: {(x, y): (N, E, S, W)}."""

    def __init__(self, walls, backdrop=0x80):
        self.slots = [[walls.get((x, y), (0, 0, 0, 0)) for x in range(16)]
                      for y in range(16)]
        self.backdrop = [[backdrop] * 16 for _ in range(16)]


def solid(colour):
    return [colour] * 64


def sets_with(defs0):
    s = g.WallSets.__new__(g.WallSets)
    s.defs = [defs0, None, None]
    # each symbol set's tiles are one solid colour: 1 shared, 2 set 1,
    # 3 set 2, 4 set 3
    s.sym = [[solid(1)] * 45, [solid(2)] * 70, [solid(3)] * 70,
             [solid(4)] * 70, None]
    return s


def test_a_tile_set_is_its_ids_range():
    v = g.View(FakeMap({}), sets_with(None), sky=0, ground=0)
    for tid, row, colour in ((0x2D, 0, 1), (0x2E, 1, 2), (0x73, 2, 2),
                             (0x74, 3, 3), (0xBA, 4, 4)):
        v.put(tid, row, 0)
        assert v.px[row * 8][0] == colour, hex(tid)


def test_transparent_tile_pixels_keep_what_is_under_them():
    s = sets_with(None)
    s.sym[1] = [[None] * 64] * 70
    v = g.View(FakeMap({}), s, sky=9, ground=9)
    v.put(0x2E, 0, 0)
    assert v.px[0][0] == 9


def test_front_wall_one_square_ahead_is_offset_3():
    # slot 1 (set 0, type 0); offset 3 reads IDX 10.. as 3 cols x 4 rows at
    # Row_D 3, Column_D 4. Only index 10 is a tile, from set 2's range.
    types = [[0] * 156 for _ in range(5)]
    types[0][10] = 0x74
    v = g.View(FakeMap({(8, 9): (1, 0, 0, 0)}), sets_with(types),
               sky=0, ground=0)
    px = v.draw(8, 10, 0)
    assert px[3 * 8][4 * 8] == 3
    assert px[3 * 8][5 * 8] == 0        # index 11 is empty
    assert sum(c == 3 for row in px for c in row) == 64


def test_the_view_turns_with_the_party():
    types = [[0x74] * 156 for _ in range(5)]
    walls = {(8, 9): (1, 0, 0, 0)}      # north of the square ahead
    north = g.View(FakeMap(walls), sets_with(types), 0, 0).draw(8, 10, 0)
    east = g.View(FakeMap(walls), sets_with(types), 0, 0).draw(8, 10, 2)
    assert north != east
    # facing east from (7, 9), the same edge is the left side, one ahead
    side = g.View(FakeMap(walls), sets_with(types), 0, 0).draw(7, 9, 2)
    assert any(c == 3 for row in side for c in row)
