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
FRUA's dark panels make about three quarters of the pixels black, and its
white text gives solid-white cells. A frame with black and white swapped (as
the 2x2 path shipped) is about one quarter black; the old 2x2 stripes half.

Starts its own Hatari and kills only that process: other sessions on this
machine run emulators of their own (never `pkill hatari`).

FRUA_ST_PRG=<path> tests that binary (release-ste passes the one it ships);
otherwise the test builds `make CPU68K=68000` into the tree's frua.prg.
Marked slow; `make test-slow` runs it.
"""
import os
import shutil
import signal
import subprocess
import time

import pytest

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAMEDATA = os.path.join(REPO, "data", "work", "gamedata")
TOS = "/usr/share/hatari/tos206us.img"
HATARI = shutil.which("hatari")
DESIGN = "HEIRS.DSN"
SAVE = os.path.join(GAMEDATA, DESIGN, "SavGamB.csv")

pytestmark = pytest.mark.slow


def _skip_reason():
    if HATARI is None:
        return "hatari not installed"
    if not os.path.exists(TOS):
        return "ST TOS 2.06 image not present"
    if not os.path.isdir(os.path.join(GAMEDATA, DESIGN)):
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
        subprocess.run(["make", "CPU68K=68000"], cwd=REPO, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT,
                       timeout=1800)
        prg = os.path.join(REPO, "frua.prg")
    assert os.path.isfile(prg), prg
    return prg


def _tree(dest, prg, autoload=None):
    """A symlinked game tree: the staged data, HEIRS current, our binary.

    Nothing the engine writes (DBG.LOG, the save it resumes) lands in the
    real data/work/gamedata.
    """
    for name in os.listdir(GAMEDATA):
        if name.upper() in ("DBG.LOG", "FRUA.PRG", "START.DAT", "AUTOLOAD.DAT",
                            DESIGN):
            continue
        os.symlink(os.path.join(GAMEDATA, name), os.path.join(dest, name))
    os.symlink(prg, os.path.join(dest, "FRUA.PRG"))
    start = bytearray(open(os.path.join(GAMEDATA, "start.dat"), "rb").read())
    start[:16] = DESIGN.encode().ljust(16, b"\0")
    open(os.path.join(dest, "start.dat"), "wb").write(start)
    dsn = os.path.join(dest, DESIGN)
    os.mkdir(dsn)
    src = os.path.join(GAMEDATA, DESIGN)
    for name in os.listdir(src):
        if name.upper() in ("SAVE",) or name.upper().startswith("SAVGAM"):
            continue
        os.symlink(os.path.join(src, name), os.path.join(dsn, name))
    os.mkdir(os.path.join(dsn, "SAVE"))
    if os.path.isdir(os.path.join(src, "SAVE")):
        for name in os.listdir(os.path.join(src, "SAVE")):
            if name.upper().endswith(".CCH"):
                shutil.copy(os.path.join(src, "SAVE", name),
                            os.path.join(dsn, "SAVE", name))
    if autoload:
        shutil.copy(SAVE, os.path.join(dsn, "SAVE", "SAVGAM%s.CSV" % autoload))
        shutil.copy(SAVE, os.path.join(dsn, "SavGam%s.csv" % autoload))
        open(os.path.join(dest, "autoload.dat"), "wb").write(autoload.encode())


def _boot_and_shoot(tree, shots, fifo, marker, settle_s, timeout_s=400):
    """Boot Hatari on `tree` until DBG.LOG shows `marker`, wait `settle_s`,
    take Hatari's own screenshot; return (log text, png path or None)."""
    log = os.path.join(tree, "DBG.LOG")
    env = dict(os.environ)
    env.pop("DISPLAY", None)
    env["SDL_VIDEODRIVER"] = "dummy"
    env["SDL_AUDIODRIVER"] = "dummy"
    proc = subprocess.Popen(
        [HATARI, "--machine", "st", "--monitor", "mono", "--memsize", "4",
         "--tos", TOS, "--fast-forward", "yes", "--sound", "off",
         "--confirm-quit", "off", "--statusbar", "no", "--crop", "yes",
         "--screenshot-dir", shots, "--cmd-fifo", fifo,
         "-d", tree, "--auto", "C:\\FRUA.PRG"],
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT, env=env, start_new_session=True)
    text, png = "", None
    try:
        t0 = time.time()
        while time.time() - t0 < timeout_s:
            if os.path.exists(log):
                text = open(log, errors="replace").read().replace("\r", "\n")
                if marker in text:
                    break
            if proc.poll() is not None:
                break
            time.sleep(1)
        else:
            return text, None
        if marker not in text:
            return text, None
        time.sleep(settle_s)
        with open(fifo, "w") as f:
            f.write("hatari-shortcut screenshot\n")
        t1 = time.time()
        while time.time() - t1 < 30 and png is None:
            pngs = [p for p in os.listdir(shots) if p.endswith(".png")]
            if pngs:
                time.sleep(1)                       # let the write finish
                png = os.path.join(shots, sorted(pngs)[-1])
            else:
                time.sleep(0.5)
        text = open(log, errors="replace").read().replace("\r", "\n")
    finally:
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        proc.wait(timeout=30)
    return text, png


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
    assert 0.6 <= black <= 0.9, (
        "%s: %.2f of the frame is black, where FRUA's dark panels give about "
        "0.75 (0.25 = black and white swapped, 0.5 = the old 2x2 stripes, "
        "1.0 = nothing drawn); see %s" % (what, black, png))
    assert solid_white >= 50, (
        "%s: only %d solid-white 4x4 cells: no white text strokes; see %s"
        % (what, solid_white, png))


def _keep(png, name):
    """Copy a frame where a person can look at it after the run."""
    out = os.environ.get("FRUA_ST_MONO_SHOTS")
    if out and png:
        os.makedirs(out, exist_ok=True)
        shutil.copy(png, os.path.join(out, name))


def test_st_mono_menu(st_prg, tmp_path):
    tree = tmp_path / "gd"
    tree.mkdir()
    shots = tmp_path / "shots"
    shots.mkdir()
    _tree(str(tree), st_prg)
    text, png = _boot_and_shoot(str(tree), str(shots), str(tmp_path / "fifo"),
                                "menu: modal up", settle_s=8)
    assert "sthigh: 640x400 mono (4x4 Bayer" in text, (
        "the ST High backend did not come up:\n"
        + "\n".join(text.splitlines()[-15:]))
    assert "menu: modal up" in text, (
        "no main menu:\n" + "\n".join(text.splitlines()[-15:]))
    assert png, "Hatari wrote no screenshot"
    _keep(png, "st-mono-menu.png")
    _check_frame(png, "main menu")


def test_st_mono_walk(st_prg, tmp_path):
    if not os.path.exists(SAVE):
        pytest.skip("HEIRS.DSN has no SavGamB.csv to resume")
    tree = tmp_path / "gd"
    tree.mkdir()
    shots = tmp_path / "shots"
    shots.mkdir()
    _tree(str(tree), st_prg, autoload="B")
    text, png = _boot_and_shoot(str(tree), str(shots), str(tmp_path / "fifo"),
                                "autoload: resumed", settle_s=40)
    assert "autoload: resumed" in text, (
        "save B did not resume:\n" + "\n".join(text.splitlines()[-15:]))
    assert png, "Hatari wrote no screenshot"
    _keep(png, "st-mono-walk.png")
    _check_frame(png, "the walk")
