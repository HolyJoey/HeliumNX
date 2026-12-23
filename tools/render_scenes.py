#!/usr/bin/env python3
"""Render assets/scenes/*.svg to romfs/wallpapers/scene-*.png and list them first in index.txt.

Run tools/make_scenes.py first. Needs python3-gi, python3-cairo, gir1.2-rsvg-2.0 and python3-pil.
"""
from pathlib import Path

import cairo
import gi

gi.require_version("Rsvg", "2.0")
from gi.repository import Rsvg  # noqa: E402
from PIL import Image  # noqa: E402

from make_scenes import OUT, SCENES  # noqa: E402

dest = OUT.parent.parent / "romfs" / "wallpapers"
lines = []
for file, name, _ in SCENES:
    surface = cairo.ImageSurface(cairo.FORMAT_RGB24, 1440, 810)
    box = Rsvg.Rectangle()
    box.x, box.y, box.width, box.height = 0, 0, 1440, 810
    Rsvg.Handle.new_from_file(str(OUT / f"{file}.svg")).render_document(cairo.Context(surface), box)
    im = Image.frombuffer("RGB", (1440, 810), bytes(surface.get_data()), "raw", "BGRX", surface.get_stride(), 1)
    im.save(dest / f"scene-{file}.png", optimize=True)
    lines.append(f"scene-{file}.png|{name}|Drawn for HolyLauncher")
index = dest / "index.txt"  # thumbnails: tools/make_thumbs.py
photos = [l for l in index.read_text().splitlines() if l and not l.startswith("scene-")]
index.write_text("\n".join(lines + photos) + "\n")
