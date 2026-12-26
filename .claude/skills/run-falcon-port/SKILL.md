---
name: run-falcon-port
description: Build, run, screenshot, and drive the FRUA Atari Falcon030/TT030 port (frua.prg) in the Hatari emulator. Use when asked to run, build, boot, screenshot, or interact with the game/engine, or run its test suite.
---

This repo cross-compiles `frua.prg` (a Forgotten Realms: Unlimited Adventures
port) for the Atari Falcon030/TT030 and runs it inside the **Hatari** emulator.
There is no native Linux binary — you drive it through Hatari under a virtual X
server. The handle is **`.claude/skills/run-falcon-port/driver.sh`**: it builds,
boots Hatari under Xvfb, screenshots the Falcon display, and sends keystrokes.
It is a thin headless wrapper over the project's real harness,
`tools/hatari_ui.sh`.

All paths below are relative to the repo root.

## Prerequisites

This box is **Linux Mint 22.2 (Ubuntu 24.04 base) → `apt`**. (An earlier revision
of this skill said Arch/`pacman`; that was wrong for this machine.)

```bash
sudo apt install hatari xvfb imagemagick x11-utils xdotool python3
```

- **Falcon TOS ROM** ships with the `hatari` package at
  `/usr/share/hatari/TOSv4.04.img` (the Makefile/harness default).
- **Cross toolchain** — the hard prerequisite. `make` needs the private
  `m68k-atari-mint` GCC with an **added soft-float `m68020-60` multilib**
  (the FPU-less Falcon030 target). It is NOT a stock package; build it per
  `docs/toolchain-softfloat-020.md` into `~/opt/cross-mint` (the Makefile's
  `TOOLROOT` default). Verify it resolves: `m68k-atari-mint-gcc --version`.
- **Game data** is copyrighted and git-ignored (`data/`). It is staged at
  `data/work/gamedata` here. `run`/`screenshot` need it; without `frua.rsc`
  or the ALWAYS art library the engine puts up a GEM alert saying what is
  missing and exits (`check_game_data` in src/main.c), so `start` never sees
  "menu: modal up". Staging is documented in
  `docs/mac-release.md` (`make gamedata DSN=HEIRS.DSN`).

## Newer Hatari (2.6.1) — already built at `~/opt/hatari`

Ubuntu/Mint ship **2.4.1**. A 2.6.1 build lives at `~/opt/hatari/bin/hatari` and
`driver.sh` picks it up automatically (override with `HATARI_BIN`). Nothing to do
unless it's missing.

If you need to rebuild it: Debian's own 2.6.1 `.deb` will NOT run here (it wants
glibc 2.42; Mint has 2.39), so build from source — and `sudo` needs a password on
this box, so get the dev headers WITHOUT root by unpacking the debs into a
sysroot:

```bash
apt-get download libsdl2-dev zlib1g-dev libpng-dev   # works as a normal user
for d in *.deb; do dpkg-deb -x "$d" sysroot; done
# the dev .so symlinks point at runtime libs that live in the SYSTEM, not the
# sysroot — repoint the dangling ones or the link fails:
ln -sf /usr/lib/x86_64-linux-gnu/libSDL2-2.0.so.0.3000.0 sysroot/usr/lib/x86_64-linux-gnu/libSDL2.so
ln -sf /usr/lib/x86_64-linux-gnu/libz.so.1.3            sysroot/usr/lib/x86_64-linux-gnu/libz.so

curl -LO https://github.com/hatari/hatari/archive/refs/tags/v2.6.1.tar.gz
# cmake is not installed either — Kitware's binary tarball needs no root.
cmake -S hatari-2.6.1 -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=$HOME/opt/hatari \
  -DCMAKE_LIBRARY_PATH=$PWD/sysroot/usr/lib/x86_64-linux-gnu \
  -DCMAKE_C_FLAGS="-I$PWD/sysroot/usr/include/x86_64-linux-gnu -I$PWD/sysroot/usr/include"
cmake --build build -j"$(nproc)" && cmake --install build
```

