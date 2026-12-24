#!/usr/bin/env python3
# Copyright (C) 2026 HolyJoey
# SPDX-License-Identifier: GPL-3.0-only
"""Cut the four Figtree weights HolyLauncher uses from the variable font.

Usage: python3 tools/make_fonts.py "Figtree[wght].ttf"

Get the variable font from https://github.com/google/fonts/tree/main/ofl/figtree
Needs fonttools (python3-fonttools). Writes romfs/fonts/Figtree-{Regular,Medium,SemiBold,Bold}.ttf.

The subset is Basic Latin, Latin-1, Latin Extended-A and a few punctuation marks: enough for app
names and the UI. CJK names fall back to the system shared font (later milestone).
"""
import sys
from pathlib import Path

from fontTools.subset import Options, Subsetter
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

WEIGHTS = {"Regular": 400, "Medium": 500, "SemiBold": 600, "Bold": 700}

# U+0020-007E, U+00A0-017F, plus dashes, quotes, bullet, ellipsis, euro, trademark.
UNICODES = (
    list(range(0x20, 0x7F))
    + list(range(0xA0, 0x180))
    + [0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC, 0x2122]
)


def main() -> None:
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    src = Path(sys.argv[1])
    out_dir = Path(__file__).resolve().parent.parent / "romfs" / "fonts"
    out_dir.mkdir(parents=True, exist_ok=True)

    for name, weight in WEIGHTS.items():
        font = instancer.instantiateVariableFont(TTFont(src), {"wght": weight})
        opts = Options()
        opts.layout_features = ["kern", "liga"]
        opts.hinting = False  # NanoVG renders unhinted
        opts.name_IDs = ["*"]  # keep copyright/licence names
        sub = Subsetter(options=opts)
        sub.populate(unicodes=UNICODES)
        sub.subset(font)
        dest = out_dir / f"Figtree-{name}.ttf"
        font.save(dest)
        print(f"{dest.name}: {dest.stat().st_size // 1024} KB")


if __name__ == "__main__":
    main()
