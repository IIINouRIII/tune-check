# Tune Check

[![tests](https://github.com/IIINouRIII/tune-check/actions/workflows/tests.yml/badge.svg)](https://github.com/IIINouRIII/tune-check/actions/workflows/tests.yml)
[![license: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

**A chromatic tuner in your browser, with a C++ pitch detector.** Play one note
near the microphone, or drop a `.wav` file, and the page shows the note, the
cents from that note and the input level.

The detector is YIN, written in freestanding C++ and compiled to WebAssembly.
No emscripten, no maths library, no dependencies, no upload: the microphone
stream and the file are read on your computer.

**[Open the app →](https://iiinouriii.github.io/tune-check/)** · three built-in
WAV samples: A4 at 440 Hz, a plucked guitar E2 and A4 at 443 Hz.

## Why

A tuner is a small problem with a real engine inside it. The note name is easy;
the hard part is to find the period of a signal that has harmonics, noise and a
decaying envelope, and to do it fast enough to follow a string while it is
turned. A browser tuner that only compares volumes or peaks is wrong on a guitar
low E; a proper detector needs a period estimate with sub-sample precision.

Tune Check keeps that engine in one C++ file. The page is a thin shell around
it, and the same file builds a command line tool that measures a WAV.

## What it reports

| Value | Meaning |
| --- | --- |
| Note | The nearest semitone, from C-1 to G9 |
| Cents | Distance from that note, −50 to +50, green inside ±5 |
| Pitch | The measured frequency in Hz |
| Level | RMS of the block, shown as a meter |
| Confidence | 1 − the normalised difference at the chosen period |

The gauge turns while the tuner listens. The A4 setting (440, 442, 415 Hz)
moves the note table and the cents, so a baroque or orchestra tuning reads
correctly. Reference tones use the same table.

For a file, three windows are measured and the median pitch is reported, with
the waveform and the measured window drawn below it.

## How the maths works

- **YIN.** For every lag from one period to a fraction of one, the core sums the
  squared difference between the block and its shifted copy. The cumulative
  mean normalisation removes the bias towards long lags, the first dip under
  0.15 is taken as the period, and a parabola through three points of the curve
  gives the fraction of a sample. A 440 Hz tone at 48 kHz has a period of
  109.09 samples, so that fraction is the difference between 440.0 and 443 Hz.
- **Rejection.** Silence and noise have no dip under the threshold. White noise
  is refused, a quiet tone is not.
- **Notes.** The frequency becomes a MIDI number with the core's own `log2`
  (exponent taken from the bits, series on the mantissa), then cents are the
  distance to the rounded note. The A4 calibration scales the ratio.
- **No maths library.** `sin` (range reduction and Taylor series), `log2`,
  `sqrt` and `floor` are in the file or are single wasm instructions. The wasm
  is 6 KB.

## How it is built

| File | Role |
| --- | --- |
| `core/tune.cpp` | The engine. Freestanding C++17: YIN detector, note maths, tone generator, ten self checks. |
| `docs/tune.wasm` | The same file compiled for wasm32 — 6 KB |
| `docs/wasm.js` | Loads the module, hands it a float block, reads pitch and cents |
| `docs/ui.js` | Microphone loop, gauge, reference tones, WAV analysis, waveform |
| `cli/main.cpp` | `tune file.wav`: WAV reader (8/16/24/32 bit, mono or stereo), report or JSON |
| `tests/test_core.cpp` | 33 native checks |
| `tests/wasm.test.mjs` | 12 checks in Node against the wasm build |
| `docs/tests.html` | 21 checks in the browser, including the three sample files |

The wasm build has its own 4 MB bump allocator, so JavaScript asks for a block
of floats once and reuses it for every audio frame.

## Build it

Windows, with the C++ workload of Visual Studio (Clang and wasm-ld are in the
same install):

```bat
build.bat        :: build\tune.exe and build\test_core.exe
build-wasm.bat   :: docs\tune.wasm
```

Linux or macOS:

```bash
clang++ -std=c++17 -O2 -o tune cli/main.cpp core/tune.cpp
clang++ -std=c++17 -O2 -o test_core tests/test_core.cpp core/tune.cpp && ./test_core
clang++ --target=wasm32 -std=c++17 -O2 -ffreestanding -fno-exceptions -fno-rtti -nostdlib \
  -Wl,--no-entry -Wl,--export-all -Wl,--export-memory \
  -o docs/tune.wasm core/tune.cpp
```

Then serve the folder: `python -m http.server 8775 --bind 127.0.0.1` and open
`http://127.0.0.1:8775/`.

```bash
./tune --selftest
./tune docs/samples/a4-440.wav
./tune docs/samples/e2-guitar.wav --json
```

The samples are built by `tools/make_samples.py`, the social card by
`tools/make_og.py`.

## Tests

- `tests/test_core.cpp` — 33 checks: A4, middle C, the guitar low E, a quiet
  tone, harmonics, white noise, silence, RMS level, the note table, the A4
  calibration, an octave in cents, the tone generator and the arena.
- `tests/wasm.test.mjs` — 12 checks against the wasm build in Node.
- `docs/tests.html` — 21 checks in the browser, including the three samples.

GitHub Actions builds the native core, the command line tool and the wasm
module on every push, runs both test suites, the core self test and the CLI on
all three samples.

## Limits

- No polyphonic detection: one note at a time. A chord reads as its strongest
  period or as no note.
- A very low note needs a long window. The lowest clear note is about 40 Hz; a
  5 string bass low B at 30.9 Hz is out of range.
- The microphone needs a secure page (https or localhost) and the permission of
  the browser. The WAV path needs no permission.
- The file reader takes `.wav`. MP3 and M4A work only if the browser can decode
  them, and the drop zone accepts what `decodeAudioData` accepts.
- No recording, no history, no metronome.

## License

MIT.
