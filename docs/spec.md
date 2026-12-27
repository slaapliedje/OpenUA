# AdLib-to-Retro-Computer Audio Conversion Toolkit

## Objective

Build an offline conversion toolkit that transforms DOS-era AdLib/OPL2 music and sound effects into reusable audio assets for:

- Atari ST, STe, and TT
- Atari Falcon
- Commodore Amiga

Do **not** rely on real-time Yamaha OPL2 emulation on target hardware. Instead, analyze, translate, or render source material on a modern development machine, then export data that each target platform can play efficiently.

Use any available skills, tools, libraries, documentation lookup, code-generation, testing, reverse-engineering, audio-analysis, and platform-specific development capabilities necessary to complete the task.

## Core Principle

The goal is not necessarily bit-perfect reproduction. Yamaha OPL2 FM synthesis does not map directly to Atari PSG audio or Amiga Paula audio.

Prioritize preservation of:

1. Musical timing and note data
2. Melodies, bass lines, rhythm, and harmony
3. Instrument character where practical
4. Sound-effect recognizability
5. Target-platform constraints and efficient playback

Provide explicit fidelity modes:

- **Native synthesis mode:** Convert events and instruments into target-native synthesis data.
- **Sampled mode:** Render OPL2 output offline to PCM samples and optimize them for the target.
- **Hybrid mode:** Use native synthesis for suitable musical voices and samples for unsupported or complex sounds.

## Source Inputs

Support a modular input architecture capable of handling:

- IMF files
- DRO files
- Raw OPL register-write streams
- Game-specific AdLib music or sound-effect formats through import adapters
- Optional MIDI import for testing and validation

The internal representation should preserve, where present:

- OPL register writes
- Timing / tick rate
- Note-on and note-off events
- Instrument/operator settings
- Frequency and octave values
- Volume changes
- Pitch bends and vibrato
- Tremolo
- Rhythm/percussion mode
- Channel allocation and priority

## Target Outputs

### Atari ST / STe / TT

Provide at least two back ends:

1. **YM2149 PSG conversion**
   - Three tone channels plus noise
   - Envelope-shape support where useful
   - Arpeggiation or note-stealing strategy for polyphony beyond three voices
   - Configurable percussion approximation

2. **STE DMA PCM conversion**
   - Rendered PCM for sound effects and optional music stems
   - Configurable sample rate, mono/stereo mode, bit depth, looping, and memory budget
   - Export in a simple format suitable for target playback

### Atari Falcon

Provide:

- DMA PCM output suitable for Falcon playback
- Optional DSP-oriented rendering or mixing path if practical
- PSG fallback output where appropriate
- Higher-fidelity sample options than ST/STE targets

### Commodore Amiga

Provide:

- Paula-compatible PCM sample output
- Four-channel allocation strategy
- Loop point detection and loop export
- Optional tracker-oriented output:
  - MOD-compatible data where feasible
  - Pattern/event stream plus sample set as an alternative
- Voice reduction, priority, and sample-sharing strategy

## Architecture

Implement the project as separate, testable components.

```text
source importers
    ↓
OPL event parser / timing normalizer
    ↓
intermediate representation (IR)
    ├── OPL2 renderer
    ├── musical-event extractor
    ├── instrument analyzer
    └── channel / polyphony analyzer
    ↓
conversion strategy
    ├── native PSG translator
    ├── PCM renderer and optimizer
    └── hybrid allocator
    ↓
target exporters
    ├── Atari ST/STE/TT package
    ├── Atari Falcon package
    └── Amiga package
    ↓
target playback libraries and test assets
```

## Internal Representation

Define a documented intermediate representation that can carry both low-level and high-level data.

Suggested concepts:

```text
Song
  metadata
  timing model
  tracks
  events
  instruments
  source OPL metadata

Event
  timestamp
  event type
  channel
  note / frequency
  volume
  pitch
  instrument
  raw OPL write, when applicable

Instrument
  OPL operator parameters
  derived envelope properties
  derived timbral classification
  target-specific conversion hints
```

Preserve raw source register events so conversion logic can be improved without re-importing source files.

## Conversion Strategies

### 1. Native PSG Translation

Implement an OPL-to-PSG approximation pipeline.

Required capabilities:

- Extract melodic note events from OPL frequency and key-on/key-off writes
- Map OPL volume changes to PSG volume levels
- Approximate OPL instruments using:
  - PSG tone
  - Noise
  - hardware envelope
  - software volume envelopes
  - software vibrato
  - software pitch modulation
- Provide configurable polyphony reduction:
  - voice priority
  - melody preservation
  - bass preservation
  - arpeggiation
  - note stealing
- Map OPL rhythm-mode instruments to PSG noise/tone approximations where possible
- Produce a report for events or effects that cannot be represented well

### 2. PCM Rendering and Optimization

Implement a software OPL2 renderer on the host machine, or integrate a suitable renderer, to create PCM output offline.

Required pipeline:

1. Render source OPL data to high-quality PCM.
2. Split music into complete mixes, stems, phrases, or instruments as configured.
3. Resample to target-selected rates.
4. Convert to target-compatible unsigned/signed sample formats.
5. Optionally reduce bit depth or apply companding/dithering where useful.
6. Detect and preserve loop points for sustained instruments.
7. Normalize safely and prevent clipping.
8. Estimate memory use and reject or warn about assets over budget.

Support configurable output profiles such as:

```text
atari-st-psg
atari-ste-low-memory-pcm
atari-ste-quality-pcm
atari-falcon-pcm
amiga-4ch-compact
amiga-4ch-quality
```

