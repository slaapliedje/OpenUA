# Plan

`docs/spec.md` is the brief this project started from. This file records how the work is
ordered and where it departs from the brief, and why.

## The register-write stream is the core

Every importer produces a stream of timestamped OPL register writes (`src/stream.h`), and every
renderer and analyser reads one. That makes a recording of a game's own driver the general
importer for any game:

- DOSBox and DOSBox-X record DRO files from anything they run (`Ctrl+Alt+F7` starts and stops
  the capture).
- Where a game has been decompiled, a small harness can run its own driver on the host and
  record what it writes, with no emulator at all.

A recording keeps everything a driver does that a reimplementation would have to get right:
voice stealing, vibrato and pitch slides, and effects of a driver's own such as Origin's
time-variant timbres (TVFX), which the XMIDI player now plays itself.

## Miles AIL XMIDI is the most important importer

The brief names IMF and DRO. Several of the games this project is wanted for keep their AdLib
music as XMIDI with a Miles AIL Global Timbre Library (`.AD`) instead:

| Game | Music | Instruments |
|---|---|---|
| Ultima VII: The Black Gate, ending | XMIDI (`ENDSCORE.XMI`) | `XMIDI.AD` |
| Ultima VII, intro and in game | Origin's own formats (`INTROADM.DAT`, `ADLIBMUS.DAT`), not XMIDI | Origin's own; best reached by recording the decompiled drivers |
| Ultima Underworld | XMIDI | `UW.AD` |
| Unlimited Adventures modules (custom music) | `.xmi` | `INSTR.AD` |

An XMIDI player with an AIL-style OPL2 voice allocator therefore comes straight after the
recording importers. It turns songs into register-write streams, so everything downstream is
shared. Origin's in-game driver can be reached either by recording it (the Ultima VII decomp
has it) or by a second player later.

### How the XMIDI player was checked

`src/ailopl.c` and `src/xmidi.c` are written from how the AIL 2.x driver behaves, not copied
from any source. The Ultima VII decomp contains a native rewrite of that driver
(`game/endgame/ailopl.cpp` and `ailxmidi.cpp` in the `ultima7-portable` tree), Origin's TVFX
included, with the 1991 build's differences marked. Built on the host with a few stubs for its
platform layer, it prints the register writes it makes for a song and the 120 Hz service each
falls in. adlconvert's `dump` matches it write for write, times included, in both builds
(`--ail-build later` and `1991`):

- every AdLib song of Unlimited Adventures (ADDQ1-3), Eye of the Beholder III (INTRO, DARK,
  LICH and FINALE.GFF) and Serpent Isle (A_SEND, A_SINTRO, A_VALOR), up to the loop point
  where a song loops;
- Ultima VII's `ENDSCORE.XMI` with `XMIDI.AD`, all five songs; songs 3 and 4 are the AdLib
  arrangements and play 13 and 3 notes on TVFX timbres (15188 and 4627 writes in the later
  build, 5434 and 1961 in the 1991 build);
- generated songs that play all 8 TVFX timbres of Ultima VII's bank and all 132 of Serpent
  Isle's, with notes enough to make voices be stolen, pitch bends, vibrato, volume, sustain,
  voice protection, resets and all-notes-off: about 1.15 million writes, none different.

The harness stays out of this repository, since the decomp is not MIT. It installs a song's
timbres in its TIMB order into the driver's 3584-byte cache, which every song above fits.

Deliberate differences:

- A song with no TIMB chunk gets the whole bank installed. The driver alone would install
  nothing and play silence (Eye of the Beholder III's PC speaker arrangements have no TIMB).
- When a song ends, or stops at its loop, the notes still waiting for their ends are ended
  then. The real sequencer leaves them to the program, which stops the sequence.
- After a song that does not loop, the driver goes on being served until its TVFX notes are
  over, for at most ten seconds; a game would go on serving it for as long as it runs.
- There is no timbre cache: every timbre stays installed, so a song whose timbres overflow the
  driver's 3584 bytes plays as if the cache were big enough. A TVFX list that points outside
  its own timbre reads zeros here, where the driver read whatever lay next to it in the cache.
- A 25-byte OPL3 timbre is not played (the later driver would play it with whatever the slot
  last held, the 1991 one as a TVFX timbre), and notes on one are counted.

### The two builds of the driver

The 1991 build (the ADLIB.ADV of Ultima VII's intro and ending and of Serpent Isle) differs
from the later 2.x builds in ways that change the register writes, not the timbres:

- it does not write a voice register with the value it already holds;
- it looks for a free voice from voice 0 every time, where the later build goes on from the
  voice it gave out last;
- it re-deals voices by priority only when more notes are playing than there are voices, and
  goes on dealing when the waiting note's priority is zero;
- it writes the whole C0h byte a TVFX list sets (the later build keeps only its connection bit),
  and refreshes every timbre type but the 14-byte one;
- resetting all controllers leaves the sustain pedal as it was.

`--ail-build later` stays the default, as adlconvert behaved before.

## Interactive music versus rendered music

Rendering a whole song to PCM is the most faithful result and costs the target almost no CPU:
it streams samples to DMA sound. It costs memory and disk (about 12.5 KB a second at 12.5 kHz,
8-bit mono) and loses interactivity: a song that loops forever must be rendered as an intro
and a loop body, from the XMIDI loop markers (controllers 116 and 117).

The alternative keeps the song as note events and renders each instrument to a short sample
offline; the target then mixes samples as notes play. It is far smaller and keeps tempo and
loops exact, at the cost of a software mixer on the target.

Both are planned. Rendered songs first, since they reuse the renderer directly.

## Order

1. Register-write stream, DRO 0.1 and 2.0, IMF, offline render to WAV with Nuked OPL3. (done)
2. XMIDI reader (FORM/CAT/XDIR containers, note durations, loop markers) and the AIL `.AD`
   timbre bank; an OPL2 driver that plays them into a stream. (done, TVFX included, in the
   1991 and later driver builds)
3. Target PCM export: Atari DMA (8-bit signed, the STE/TT and Falcon rates), Amiga Paula
   (8-bit signed, period-based rates), with loop points and a memory estimate. (done:
   `docs/formats.md`)
4. Target playback libraries: Atari (TT, Falcon, STE) and Amiga, streaming rendered songs.
5. Instrument rendering and a sample-mixing player (the hybrid mode).
6. YM2149 PSG translation for the plain ST.
7. Reports, more importers (raw OPL, VGM, Origin's driver), quality metrics.

## Licences

The project's own code is MIT, so it can go into GPL projects (OpenUA) and MIT ones (the
Ultima VII port) alike. Nuked OPL3 is LGPL 2.1 or later and is used only by the host tool; no
target playback code links it.