The `-I .../x86_64-linux-gnu` is load-bearing: Ubuntu's `SDL_config.h` is a shim
that includes `SDL2/_real_SDL_config.h` from the arch-specific include dir, which
GCC only searches by default under `/usr`.

## Build

```bash
make            # soft-float frua.prg + frua.rsc (runs on Falcon030 AND TT030)
# make FPU=1    # FPU-required TT030 variant (hard-float 68881)
```

Output: `frua.prg` (an `Atari ST M68K` executable). Confirm 020 codegen took:

```bash
m68k-atari-mint-objdump -d src/engine/boot.o | grep -cE 'muls\.l|bfextu|bfins'
# non-zero (e.g. ~1794) means -m68020-60 is in effect
```

## Run / screenshot (agent path) — USE THIS

`driver.sh` auto-starts a persistent Xvfb on `:99` when no usable `DISPLAY`
exists, then delegates to `tools/hatari_ui.sh`. One-shot build→boot→screenshot:

```bash
.claude/skills/run-falcon-port/driver.sh smoke /tmp/frua.png
# -> builds, boots, waits for "menu: modal up", saves a STABLE frame, stops
```

Or step by step (each call is a separate invocation; Hatari persists between
them via state in `/tmp/frua-ui`):

```bash
D=.claude/skills/run-falcon-port/driver.sh
"$D" start                 # boot; returns when "menu: modal up" (~12s here)
"$D" dump /tmp/frua.png    # PREFERRED screenshot: Hatari's OWN screendump (clean,
                           #   cropped, no X grab; robust in fullscreen). See below.
"$D" shots /tmp/frua.png   # X-grab screenshot (waits for the frame to settle)
"$D" shots /tmp/f.png 200 30 2   # ...with a 2s GAP: for dialogs that load files
                                 #   as they open (see the STABLE IS NOT SETTLED gotcha)
"$D" key e                 # send keystrokes — MENU HAS LETTER ACCELERATORS (e=Edit
                           #   Modules, p=Play); inside dialogs n=NEXT, p=PREV
"$D" click 150 298         # click a display pixel (works: --mousewarp no). See Gotchas
"$D" drag 85 65 85 92      # press-drag-release — Mac pulldown menus (FILE/MAP/UTILITIES)
"$D" beginplay             # from the menu: seat the seeded party + enter the dungeon
                           #   (p,a,Return,Escape,b + a view nudge). The ONLY headless
                           #   route to the 3D view/combat. Mono ST is slow: prefix
                           #   PLAY_STEP_DELAY=6. Needs a design starting on a level>=5.
"$D" wait 'regex' [n]      # block until the conout log has >= n matches
"$D" log                   # dump the conout log — BUT SEE THE SINK SWITCH BELOW
"$D" dbg '<cmd>'           # run a Hatari-debugger command (see below)
"$D" quit                  # GRACEFUL shutdown (finalizes an open AVI recording)
"$D" stop                  # kill Hatari (leaves Xvfb up for reuse)
```

## Sound (agent path) — how to check audio without ears

A screenshot can't tell you whether the DMA path is silent, so `driver.sh sound`
records the emulator's audio and reports it:

```bash
"$D" sound /tmp/frua-sound.wav     # ~60s: build+boot+record+quit+analyze
```

It builds the **`FRUA_SNDTEST`** harness (`src/engine/boot.c` — fires four sfx
through `jt52` right after boot, and logs the two gates `-806` / `-17444` so a
silent run says WHICH gate closed), boots with `--avirecord`, quits Hatari
gracefully, and runs `tools/avi_audio.py` to print every burst of sound:

```
4 burst(s) of sound:
  #1  start  33.33s  dur  0.98s  peak  7872  ~ 386 Hz dominant
  ...
```

Four bursts = the sfx path is live end-to-end. `NONE — the DMA path produced
silence` (exit 1) = it is not. Afterwards run plain `make` to get the stock
binary back (the harness build is left in place).

Sound gotchas, all of which cost real time to find:

- **Quit Hatari, don't kill it.** An `--avirecord` AVI is finalized on close;
  `stop` SIGKILLs, leaving RIFF sizes at 0 and the file unparseable. Use `quit`
  (needs `--confirm-quit off`, which `sound` passes).
- **Record at real speed** (`--fast-forward no`), or the samples are dropped.
- **Hatari writes UNPADDED AVI chunks**, against the spec — a spec-conformant
  parser desyncs a byte on the first odd-sized chunk and finds no audio at all.
  `tools/avi_audio.py` resyncs; don't hand this AVI to a strict reader.
- `"main: sound chip locked"` in the log is **success** — it's the engine
  reporting `Locksnd()` worked, not an error.

**Debugger (`dbg`).** Stock Hatari 2.4.1+ speaks the `hatari-debug` protocol
over the cmd-fifo — no fork needed. Boot with `HATARI_BIN=hrdb "$D" start` to
auto-load frua.prg's symbol table, then reference engine names directly:

```bash
HATARI_BIN=hrdb "$D" start          # boot + `symbols prg` (engine names resolve)
"$D" dbg 'd _l28d4'                  # disassemble a function by name
"$D" dbg 'm _jt272'                  # dump memory at a symbol
"$D" dbg 'e _g_a5_below+12288'       # evaluate expr -> address (A5 globals);
                                     #   then `m $<hex>` to dump it
"$D" dbg 'r'                         # CPU registers + next instruction
"$D" dbg 'b pc=_jt272'               # set a conditional breakpoint (halts on hit)
"$D" dbg 'b'                         # list breakpoints
```

Syntax notes (stock Hatari): `m`/`d` take a bare symbol or hex — NOT `sym+off`
arithmetic; use `e sym+off` to get the address, then `m $hex`. `b` alone lists
breakpoints; `b pc=_sym` sets one. Output is captured from the stdout log. To
catch a crash PC, boot with `HATARI_ARGS="--debug"` so a CPU exception drops
into the debugger, then `dbg 'r'`. (Avoid `--trace cpu_exception` — it floods
on every TOS TRAP and makes boot impractically slow.)

Then view the PNG with the Read tool. A correct boot looks like the main menu:
title "UNLIMITED ADVENTURES", "CURRENT GAME DESIGN: HEIRS.DSN", and a 2-column
button grid (PLAY THE GAME … QUIT FROM GAME), over a Hatari status bar reading
"14MB Falcon, TOS 4.04" (the dev default; `FRUA_MEM=4` or `1` selects the
memory-fit configurations — the shipping floor is 4MB today, 1MB the goal).

- **Prefer `dump` over `shots`/`shot`.** `dump` triggers Hatari's built-in
  screendump over the control FIFO (`hatari-shortcut screenshot`; the launch sets
  `--screenshot-dir $STATE/shots --crop yes`). It needs no X window grab or
  imagemagick, gives a clean statusbar-cropped 688x490 PNG, and works in
  fullscreen (where the X-grab breaks). `shots` (the X-grab) still works and is
  the fallback. Both wait for a fresh frame.
- Env: `GEMDOS_DIR` (C: mount, default `data/work/gamedata`), `FALCON_TOS`,
  `FRUA_XVFB_DISPLAY` (default `:99`), or set `DISPLAY` to reuse a real X server.

## Run the Falcon on a VGA monitor — DO THIS FOR ANY DISPLAY CHANGE

The harness default is **RGB**, which lands on the 320x200 mode where the
engine's frame exactly fills the screen. A real Falcon is often on **VGA**,
which has no 200-line mode at all (VGA+VERTFLAG = 320x240, VGA alone =
640x480), so there are 40 spare lines and a whole second code path:

```bash
export HATARI_ARGS="--monitor vga"
"$D" start                  # status bar reads "VGA 60 Hz"
"$D" shots /tmp/vga.png
```

Confirm from the console log (these lines run BEFORE the file-sink switch, so
they are in `/tmp/frua-ui/conout.log`, **not** `DBG.LOG`):

