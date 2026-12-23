#!/usr/bin/env python3
"""Draw assets/icon.jpg (256x256, the size the homebrew menu expects). Needs Pillow."""
from pathlib import Path
from PIL import Image, ImageDraw

out = Path(__file__).resolve().parent.parent / "assets" / "icon.jpg"
img = Image.new("RGB", (256, 256), (0x03, 0x34, 0x3b))
d = ImageDraw.Draw(img)
# A small tile grid: one wide, two small, one medium, in the mockup's colours.
tiles = [
    ((40, 40, 216, 116), (0xb4, 0x23, 0x5f)),
    ((40, 124, 124, 216), (0x00, 0x8a, 0x7e)),
    ((132, 124, 216, 168), (0xff, 0xff, 0xff)),
    ((132, 172, 216, 216), (0x2d, 0x7d, 0xd2)),
]
for box, colour in tiles:
    d.rectangle(box, fill=colour)
img.save(out, quality=92)
print(out)