### 3. Hybrid Conversion

Provide a strategy that chooses between PSG/native playback and samples per sound or voice.

Example policy:

- Use PSG for sustained simple lead/bass voices.
- Use samples for percussion and complex FM sounds.
- Reserve limited Amiga channels for priority melodic voices.
- Fall back to pre-mixed PCM passages where real-time channel limits cannot preserve the arrangement.

## Asset Packaging

Export self-contained target packages.

Suggested package contents:

```text
music/
  song_metadata.json
  event_stream.bin
  instruments.bin
  samples/
  loops/
  conversion_report.json

runtime/
  target playback source code
  target playback headers
  integration notes
```

For each target, include:

- Data format specification
- Example asset package
- Playback API
- Memory-use estimate
- CPU-use estimate where meaningful
- Conversion warnings and fidelity notes

## Target Playback Libraries

Create small, portable playback libraries appropriate for each target.

### Required API Concept

```c
bool audio_init(const AudioConfig *config);
bool audio_load_song(const void *data, size_t size);
void audio_play(void);
void audio_stop(void);
void audio_update(void);
void audio_set_master_volume(uint8_t volume);
bool audio_play_sfx(uint16_t sound_id, uint8_t priority);
```

Adapt this API to each platform’s conventions and constraints.

### Constraints

- Avoid dynamic allocation during playback where possible.
- Keep interrupt-time work minimal.
- Support predictable memory allocation.
- Separate music and sound-effect priority handling.
- Document expected frame or timer update requirements.

## Command-Line Tool

Create a host-side CLI.

Example interface:

```bash
adlconvert input.imf \
  --target amiga \
  --mode hybrid \
  --profile amiga-4ch-quality \
  --output build/amiga/song01
```

Additional examples:

```bash
adlconvert sound.dro \
  --target atari-ste \
  --mode pcm \
  --sample-rate 12500 \
  --memory-budget 256k \
  --output build/ste/sound01

adlconvert music.imf \
  --target atari-st \
  --mode psg \
  --polyphony arpeggiate \
  --output build/st/music01
```

Include:

- `--target`
- `--mode`
- `--profile`
- `--sample-rate`
- `--memory-budget`
- `--polyphony`
- `--tempo-scale`
- `--loop`
- `--report`
- `--verbose`

## Conversion Report

Generate a human-readable and machine-readable report.

Include:

- Source format and timing details
- Detected OPL channels and instruments
- Peak polyphony
- Target channel allocation decisions
- Estimated target memory usage
- Estimated output duration
- Sample rates and output formats
- Lost or approximated effects
- Unsupported source features
- Warnings for clipping, timing drift, or memory-budget overflow

## Validation

Build validation into the workflow.

### Host-Side Tests

- Parse known IMF/DRO fixtures.
- Verify event timing.
- Verify note extraction.
- Verify OPL rendering determinism.
- Verify exported binary format.
- Verify loop-point behavior.
- Verify sample conversion and resampling.
- Test pathological input:
  - malformed files
  - extreme tempo
  - dense polyphony
  - rapid register updates
  - rhythm mode
  - incomplete note-off events

### Audio Comparison

Where practical:

1. Render original OPL2 audio on the host.
2. Render or simulate the converted result.
3. Compare duration, event alignment, loudness, and spectral characteristics.
4. Produce optional waveform/spectrogram output for debugging.

### Target Testing

Provide small target-side test programs for:

- Atari ST/STE/TT
- Atari Falcon
- Amiga

Each test program should:

- Load an exported asset
- Play, stop, loop, and restart it
- Exercise music plus sound effects
- Display memory usage and basic playback status
- Include instructions for emulator and real-hardware testing

## Documentation Deliverables

Create:

- `README.md` with build and usage instructions
- `docs/architecture.md`
- `docs/formats.md`
- `docs/opl2-analysis.md`
- `docs/atari-st.md`
- `docs/atari-falcon.md`
- `docs/amiga.md`
- `docs/conversion-quality.md`
- `docs/known-limitations.md`

Clearly document that exact OPL2 reproduction is not guaranteed in native-synthesis modes.

## Acceptance Criteria

The project is complete when it can:

1. Import at least IMF and DRO source files.
2. Render imported OPL2 data to PCM offline.
3. Export optimized PCM assets for Amiga, STE, and Falcon targets.
4. Convert basic melodic OPL2 content into YM2149-compatible PSG event data.
5. Export and play a sample song and several sound effects on each target runtime.
6. Provide target-specific playback code and integration examples.
7. Generate useful conversion reports.
8. Include automated tests and documented known limitations.

## Non-Goals

Do not treat these as required for the first implementation:

- Cycle-accurate OPL2 emulation on original target hardware
- Guaranteed bit-perfect conversion of all OPL2 music
- Support for every proprietary DOS-game audio format
- Real-time conversion on Atari or Amiga hardware
- Automatic perfect conversion of arbitrary FM instruments to PSG timbres

## Recommended Development Order

1. Define the IR and importer interfaces.
2. Implement IMF import and timing normalization.
3. Implement offline OPL2-to-PCM rendering.
4. Implement PCM export for Amiga, STE, and Falcon.
5. Create minimal playback libraries and test programs.
6. Add DRO import.
7. Implement OPL note/instrument analysis.
8. Implement PSG conversion for Atari ST-family systems.
9. Add hybrid allocation and tracker-oriented Amiga export.
10. Expand format adapters, tuning controls, reports, and quality metrics.
