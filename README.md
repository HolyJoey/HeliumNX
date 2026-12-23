# TilesNX

A tile-based homebrew launcher for Nintendo Switch. It runs as a normal `.nro`
that you open yourself, and it never becomes the default for anything.
See `docs/PLAN.md` for the full plan and `docs/tilesnx-mockup.html` for the design.

**Status:** M0. A teal Start screen; `+` exits.

## Build

```sh
./build.sh switch   # build/switch/TilesNX.nro
./build.sh pc       # build/pc/tilesnx-pc, then runs the tests
```

The Switch build uses `$DEVKITPRO` if devkitPro is installed (needs `switch-dev deko3d switch-cmake switch-glm switch-zlib`).
Otherwise it runs in the official `devkitpro/devkita64` container through podman or docker.
The PC build needs CMake, a C++20 compiler, OpenGL, GLFW and zlib (`libglfw3-dev zlib1g-dev` on Debian).

PC keys: arrows = d-pad, Enter = A, Backspace = B, Esc or `+` = Plus.
The PC build's SD card is `build/pc/sdcard/` (override with `LTNX_SD=/path`).
Set `LTNX_APPLET=1` to preview the applet-mode label.

## Install

Copy `TilesNX.nro` to `/switch/TilesNX/TilesNX.nro` on the SD card.

## What it writes

Only `/switch/TilesNX/` and `/config/TilesNX/`. All writes go through
`source/core/fs.cpp`, which refuses everything else (tests in `tests/test_fs_guard.cpp`).

## Uninstall

Delete `/switch/TilesNX/` and `/config/TilesNX/`.

## Licences

- TilesNX: GPL-3.0 (`LICENSE`). Parts of the launch code will be adapted from [sphaira](https://github.com/ITotalJustice/sphaira) (GPL-3.0).
- `third_party/nanovg-deko3d`: zlib (NanoVG, deko3d framework, stb).
- `romfs/fonts`: Open Sans, SIL Open Font License 1.1 (`romfs/fonts/OFL.txt`).
  Cut down with `tools/make_fonts.py`.
