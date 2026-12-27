# CLAUDE.md

Guidance for Claude Code when working in this repository.

## What this is

**OpenUA** — an open reimplementation of SSI's *Unlimited Adventures* engine
(FRUA, 1993) for Motorola 68k retro machines, based on a decompilation of the
**Macintosh 68k** release. It targets the Atari Falcon030 / TT030 today, with an
Amiga AGA port in progress (ADR-0012). Mac 68k → 68020/030: the CPU code carries
over; the work is retargeting the Mac Toolbox and the display/sound/input paths
behind a HAL, so one engine serves several machines. (The repo was originally
named `falcon-port`, before the second target; some tooling still uses that
name.)

## Ratified decisions (see docs/decisions.md before changing course)

- Port from the **Macintosh** release, not MS-DOS (ADR-0001).
- **Hybrid** decompilation: recompilable C, with 68k asm where lifting is hard
  (ADR-0002).
- **Mac Toolbox compatibility shim** first; migrate to native Atari APIs later
  (ADR-0003).
- **m68k-atari-mint GCC** cross toolchain (ADR-0004).
- **Display HAL** with VIDEL / TT-shifter / VDI backends (ADR-0005).
- **Editor UI** reimplemented inside the Toolbox shim, not mapped to AES
  (ADR-0006).
- **Resource fork** delivered as a flat `(type, id)` archive built by
  `tools/rsrcpack` (ADR-0007).
- **Runtime first**: port the play-UA-modules runtime before the design tools
  (ADR-0008).
- **Disassembly** via `tools/dis68k.py` (objdump-driven); listings are
  git-ignored, the lifted C in `src/engine/` is the committed work (ADR-0009).
- **Art libraries resolve design-first, root-fallback**; a module's replacement
  art lives in its `.DSN` and never overwrites the base game (ADR-0011).
- **The other Gold Box games run through a second module driver, not through
  FRUA's event table** (ADR-0023). Their MAPS are translated into the engine's
  own 6-byte cells (`tools/gbgeo.py`); their SCRIPTS (ECL bytecode) are
  interpreted natively (`src/engine/ecl.c`, host glue at the end of `boot.c`
  under "GOLD BOX SCRIPT AREAS"). See the section below before touching either.