```
videl_init: height   = 240
videl_init: letterbox= 20     # 0 on RGB
```

A correct VGA frame is **20 black rows / 200 rows of game / 20 black rows**.
Measure it, do not eyeball it:

```python
from PIL import Image
im = Image.open('vga.png').convert('RGB'); w,_ = im.size; px = im.load()
blk = lambda y: all(px[x,y] == (0,0,0) for x in range(0, w, 4))
top = 0
while top < 480 and blk(top): top += 1
bot = 479
while bot > 0 and blk(bot): bot -= 1
print(top//2, (bot-top+1)//2, (479-bot)//2)   # -> 20 200 20
```

This class of bug is INVISIBLE on RGB — the VGA light-band shipped to real
hardware because every test ran RGB. Run both monitors and diff: RGB frames
must stay byte-identical to the previous build, VGA frames must measure
20/200/20.

## Driving into the game — the HEIRS walk view at 10,8

`beginplay` lands on the entry-event chain, NOT the walk view. The chain ends
on the **treasure screen, which ignores Return** — sixteen of them will sit
there with every later key eaten. Clear it with `e` then `n`:

```bash
"$D" beginplay                                  # party seated, in the dungeon
"$D" key Return; "$D" key Return; "$D" key Return   # -> treasure screen
"$D" key e            # EXIT the treasure screen
"$D" key n            # NO, don't go back and claim the rest
for i in $(seq 10); do "$D" key Return; done    # caravan farewell messages
# now at the walk view: 10,8  12:00 AM, command bar AREA CAST VIEW ...
```

Pace these ~2s apart and screenshot to confirm — a fixed Return count desyncs
if any key is dropped.

**`PLAY_NUDGE=0` for ANY test that reads a direction.** `beginplay` ends with a
Right+Left "view nudge" that is net-zero *only if both keys land*; when one is
dropped the party is silently rotated 90 degrees and every direction
measurement after it is wrong by a quarter turn with nothing on screen to say
so. Two such runs once produced an "observed = 6 - f" reflection that looked
like an engine axis bug and was entirely this.

**(10,8) is deliberately asymmetric.** A transposed-coordinate bug is invisible
wherever row == col — a trace taken at (9,9) looked perfectly clean and
disproved nothing. Break the diagonal before concluding coordinates are fine.

## Run the TT030 variant (same binary, TT-low letterbox)

The same `frua.prg` runs on an emulated TT (the `_VDO` cookie picks the
TT-shifter backend: 320x480 TT low, the 320x200 frame line-doubled into a
40-line letterbox). Boot it through this same driver with overrides —
`HATARI_ARGS` is applied last, so it overrides `--machine`:

```bash
export FALCON_TOS=~/opt/etos512us.img          # EmuTOS 512k (TT-capable)
export HATARI_ARGS="--machine tt --dsp none"
"$D" start                                     # "menu: modal up" as usual
```

