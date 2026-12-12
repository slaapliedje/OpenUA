"""platform/include/copsched.h: the order of the ECS backend's colour
writes at a band boundary (#167).

The check is a replay independent of the scheduler: walk the writes in
order with the same cost model (a WAIT holds until its time, every MOVE and
WAIT costs CS_COST), and for every changed register require that it lands
after its last use on the line above and before its first use on the
boundary line. The scheduler's own miss count must agree with the replay.
"""
import glob
import os
import random
import subprocess
import sys

import pytest

ROOT = os.path.join(os.path.dirname(__file__), "..")
LINE, X0, COST, MARGIN, DELAY, NREG = 455, 129, 12, 8, 40, 32
DUMPS = os.path.join(ROOT, "data", "work", "amiga-mount", "ECSDMP*.BIN")


@pytest.fixture(scope="module")
def cbin(tmp_path_factory):
    exe = str(tmp_path_factory.mktemp("copsched") / "copsched_host")
    subprocess.run(["cc", "-O2", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                    "-I", os.path.join(ROOT, "platform", "include"), "-o", exe,
                    os.path.join(ROOT, "tests", "copsched_host.c")],
                   check=True)
    return exe


def schedule(cbin, cases):
    text = "\n".join(" ".join(str(v) for v in lo + fn + ch)
                     for lo, fn, ch in cases) + "\n"
    out = subprocess.run([cbin], input=text, check=True, capture_output=True,
                         text=True).stdout.splitlines()
    res = []
    for line in out:
        f = line.split()
        res.append((int(f[0]), [tuple(int(v) for v in w.split(":"))
                                for w in f[1:]]))
    return res


def replay(lo, fn, ch, writes):
    """Bad registers under the cost model: written while in use."""
    t, bad = -1, 0
    for reg, wait in writes:
        if wait >= 0:
            t = max(t, wait) + COST
        t += COST
        if not ch[reg]:
            continue
        land = t                                  # the write's latest time
        start = t - COST
        if lo[reg] >= 0 and start <= X0 + DELAY + lo[reg]:
            bad += 1
        elif land > LINE + X0 + DELAY + fn[reg] - MARGIN:
            bad += 1
    return bad


def check(cbin, cases):
    for (lo, fn, ch), (miss, writes) in zip(cases, schedule(cbin, cases)):
        assert sorted(r for r, _ in writes) == list(range(NREG))
        assert writes[0][1] >= 0, "a band's writes must start with a WAIT"
        waits = [w for _, w in writes if w >= 0]
        assert waits == sorted(waits)
        assert replay(lo, fn, ch, writes) == miss


def test_free_registers_fit(cbin):
    # nothing in use near the boundary: every changed register fits
    lo, fn, ch = [-1] * NREG, [320] * NREG, [1] * NREG
    (miss, writes), = schedule(cbin, [(lo, fn, ch)])
    assert miss == 0
    check(cbin, [(lo, fn, ch)])


def test_busy_left_and_right(cbin):
    # half the registers fill the right end of the line above, the other
    # half the left of the boundary line: all fit around them
    lo = [319 if r < 16 else 100 for r in range(NREG)]
    fn = [200 if r < 16 else 0 for r in range(NREG)]
    case = (lo, fn, [1] * NREG)
    (miss, _), = schedule(cbin, [case])
    assert miss == 0
    check(cbin, [case])


def test_unavoidable_is_counted(cbin):
    # every register used on every pixel of both lines: only the blank is
    # free, which holds only a few 12-pixel writes, so most must miss
    case = ([319] * NREG, [0] * NREG, [1] * NREG)
    (miss, _), = schedule(cbin, [case])
    assert miss > 20
    check(cbin, [case])


def test_random(cbin):
    rnd = random.Random(167)
    cases = []
    for _ in range(300):
        lo = [rnd.choice([-1, rnd.randrange(320)]) for _ in range(NREG)]
        fn = [rnd.choice([320, rnd.randrange(320)]) for _ in range(NREG)]
        ch = [rnd.randrange(2) for _ in range(NREG)]
        cases.append((lo, fn, ch))
    check(cbin, cases)


@pytest.mark.skipif(not glob.glob(DUMPS), reason="no ECS dumps here")
def test_real_frames_clean(cbin):
    # the backend's own state dumps (FRUA_ECSDUMP): each boundary's use of
    # every register, as the frame maps it. The old fixed order got 113 to
    # 510 pixels wrong per frame on these; the schedule must miss none.
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import ecsdump
    for path in sorted(glob.glob(DUMPS)):
        d = ecsdump.Dump(open(path, "rb").read())
        rpb = d.h // d.nbands
        cases = []
        for b in range(1, d.nbands):
            y1, y2 = b * rpb - 1, b * rpb
            lo, fn = [-1] * NREG, [d.w] * NREG
            for x in range(d.w):
                lo[d.slot_of(b - 1, d.idx_at(x, y1))] = x
                s = d.slot_of(b, d.idx_at(x, y2))
                fn[s] = min(fn[s], x)
            ch = [int(d.slot_rgb(b, s) != d.slot_rgb(b - 1, s))
                  for s in range(NREG)]
            cases.append((lo, fn, ch))
        res = schedule(cbin, cases)
        assert sum(m for m, _ in res) == 0, path
        check(cbin, cases)
