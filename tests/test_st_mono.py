"""Gate: the ST build on a MONO monitor (ST High) boots, walks and looks right.

The ordinary 68000 build (the ST zip's frua.prg) plays on an SM124 through
platform/display_sthigh.c: the 320x200 colour frame doubled to 640x400, each
palette entry a level of a 4x4 ordered dither. It needs only the DOS data, so
this test does not skip for want of the Mac release (test_mono_boot.py covers
the other mono build, FRUA_BWMODE, which does).

Two boots on an emulated 4 MB ST, TOS 2.06, mono monitor, headless:
- to the main menu (the engine's `menu: modal up`), and
- straight into HEIRS's walk through autoload.dat (save B), no keys needed.
Each takes Hatari's own screenshot and holds it to what a right frame has:
FRUA's black panels make about three quarters of the pixels black, and its
white text gives solid-white cells. A frame with black and white swapped (as
the 2x2 path shipped) is about one quarter black; the old 2x2 stripes half.

Boots through tests/hatari_boot.py: a Hatari of its own, killed by PID,
on a private symlinked tree.

FRUA_ST_PRG=<path> tests that binary (release-ste passes the one it ships);
otherwise the test builds `make CPU68K=68000` into the tree's frua.prg.
Marked slow; `make test-slow` runs it.
"""
import os
import shutil
import subprocess

import pytest

import hatari_boot as hb

DESIGN = "HEIRS.DSN"
SAVE = os.path.join(hb.GAMEDATA, DESIGN, "SavGamB.csv")

pytestmark = pytest.mark.slow


def _skip_reason():
    if hb.HATARI is None:
        return "hatari not installed"
    if not os.path.exists(hb.tos_of(hb.ST_MONO)):
        return "ST TOS 2.06 image not present"
    if not os.path.isdir(os.path.join(hb.GAMEDATA, DESIGN)):
        return "game data not staged (data/work/gamedata with HEIRS.DSN)"
    if not os.environ.get("FRUA_ST_PRG") and not shutil.which("m68k-atari-mint-gcc"):
        return "cross toolchain not installed"
    return None


@pytest.fixture(scope="module")
def st_prg():
    reason = _skip_reason()
    if reason:
        pytest.skip(reason)
    prg = os.environ.get("FRUA_ST_PRG")
    if prg:
        prg = os.path.abspath(prg)
    else:
        subprocess.run(["make", "CPU68K=68000"], cwd=hb.REPO, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT,
                       timeout=1800)
        prg = os.path.join(hb.REPO, "frua.prg")
    assert os.path.isfile(prg), prg
    return prg


def _frame_stats(png):
    """Black share of the 640x400 frame and the count of solid-white 4x4
    cells (text strokes)."""
    from PIL import Image
    im = Image.open(png).convert("L")
    assert im.size[0] >= 640 and im.size[1] >= 400, im.size
    px = im.crop((0, 0, 640, 400)).load()
    black = 0
    solid_white = 0
    for by in range(0, 400, 4):
        for bx in range(0, 640, 4):
            n = 0
            for j in range(4):
                for i in range(4):
                    if px[bx + i, by + j] < 128:
                        n += 1
            black += n
            if n == 0:
                solid_white += 1
    return black / (640.0 * 400.0), solid_white


def _check_frame(png, what):
    black, solid_white = _frame_stats(png)
    assert 0.6 <= black <= 0.95, (
        "%s: %.2f of the frame is black, where FRUA's black panels give about "
        "0.75 (0.25 = black and white swapped, 0.5 = the old 2x2 stripes, "
        "1.0 = nothing drawn); see %s" % (what, black, png))
    assert solid_white >= 50, (
        "%s: only %d solid-white 4x4 cells: no white text strokes; see %s"
        % (what, solid_white, png))


def test_st_mono_menu(st_prg, tmp_path):
    tree = tmp_path / "gd"
    tree.mkdir()
    hb.make_tree(str(tree), st_prg, design=DESIGN)
    text, png = hb.boot(str(tree), hb.ST_MONO, ["menu: modal up"], str(tmp_path),
                        settle_s=8, shoot=True)
    assert "sthigh: 640x400 mono (4x4 Bayer" in text, (
        "the ST High backend did not come up:\n" + hb.tail(text))
    assert "menu: modal up" in text, "no main menu:\n" + hb.tail(text)
    assert png, "Hatari wrote no screenshot"
    hb.keep(png, "st-mono-menu.png")
    _check_frame(png, "main menu")


def test_st_mono_walk(st_prg, tmp_path):
    if not os.path.exists(SAVE):
        pytest.skip("HEIRS.DSN has no SavGamB.csv to resume")
    tree = tmp_path / "gd"
    tree.mkdir()
    hb.make_tree(str(tree), st_prg, design=DESIGN, autoload="B", save_from=SAVE)
    text, png = hb.boot(str(tree), hb.ST_MONO, ["autoload: resumed"],
                        str(tmp_path), settle_s=40, shoot=True)
    assert "autoload: resumed" in text, "save B did not resume:\n" + hb.tail(text)
    assert png, "Hatari wrote no screenshot"
    hb.keep(png, "st-mono-walk.png")
    _check_frame(png, "the walk")