- **The engine reads the Gold Box games' own files at run time, and classes
  and races come from a ruleset** (ADR-0026). FRUA's rules are the built-in
  default, so FRUA modules must play byte-identically through every step;
  a game's own rules are read from its files (DQK.EXE); a new game writes a
  ruleset file. The Python converters (gbgeo, gbmon, gbchar) become reference
  implementations the C loaders are tested against. Dark Queen's rules are
  read from DQK.EXE by `src/engine/rules_gb.c` (reference `tools/gbrules.py`):
  7 races, 15-byte race-class rows, and XP/spell rows for 11 progressions
  (clerics by god, knights by order, mages by robe), not the 7 slots. A
  design holding DQK.EXE PLAYS by them (chosen in jt361; its ITEMS.DAT too).
  FRUA's rules written into code test races through RACE(r) (race_base) and
  class slots through PROG(rec, slot): never compare rec[88] to a number.
  A Krynn character's god, robe and knightly order live in rec[91]
  (REC_KRYNN, rules.h; FRUA leaves it 0) and pick the progression as
  DQK.EXE 0xbb19 does; Sword and Rose knights cast clerical spells (jt908
  case 1) and a Rose knight has no race cap, behind `g_rules->knights`.
  A god grants (DQK 0x3ddff, rules.h): Kiri-Jolith, and Reorx for a
  dwarf, +1 base THAC0 re-added on every recompute (`KRYNN_TOHIT`), and
  the god's own spells, class 3 ids 57..64, as known-spell bits in
  rec[346] (`KRYNN_GOD_SPELLS`). Those are memorized at "Special" (level
  0; DQK 0x44ad8: a cleric has 3 slots for Mishakal, none for Reorx, else
  1, `rec_spell_slots`; never index rec[355 + cls*9 + lvl-1] directly)
  and cast as clerical spells, at the clerical caster level (jt17 case
  3); they are studied at DQK 0x6cc9's level (`spell_study_level`), as
  level 0 they took no rest and never memorized. Krynn's moons are script cells 0x1fa..0x1ff
  in the Dark Queen (phase, then a day count; `krynn_moons_day` from
  l025a's hour-to-day carry, reference `gbsave.moons_day`): a mage of a
  robe gets his moon's bonus spells (1 waxing, 2 high sanction) in FRUA's
  own -22727 bonus byte, which jt961 shows as "Bonus :" and l0bc6/l54ac
  already spend, and his saves (jt866) and casting level (jt17) go 1
  worse at low sanction, 1 better at high (the level only above 5th).
  Without the Dark Queen's cells there are no moons (KRYNN_NO_MOON).
  The hall's item 4 under Krynn's rules is "Knight new Order"
  (`krynn_knight_order`, DQK 0x487f2/0x48710; the Dark Queen has no
  Human Change Class), checked against DOS with Roland. The sheet's
  class line takes the ruleset's sheet words (`sheet_kind`, `god_name`,
  `robe_name`, `order_name`; DQK 0x5cd06, RULES.DAT's SHET): "Sirrion
  Cleric/Fighter/Red Mage", "Knight of the Sword"; NULL under FRUA's.
  The hall reads Dark Queen heroes (.QCH in the design's SAVE) itself:
  `src/engine/qch.c` (reference gbchar.py) makes the .CCH stream and jt577
  reads it from memory; a .CCH of the same stem shadows the .QCH. The
  hall never deletes a .QCH, but in a design on the Dark Queen's rules it
  writes one back (`qch_write_back` after each .CCH, `qch_from_cch`,
  reference gbchar.py `to_qch`): only a .QCH already there, the old file
  supplying what FRUA's record cannot hold; DOSBox loads the result.
  Krynn's one coin is steel where FRUA's is platinum (same record word,
  rec[76], one for one); its name is DQK.EXE's money table
  (`g_rules->coin`). A design holding RULES.DAT plays by THAT, in place
  of DQK.EXE's rules: `tools/rules.py` compiles it from text and writes
  FRUA's or Krynn's rules as text to start from (`rules.py frua RFORK|CKIT.EXE`,
  `rules.py dqk DQK.EXE`); `src/engine/rules_file.c` parses it in place
  (reference rules.py, `tests/test_rules_file.py`), `rules_load_file()`
  in rules.c makes the ruleset, `gbs_rules` (jt361) chooses it. A money row's name comes from `rules_money_name(i)`,
  never the -14492 slot directly, and text that says "platinum" goes
  through `rules_coin_text()` (FRUA's rules: the text itself).
- **The bitplane machines render natively in planes**, not through the Mac's
  chunky surface — writers stamp bitplanes at draw time and the present skips
  the conversion for the rows they own (ADR-0016). Shipping on **all three**:
  ST/STE, Amiga ECS and Amiga AGA. Falcon (VIDEL) and Amiga RTG stay chunky by
  design — they are chunky-native, so there is nothing to convert. **The TT030
  is NOT chunky** (TT-Low is 320x480 in 8 word-interleaved bitplanes). It no
  longer converts every row of every frame: #99 gave it the dirty-row present and
  found that `qd_set_palette`'s unconditional `qd_touch_all()` was forcing a full
  frame ~1x per present, which also blocked the #152 clean-present skip. A new
  `dsp_backend_t.hw_palette` flag (set ONLY by the TT, whose planes hold the index
  and whose palette is hardware) took the same drive from 95,092 converted rows to
  5,792 — 619 of 651 presents now skipped entirely — with six frames
  pixel-identical. **The draw-time WRITER half is done on the TT too**
  (`t_dt` in `platform/display_tt.c`): every build defines `FRUA_PLANAR`
  unless `PLANAR=0` is passed, the 020 one included. An earlier revision of
  this file said the opposite; it was stale. The 2026-11-16 TT walk profile
  (`tools/profile/walk_profile.sh`) and the fixes that came out of it are in
  the "Profiling" section below.
  Note that "native planar" removes the conversion only for rows a writer
  actually stamped. An earlier measurement (2026-07-26) put that at "~47% of
  presented ST rows still convert", attributed to reband epoch-resets — **read
  that as a BOOT figure, not a steady-state one.** Re-measured the same day
  with the phases separated: the boot converts ~186 rows per present and
  re-bands 11 times, while the post-menu screens converted **zero** rows and
  re-banded **zero** times. The profiler's window is 16 presents and the boot
  is 16 presents, which is how the boot came to stand in for the whole run. The
  play loop itself is still unmeasured — see the #90 section of
  `docs/planar-plan.md`.

## Source material

The Mac release ships as a StuffIt of three DiskCopy floppy images. Unpacking
it (StuffIt → HFS → DiskDoubler → DDAR) is documented in `docs/mac-release.md`,
including how to produce `data/work/UnlimitedAdventures.rfork` — the
application resource fork holding the 23 `CODE` segments that are the
decompilation target. Built with THINK C (A5-relative globals; `CREL`/`DREL`
relocations). `data/` is git-ignored; nothing there is committed.

`python3 tools/dis68k.py data/work/UnlimitedAdventures.rfork` regenerates the
annotated disassembly under `data/work/disasm/`. The runtime model and the
lifting workflow are in `docs/decompilation.md`.

## Reference tooling (MCP)

Two local MCP servers back this work — check whether they're connected (their
`mcp__…` tools appear in the session); if a needed one is missing, register it
and reconnect the session (MCP servers load at session start).

- **`frua-reference`** — the FRUA/Mac-Toolbox corpus: `jt_lookup`, `fc_groups`,
  `toolbox_search`/`toolbox_get`/`toolbox_list`, plus disasm/symbol/trace tools.
  Use before lifting Resource-Manager / purgeable-handle / FC-cache code.
- **`atari-compendium`** — Scott Sanders' *Atari Compendium* (842 pages: XBIOS,
  GEMDOS, BIOS, VDI, AES, Line-A, hardware registers) as a searchable index.
  Tools: `search`, `get_page`, `table_of_contents`. Reach for it on ANY
  Atari-hardware/OS detail — `Blitmode`/BLiTTER, `Setscreen`/`Vsync`, VDI
  blits, colour-register/copper timing behind the ST/StE/Falcon display work.
  Server: `tools/atari-compendium-mcp/` (see its README). Register with:
  `claude mcp add atari-compendium -s user -- \
   tools/atari-compendium-mcp/.venv/bin/python \
   tools/atari-compendium-mcp/server.py` (use absolute paths). The PDF + its
  text cache are NOT committed (copyright, like `data/`); only the server code.

## Vendored subtree: `third_party/c2p-68k`

The chunky→planar converter (`c2p32.h`, `c2p4st.h`, `c2p_amiga.*`) lives in a
**git subtree**, not in `platform/`. It is shared with another project, so this
repo is a CONSUMER — upstream is the source of truth.

```sh
# pull upstream changes in
git subtree pull --prefix=third_party/c2p-68k c2p-68k main --squash
# push local edits back out (do this, or the copies diverge silently)
git subtree push --prefix=third_party/c2p-68k c2p-68k main
```

Upstream is <https://github.com/slaapliedje/c2p-68k> (MIT). A fresh clone of
OpenUA has no `c2p-68k` remote — the subtree's code is committed in-tree so the
build works regardless, but before the first pull/push you need:

```sh
git remote add c2p-68k git@github.com:slaapliedje/c2p-68k.git
```

- **Do not re-add local copies** of those files under `platform/`. Edit them in
  `third_party/c2p-68k/` and push upstream.
- The subtree carries its OWN tests; `make test` runs them via an explicit
  `third_party/c2p-68k/tests` path. Adding tests there is free, but they only
  run because that path is named.
- `third_party` is in the BUILDSTAMP purge and in `clean`. It has to be: the
  subtree's `c2p_amiga.o` would otherwise survive a `CPU68K` switch and link
  68020 code into a 68000 binary — exactly the staleness the stamp exists to
  prevent.
- Licensing differs deliberately: OpenUA is GPL-2.0, the subtree is MIT (see
  `third_party/c2p-68k/PROVENANCE.md`).

## Layer rule

`src/engine/` (engine) → `compat/` (Mac Toolbox shim) → `platform/` (HAL) →
TOS. Only `platform/` may know which machine it runs on. Engine code must not
call XBIOS/TOS directly — go through the shim or the HAL.

## Build / test

```sh
make              # build frua.prg (soft-float — runs on Falcon030 and TT030)
make FPU=1        # FPU-required TT030 variant
make CPU68K=68000 # bare-68000 ST/STE build — NATIVE PLANAR (see below)
make run          # boot in Hatari (Falcon mode)
make test         # host-side pytest suite over tools/ (tests/, synthetic data)
make test-slow    # the Hatari boots (tests/hatari_boot.py: own PID, headless)
```

`CPU68K=68000` implies **`-DFRUA_PLANAR`** (ADR-0016): the low-end bitplane
build stamps planes at draw time and page-flips instead of running a
chunky→planar conversion each present. This is what the ST/STE and Amiga ECS
zips ship, so the build you boot in an emulator is the build that ships —
verified byte-identical to the `release-ste` / `release-amiga-ecs` output.
`make CPU68K=68000 PLANAR=0` restores the chunky path for A/B comparison.

**`-DFRUA_PLANAR` is on in EVERY build unless `PLANAR=0`** (Makefile, `ifneq
($(PLANAR),0)`), the 020 one included — the TT's draw-time writers need it.
What stays chunky is the Falcon's VIDEL backend and Amiga RTG, by design.

## Branches

Work lands on **`main`**. `unix-port` was the working branch until
2026-11-16, when it was fast-forwarded into `main`; it has not moved since.

## Profiling and the row police

Measure before optimising, and prove a display change exact before measuring
it. The instruments, newest first:

- **`tools/profile/walk_profile.sh tt|falcon|ste <outdir>`** — a Hatari cycle
  profile of a scripted HEIRS walk, cut on engine ticks. Build with
  `EXTRA_CFLAGS="-DFRUA_AUTOPLAY -DFRUA_AUTOWALK -DFRUA_AUTOWALK_TREASURE
  -DFRUA_WALKPROF"`; aggregate with `tools/profile/walk_aggregate.py`. Three
  runs agree to about 1%. Prefer it to `tools/profile/st_profile.sh`, whose
  xdotool drive is paced by host time (about 15% run-to-run) and whose
  aggregator assumes the STE's load address.
- **The police** — each proves a dirty-row or partial present left nothing
  stale. Run the one for the backend you touched, AND the others if the change
  is in shared code (`compat/`, `src/engine/`):
  - `-DFRUA_TTCHK` (TT): reports any row nobody announced that no longer
    matches what is on screen, with the rows that were announced.
  - `-DFRUA_VIDELVERIFY` (Falcon): compares every written page with a
    from-scratch blit.
  - `-DFRUA_DIRTYCHECK -DFRUA_STPROF` (ST/STE; ECS has its own): the count is
    only PRINTED under `FRUA_STPROF`.
- **A time-boxed window is partly idle.** Freed cycles show up as more idle
  polling, not a shorter total; ask what fraction of the window was doing the
  thing you care about.
- **Never `pkill hatari` / `pkill amiberry`.** Other sessions on the machine
  run their own emulators; kill only PIDs you started. The older scripts and
  the skill drivers kill by name — do not run them unmodified. The native
  amiberry also ignores `DISPLAY` unless `SDL_VIDEODRIVER=x11` is set and
  `WAYLAND_DISPLAY` is unset; without both it opens on the real desktop.
- **A helper that greps build output for errors must also check make's exit
  status.** One that grepped for `" error "` (GCC prints `error:`) let two
  "verification" runs go by on a stale binary.

What the 2026-11-16 pass found, so it is not rediscovered:

- **Colour cycling drives most presents in the dungeon** (a few CLUT entries
  every 11 ticks). On the Falcon each step re-blitted the whole truecolour
  frame; `platform/display_videl.c` now keeps per-page debt and blits only
  the 80-pixel segments that use a changed colour (`video.cfg` `partial=off`
  restores the full blit). On the TT a palette write is hardware and free.
  On AGA the write was free but a full 200-row present still followed it;
  `aga_present` now keeps per-page row debt and copies only what a page
  owes (`-DFRUA_AGAVERIFY` is its police; `video.cfg` `agarowdebt=off`
  restores the old present). ECS ignores small writes but still presents;
  that present now costs about 21 ms instead of 200, because the ink-hold
  and ink-adoption scans walk only announced rows that CHANGED (the pointer
  announces 16 rows every present).
- **The 88-pixel walk viewport is two 32-pixel transposes and a 24-pixel
  tail on every row**, and the tail was a per-pixel, per-plane bit loop. It
  is a table lookup now (`third_party/c2p-68k`): viewport present 24 -> 18
  ticks on an A500 build, 5 -> 2 on an A1200 build. The table is slower than
  the transpose for whole frames, even on a 68000 — do not swap them.
- **The 3D view was the walk on every machine, and three per-pixel loops
  were most of it** (2026-11-17, `render_3d_faithful` and the tile blit):
  the static backdrop was rescaled and stored through a bounds-checked
  `map_px` every step (now scaled once and laid down by rows;
  `-DFRUA_NOBDCACHE` opts out); a coverage bitmap only `FRUA_VPPLANAR`
  reads was filled per pixel in shipping ST builds; and `planar_tile_blit`
  folded its clip into the mask one pixel at a time. Scripted walk: 68000
  ST 452 -> 255 s, Falcon 50.8 -> 39.5 s, TT 31.0 -> 25.1 s; step render
  on the A500 build 24-29 -> 13 ticks, on the A1200 build 6 -> 3. To find
  the next one, list the hot instructions inside a function from the Hatari
  per-address dump rather than trusting the per-function table — inlined
  loops hide in the caller's exclusive time.
- **`FRUA_DIRTYCHECK` on ECS reports 63 unannounced rows (24..95) once in
  the HEIRS walk, right after a reband cache hit.** It predates the
  2026-11-17 changes (the unmodified build reports the same 63) and is not
  yet explained.
- **ECS band colours are written by the copper around their pixels**
  (`platform/include/copsched.h`, #167): a register is rewritten after its
  last use on the line above a band boundary and before its first use on
  the boundary line, about 40 lores pixels after the beam (`CS_DELAY`).
  DIWSTOP 0xC1 is CCK 224, not 193; the old block at CCK 200 drew streaks
  on rows mod 8 == 7 and 0. **amiberry does not draw mid-line colour
  writes where they land, so it cannot judge this: the MiSTer's Minimig
  can** (ask the user before loading a core on the main board).
- **`l2d4e` announces the piece's rows, not the clip.** The compass's
  full-screen clip had every walk key marking all 200 rows.
- **The software cursor's 16 rows stay announced across a present** — the
  screen shows the pointer, the surface does not.
- **`port_draw_compass` redraws only when the facing or the pixels under it
  changed** (it keeps a copy of what it drew; `-DFRUA_NOCOMPASSCACHE` opts out).

## Modern hosts (ADR-0027)

Linux/macOS/Windows run the SAME 68k engine in an embedded CPU core:
`make MACHINE=vm` builds `openua.vm` (an Atari program; platform/vm/),
`make -C host` builds `host/uavm` (native, SDL2, Musashi from
`third_party/musashi`), and `host/uavm -C data/work/gamedata openua.vm`
runs it. Files are GEMDOS, done by host/gemdos.c on the host folder (case
ignored, 8.3 capitals); screen, input, clock and log are `trap #15`
(platform/vm/vmcall.h and host/uavm.h hold the same numbered list: append,
never renumber). Traps are caught by Musashi's trap callback before the
CPU takes them, so there is no ROM; every exception vector lands on a stub
that prints the registers. Traps already paid for: Musashi's SR write does
not swap A7 (`set_sr` in uavm.c does); mintlib refuses to start without a
`_CPU` cookie >= 20; `dsp_color_t` is 4 bytes on this ABI (the palette
call passes the size). Headless: `SDL_VIDEODRIVER=dummy`,
`UAVM_KEYS=6000:Return,...` (ms:SDL key name), `kill -USR1` writes the
frame to `$UAVM_SHOT` as PPM, `UAVM_FTRACE=1` names every file asked for.
Sound is the shared mixer rendered in the guest (platform/vm/sound_vm.c,
the X11 port's design) into SDL's audio queue (host/audio.c);
`SDL_AUDIODRIVER=dummy` plays it to nowhere in real time, `UAVM_SNDREC=f`
keeps what was queued, `UAVM_NOSOUND=1` runs silent. HEIRS plays through
(load, walk, events, a fight, save and load back); a fight is paced by
the game's clock, ~10 minutes for GEO007's thieves under FRUA_CBTPLAY.
Windows: `make -C host WIN64=1` (MinGW-w64, SDL2 MinGW dev folder in
`SDL2_MINGW`) makes a GUI uavm.exe; with no arguments uavm plays the folder
it is in with the openua.vm beside it, so uavm.exe + SDL2.dll + openua.vm
go in the game folder. Test it in the shared Windows VM (`winvm`; it has
no sound device). CI builds and starts uavm on Linux x86-64/ARM64 and
macOS ARM64; it has never PLAYED on a Mac. F12 is the screenshot key.

## DOS (ADR-0029)

`make -C host DOS=1` builds host/UAVM.EXE with Open Watcom
(~/dev/toolchains/watcom; `WATCOM`), 32-bit under DOS/32A: run
`DOS32A.EXE UAVM.EXE` (dos32a.exe from Watcom's binw) beside the game
data and openua.vm. host/video_dos.c replaces SDL: mode 13h is the
engine's frame, keys from the BIOS (set-1 scancodes are the ST's), the
mouse from INT 33h, the clock from the BIOS tick plus the PIT. Sound
is a Sound Blaster by BLASTER (host/audio_dos.c): an auto-init DMA loop
filled from the main loop, its position read from the 8237's count, the
card's IRQ masked (no handler); DSP 4 plays the guest's signed 8-bit
stereo at 25033 Hz, older DSPs a mono mix near 22 kHz. In DOSBox-X turn
its MIDI off ([midi] mpu401=none, mididevice=none), or its fluidsynth
opens the real audio device; SDL_AUDIODRIVER=disk records DOSBox's
output (S16 stereo 44100, only part of the run). Watcom has no -include or function-like -D: Musashi's settings come
from host/uavm_dos.h through -fi. Test in DOSBox-X on a private Xvfb
(cputype pentium: an -march=i686 build does not start): UAVM_KEYS,
UAVM_SHOTS=ms,... (SHOTn.PPM), UAVM_QUIT=ms and UAVM_ERRFILE (stderr to a
file) in the autoexec. xdotool clicks must be XTest (`xdotool click`,
not `--window`, which SDL ignores). UAVM_STATS prints the busy speed:
about 25 million 68k cycles a second at DOSBox max here, 9.7 million at
300,000 cycles. FRUA's title screens wait for a key: a scripted key sent
before the menu is spent on them. MIDI music (the DOS game's RODQ*.XMI,
sound.cfg `music=midi midi=mt32|gm` in the game folder, as on the
Atari): the guest's midi_seq.c sends a timed stream (0xF9 n = wait n ms,
a second ahead) through VM_MIDI_WRITE, and host/midi.c sends each byte
when due: an MPU-401 in UART mode on DOS (BLASTER's P, or UAVM_MPU),
winmm on Windows, UAVM_MIDI=path elsewhere; UAVM_MIDILOG=file logs
"ms byte" to check the timing against the score. DOSBox-X's MPU-401
(mpu401=uart or intelligent, mididevice=none) is enough for that.
AdLib music (sound.cfg `music=adlib`; ADDQ1-3.XMI and INSTR.AD in the
game folder, DOS and the modern hosts only): the guest hands the host the
bank once (VM_OPL_OPEN) and each song's XMIDI whole (VM_OPL_SONG); host/
opl.c plays it ahead of time through adlconvert's model of the AIL 2.x
Ad Lib driver (`third_party/adlconvert`, a subtree of the user's MIT
project: remote `adlconvert`, push edits back as with c2p-68k) into timed
OPL2 writes, sent to the FM chip at 388h on DOS (UAVM_OPL=hex; detected
by AdLib's timer test, counted in port reads because host_ms is cached)
and elsewhere into Nuked OPL3 mixed into the guest's sound as it is
queued (VM_OPL_OPEN answers 2; the guest then keeps its sound flowing,
vm_opl_feed). UAVM_OPLLOG=file logs "ms reg value": on ADDQ1 both the
Linux and the DOSBox-X run match `adlconvert dump` write for write (DOS
within 1 ms, 14 at worst, at 300,000 cycles).

## The Mac 68k (ADR-0028)

`make MACHINE=mac mac-app` builds the same engine and shim with Retro68
(`toolchain/m68k-apple-macos.mk`, `RETRO68` = ~/opt/Retro68-build/toolchain)
into OpenUA.APPL (+ `.rsrc/`, `.finf/` for BasiliskII's shared folder),
OpenUA.bin (MacBinary) and OpenUA.dsk. platform/mac/ is the backend: an
8-bit PixMap of the chunky surface CopyBits'd into a window doubled,
Event Manager keys as Atari scancodes, TickCount. Only platform/mac/*.c
include Apple's headers (`<Multiverse.h>`); compat/files_mac.c reaches
the File Manager through platform/mac/macfs.h, so the shim's FSOpen and
the real one never meet (Pascal traps have upper-case or no symbols, so
nothing clashes at link). Traps already paid for: Retro68's start code
does no Toolbox init and no MaxApplZone (sys_mac.c does, and lowers
ApplLimit for a 256 KB stack, the Amiga's; the app asks for 6 MB and
runs in 3.5 MB, about 290 KB spare through menu, walk, fight and save); BasiliskII's shared folder refuses partial
paths and is case-sensitive underneath, so mfs_mac.c walks folders by
directory ID and re-spells a name it cannot find (a ':HEIRS.DSN:...' open
failing showed up as "Group 19 in use for ''" from jt127's .glb fallback).
Sound is the shared mixer at 22254 Hz mono, played through a Sound
Manager channel as a ring of four bufferCmd buffers (platform/mac/
sound_mac.c); the sequencer runs once per tick of sound rendered.
Black and white (no Color QuickDraw, or a 1-bit main screen;
`mac_mono_screen`): each palette entry a level by monolevel.h (as ST
High, below), dithered 4x4 ordered into a 1-bit BitMap, 1x on a 512x342
screen and 2x where 640x400 fits. Test it in
BasiliskII with Monitors at Black & White and `screen win/512/342`; it
has never run on a 68000 (no Plus/SE/Classic ROM here; the CPU68K=68000
objects hold no 020 instruction). BasiliskII ignores SIGTERM: kill -9
its PID, or the next start shares the system disk with the old one.
BasiliskII needs `nosound false` in its prefs, and
`SDL_AUDIODRIVER=disk SDL_DISKAUDIOFILE=f` records its output (S16LE
stereo 44100) for a check without speakers. Test rig: BasiliskII with
`rom ~/Apple/Mac/maciici.rom`, a COPY of `~/Apple/Mac/System7_5_3.img`,
`extfs` = a folder holding the game data and OpenUA.APPL with its .rsrc/
.finf, on a private Xvfb (never the user's ~/.basilisk_ii_prefs). Set 256
colours in Monitors once (it starts in black and white). The Finder only
lists files that were there when its window opened; select by typing the
name and open with alt+o. About two minutes to the menu without JIT.

## The ST on a mono monitor

The ordinary 68000 build (the ST zip's binary) plays on an SM124 in ST
High: `display_sthigh.c` takes the 320x200 colour frame 2x to 640x400,
each palette entry a level of a 4x4 ordered dither chosen by
`platform/include/monolevel.h`, which the Mac's B&W path shares. It copies
the real Mac's B&W look (`data/mac-mono-ref/`) by palette entry: while
entries 16..31 hold the stone frame's colours, 23 (the panel fill) is
solid black, 0 (engraved disabled text, outlines) a grey stipple, text
colours solid white and the stone light with black cracks; everything
else is brightness averaged with the brightest channel, contrast 1.5. A
set bit is BLACK. To tune it, render the VM's frames (`UAVM_RAWSHOT=1`
writes the index frame + palette) offline rather than booting Hatari per
try. Gate: `tests/test_st_mono.py` (slow; menu + walk through autoload,
headless, own Hatari PID), run by `release-ste` on the shipped binary.
`FRUA_BWMODE` is the other mono build: the Mac's own B&W mode (480x300,
the Mac release's 1-bit art; its open bugs are in the memory notes).

## Module manager (ADR-0025)

The manager runs ON the ST and the Amiga, in C ("desktop" in that request
meant the machine's desktop, not a PC). The shared rules are
`installer/modcore.c` (archive layouts, what the engine reads, 8.3 names,
PKZIP 1.x implode, saved-web-page detection); `uainst` (installer/main.c)
uses them and stages every install in `<DESIGN>.NEW`. `uainst --plan ZIP`
prints the plan; `tests/test_installer.py` holds it to `tools/modman`, the
Python reference (which also has a tkinter window, superseded as the
product). `installer/modnet.c` is the HTTP/1.0 client and the parser for the
archive's list (`frua.rosedragon.org/modulelist/export.php`, one `|`-separated
line per module inside a `<pre>`; use the path column, the file column is cut
short). It runs over retroplat's `plat_transport` ("tcp:host:port");
`tests/test_modnet.py` drives it against a local web server. The window is
`installer/modapp.c` (shared screen and actions, tested headless by
`tests/test_modapp.py`) inside `modapp_gem.c` (`make modman`, needs the
system mint toolchain's gemlib) or `modapp_amiga.c` (`make modman-amiga`).
On the Amiga, opendir() wants "" for the current directory, not "." (CWD). The Amiga
(bsdsocket.library) and Atari (MiNTnet/STinG) `tcp:` transports go into
retroplat UPSTREAM — coordinate with the RetroWP session before editing
`transport_*.c` there, and work in your own worktree (~/dev/retroplat holds
its uncommitted work). MiNTnet, STinG (plain TOS, always compiled in) and
Amiga are all on retroplat master and in third_party/retroplat (subtree
pull from the `retroplat` remote). Build modman against a branch with
`make modman RETROPLAT=<path>`.
The STinG `tcp:` is verified on the rig in `data/work/sting-rig/` (ARAnyM +
EmuTOS + STinG 1.26, no root; README there): `AUTORUN='C:\PROG.PRG' sh
rig.sh up`, serve from its `www/`, the Atari reaches 192.168.251.1:8080.
Input does not reach ARAnyM there, so test with a headless autorun program
logging to C: (the modnet/modinst check got list + two installs, ~89 KB/s).
STNGTEST must stay in AUTO: it is what switches the STinG port on.
The Atari `tcp:` (MiNTnet) is verified in ARAnyM: copy
`~/dev/highwire/tools/aranym/{drive_c,system,config}` (it has the
`nfeth.xif` AFROS lacks; never edit HighWire's own copy), point HostFS
D:/E: at your files, serve on 192.168.251.1 (tap0), and add `run
D:\MODMAN.PRG` to `xaaes.cnf`. That link is bursty (about 10 KB/s, with
silences over 30 s while TCP retransmits; a bare read() loop sees the same),
which is why `MN_READ_MS` is 60 s. Under fVDI, a font request that names a family gets an
outline face; the GEM shell asks for neither so it keeps the system
font. The Amiga toolchain is GCC 16 at `~/dev/toolchains/amigaos-gcc16`
(`AMIGA_TOOLROOT`; never `TOOLROOT`, which also reaches the Atari sub-makes);
the old `~/opt/amiga` GCC 6.5 lacks `__udivdi3`. Half of an early test download set was saved web error pages
renamed `.zip`. Still ask the user before fetching modules from the internet.

## Gold Box script areas (ADR-0023)

FRUA never played the Krynn games or any other Gold Box title. The port is
growing that: Dark Queen of Krynn's opening plays from the game's own files.

- **Converter:** `tools/gbgeo.py GEO.GLB --design OUT --ecl ECL.GLB --start N`
  writes an ordinary design folder plus `GBDnnn.DAT` (per area slot: the map's
  cell-descriptor plane), `ECLnnn.DAT` (per SCRIPT, numbered as the game
  numbers it) and `GBMAP.DAT` (map numbers to area slots). With the Dark
  Queen's DQK.EXE (`--exe`) none of those are written: the engine makes each
  from the game's GEO.GLB and ECL.GLB when the design lacks the file
  (`src/engine/gbmaps.c`, held byte for byte to gbgeo.py by
  `tests/test_gbmaps.py`; area slot 5 + i is the library's map i), and the
  design's start area runs script 4, as DQK.EXE 0x32e3a starts a new game
  (script 1 is SSI's debug jumper, never run by the game). **A copy of the
  game's own folder (DQK.EXE, DISK1..3, SAVE), renamed `<NAME>.DSN`, is a
  design as it is**: with no GAME001.DAT jt127 asks `gbs_game_header` for
  the header gbgeo.py would write ("The Dark Queen of Krynn", area 5), and
  the pictures come from DISK1..3 (`gbs_game_art`, below). Checked in
  Hatari: nothing is written into it but PICB.ctl/PICC.ctl at its top level
  and the hall's .CCH in SAVE. **A copy of Death Knights' or Champions' own folder is a design
  too** (no GEO.GLB): maps from GEO1..9.DAX (area slot 5 + i the
  archives' i-th map; `src/engine/gbdax.c`, reference ecl.py
  `dax_blocks`; a block is a header word, 0x0400 in Champions, another
  value in Death Knights, then the 1024 plane bytes, `gbg_from_block`),
  scripts from ECL1..9.DAX by number (Death Knights' dialect when DKK.CFG
  is there), the header from `gbs_game_header`, and the start area runs
  script 16 in Death Knights, 36 in Champions (the inn at Solace; it sets
  cell 0x4bf2 that 16 needs). Their pictures and sprites are built into
  the design folder on first open (`gbs_dax_art`: PICG/BIGPIC/SPRIT.ctl
  from PIC/BIGPIC/SPRIT1..9.DAX, `src/engine/gbdaxart.c`, reference
  `tools/gbdaxart.py`); a big picture n is FRUA's n + 128. The Amiga
  releases' redrawn 32-colour art (.DAA) goes in the same libraries,
  matched by picture number, a DOS picture kept where the Amiga has none:
  the engine builds them from PIC/BIGPIC/SPRIT<n>.DAA in the design folder
  or its AMIGA folder (`gbs_daa_index`, src/engine/gbdaa.c, reference
  tools/gbdaa.py and `tools/gbdaaart.py DOS_DIR AMIGA_DIR DESIGN`, held
  byte for byte by tests/test_gbdaa_c.py; checked identical in the engine
  on Death Knights). Such a library ends in "Amga" past its declared size;
  one without it is rebuilt once the .DAA files are there
  (`gbs_game_art_broken`). Their FIGHTS take the Amiga's too when the
  design has DUNGCOM.DAA and WILDCOM.DAA (and Champions' RANDCOM.DAA;
  `gbs_daa_fight_art`): the floors as set 125 (DUNG1125/WILD1125.CTL,
  laid as set 124 is; Death Knights' wilderness its first 38 tiles) and
  the icons in CPIC.CTL by the DOS archive's ids, per area file in
  Champions (`gbdaa_combat`, `gbdaa_icon`; reference gbdaaart.py). A
  game's combat archives share one palette: its EGA half goes to CLUT
  144..159, its own sixteen to 160..175, which only set 125 sets, so the
  icons are the Amiga's only with its floors. Checked identical in the
  engine on Death Knights' first fight (WILD1125.CTL and CPIC.CTL). Their
  libraries start at PICG because PICA..PICF must stay FRUA's: the
  engine's own screens name those by picture number (the treasure after
  a fight asks PICB). Champions numbers its pictures again in each PIC
  file, so there PICn.DAX is library PIC<G+n-1>, chosen by the running
  script's ECL file. A PIC
  frame after the first is XORed with the first; a sprite masks colour 0
  and draws 13 as black (COAB's ovr030.cs load_pic_final). LOAD_FILES 127
  keeps the loaded map. Their monsters are their own (`gbs_dax_monster`,
  `src/engine/gbdaxmon.c`, reference `tools/gbdaxmon.py`, whose
  docstring has the map): a monster is a character, block n of
  MON<file>CHA.DAX (the running script's file in Champions, MON1 in
  Death Knights), carried Champions -> Death Knights -> Dark Queen by
  the games' OWN import code (Death Knights' GAME.OVR 0x12cb4, DQK.EXE
  0x33ec5) and then to FRUA's by gbm_convert; effects (SPC), items (ITM)
  and a caster's memorized spells (WIZ, or Champions' 0x1e) go with it.
  A number rides ONE UP into FRUA's fight (Death Knights has a monster 0,
  FRUA's 0 is "no group"). Items are the Dark Queen's 17-byte entries
  (DQK 0x3497b's reordering and its word, spell and effect tables):
  Death Knights' table is ITEM0.DAX (entry k item k + 1, as its
  treasure shows), then every distinct item record of ITEM1..9.DAX and
  MON1..9ITM.DAX, which is all of Champions' (`gbs_dax_items`). Their
  item words come from START.EXE (EXEPACK). Champions' TREASURE is the
  long frame: silver, copper, bronze, platinum, steel, gems, jewelry,
  then a block of ITEM<file>.DAX (`gbs_treasure_gen1`); steel is FRUA's
  coin, the other four coins and random items (128 + n) are not done.
  The monster-kind bytes (FRUA 0xbf/0xc0, undead and the like) are
  copied as the Dark Queen's import copies them, but the games encode
  them differently and only bits 0x08 and 0x02 agree; four Champions
  quest items (Vial, Spike, Chime, Flask of Oil) are named by their
  stored text there, which a FRUA item cannot hold, so they show their
  words (Diamond, Emerald, Sapphire, Ruby). Their RULES are read from
  START.EXE's data segment (EXEPACK, Turbo Pascal) and GAME.OVR
  (`rules_load_dax`, `gbr_load_dax` in rules_gb.c, reference
  `tools/gbrules.py` read_dax, whose docstring has the map) into the
  Dark Queen's tables, so they play as a Krynn ruleset: 8 slots with the
  Knight in slot 7, moved to 1 as the Dark Queen's import moves it;
  levels to 18 (Champions 12); Champions has no paladin and no cap table
  (a class stops where its XP does). Their item TYPES are the game's
  ITEMS (a word, then FRUA's 128 x 16 table). Their CHARACTERS join the
  hall beside the .QCH: Death Knights' .GAM (.WIZ caster block, .JNK
  items, .EFF effects) and Champions' .SAV (.STF, .SFX), a saved game's
  party (CHRDAT<save letter><place>) among them as the Gold Box halls
  list it; each becomes a .QCH (`gbx_qch`, reference gbdaxmon.py
  `character`, `dax_char_read` in boot.c) and is read as one. The caster
  block's layout is the Champions import's (GAME.OVR 0x12e81); a .CCH
  named after the hero shadows the file, which is never deleted or
  written. Their scripts place the party through cells 0xC04B (east-west),
  0xC04C (north-south) and 0xC04D (facing 0..3), with 0xC04E the wall slot
  ahead and 0xC04F the cell byte (COAB ovr008, the same engine; both games'
  scripts write the first three, about 100 times each in Champions):
  `gbs_seed` fills all five, `gbs_apply` carries the first three back as
  it does the Dark Queen's 0x34/0x35/0x11 (`GBS_CELL_X` etc.). The
  OVERLAND plays (`gbs_overland_turn`, from jt948's loop in place of the
  walk, while 0x4be6 is 0 and 0x4cf7 set; Champions GAME.OVR
  0x19b9a..0x1a46b): the square is 0x4bc3/0x4bc4 on a 38 x 15 grid that
  is FRUA's own overland (l2cf4/jt928 draw the mark, jt171 the pad, the
  step is l3a28 to the byte, 12 hours), the map big picture 121
  (Champions) / 112 (Death Knights); vmRun1 sees the direction in 0x4bea
  and cancels the step with 0x7ec9 = 255; a NEWECL onto it runs vmRun1
  and searchLocation first (COAB sub_29677). Champions' 120/121 are
  FRUA's 248/249, which l579e would look for in BIGPIX
  (`gbs_bigpic_is_games`). The mark is the game's own 8 x 8 square
  (`gbs_ov_mark`, from l2cf4, CLUT 32..47): Champions' rings white, black,
  yellow; Death Knights' white, black (dark grey corners), magenta (dark
  magenta corners), a yellow 2 x 2. The header's byte 38 is the COLUMN
  (l2cf4, jt171), 37 the row; it keeps what it covers and
  `gbs_ov_unmark` puts that back (jt928's backing store never held the
  map). Port and DOS match pixel for pixel on Death Knights' save G
  (23,1) and a step west, and Champions' save C at the outpost (DOSBox
  Ctrl+F5 raw captures; Champions' first step anywhere is the caravan).
  Fights use the game's own floor
  (FRUA set 124, DUNG1124/WILD1124.CTL built into the design by
  gbda_combat from DUNGCOM/WILDCOM.DAX over FRUA's WildCom set 1, the
  dungeon too, since FRUA's DungCom set has only 26 tiles; reference
  gbdaxart.py combat_set / dungeon_set; the game's EGA colours at CLUT
  144..159, which no FRUA floor tile uses. A set the engine finds is
  used as it is, so the number moves when a set's contents change: 120
  held the colours at 32..47, where FRUA's own tiles are drawn; 121 had
  Champions' wilderness as FRUA's tiles, 122 by role, 123 the dungeon
  over DungCom): WILDCOM whenever
  0x4be6 is clear (the overland, Gargath), DUNGCOM in a dungeon. A
  CHAMPIONS outdoor fight is its own (GAME.OVR 0xf162, COAB
  SetupWildernessFloor): WILDCOM 0..33 as they are and RANDCOM at
  34..39 (`gbda_cok_wild` then `gbda_cok_rand`, gbdaxart.py
  cok_wild_set), its terrain table (START.EXE DS:0x1ee4, COAB's
  BackGroundTiles, `gbx_cok_terrain`) in FRUA's -27848 slot, which has
  the same layout (cost, height, sight height, tile), FRUA's put back
  for any other fight (`gbs1_terrain`), and its builder
  (`gbs1_cok_field`): its city is always 15, flags 0x04, so no river,
  trees at 8 in 100 (a top 1d6 + 0x1f, a foot 1d4 + 0x25, where COAB's
  are d5) and the 30..69 scatter band. DEATH KNIGHTS' outdoor field IS
  FRUA's (l3ef6's passes = GAME.OVR 0xc7c0..0xce3a, constant for
  constant; its city table DS:0x3ae = FRUA's -7914, its tree mask 2 =
  -8584, its terrain table's entries 32..69 = FRUA's), over its own
  tiles in FRUA's order, on two inputs of its own (`g_gbs1_dkk_field`):
  city 15 (0xce26, flags 0x04) where FRUA reads -28006[418], and the
  river from script cell 0x4bf3 (area byte 0xf3; the overland script
  sets it on a river square) where FRUA reads -28006[51]. Every fight
  on their floor plays on the game's own terrain table (Death Knights'
  START.EXE DS:0x4420, `gbx_dkk_terrain`). Their DUNGEON builder is
  FRUA's l3540 plus a pass FRUA dropped (`gbs1_furnish`; Death Knights'
  GAME.OVR 0xbe01 = Champions' 0xe26b, COAB sub_370D3): a map square
  whose plane-2 byte has bit 0x40 (only Champions' GEO2 map 64, Death
  Knights' GEO2 map 50), in a room, gets tables (entry 26) and chairs
  beside them. Their chair is entry 27, which FRUA's fight reads as a
  big monster's cell (27..29; 30..31 bodies and events) and draws an
  overlay on, so it goes in as 70 (`GBS1_CHAIR`) and FRUA's 27..31
  stay. Champions' table and chair are RANDCOM's first two (loaded at
  34..39 for every fight); Death Knights' name tiles 38/39, which it
  never loads in a dungeon, so FRUA's table and chair are put on its
  floor there (`gbda_dkk_furniture`, this port's choice).
  `-DFRUA_GBFURNISHALL` furnishes every room square for testing.
  Allies come in the monster record (side byte 0, NPC
  morale; Death Knights' Solamnic Knight, monster 64) and keep it. A
  knight LEADS an ally as a fight begins (FRUA's jt542/l5392, whose
  FRUA leader is a paladin by level; `g_rules->leadership` makes it a
  knight by his order, Crown 20 / Sword 40 / Rose 80 + (CHA-13)*5, as
  DQK.EXE 0x29b32 and Death Knights' GAME.OVR 0x237de do; Champions
  has none); a led ally is the player's to command, and Death Knights
  shows "Using leadership ability" / "X leads Y." (`gbs_leadership`).
  Their fights draw their own monster icons: CPIC<n>.DAX built into
  the design as CPIC.ctl (gbda_icon, reference gbdaxart.py
  icon_library; block n ready, n + 128 attacking, FRUA's own pair of
  ids); Champions' CPIC2/3 (by game area, the running script's ECL
  file) as CPID.ctl/CPIE.ctl, which jt56 names (`gbs_icon_letter`).
  jt56 shows the picture LOAD_MONSTER's third operand named
  (`gbs_icon_of`; not always the monster number), an NPC the game's
  monster number. FRUA never installs CPIC's palette: a fight is drawn
  in its FLOOR set's (CLUT 32..255, FRUA's icons in 144..255), so the
  icons use the games' floor EGA at 144..159.
  A save on the overland keeps the last DUNGEON square in its trailer
  and the overland one in 0x4bc3/0x4bc4, in DOS too (its saves C and G);
  the port's of C writes the same square. Outside a dungeon with no 3D
  map loaded yet (0x4be6 and 0x4bc5 both 0) the game reads an empty map:
  the wall slot, the descriptor 0xC04F and its low bits in 0x7f79 are 0
  (`gbs_seed`), where the engine's level is some other map. DOS's own
  C was saved from the HALL (a load then "Save current game" keeps the
  loaded cells: its 0x7ed2/0x7ed3 are Gargath's preCampCheck, 255/100);
  loaded, camped and saved in DOSBox it holds 17's 96/15, and the port's
  save made the same way matches that DOS save in every cell and in the
  trailer. A PRINT carries on at the pen with nothing between
  (COAB press_any_key; all three games' scripts carry their own spaces,
  "S" "HE" is SHE): the port used to put a space between PRINTs. Their
  SAVES load: SAVGAMx.DAT (Champions) / .PTY (Death Knights) in SAVE,
  listed by jt582 (`gbs_dax_save_load`, reader `gbs1_read` in gbsave.c,
  reference gbsave.py `Gen1Save`, whose docstring has the layout: COAB's
  SaveGame without its script block; cells a word each in Champions, a
  byte in Death Knights). The members are the CHRDAT files it names; the
  three cell blocks go back and, as COAB loads, the script in 0x4bf2 runs
  its initial entry again (`g_gbs_resume_init`; the play loop's
  `gbs_arrive`). A save at script 0 (the shipped ones) is a new game.
  DOSBox saves in data/work/cok-saves and dkk-saves. Saving also writes
  them (`gbs_dax_save`: gbs1_write over the slot's old save or SAVGAMA,
  reference gbsave.py `write_gen1`; each member back into his own game
  files by `gbx_character_back`, reference gbdaxmon.py `character_back`,
  found by name: the slot's CHRDAT, the save he was loaded from, his
  hall file, any saved party). A hero made in OpenUA has no game file,
  and then nothing is written. The wall sets are COAB's setBlocks, kept
  from LOAD_PIECES (`gbs1_load_pieces`, block counts from WALLDEF<n>.DAX)
  in GBSAV's "WSET" trailer; a script load sets 0x4be6 (COAB
  vm_init_ecl) and LOAD_FILES in a dungeon sets 0x4bc5. Checked: DOS
  Champions loads the port's saves (the party, the outpost, a member
  removed in the hall), and DOS Death Knights the port's save of its
  save C (the eulogy at 7,13, as the original save shows it). In a
  DUNGEON too (Champions' Throtl, script and map 32, saves G/H in
  data/work/cok-saves): DOS writes 0x4bc5 = 32 and the sets (1,1),-1,-1
  for LOAD_PIECES 1,2,255 (0x4be7/0x4be8 set: set 1 only), the port
  loads G on its square and a port save one step on matches DOS's H but
  for 0x4c3c (a counter no script reads: 1 at the outpost, +1 entering
  Throtl, +1 a step) and scratch cells; DOS loads it. 0x4bf0/0x4bf1 are
  the square before the last step (COAB lastXPos/lastYPos,
  `GBS1_CELL_LAST`, `gbs1_note_square`). A Champions 3D
  area DRAWS ITS OWN VIEW (`gbs1_view_draw` -> src/engine/gbview.c,
  reference tools/gbdaxwall.py, source COAB ovr031 Draw3dWorld): the
  game's 8 x 8 tiles (8X8D<area>.DAX) laid into the 88 x 88 window per
  WALLDEF<area>.DAX, from the engine's map (edge low nibble = the game's
  slot) and g_gbs1_sets, sky 0x4bfd/0x4bfe, colours at CLUT 32..47; a
  wall type mixes tiles of several symbol sets, a tile's set being its
  id's range. Throtl's gate (7,15) is the archway DOS draws. Death
  Knights draws its own view too, numbered otherwise (GAME.OVR, in
  gbdaxwall.py's docstring): its slot 0 block (LOAD_PIECES' first
  operand) is one WALLDEF block of three sets, ids as stored, and 256
  tiles where tile = id, both from the file the BLOCK names (1->1, 2->4,
  3/4->2, 5/6->3, 7->5); the backdrop is SKYGRND.DAX 2 and, from hour
  14, 1, unmasked, and its outdoor sky cell is 0x4bfe (Champions':
  0x4bfd). Port and DOS match pixel for pixel in Kalaman (DOS EGA
  captures with DOSBox Ctrl+F5, view at 24,24). On
  the ST the palette cache re-cuts a group with more than 4 indices its
  pinned cut never saw (`ST_PC_NEWMAX`), or that view came out grey;
  and a view of at most 12 colours keeps them exact (`st_vp_force`,
  quantize.h `quant_force`), or the frame's shades took half the 16 slots
  and Kalaman's 11-12 EGA colours came out as 8. The
  games' pictures all install the same 16 EGA entries, so on the
  quantising machines (ST, ECS) a picture must not reuse the previous
  one's cut: jt1066 commits at least 32 entries (a smaller write is
  taken for colour cycling and never re-cuts; Death Knights' dragon was
  black on the STE), and the ECS's CLUT-keyed cache drops an entry whose
  cut leaves more than 1% of the frame 40 a gun off (`ERC_BADDIST`;
  counting unseen indices missed Sir Karl, whose browns Lady Maya's cut
  had merged). The view's art and the combat floor's buffers are sized
  to what they hold: a 4 MB ST has about 100 KB in one block, and the
  floor's old 384 KB request fell back to FRUA's floor without a word.
  Checked on a 4 MB STE, AGA and ECS (2026-12-09): both games' views,
  pictures, overland, leadership screen and fights.
  The load recomputes a member's to-hit (jt21; rec[384], CoK 0x18c), and
  so does DOS (it loads 40 and writes 42): a kender with a hoopak hits at
  +2 in both Krynn games (Champions GAME.OVR 0x36780, DQK.EXE 0x9d6d,
  after the elf's weapon bonus; `KRYNN_HOOPAK_TOHIT`), so Molly writes
  back 42 and all 17 member files match DOS's H. Champions' elf bonus
  covers weapon types 22..26, 18 and 19 where the Dark Queen's and
  FRUA's cover 21..27: not carried (the ruleset does not tell the two
  games apart there).
  PROGRAM in these games: 0 is the training hall and 9 the inn's camp, as
  in the Dark Queen (COAB CMD_Program); the hall's class mask is cell
  0x7ea8 (`GBS1_CELL_TRAIN`), not 0x0030. Their 3 is not the Dark Queen's
  drain (COAB: the party is killed) and is left unhandled. Without 0 and
  9 the outpost menu's INN and HALL fell straight back to the menu, which
  looked like a menu that took no input. COMBAT with no monsters is a
  shop when cell 0x7f6c is 1 (over the pile the script's TREASURE just
  staged, priced by 0x7f6d in sixteenths of list price) and a temple when
  0x7ee2 is (COAB CMD_Combat; `GBS1_CELL_SHOP/PRICE/TEMPLE`). After the
  shop, the temple or the inn, `gbs_play_rebuild` restores the play screen
  and the script's picture. That is Champions' shop; Death Knights opens
  one with opcode 0x3c and a type 1..8 (GAME.OVR 0x30ef), as the Dark
  Queen does: the stock lists are START.EXE's DS:0x08+t-1 (first),
  DS:0x10+t-1 (count) and DS:0x17+i (the items, already the port's
  numbers: GAME.OVR 0x1b063 loads ITEM0.DAX entry k at k + 1), read by
  `gbx_dkk_shops` (reference gbdaxmon.py `dkk_shops`), priced by 0x7f6d
  too, and staged in list order (DOS lists them last first, as FRUA's
  pile does). Checked against DOS on Kalaman's bazaar merchant (map 32
  at 6,6, by day): the same six items, order and prices. In their 3D WALK vmRun1 runs BEFORE the
  step and before the wall test, on the square being left and facing the
  way of the step, and 0x7ec9 = 255 cancels the step
  (`gbs1_before_step`, COAB's 3D loop: locked gates, "SHUT FOR THE
  NIGHT.", Kalaman's "CUT THROUGH?"); the Dark Queen's walk still runs
  it after. Kalaman's descriptors are remapped by time of day (0x4bfd
  from the hour 0x4bc9 in a GOSUB): the bazaar centre is its merchant by
  day and "WAIT HERE?" at night. The clock cells 0x4bc7..0x4bc9
  (minutes, tens, hours) are served from FRUA's h[6..8] (`gbs_var`);
  as plain memory they kept the hour of the last load. A NEWECL into a
  3D area runs the new script's vmRun1 then searchLocation after its
  initial entry (COAB sub_29677), as onto the overland. Both games
  write the script being left into 0x4bf2 at a NEWECL (Death Knights'
  GAME.OVR 0x157d, Champions' 0x161d) and the running script after a
  run with none pending (0x3598.. / 0x4510..): Kalaman (32) never
  writes it, so a save held the overland's 17. Death Knights' save
  routine puts the GAME AREA into 0x7f12 (0x144cc) and its loader reads
  the area back from it to find the map (0x1412c); the scripts' own
  0x7f12 values (2..6 from the overland) stop DOS with "unable to load
  geo from load3dMap". Its wall table is FOUR SLOTS 0..3, (block, slot)
  at DS:0xc078 (0x3aa7f), the file by block (1->1, 2->4, 3/4->2, 5/6->3,
  7->5); LOAD_PIECES with 0x4be7/0x4be8 set (every 3D area) loads slot 0
  and 3 (0x164c), so Kalaman saves (2, 0); (2, 1) stops DOS with
  "unable to load 2 from 8x8d1". Checked: DOS loads the port's save made
  on entering Kalaman from the overland (overland test save: script 17,
  0x4be6 0, 0x4cf7 1, 0x4bc3/0x4bc4 = 24,1; Kalaman is (25,1)), and the
  two saves differ only in 0x7ec0 (no script uses it; DOS's F
  alone has it set). 0x4cf6 counts the saves, 0..9 (GAME.OVR 0x117a5:
  the tenth asks the manual's word, which the port skips;
  `GBS1_CELL_SAVES`). A script load
  clears 0x7ed2/0x7ed3 and, unless it restores a saved game, the
  scratch cells 0x4c00..0x4c1f and 0x7f79..0x7f82 (Death Knights'
  GAME.OVR 0x6d69, Champions' 0x8d2e, COAB vm_init_ecl;
  `gbs_script_load(id, fresh)`). Encamp in their areas runs preCampCheck, and a rest
  the area's roll interrupts closes the camp and runs campInterrupted
  (`gbs_camp_before/after`, COAB TryEncamp); the roll replaces FRUA's
  l0e3e there (`gbs1_rest_roll`, Death Knights' GAME.OVR 0x284f5): a
  counter of five-minute ticks while 0x7ed2 (the period) is above 0,
  then d100 <= 0x7ed3. Checked: Kalaman by day, "'GO TO AN INN!'".
  The games' PRINTCLEAR never waits (DQK.EXE 0x41f93, COAB CMD_Print)
  and DELAY is only a timed pause (DQK 0x32746): the port, holding text
  until the next pause, waits at PRINTCLEAR only on text not drawn yet,
  never on what a DELAY or a menu drew, a sprite, or an empty box
  (Kalaman's arrival, the Dark Queen's narrated scenes: text, DELAY x4,
  the next line), and text of blanks only (PRINTCLEAR " ", how the
  scripts clear the box; Throtl's 7,14) just clears it. The Dark Queen's
  script 7 is its DEMO: the title menu's "Play Demo Quit" (DQK.EXE
  0x31ccd, string 0x688f4) sets DS:0xae59 for Demo, and a new game then
  runs 7 in place of 4 (0x32e2c); the port has no demo and never runs
  it (30 of the 36 narrated text-DELAY-PRINTCLEAR sites are there).
  Scripts and maps
  are numbered separately in these games — Dark Queen has 47 scripts over 20
  maps.
- **`tools/ecl.py`** disassembles the scripts (Champions, Death Knights, Dark
  Queen each have their own operand table; a wrong one shows as undecodable
  or doubly-claimed bytes). The opcode tables and semantics are the Greybox
  project's (`kblood/Greybox_CombinedGoldbox`, 0BSD) — go there before
  guessing at an opcode. OpenGoldBox (`jjanow/OpenGoldBox`, MIT) lists
  about 230 bugs in the original DOS programs (Pool of Radiance, Curse,
  Silver Blades, Pools of Darkness) with their START.EXE/GAME.OVR offsets
  in `docs/re/original-bugs.md`; much of that code is the same engine as
  Champions', Death Knights' and FRUA's, so check it before copying a
  routine faithfully, and confirm in our own binary.
- **`src/engine/ecl.c` is plain C99 with no engine, shim or platform headers**,
  so it builds on the host for `tests/test_ecl_c.py`. Keep it that way: what a
  script does TO THE GAME goes through the one host callback.
- **The engine's map holds 784 cells** (`GEO_MAX_CELLS`), not the Mac's 576.
  A FRUA area is still held to the Mac's file sizes; a larger map arrives as a
  "wide area" (`docs/geo-format.md`). The area EDITOR stays a 576-cell tool.
- **A cell's four edge bytes are N, E, S, W** (the engine reads byte
  `facing >> 1`), and `tools/geo.py`'s `row` is the east-west axis. A square
  test room cannot tell the orders apart — use an asymmetric map.
- **Wired so far:** text, menus (on the engine's button bar, JT[182]), yes/no,
  number input (JT[891]), script chains, map loads, party placement (the
  Dark Queen's position variables; Champions' and Death Knights' 0xC04B..D), pictures, fights, treasure, temples,
  shops, inns, training halls, text entry (`jt98`), approaching monsters,
  the fight's starting range, and WHO (`gbs_who`: the camp's roster cursor
  under a Select bar; jt182 only reports the arrows with its echo and wait
  arguments at 1). SETUP_MONSTER's fourth operand is the edges the monsters come from (DQK
  0x2d603; 15 surrounds the party): FRUA's placement loop l4af4 does the
  same from -22634, so it rides in ev[16] bits 5..7 / ev[18] bit 5 (0x20,
  a DQK arena, is not carried). PRINT_RETURN, DELAY (jt476 IS DQK's wait),
  LOAD_CHARACTER and CALL (1 refresh, 2 step forward, 3 sprite frame; the
  operand's raw word, not what it addresses) are read out of DQK.EXE too,
  and 0x2c, PARLAY in Champions, is SOUND in Dark Queen: its dispatcher is
  FRUA's jt52 case for case (FRUA kept the Gold Box sound code), and 0x41
  is AWARD_XP (n hundred, party or selected; FRUA's l2b2a arithmetic),
  and DAMAGE (FRUA's jt866 IS DQK's save routine, jt862 its roll vs AC,
  l0730 the hit; DQK's party/random cases swap half and full, reproduced),
  and 0x1f is JOURNAL n ("recorded as journal entry n" in DQK).
  Companions: ADD_NPC is FRUA's jt592 (DQK's loader is the same code,
  offsets 8 on) plus morale/2|0x80 into rec[147]; 0x37 is FIND_NPC (name
  -> party place, +0x80 down, 0xff absent; Greybox's LOAD_PIECES is
  Champions'); DUMP is FRUA's jt19(0,1). An NPC takes a cg_pool slot (the
  roster walks stop at any node outside it) and save_roster writes no
  .CCH for it. A companion survives save and load: SAVGAMx carries its
  record, jt579 puts it back in a pool slot with the NPC bit, and the
  area script does not add it again (checked over five loads in a row). ROB, SPELL, FIND_ITEM and FIND_SPECIAL are read out of
  DQK.EXE too; the front of DQK's character record lines up with FRUA's
  byte for byte (money rec[76..81], items rec[8] with the item record at
  node[40], affects rec[4] with the id in byte 0, memorized spells
  rec[198]), and the spell and affect numbers are FRUA's.
  **The character cells 0x401..0x800 are the selected character's
  record** in the Dark Queen (DQK 0x406cd reads, 0x41e1e writes:
  0x41f+n memorized spell n, 0x54c steel, 0x5ee status, 0x5fd HP, ...).
  `src/engine/gbcells.c` maps them (reference `tools/gbcells.py`, which
  also reads the tables out of DQK.EXE); the core asks the host first on
  every numeric read and write (`ecl_host.var`), so a host op that writes
  a result into a script variable uses `ecl_var_set`, never `ecl_poke`.
  String cells and the host's own peeks stay in script memory.
  No Dark Queen script uses DESTROY_ITEMS.
  **Low cells the GAME keeps** (read by scripts, written by none; FRUA's
  game record h[] is the same Gold Box block, as the clock showed):
  0x20 party size, companions counted (= h[32]; 58 party loops use it),
  0x19 searching (h[25] bits 0/1), 0x13 the map, 0x0d the selected
  member's place, 0x15 the monsters fallen in the last fight (= h[21]:
  DQK's sweep 0x4b4d0 IS FRUA's l4046): all served by `gbs_var`. 0x21
  is set when a step is held at the map's edge: FRUA's maps are toroidal
  (l5368), DQK's walk (0x43a6a) clamps, so in a Dark Queen area
  `gbs_holds_edge` keeps the party there and the step's scripts still
  run (script 66 leaves its area that way); Champions and Death Knights
  still wrap, their walks unread. Look in a script area
  runs searchLocation (`gbs_look`). LOAD_FILES' second operand is the
  combat backdrop set (1..6, 255 keeps it): `gbs_combat_backdrop` gives
  l3f24 set 100 + n, whose per-set override DUNG1<100+n>.CTL is cut once
  from the game's DUNGCOM.TLB (converted into the design as GBDCOM.CTL);
  FRUA's DUNGCOM.CTL is never replaced (its set 1 is also the combat
  figures). WildCom is not used: the port's Dark Queen areas are dungeons.
  To find such gaps again: list every cell a script reads that no script
  writes (skip block 1, the debug jumper; DIVIDE writes 0x29 implicitly).
  Census: walk every ECLnnn.DAT with tools/ecl.py's Block.walk(). PROGRAM is
  read out of DQK.EXE (0x328cf, a ten-entry jump table): 0 training, 1
  the copy-protection overlay (a no-op here), 3 an energy drain on the
  selected character (= FRUA's l5746, one level), 4..8 nothing, 9 rest.
  TREASURE item 255 is a random item in DQK.EXE, but no Dark Queen script
  uses it outside the debug jumper. Greybox's
  `docs/engine/research/decompile-dqk-ecl-dispatch.md` maps every opcode
  to its handler's file offset, and `dqk-overlay-map.md` explains the
  overlay stubs (an overlay's code base is not always the documented
  prefix: fit it by making the stubs' targets land on prologues).
- **String cells (0x81 operands) live in script memory, one character a
  word**, NUL-terminated, 16 characters at most (`ecl_str_get/put`); the core
  compares text as text. Cell 0x401 is the selected character's name and is
  seeded before every run. The Dark Queen has **no surprise** — no script
  sets it and the game never prints it — so fights get FRUA's "nobody
  surprised". SETUP_MONSTER's sprite comes from SPRIT (an event record with
  ev[7] bit 7 CLEAR; set selects the PIC libraries).
- **The Dark Queen's own saves load too** (`SAVGAM<c>.QSV` in the design's
  SAVE; `src/engine/gbsave.c`, reference `tools/gbsave.py`, whose docstring
  has the layout found by saving in DOSBox). jt582's picker lists them beside
  the engine's slots and `gbs_qsv_load` reads one unless the port has saved
  that slot (.CSV shadows .QSV); the party goes through qch.c (an NPC keeps
  its bit), the square/facing/map go into the record with h[134] = 1 so
  l0bbc RESUMES (without it Begin cleared script memory and replayed the
  arrival), and the 1024 script cells are poked back, one byte a cell. A
  save at map 0 (the one the game ships) starts like a new game. Checked:
  Caergoth save D walks into the dragon ambush on the same step as in DOS.
  The clock IS script cells 5..11 in the Dark Queen (rounds, minutes,
  tens, hours, days, months, years, carried lazily): the same seven fields
  and radices as FRUA's game clock h[5..11], so `gbs_var` serves those
  cells from h[] and the load copies them there. The vault, VAULT<c>.DAT,
  is FRUA's vault file with 17-byte items (866 bytes, a size FRUA's never
  has): jt74 reads either, and jt75 writes the game's format in a design
  holding DQK.EXE. Real saves for tests live in
  `data/work/dqk-saves` (README there; E/F/G are from an HP-edited save).
  Saving in such a design also writes SAVGAM<c>.QSV for the original game
  (`gbs_qsv_save` over `gbv_write`, reference gbsave.py `write_qsv`;
  DOSBox loads it); offset 1033 is the area's art set (LOAD_FILES' second
  operand, DS:0xca03): 0 there and the game cannot load the save.
- **Script memory is saved beside the slot** (`<design>\SAVE\GBSAV<slot>.DAT`,
  written after FRUA's own file, read back at the end of `l143e`). Two traps
  found doing it: the engine reloads the level AGAIN when the player leaves
  the hall after a load, which restarted the area's script on top of the
  restored state (`g_gbs_resume`); and `l0bbc` puts the party back at
  rec[67]/[68]/[17] every time play is re-entered, so a script's move was
  undone by the first Encamp until `gbs_apply` wrote those too. A new
  game clears script memory (`gbs_new_game`, from l0bbc's fresh-entry
  branch, before jt198 starts the area's script). To test it in one
  session: camp, SAVE, answer "Exit play?" yes, then Play, re-add the
  party (the hall empties it), Begin.
- **A level change raises -5221, and the Mac does NOT reload on it**
  (jt948 L4c8e..L4cd0 refreshes, clears it, walks on; l5676 already
  loaded the level). The port broke to the outer reload, whose l0bbc puts
  the party at rec[67]/[68] — so a FRUA passage to another level landed on
  a stale square (0,0), and the reload ate the next command ("Encamp does
  nothing after a script moves the party"). Now: l63c0 leaves the walk as
  soon as a step sets the flag, carrying the landing into its rec+46
  mirror; jt297 skips its view-cell restore; jt948 refreshes and walks on
  (a change to an OVERLAND level still takes the reload). Also l5676 must
  copy ev[8]/[9]/[13] out BEFORE jt198 — ev points into the ENCR table
  the load overwrites. Test with a two-area design whose landing differs
  from the start square (two identical rooms hid both bugs). The overland
  exit is checked with HEIRS GEO017 event 0 (build with
  `-DFRUA_ENTRY_LEVEL=17 -DFRUA_ENTRY_COL=1 -DFRUA_ENTRY_ROW=1
  -DFRUA_ENTRY_FACING=6`, keys Return Up y): the party lands on area 1
  and Encamp answers at once. HEIRS's overland map draws on entry now
  (2026-12-13: the old "black until the first move" no longer shows);
  what remained was the party's mark missing after camp, because
  jt935's first-entry L2cf4, the Mac's own mark on the overland, had
  been gated to the area editor as a "cursor". `g_ov_mark_on` keeps the
  port's entry draw from drawing it a second time (a ghost after the
  step).
- **Shops are opcode 0x3c** (PROTECTION in Greybox's table) with a shop type
  1..9; the stock lists live in DQK.EXE, which the engine reads them from
  (`src/engine/gbitems.c`, at fixed positions with sums; a design without
  DQK.EXE falls back to the GBSHOP.DAT `gbgeo.py` writes, found by shape).
  They are sold through `jt183`,
  FRUA's shop. **Inn = PROGRAM 9** (`l473e`), **training = PROGRAM 0**
  (`jt918`). Each keeps the script's own picture and greeting. The price
  level (area byte 0x28) is read as sixteenths of list price and the
  training class mask (0x30) is passed to FRUA's hall as-is — both are
  inferences from the scripts, not read out of the game's code.
- **A converted game uses its OWN item table.** FRUA loads item.dat once and
  a design cannot replace it, so `gbs_items` reads the game's own ITEM.DAT
  (17-byte entries, `gbi_item_table` makes FRUA's 18) or a converted
  GBITEM.DAT over it when a script area comes up and restores FRUA's when an
  ordinary one does. Monster items, treasure and shop stock are all numbers
  into it. The item words past FRUA's 126 come from DQK.EXE (GBWORDS.DAT
  without it); the item TYPE table is the design's ITEMS.DAT under its
  rules. `gbs_read_game` also looks in the game's DISK1..3 folders. **A
  folder past "<name>.DSN:" is cut away by the shims**, which then open the
  ROOT file of that name (FRUA's own ITEM.DAT) instead of failing: put the
  subfolder in the file name ("DISK1\ITEM.DAT"), never join it with jt431.
- **Fights run through `l159a`, FRUA's combat event handler,** on a 20-byte
  record built from the groups LOAD_MONSTER queued (`gbs_combat`). The
  monsters are the game's OWN: jt127 asks `gbs_monster` for MONSTnnn when the
  design has no MONSTnnn.DAT, and `src/engine/gbmon.c` reads member nnn of
  the game's MONCHA.GLB (design folder or DISK2) and rewrites it in FRUA's
  450-byte layout; a design without it falls back to `tools/gbmon.py`'s
  converted MONSTnnn.DAT, then the stock library. The field map is in
  gbmon.py's docstring and was derived from the 29 monsters both games share,
  not guessed — re-run `gbmon.py --compare MONST.GLB` after touching it. A
  monster's items are numbers into the item table counting from 1 (ITEM.DAT
  entry k is item k + 1).
- **TREASURE stages, COMBAT hands out.** The original adds to a pending pile
  and shows nothing until the next COMBAT; FRUA has the same pile (-25314
  money, -25310 gems, -25306 jewelry, items at -25302), so the script stages
  into it with `jt187` and `jt930` shows it — alone when COMBAT has no
  monsters, with the monsters' own loot when it has. With no monsters and
  area byte 0x14 set, COMBAT is a temple instead (`l216a`; the level and
  price band are this port's choice, the game has neither). Area byte 0x31
  set makes it the vault (the Imperial Bank of Kristophan): `gbs_vault`
  runs jt185, FRUA's vault screen, whole.
- **To test a script opcode in the engine, write a script.** `tests/test_ecl.py`
  has the assembler (`block`, `imm`, `text`); "GBS2", the dialect byte, three
  zeros and the block is an `ECLnnn.DAT`. Build with `-DFRUA_CBTPLAY` to have
  the fight play itself — it also answers every text prompt, so make the
  script end somewhere visible (a NEWECL into a menu).
- **Pictures go through `l442e`, FRUA's own event-picture painter.** Dark
  Queen's PICA/PICB/PICC/BIGPIC/SPRIT/CPIC are FRUA's container and names.
  A design holding DQK.EXE needs no copies: on a miss in the design folder
  l17e2 asks `gbs_game_art`, which converts the game's own NAME.TLB from
  DISK1..3 into the design folder (never beside the game's file), as any
  design's DOS art converts on first open (ADR-0014/0019); checked
  byte-identical to `art_convert.py`. (`gbgeo.py --pictures DISK2` still
  makes the copies ahead of time; copies made before 2026-11-22 predate the
  type-7 skip fix and are stale.) The one difference is which numbers live in which file (Dark Queen: PICA below
  128, PICB to 150, PICC from 151), bridged by `g_gbs_pic_letter`. Do NOT
  copy the game's FRAME/wall/combat libraries into the design: FRUA's screen
  is built from its own pieces of those and the button bar loses its plates.
- **Three opcode NAMES in Greybox's table are Champions' and wrong for Death
  Knights and Dark Queen:** 0x1d is "press Return", 0x22 a yes/no that sets
  the == / != flags, 0x23 "clear the text box and EXIT" (read out of
  DQK.EXE; about 2,900 uses in Dark Queen). Skipping 0x23 runs a script on
  into the next cell's code. Read the handler before trusting a mnemonic.
- Game data is the user's own (the Steam DOS releases work); never commit it.

## Toolchain flags (non-negotiable)

- `-m68020-60` — runs on 020/030/040/060; gets 32-bit muls/divs and
  bitfield ops. Falcon030 and TT030 are both 68030, so this is the
  correct target. Do NOT use bare `-m68000` or default codegen.
- `-msoft-float` in the default build (Falcon030 has no FPU).
- `make FPU=1` flips to `-m68881` and drops `-msoft-float`; only for
  the TT030 variant.
- `-std=gnu99`, `-fomit-frame-pointer`, `-Wall -Wextra`.
- Verify with: `m68k-atari-mint-objdump -d build/<obj>.o | grep -E 'muls\.l|bfextu|bfins'`
  — if you see none of these across the whole build, the flag isn't taking effect.
  **On the AMIGA side you must pass `-m m68k:68020`**: an Amiga hunk binary
  carries no CPU tag, so objdump falls back to 68000 and silently MISDECODES
  020 instructions. The AGA build shows 433 `mulsl` / 233 `bfextu` with the
  flag and exactly zero without it — i.e. the bare recipe reports a perfectly
  good 020 build as broken.
  **Run it on the OBJECT FILES, not on `frua.prg`, when asking the INVERSE
  question** ("is this 68000 build really 68000?"). A GEMDOS PRG's TEXT segment
  also holds the read-only data GCC parks in `.text`, and objdump disassembles
  that too: a clean `CPU68K=68000` build reports ~6 phantom `bfextu`/`bfins`
  hits, all of them a monotonic lookup table (`e9ba,61c6 / e9c2,61d4 / …`)
  being read as opcodes. The honest check is
  `objdump -d --section=.text <each .o> | grep -cE 'bfextu|bfins|muls\.l|divs\.l'`,
  which sums to exactly 0 on a real 68000 build — verified 2026-08-07 before
  putting a binary on real Mega STe hardware.

If a build error looks fixable by changing flags, fix the Makefile and
show the diff before touching source.

Default build is **soft-float** so one binary serves the FPU-less Falcon030
and the 68882-equipped TT030. Do not assume an FPU in shared code.

## Conventions

- C is `gnu99`; tabs for indentation (matches existing files).
- Keep ratified decisions in `docs/decisions.md` (append-only ADRs).
- Update `docs/toolbox-mapping.md` whenever a Toolbox manager's status changes.
- Never commit anything under `data/` — original FRUA assets are copyrighted.

## Decompilation workflow

### Lift levels — pick one per function

When porting a Mac function across, choose the level that fits the
session's scope; don't promise more than you can sustain:

1. **PROBE-only stub** — `static <ret> jtN(...) { PROBE("jtN"); ... }`.
   Records the call in the engine probe. Right for leaf entries whose
   body lives in CODE we haven't touched, or for entries that don't yet
   gate engine progress.
2. **Structural skeleton** — full C body that mirrors the asm CFG and
   calls every JT entry in order, but inner per-arm dispatch is
   deferred with `/* TODO */` comments. Right when the call sequence
   matters more than the per-arm work (e.g., dialog-loop dispatchers).
3. **Full lift** — every arm faithfully translated; the only stubs
   left are leaf JT entries the function calls. Reserve for tight
   functions or critical paths.

The L02dc / L12a0 / L15e2 commits are good examples of level 3 / 2
trade-offs. Match the depth to the session's budget, not the
function's importance.

### Naming

- `jtNNN` — a JT entry, lifted from `data/work/disasm/jumptable.txt`.
  Always lower-case; the asm uses `JT[NNN]` upper-case.
- `lXXXX` — a CODE-local helper at hex address `0xXXXX` (e.g., `l02dc`).
  Lower-case to match `jtNNN`. Always reach across the prefix when
  cross-segment.
  - **Before lifting any `lXXXX`, check `docs/lxxxx-jt-aliases.md`.** If the
    label is also a `JT[N]` export it is the SAME function and is very likely
    already lifted as `jtN` — alias/repoint to it instead of re-lifting (the
    `l30bc`=`jt882`, `l25ce`=`jt893`, `l2f6e` duplicate traps). The same hex
    offset recurs across CODE segments (`l3540`/`l2f6e`/`l23d2` exist in
    several) — these are DIFFERENT functions; match on `(CODE, offset)` and, on
    a name clash with an already-lifted other-segment helper, suffix `_cNN`.
    Regenerate the map with `tools/gen_jt_aliases.sh > docs/lxxxx-jt-aliases.md`.
- `g_a5_N` — an A5-world global at offset `-N`. Read as a macro over
  `g_a5_below[]` (see below).

### A5-world storage

The A5-relative globals live in a single `g_a5_below[A5_BELOW_SIZE]`
buffer set up by `data_pool_replay()` (zero-fill + DATA blit + DREL
relocs). Address each slot via typed macros at the top of `boot.c`:

```c
#define g_a5_NNNN g_a5_byte(-NNNN)    /* or _word / _long / _ptr / _buf / _chars / _shorts / _longs */
```

The macros work as l-values (assign through them) and rvalues.
Non-zero scalars get re-seeded in `boot_a5_seed_defaults()` since
the buffer is zero on startup.

**Heap-equivalent** buffers (NewPtr / NewHandle on the Mac side)
stay file-static in C — the address ends up in an A5 *pointer* slot,
but the bytes themselves are not part of the A5 world. `g_dlitem_pool`
is the canonical example.

### Toolbox shim (compat/)

Mac Toolbox types and calls live in `compat/mac_compat.h` (+ `.c` for
non-inline bodies). Engine code keeps the Mac spellings — `FSOpen`,
`NewHandle`, `OSErr`, `Str255`, `ConstStr255Param`, `noErr`, `fnfErr`,
etc. — and the shim routes them to GEMDOS / Mxalloc / etc.

Rules:
- New Toolbox symbols go into `mac_compat.h`; never inline a GEMDOS
  call in `src/engine/`.
- Keep returning Mac `OSErr` to callers. Translate GEMDOS errors at
  the shim boundary (`gemdos_to_oserr()`).
- Pascal strings are converted to C strings inside the shim
  (`p2cstr_buf`); call sites stay Pascal.
- File handles: GEMDOS handle fits in `int16_t`, store directly in
  the Mac `refNum` slot. No descriptor table needed.
- Memory: `NewPtr`/`NewHandle` over `malloc`. Use `Mxalloc(size, 0)`
  (ST-RAM) for buffers the Videl/DMA-sound/DSP will touch; flag
  these as `NewPtrST` in the shim and call them explicitly from
  `platform/` — not from engine code.
- When a Toolbox manager's coverage changes, update
  `docs/toolbox-mapping.md` in the same commit.

If a Toolbox call has no clean GEMDOS/HAL mapping, stop and ask —
do NOT stub it to return `noErr`.

### THINK C inline switch (JT[3])

Every `switch` in the Mac build compiles to `jsr JT[3]` followed by
an inline table:

```
.short min, max, default_off, case0_off, case1_off, ..., caseN_off
```

Each `*_off` is PC-relative to its own slot. There are ~307 sites
across CODE 1..23; each has a unique table. There's no shared
dispatch to lift — at every call site, read the inline table and
emit an equivalent C `switch`.

```sh
python3 tools/jt3_extract.py data/work/disasm/CODE_NN.bin --jsr-at 0xXXXX
```

prints the decoded arms and a ready-to-paste C `switch` skeleton.

### Commit cadence

One focused commit per session step — array migrations, single-
function lifts, single-tool additions. Push after each commit so
GitHub Actions catches regressions early; the test budget is small
enough that this is cheap. Avoid bundling unrelated changes even
when the diff is small.
