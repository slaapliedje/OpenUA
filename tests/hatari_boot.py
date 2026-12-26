"""Boot frua.prg in a Hatari of the test's own, headless, on a private tree.

For the slow tests. Other sessions on this machine run emulators of their
own, so this never kills Hatari by name (the run-falcon-port driver does):
it starts one process group and kills only that. Nothing is written into
data/work/gamedata: the tree is symlinks to it plus the files a test
changes (start.dat, autoload.dat, the design's SAVE folder, the binary).
"""
import os
import shutil
import signal
import subprocess
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAMEDATA = os.path.join(REPO, "data", "work", "gamedata")
HATARI = shutil.which("hatari")

ST_MONO = ["--machine", "st", "--monitor", "mono", "--memsize", "4",
           "--tos", "/usr/share/hatari/tos206us.img"]


def falcon_args():
    """A Falcon on an RGB monitor, as the run-falcon-port driver boots it."""
    for tos in ("/usr/share/hatari/TOSv4.04.img", "/usr/share/hatari/tos404.img",
                os.path.expanduser("~/opt/hatari/share/hatari/TOSv4.04.img")):
        if os.path.exists(tos):
            break
    return ["--machine", "falcon", "--monitor", "rgb", "--memsize", "14",
            "--dsp", "none", "--tos", tos]


def tos_of(args):
    return args[args.index("--tos") + 1]


def make_tree(dest, prg, design=None, autoload=None, save_from=None):
    """Symlink the staged data into `dest`, with `prg` as FRUA.PRG.

    design:   make it current in start.dat, and give it a private SAVE folder
              (its .CCH copied; nothing the engine writes reaches the real one)
    autoload: a slot letter for autoload.dat; save_from is copied in as that
              slot's save (in SAVE and in the design folder, where autoload
              resolves it)
    """
    own = {"DBG.LOG", "FRUA.PRG", "AUTOLOAD.DAT"}
    if design:
        own |= {"START.DAT", design.upper()}
    for name in os.listdir(GAMEDATA):
        if name.upper() in own:
            continue
        os.symlink(os.path.join(GAMEDATA, name), os.path.join(dest, name))
    os.symlink(os.path.abspath(prg), os.path.join(dest, "FRUA.PRG"))
    if design:
        start = bytearray(open(os.path.join(GAMEDATA, "start.dat"), "rb").read())
        start[:16] = design.encode().ljust(16, b"\0")
        open(os.path.join(dest, "start.dat"), "wb").write(start)
        src = os.path.join(GAMEDATA, design)
        dsn = os.path.join(dest, design)
        os.mkdir(dsn)
        for name in os.listdir(src):
            if name.upper() == "SAVE" or name.upper().startswith("SAVGAM"):
                continue
            os.symlink(os.path.join(src, name), os.path.join(dsn, name))
        os.mkdir(os.path.join(dsn, "SAVE"))
        if os.path.isdir(os.path.join(src, "SAVE")):
            for name in os.listdir(os.path.join(src, "SAVE")):
                if name.upper().endswith(".CCH"):
                    shutil.copy(os.path.join(src, "SAVE", name),
                                os.path.join(dsn, "SAVE", name))
        if autoload and save_from:
            shutil.copy(save_from, os.path.join(dsn, "SAVE", "SAVGAM%s.CSV" % autoload))
            shutil.copy(save_from, os.path.join(dsn, "SavGam%s.csv" % autoload))
    if autoload:
        open(os.path.join(dest, "autoload.dat"), "wb").write(autoload.encode())


def _read(log):
    if not os.path.exists(log):
        return ""
    return open(log, errors="replace").read().replace("\r", "\n")


def boot(tree, machine, markers, workdir, timeout_s=400, settle_s=0,
         shoot=False, hold_s=0):
    """Boot Hatari on `tree` with `machine` args until DBG.LOG holds one of
    `markers` (or `timeout_s`), then wait `settle_s` and, with `shoot`, take
    Hatari's own screenshot. `hold_s` keeps running that long past the first
    marker regardless (to see that some other line does NOT come).
    Returns (log text, png path or None); the process is always killed."""
    log = os.path.join(tree, "DBG.LOG")
    shots = os.path.join(workdir, "shots")
    os.makedirs(shots, exist_ok=True)
    fifo = os.path.join(workdir, "hatari.fifo")
    env = dict(os.environ)
    env.pop("DISPLAY", None)                    # never the user's desktop
    env["SDL_VIDEODRIVER"] = "dummy"
    env["SDL_AUDIODRIVER"] = "dummy"
    proc = subprocess.Popen(
        [HATARI] + machine
        + ["--fast-forward", "yes", "--sound", "off", "--confirm-quit", "off",
           "--statusbar", "no", "--crop", "yes", "--screenshot-dir", shots,
           "--cmd-fifo", fifo, "-d", tree, "--auto", "C:\\FRUA.PRG"],
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT, env=env, start_new_session=True)
    text, png = "", None
    try:
        t0 = time.time()
        hit = False
        while time.time() - t0 < timeout_s and proc.poll() is None:
            text = _read(log)
            if any(m in text for m in markers):
                hit = True
                break
            time.sleep(1)
        if hit and (settle_s or hold_s):
            time.sleep(max(settle_s, hold_s))
        if hit and shoot:
            with open(fifo, "w") as f:
                f.write("hatari-shortcut screenshot\n")
            t1 = time.time()
            while time.time() - t1 < 30 and png is None:
                pngs = sorted(p for p in os.listdir(shots) if p.endswith(".png"))
                if pngs:
                    time.sleep(1)               # let the write finish
                    png = os.path.join(shots, pngs[-1])
                else:
                    time.sleep(0.5)
        text = _read(log)
    finally:
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        proc.wait(timeout=30)
    return text, png


def keep(png, name):
    """Copy a frame to $FRUA_TEST_SHOTS, for a person to look at."""
    out = os.environ.get("FRUA_TEST_SHOTS")
    if out and png:
        os.makedirs(out, exist_ok=True)
        shutil.copy(png, os.path.join(out, name))


def tail(text, n=15):
    return "\n".join(text.splitlines()[-n:])
