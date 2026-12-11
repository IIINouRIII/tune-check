#!/usr/bin/env python3
"""Draw the 1200 x 630 social card for Tune Check."""

import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

OUT = Path(__file__).resolve().parent.parent / "docs" / "og.png"

BG = (8, 17, 15)
PANEL = (15, 28, 26)
LINE = (29, 51, 48)
TEXT = (230, 240, 237)
MUTED = (147, 168, 162)
TEAL = (45, 212, 191)
GOOD = (63, 214, 168)
WARN = (227, 179, 65)
BAD = (255, 123, 114)

BOLD = [
    "C:/Windows/Fonts/segoeuib.ttf",
    "C:/Windows/Fonts/arialbd.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
]
REG = [
    "C:/Windows/Fonts/segoeui.ttf",
    "C:/Windows/Fonts/arial.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
]


def font(size, bold=True):
    for path in (BOLD if bold else REG):
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            continue
    return ImageFont.load_default()


def main():
    img = Image.new("RGB", (1200, 630), BG)
    d = ImageDraw.Draw(img)

    # A faint grid, like the page background.
    for x in range(0, 1200, 60):
        d.line([(x, 0), (x, 630)], fill=(13, 26, 24))
    for y in range(0, 630, 60):
        d.line([(0, y), (1200, y)], fill=(13, 26, 24))

    # Title.
    title_font = font(76)
    d.text((80, 104), "Tune ", font=title_font, fill=TEXT)
    w = d.textlength("Tune ", font=title_font)
    d.text((80 + w, 104), "Check", font=title_font, fill=TEAL)

    body = font(28, bold=False)
    for i, line in enumerate([
        "A chromatic tuner whose pitch",
        "detector is C++ in WebAssembly.",
        "Microphone or WAV file, nothing",
        "leaves the browser.",
    ]):
        d.text((82, 222 + i * 40), line, font=body, fill=TEXT if i < 2 else MUTED)

    d.text((82, 508), "iiinouriii.github.io/tune-check", font=font(21, bold=False), fill=TEAL)
    d.text((82, 546), "C++  ·  WebAssembly  ·  MIT  ·  no upload",
           font=font(19, bold=False), fill=MUTED)

    # Gauge card on the right.
    cx, cy, r = 890, 408, 168
    d.rounded_rectangle([640, 112, 1140, 512], radius=22, fill=PANEL, outline=LINE, width=2)

    bands = [(BAD, -50, -15), (WARN, -15, -5), (GOOD, -5, 5), (WARN, 5, 15), (BAD, 15, 50)]
    for colour, a, b in bands:
        d.arc([cx - r, cy - r, cx + r, cy + r], 270 + a * 1.2, 270 + b * 1.2,
              fill=colour, width=13)

    for c in range(-50, 51, 10):
        angle = math.radians(270 + c * 1.2)
        long = c % 25 == 0
        inner = r - (30 if long else 23)
        d.line([(cx + math.cos(angle) * inner, cy + math.sin(angle) * inner),
                (cx + math.cos(angle) * (r - 15), cy + math.sin(angle) * (r - 15))],
               fill=MUTED, width=2)

    label_font = font(16, bold=False)
    for c in (-50, 0, 50):
        angle = math.radians(270 + c * 1.2)
        text = f"{c:+d}" if c else "0"
        tx = cx + math.cos(angle) * (r - 52)
        ty = cy + math.sin(angle) * (r - 52)
        d.text((tx - 11, ty - 9), text, font=label_font, fill=MUTED)

    # Needle at +2 cents.
    angle = math.radians(270 + 2 * 1.2)
    d.line([(cx, cy), (cx + math.cos(angle) * (r - 12), cy + math.sin(angle) * (r - 12))],
           fill=GOOD, width=5)
    d.ellipse([cx - 11, cy - 11, cx + 11, cy + 11], fill=TEAL)
    d.ellipse([cx - 4, cy - 4, cx + 4, cy + 4], fill=BG)

    # Readout inside the card, under the gauge.
    d.text((700, 424), "A4", font=font(48), fill=TEXT)
    d.text((778, 440), "+2.0 cents", font=font(26, bold=False), fill=GOOD)
    d.text((700, 474), "440.1 Hz", font=font(20, bold=False), fill=MUTED)

    OUT.parent.mkdir(parents=True, exist_ok=True)
    img.save(OUT, "PNG")
    print(f"{OUT}  {OUT.stat().st_size / 1024:.0f} KB")


if __name__ == "__main__":
    main()
