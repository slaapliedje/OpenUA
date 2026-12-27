# Output formats

`adlconvert export` writes music as PCM for the Atari's DMA sound or the Amiga's Paula. Every
format holds signed samples. The length, and both loop points when there are any, are even
numbers of samples: both machines fetch sound a word at a time.

A loop runs from `loop_start` up to, not including, `loop_end`. The samples before
`loop_start` are the intro, played once. For an XMIDI song the export ends at the end of the
song's second time round its loop-for-ever and loops that second time. The first time warms up
the notes that ring over the seam, so the wrap does not click.

## ADPC (adlconvert's own)

A 32-byte header, all fields big-endian, then the samples.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `ADPC` |
| 4 | 2 | version, 1 |
| 6 | 2 | channels: 1, or 2 interleaved left then right |
| 8 | 2 | bits a sample: 8, or 16 (big-endian) |
| 10 | 2 | flags: bit 0 set when it loops |
| 12 | 4 | samples a second |
| 16 | 4 | frames (one sample of each channel) |
| 20 | 4 | loop start, in frames |
| 24 | 4 | loop end, in frames; 0 when it does not loop |
| 28 | 4 | offset of the samples from the start of the file (32) |

8-bit mono or stereo plays as it is on the STE, the TT and the Falcon. 16-bit stereo is for the
Falcon. The samples start 32 bytes in, so a reader that loads the file to an even address can
point the DMA straight at them.

## U6PC (the u6e engine's music)

The format of [u6e](../../u6e)'s `tools/m2pcm`, so u6e plays adlconvert's renders unchanged
(Savage Empire and Martian Dreams music captured from DOSBox, for instance). A 16-byte header,
big-endian, then 8-bit signed mono samples:

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `U6PC` |
| 4 | 4 | samples a second |
| 8 | 4 | samples |
| 12 | 4 | loop start; u6e loops from here to the end, and from 0 for a song that does not loop |

## 8SVX (Amiga)

Standard IFF 8SVX: `VHDR` then `BODY`, 8-bit signed mono. The intro is the one-shot part and
the loop the repeat part (`oneShotHiSamples`, `repeatHiSamples`); `samplesPerSec` is the rate
Paula plays at for the chosen period. A Paula channel plays at most 131,070 bytes from one
pointer, so a longer song is played by queueing the next block in the channel's registers at
each audio interrupt.

## raw, WAV

`raw` is the samples alone. `wav` is the same export as unsigned 8-bit or little-endian
16-bit WAV, with a `smpl` chunk holding the loop, for listening on a PC at the target's rate
and depth.

## Rates

| Target | Rates |
|---|---|
| STE, TT | 6258, 12517, 25033, 50066 Hz |
| Falcon | 12517, 25033, 50066 Hz (STE-compatible clock); 49170, 32780, 24585, 19668, 16390 Hz (the codec's: 25.175 MHz / 256 / (prescale + 1)). No 6258 Hz. |
| Amiga | 3,546,895 Hz (PAL) or 3,579,545 Hz (NTSC) over the period, 124 or more |

The Atari Compendium's Falcon prescale table gives 33880, 20770 and 16490 Hz for prescales 2,
4 and 5; those are misprints of 32780, 19668 and 16390.

Memory, per minute of mono 8-bit (1 KB = 1024 bytes): 367 KB at 6258 Hz, 733 KB at 12517 Hz,
971 KB at 16574 Hz (Amiga period 214), 1441 KB at 24585 Hz, 1467 KB at 25033 Hz.