TT-specific input gotcha: Hatari's absolute click targeting desyncs from the
engine (engine clamps its pointer to 320x200; Hatari's model spans 320x480).
Re-sync BEFORE every targeted click with two dead-zone clicks, then click at
**(2*engine_x, engine_y)** window coordinates (x doubled, y RAW engine, not
the on-screen 2*y+40):

```bash
"$D" click 638 478 && sleep 1     # far corner: both models clamp
"$D" click 1 1     && sleep 1     # origin: both models at (0,0)
"$D" click 460 179                # = engine (230,179), BEGIN ADVENTURING
```

Keys need no translation. Sound works on the TT too (the STE-DMA ring path
in `sound_falcon.c`, picked by the `_VDO` cookie at 25033 Hz). To capture
audio, boot with `--fast-forward no` in `HATARI_ARGS` (fast-forward garbles
Hatari's sound) and record the pulse monitor:
`parec -d "$(pactl get-default-sink).monitor" --file-format=wav out.wav`.

## Run the mono ST/STE variant (BWMODE, B&W)

The black-and-white build (`make run-mono` = ST High + mono monitor) is a
DIFFERENT binary — a bare 68000 with `-DFRUA_BWMODE` — plus an ST machine on a
mono monitor. Build it, then boot through this driver with overrides:

```bash
make CPU68K=68000 EXTRA_CFLAGS='-DFRUA_BWMODE'      # the mono frua.prg (NOT plain make)
export FALCON_TOS=/usr/share/hatari/tos206us.img    # ST TOS 2.06 (or EmuTOS)
export FRUA_MEM=4                                    # ST max is 4MB
export HATARI_ARGS='--machine st --monitor mono --dsp none'
"$D" start                                          # "menu: modal up" as usual
"$D" dump /tmp/mono.png                             # B&W main menu
```

Two overrides that bite (both cost time here):

- **The TOS goes in `FALCON_TOS`, NOT in `HATARI_ARGS`.** Hatari validates
  `--tos` at PARSE time, and the harness's hardcoded `--tos $FALCON_TOS` comes
  first — so a later `--tos` in `HATARI_ARGS` never runs; Hatari dies on the
  first (here nonexistent) `TOSv4.04.img`. Point `FALCON_TOS` at the ST ROM.
  (`--machine`, `--monitor`, `--dsp` are fine to override via `HATARI_ARGS`;
  they are last-wins, no file check.)
- **`FRUA_MEM=4`** — its default is 14 MB, which is illegal on an ST and aborts
  the boot.

★ **MONO NEEDS THE MAC B&W ART SET, AND IT IS A DIFFERENT `.TLB`.** In mono
`jt1200()` returns 3 and the engine selects the **`.tlb`** art set — but a Mac
B&W `.TLB` and a DOS HLIB `.TLB` share an extension and are DIFFERENT FORMATS.
`jt398` tells them apart with `ua_refnum_is_hlib()` and deliberately fails an
HLIB one ("mono synthesis is install-time only"), which `jt987` then turns into
an INFINITE disk-swap retry — headless, that is the "mono hangs at boot".

`data/work/gamedata` is a DOS-derived tree (DOS `.TLB` + our converted `.ctl`),
so it has no art mono can use. Build a mono tree instead — symlinks, so it
costs nothing and the real tree is untouched:

```bash
MONO=/tmp/gd-mono; rm -rf $MONO; mkdir -p $MONO
cd data/work/gamedata
for f in *; do case "$f" in *.TLB|*.tlb) continue;; esac; ln -s "$PWD/$f" "$MONO/$f"; done
cd -
for f in $(find data/frua-mac -iname "*.TLB"); do ln -sf "$PWD/$f" "$MONO/$(basename $f)"; done
ln -sf "$PWD/frua.prg" "$MONO/frua.prg"
export GEMDOS_DIR=$MONO      # then boot as above
```

Sanity check that you got the right ones: the Mac B&W `ALWAYS.TLB` is **1816
bytes**; the DOS HLIB one is **5368**. Verified booting to the menu in ~5 s at
`5297636a` (2026-08-02) — there was never a code regression.

Verified (2026-07-18) to `menu: modal up`; the conout log shows the native mono
path — `Atari ST high (640x400 mono, 2x2 dither)` and `sthigh: 640x400 mono,
ENGINE B&W 480x300 1:1 up` — and the status bar reads `8MHz(CE)/- 4MB ST(WS3),
TOS 2.06, MONO 71 Hz`. The menu renders as white outlined chips on black. Run a
plain `make` afterwards to restore the default Falcon binary.

## Run (human path)

On a machine with a real display, the Makefile boots Hatari in a window:

```bash
make run                       # boot frua.prg, repo root mounted as C:
make run-game DSN=HEIRS.DSN    # stage game data + boot (HEIRS sample module)
```

Useless headless (a window opens and waits) — use the driver instead.

## ★ The conout log STOPS at `videl_init: words/row` — by design

`dbg_log` has two sinks and swaps between them: **Cconws until the display
takes the screen, then `DBG.LOG`**. `dbg_log_screen_owned()` (display_videl.c,
mirrored in the TT and ST-high backends) does the swap right after the
`words/row` line, because every Cconws after the takeover paints into the
picture (see the `dbglog-paints-the-screen` note).

So on EVERY healthy Falcon boot the conout log ends at:

    videl_init: words/row= 320

and everything after it — `main: display up`, `frua.rsc loaded`, the whole
engine trail — is in **`$GEMDOS_DIR/DBG.LOG`**. A conout log that stops there
is not a hang. I read it as one and spent a session chasing a phantom "the
binary stalls when you boot it off the floppy"; the engine had in fact
initialised completely and was sitting on a missing-game-data screen.

To get the full trail on the console (worth it when DBG.LOG cannot be written —
booting off a floppy, for instance), comment out the `dbg_log_screen_owned()`
call and rebuild. Use the RELEASE flags if it has to fit on a 1.44 MB disk:
a dev `frua.prg` is 4.6 MB, a stripped `NOEMBED=1 -DFRUA_RELEASE` one is 1.05 MB.


## Resuming a save without the keystrokes (`autoload.dat`)

A one-byte `autoload.dat` beside the game data — the slot letter `A`..`J` —
makes the engine skip BOTH menus on the first pass and land straight in the
saved game, at the saved cell, party restored. It resolves against the current
design from `start.dat`, so `<design>.DSN\SavGam<X>.csv`. This replaces the
four-key `p` / `l` / slot / `b` drive in any harness run that just needs to be
in the dungeon.

```bash
printf 'B' > data/work/gamedata/autoload.dat     # arm it
rm     data/work/gamedata/autoload.dat           # back to the faithful boot
```

★ **`menu: modal up` NEVER FIRES when it is armed** — both menus are skipped,
and that marker is what `start` blocks on, so `start` will sit there until it
times out. Wait for **`autoload: resumed <path>`** in the log instead, or boot
the emulator directly. A slot that does not exist logs `autoload: no such
slot` and falls back to the normal menu boot, so an armed-but-wrong
configuration looks like an ordinary boot, not a hang.

## Test

```bash
make test        # host-side pytest over tools/ (fast; 129 passed, 1 skipped here)
make test-slow   # the Hatari boots: Falcon menu, autoload, ST mono, BWMODE mono (~3 min)
```

`make test-slow` needs no display: every slow test boots through
`tests/hatari_boot.py`, a Hatari of its own on SDL's dummy video, killed by
PID, on a private symlinked tree, with Hatari's own screenshot over its
command FIFO. New Hatari tests should use it, not this driver (which kills
every Hatari on the machine).

## Gotchas

- **NEVER `pkill -f hatari`.** `-f` matches the full command line, and your
  launching shell contains the word "hatari" — you kill your own shell and every
  command silently exits 1. Use `pkill -9 -x hatari` (exact name). The driver's
  `stop` does this for you.
- **A SIGKILL'd driver orphans Hatari.** `start` blocks until the menu is up; if
  your *outer* command times out mid-`start`, the disowned Hatari keeps running
  and holds the C: mount, stalling the next boot. Give `start` ≥150s of headroom,
  and `pkill -9 -x hatari` before retrying if a boot hangs.
- **Drive the main menu with KEYBOARD ACCELERATORS — `driver.sh key <letter>`,
  no mouse needed.** Each menu button has a letter accelerator (first letter of
  the item): `key e` = EDIT MODULES, `key p` = PLAY THE GAME, etc. Inside
  dialogs the nav buttons take accels too (e.g. `key n` = NEXT page, `key p` =
  PREV). This is the RELIABLE way to reach the design editor and other "mouse-
  only"-looking screens. Verified: `key e` opens the record editor, `key n`
  pages it. Prefer this over the mouse.
- **Synthetic MOUSE clicks DO inject** — `driver.sh click <x> <y> [btn]` works
  because `start` bakes in `--mousewarp no` (with warp ON, Hatari runs the host
  pointer relative/grabbed and absolute XTEST positioning is consumed, so clicks
  land nowhere; warp OFF, XTEST button events register — same path as `key`).
  Verified live 2026-07-18: clicking the GEO map editor's 3D view moves the edit
  cursor; clicking a menu button navigates. **Prefer keyboard accels anyway**
  (above) for *reaching* screens — they're drift-free — and use clicks for the
  in-view work keys can't do (editor cell placement). Click caveats:
  - **Targeting is only stable WITHIN one video mode.** A mode change (menu →
    editor → GEM desktop) makes Hatari destroy+recreate its SDL window, so the
    window id churns (the driver re-finds it per call; a *cached* id goes stale
    → `BadWindow`) and the screenshot size shifts (menu 688×526, GEM 648×602) so
    screenshot↔window pixel mapping is no longer 1:1. Re-screenshot after any
    transition and read coordinates off THAT frame.
  - IKBD rate-limits synthesized motion, so a long jump can fire mid-travel; the
    `click`/`drag` helpers do a double-move + settle to absorb it.
- **FILE / MAP / UTILITIES in the editor are Mac press-DRAG menus** — they drop
  only while the button is held and select on release over an item. An atomic
  `click` can't drive them; use **`driver.sh drag <x1> <y1> <x2> <y2> [btn]`**
  (press at the title, travel to the item in steps, release). Verify the
  selection by its EFFECT (a dialog, a state change, a saved file), not by trying
  to photograph the dropped menu.
- **NEVER screenshot while a mouse button is held.** A held button under Hatari's
  SDL grab + a screenshot tool competing for the X server DEADLOCKS the whole
  `:99` display (even `xdotool mouseup`/`xwininfo` then block); recovery is
  `pkill -9 -x hatari`. So: don't try to capture a menu mid-hold — always let
  `drag` complete (it releases) and screenshot after. If the display ever hangs,
  a stuck held button is the first suspect: `pkill -9 -x hatari` clears the grab.
- **Headless GEO-editor testing recipe:** reach it by keyboard (`key e` → Edit
  Modules, `key Return` → Open the highlighted module — reliable), `click` inside
  the 3D map view for cell edits, `drag` the FILE/MAP/UTILITIES menus, then
  **assert by saving and re-reading**: drive FILE → Save, and parse the written
  `GEO<NNN>.DAT` offline with `tools/geo.py` (`Geo.parse`) — a file roundtrip is a
  far more robust assertion than a pixel diff of the mouse-driven view.
- **`shots` prints a harmless `[[: arithmetic syntax error` line** under Xvfb
  (the `magick compare` AE metric trips `set -o pipefail` when frames differ).
  It self-recovers and still saves a correct settled frame — ignore the stderr.
- **★★ `shots` CANNOT see a transient message — it skips them by construction.**
  FRUA prints messages ("BORIS CANNOT DO MAGIC", "EMPTY!", "PIOUS BUYS 20
  ARROWS") on row 24, dwells ~1s (`l4bac` -> `jt476`), then repaints. `shots`
  waits for the frame to **settle**, so it grabs the screen *after* the message
  is gone — and the command bar it finds there looks like nothing ever happened.
  This cost months: "CAST/INV/shop messages are invisible" was carried as a
  known P1 bug that **never existed**. For anything transient use **`shot`**
  (immediate) ~1s after the keypress, and build `-DFRUA_MSGTRACE` to log the
  exact string and the dwell. `shots` remains correct for STATIC screens.
- **★★ AND THE MIRROR FAILURE: `shots` CALLS A HALF-BUILT SCREEN "STABLE".**
  The one above is `shots` grabbing too LATE; this is it grabbing too EARLY, and
  it cost the tracker a phantom bug (#106) for three days. `shots` declares the
  frame settled after ONE quiet interval of **0.4 s**. A dialog that loads files
  as it opens goes quiet IN THE MIDDLE of its build: the map editor's area picker
  paints its plates, spends ~2 s enumerating each area's header with the screen
  perfectly still, then paints the rows. `shots` returns the empty-bodied dialog
  and prints `stable=1`. That is how "the ENTRY picker draws an empty list"
  became a filed bug complete with the reasoning *"it is not a timing artefact:
  the frame was stable"* — the frame was stable, it was not FINISHED. Bisection
  settled it: the accusing binary and HEAD are pixel-identical at t=0 and at
  t=6 s, so nothing was ever broken.
  **STABLE IS NOT SETTLED.** No pixel heuristic can separate "quiet because done"
  from "quiet because busy with I/O", and a Toolbox modal logs no `menu: modal
  up` to wait on. So for anything that opens a file list, pass the GAP (4th arg):
  `shots out.png 200 30 2` needs two grabs **2 s apart** to match, which a
  mid-build frame cannot do because the rows land in between. Verified on this
  exact dialog: gap 0.4 -> the half-built frame, gap 2 -> the full 11-row list,
  pixel-identical to the settled one.
- **`SDL_VIDEODRIVER=x11`** is load-bearing for screenshots; the harness sets it.
- Boot speed varies with host load (~12s here at `--fast-forward`); the
  "Your system is too slow … sound samples" warning is cosmetic.

- **A `pgrep -f`/`pkill -f` pattern MATCHES ITS OWN SHELL.** The `pkill -f
  hatari` warning below is one instance of a general trap, and the polling form
  is worse because it fails silently and forever: `until ! pgrep -f "make
  release-all"; do sleep 10; done` can never exit, because the shell running the
  pgrep has that literal string in its own command line. Four such waiters were
  found alive after 9, 6, 3 and 3 DAYS, each respawning a `sleep` and burning a
  few seconds of CPU per day — invisible unless you go looking. Wait on a
  *marker in a file* the work itself writes, or bracket the pattern
  (`pgrep -f "[m]ake release-all"`), or just run the command in the foreground
  with a generous timeout.
- **`tools/hatari_ui.sh` does NOT bootstrap an Xvfb — `driver.sh` does.** Call
  the inner script directly under `env -u DISPLAY` and SDL fails with
  *"could not initialize the SDL library: x11 not available"*, which reads like
  a broken X install on a machine where X is all there is. It means DISPLAY is
  unset. `start` now says so outright instead of letting SDL guess.
- **Writing to Hatari's `--cmd-fifo` blocks until Hatari opens it for reading.**
  Every writer goes through `fifo_send`, which refuses when the emulator is not
  running and bounds the write with `timeout` regardless. Do not go back to
  `echo > "$STATE/cmd.fifo"`: `2>/dev/null || true` does not protect you,
  because the block is in `open(2)` and there is no error to ignore. Two shells
  were found still alive after **7 days** and **4 days** holding that pipe open
  — one on `dbg`, one on `quit` — burning no CPU and reporting nothing.
- **`quit` needs `--confirm-quit off`** or Hatari waits on a dialog and the
  30-second graceful window expires into a force-kill (harmless for a
  screenshot run, fatal for an `--avirecord` AVI, which is the only reason
  `quit` exists). With the flag it returns in ~1s.

## Troubleshooting

| Symptom | Fix |
|---|---|
| `make` fails: command not found / wrong multilib | Cross toolchain missing or stock. Build the soft-float `m68020-60` toolchain per `docs/toolchain-softfloat-020.md`; check `m68k-atari-mint-gcc --version`. |
| boot hangs, never logs "menu: modal up" | Stale Hatari holding C:. `pkill -9 -x hatari`, then retry `start`. |
| `no Hatari window found` / empty (~358 B) PNG | Xvfb not up or grab too early. Driver auto-starts Xvfb on `:99`; re-run `shots` (it retries). |
| screenshot is a half-drawn/black play screen | Use `shots`, not `shot`; it waits for the frame to settle. |
| a **transient message** never appears ("CAST does nothing") | **You used `shots`.** It waits for the frame to SETTLE, so it skips transient text BY CONSTRUCTION. Use **`shot`** (immediate) within ~1s of the keypress. See the Gotcha below. |
| `make run-game` says gamedata not found | Copyrighted `data/frua-mac/joined` isn't unpacked. See `docs/mac-release.md`. |
