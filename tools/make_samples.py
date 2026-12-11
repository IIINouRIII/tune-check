#!/usr/bin/env python3
"""Write the WAV samples that ship with the page.

Three short mono files, 44.1 kHz, 16 bit:
  a4-440.wav      A4 at concert pitch, three harmonics
  e2-guitar.wav   a plucked low E string, eight harmonics with a decay
  a4-detuned.wav  A4 at 443 Hz, about 12 cents sharp
"""

import math
import struct
import wave
from pathlib import Path

RATE = 44100
OUT = Path(__file__).resolve().parent.parent / "docs" / "samples"


def build(freq, seconds, harmonics, decay=0.0):
    n = int(seconds * RATE)
    raw = []
    for i in range(n):
        t = i / RATE
        v = 0.0
        for k, amp in harmonics:
            env = math.exp(-decay * k * t) if decay else 1.0
            v += amp * env * math.sin(2.0 * math.pi * freq * k * t)
        raw.append(v)
    return raw


def shape(samples, peak=0.72, fade_in=0.02, fade_out=0.18):
    top = max(abs(v) for v in samples) or 1.0
    n = len(samples)
    fi = int(fade_in * RATE)
    fo = int(fade_out * RATE)
    out = []
    for i, v in enumerate(samples):
        gain = 1.0
        if i < fi:
            gain = i / fi
        if i > n - fo:
            gain = min(gain, (n - i) / fo)
        out.append((v / top) * peak * gain)
    return out


def write(path, samples):
    frames = b"".join(
        struct.pack("<h", max(-32768, min(32767, int(round(v * 32767)))))
        for v in samples
    )
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(frames)
    print(f"{path.name:16} {len(samples) / RATE:.2f} s  {path.stat().st_size / 1024:.0f} KB")


def main():
    OUT.mkdir(parents=True, exist_ok=True)

    write(OUT / "a4-440.wav",
          shape(build(440.0, 1.6, [(1, 1.0), (2, 0.32), (3, 0.12)])))

    write(OUT / "e2-guitar.wav",
          shape(build(82.407, 2.2, [(k, 1.0 / k ** 0.8) for k in range(1, 9)], decay=1.1),
                fade_out=0.5))

    write(OUT / "a4-detuned.wav",
          shape(build(443.0, 1.6, [(1, 1.0), (2, 0.32), (3, 0.12)])))


if __name__ == "__main__":
    main()
