# adlconvert

Converts DOS AdLib (OPL2/OPL3) music and sound effects into audio that 16/32-bit home computers
can play without emulating the chip: the Atari ST, STE, TT and Falcon, and the Amiga.

Emulating an OPL2 in real time is beyond a 68000 or a 68030. Instead, the music is played
offline on a modern machine, through an accurate emulator ([Nuked OPL3](https://github.com/nukeykt/Nuked-OPL3)),
and converted into data the target plays cheaply. See `docs/spec.md` for the brief and
`docs/plan.md` for the order of work and the design.

## Status

Early. What works:

- Imports DOSBox DRO captures (versions 0.1 and 2.0, OPL2, dual OPL2 and OPL3) and id Software
  IMF (types 0 and 1).
- Plays Miles XMIDI songs (`.XMI`) with an AIL timbre bank (`.AD`) the way the AIL 2.x Ad Lib
  driver plays them: same voice allocation, levels, pitches and timing, Origin's time-variant
  timbres (TVFX) included, as either the later 2.x build of the driver or the 1991 build
  Ultima VII and Serpent Isle ship (`--ail-build 1991`). Checked write for write against the
  driver decompiled in the Ultima VII decomp, in both builds, on every AdLib song of Unlimited
  Adventures, Eye of the Beholder III, Serpent Isle and Ultima VII's ending, and on generated
  songs that play every TVFX timbre of both Ultima VII banks. Loops that repeat for ever
  become loop points.
- Renders any of them to a WAV file, or dumps the register writes as text.
- Exports them as PCM for the Atari STE, TT and Falcon and the Amiga: resampled to a rate the
  hardware plays, normalised, 8-bit (or 16-bit for the Falcon), with loop points that wrap
  without a click. Formats: adlconvert's own `ADPC`, u6e's `U6PC`, Amiga IFF `8SVX`, raw, WAV.
- Records games unattended in DOSBox-X (`tools/dosbox-capture.sh`).

Next: the playback code for the Atari and the Amiga.

## Building

Needs a C11 compiler and CMake 3.20 or newer.

```sh
cmake -B build
cmake --build build
ctest --test-dir build
```

## Use

```sh
build/adlconvert info song.dro
build/adlconvert render song.dro -o song.wav [--rate 44100] [--tail 1000]
build/adlconvert render level1.wlf -o level1.wav        # IMF at 700 Hz, as Wolfenstein 3-D
build/adlconvert render keen.imf --imf-rate 560 -o keen.wav
build/adlconvert info ADDQ2.XMI --bank INSTR.AD                # every song in the file
build/adlconvert render ADDQ2.XMI --bank INSTR.AD --song 3 -o addq2-3.wav
build/adlconvert dump ADDQ1.XMI --bank INSTR.AD > addq1.txt     # microseconds, register, value
build/adlconvert render ENDSCORE.XMI --bank XMIDI.AD --song 3 --ail-build 1991 -o end.wav
```

`--rate` is the output rate (default 49716 Hz, the chip's own). `--tail` adds milliseconds after
the last write so notes can die away (default 1000). IMF files do not record their tick rate:
`.imf` is taken as 560 Hz and `.wlf` as 700 Hz unless `--imf-rate` says otherwise.

An XMIDI file needs the game's timbre bank: `INSTR.AD` (Unlimited Adventures), `STDPATCH.AD`
(Eye of the Beholder III), `WARCRAFT.AD` and so on. `--song` picks a song from a file that holds
several (from 0). A song that loops for ever plays `--loops` times round (default 1) and stops;
`info` shows where the last time round starts and ends, which is the loop a target repeats. As
on DOS, only MIDI channels 2 to 10 sound, and channel 10 is the drum kit (bank 127).

`--ail-build` picks the build of the AIL Ad Lib driver: `later` (the default, the 2.x driver
most games ship) or `1991`, the build in Ultima VII (its intro and ending, `ENDSCORE.XMI`)
and Serpent Isle. The 1991 build leaves out register writes that would not change anything,
always looks for a free voice from the first, and re-deals voices only when notes are
waiting: the music sounds much the same, but the register writes differ, and a voice can go
to a different note when the chip runs short. `info` counts the notes on TVFX
timbres. A TVFX note can outlast its song: after a song that does not loop, the driver is
served until its TVFX notes have died away, for up to ten seconds.

### Export for the Atari and the Amiga

```sh
build/adlconvert export FINALE.XMI --bank STDPATCH.AD --target ste -o finale.adpc
build/adlconvert export FINALE.XMI --bank STDPATCH.AD --target amiga -o finale.8svx
build/adlconvert export FINALE.XMI --bank STDPATCH.AD --target falcon --bits 16 -o finale.adpc
build/adlconvert export savage.dro --target tt --format u6pc --loop 12.4 40.9 -o SAVAGE.PCM
```

`--target` is `ste`, `tt`, `falcon` or `amiga`. The Ataris take `--rate` from the rates their
DMA sound plays (12517 Hz by default, 24585 Hz on the Falcon) and `--stereo`; the Falcon also
`--bits 16`. The Amiga takes any `--rate`, played at the nearest Paula period, or `--period`
(214 by default: 16574 Hz on a PAL machine; `--ntsc` for the other clock). Each export is
normalised to just under full scale; `--gain <dB>` sets a fixed gain instead, so all of a
game's songs keep their levels, and `--dither` adds triangular dither before rounding.

An XMIDI song that loops for ever is exported as its intro and its second time round, which
loops. A recording has no loop points of its own: `--loop <start> <end>` gives them in seconds,
and `--end` cuts a song that does not loop. `docs/formats.md` describes the files.

### Recording games

To record a game that has no importer, run it in DOSBox and press `Ctrl+Alt+F7` to start and
stop a raw OPL capture, or let `tools/dosbox-capture.sh` do it unattended. It runs DOSBox-X on a
private Xvfb display, starts the capture from DOSBox-X's Capture menu with xdotool, and can type
keys into the game to reach the music wanted. It works on a copy of the game directory.

```sh
tools/dosbox-capture.sh -t 45 ~/Games/Heroic/"The Savage Empire"/SAVAGE SAVAGE.EXE savage.dro
tools/dosbox-capture.sh -t 90 -s 15 -k "-w 8 -p 0.5 enter enter" GAMEDIR GAME.EXE song.dro
```

`-s 15` saves a screenshot every 15 seconds next to the output, to show where the game got to.
It needs DOSBox-X, xdotool and Xvfb (`-x` uses the current display instead, to watch). The
game must be set up for an AdLib or Sound Blaster at 388h.

## Layout

```
src/stream.*       the register-write stream every importer produces
src/import.*       DRO and IMF importers
src/gtl.*          Miles AIL timbre banks (.AD, .OPL), 14-byte and TVFX timbres
src/ailopl.*       the AIL 2.x Ad Lib driver's behaviour, TVFX included, in its 1991 and later
                   builds: MIDI messages in, register writes out
src/xmidi.*        XMIDI files and the AIL sequencer (120 Hz, note lengths, FOR/NEXT loops,
                   channel locks)
src/render.*       offline rendering with Nuked OPL3
src/export.*       target PCM: resampling, gain, quantizing, loop points, the file formats
src/wav.*          WAV output
src/main.c         the command-line tool
tools/             dosbox-capture.sh: unattended DOSBox-X OPL recording
tests/             host tests (synthetic files of each format, a rendered tone's pitch,
                   the driver's writes for a note, a drum, nested loops, a channel lock
                   and TVFX timbres in both driver builds)
third_party/       Nuked OPL3
docs/              the brief, the plan, and the output formats
```

## Licence

MIT (`LICENSE`). Nuked OPL3, in `third_party/nuked-opl3`, is LGPL 2.1 or later and is used only
by the host tool; target playback code does not include it.
