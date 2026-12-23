#!/usr/bin/env python3
"""Make romfs/thumbs/*.jpg (192x108) for the gallery from romfs/wallpapers. Needs python3-pil."""
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parent.parent / "romfs"
(root / "thumbs").mkdir(exist_ok=True)
for f in sorted((root / "wallpapers").iterdir()):
    if f.suffix in (".jpg", ".png"):
        Image.open(f).convert("RGB").resize((192, 108), Image.LANCZOS).save(root / "thumbs" / f"{f.stem}.jpg", quality=85)
