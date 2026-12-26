"""Visual smoke test: build frua.prg, boot it in Hatari, look at the frame.

The full build -> boot -> screenshot pipeline on an emulated Falcon: the
engine must reach the main menu (`menu: modal up`) and the frame Hatari
captures must hold a real picture, many colours over most of the screen,
not a blank or a single-colour field.

Headless through tests/hatari_boot.py: a Hatari of its own (SDL's dummy
video, killed by PID) on a private symlinked tree, Hatari's own screenshot.
It used to open a window on the user's DISPLAY and grab it with
ImageMagick, which put an emulator on the desktop and failed where the
grab did.

Marked slow: run with `make test-slow`.
"""
import os
import shutil
import subprocess

import pytest

import hatari_boot as hb

pytestmark = pytest.mark.slow


@pytest.fixture(scope="module")
def frua_prg():
    if shutil.which("m68k-atari-mint-gcc") is None:
        pytest.skip("m68k-atari-mint cross toolchain not installed")
    subprocess.run(["make"], cwd=hb.REPO, check=True,
                   capture_output=True, text=True)
    path = os.path.join(hb.REPO, "frua.prg")
    assert os.path.exists(path), "make did not produce frua.prg"
    return path


def test_post_boot_frame_renders(tmp_path, frua_prg):
    if hb.HATARI is None:
        pytest.skip("hatari not installed")
    if not os.path.exists(hb.tos_of(hb.falcon_args())):
        pytest.skip("no Falcon TOS image")
    if not os.path.isdir(hb.GAMEDATA):
        pytest.skip("game data not staged (data/work/gamedata)")
    pytest.importorskip("PIL", reason="Pillow needed for the frame check")
    from PIL import Image

    tree = tmp_path / "gd"
    tree.mkdir()
    hb.make_tree(str(tree), frua_prg)
    log, png = hb.boot(str(tree), hb.falcon_args(), ["menu: modal up"],
                       str(tmp_path), timeout_s=300, settle_s=5, shoot=True)
    assert "menu: modal up" in log, "no main menu:\n" + hb.tail(log)
    assert png, "Hatari wrote no screenshot"
    hb.keep(png, "falcon-menu.png")

    im = Image.open(png).convert("RGB")
    w, h = im.size
    colours = im.getcolors(1 << 20) or []
    top = max(n for n, _ in colours)
    assert len(colours) >= 16, (
        "only %d colours in the frame: no picture; see %s" % (len(colours), png))
    assert top < 0.8 * w * h, (
        "one colour covers %.0f%% of the frame: blank; see %s"
        % (100.0 * top / (w * h), png))
