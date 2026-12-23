# TilesNX

A Windows 8 style launcher for Nintendo Switch: your games and homebrew as live tiles.
It runs as a normal `.nro` that you open yourself. If you want, it can replace the
HOME menu (Settings > Launcher); this is new and not yet tested on a console.
See `docs/PLAN.md` for the full plan and `docs/tilesnx-mockup.html` for the design.

## What it does

- Start screen with groups, four tile sizes, touch, and an overview of all groups (right stick or pinch) to move them
- All apps with search, sorting, hidden apps and a "New" flag
- Your own picture and colour per tile, also from SteamGridDB
- Starts homebrew with 3 or 4 CPU cores and a 32, 36 or 39-bit address space, saved per app or once
- Quick settings, lock screen, wallpapers, clock styles, backup and restore
- Closes the game that is open behind it

## Build

```sh
./build.sh switch   # build/switch/TilesNX.nro
./build.sh pc       # build/pc/tilesnx-pc, then runs the tests
```

The Switch build uses `$DEVKITPRO` if devkitPro is installed (needs `switch-dev deko3d switch-cmake switch-glm switch-zlib switch-curl switch-mbedtls`).
Otherwise it runs in the official `devkitpro/devkita64` container through podman or docker.
The PC build needs CMake, a C++20 compiler, OpenGL, GLFW and zlib (`libglfw3-dev zlib1g-dev` on Debian).

PC keys: arrows = d-pad, Enter = A, Backspace = B, Esc or `+` = Plus.
The PC build's SD card is `build/pc/sdcard/` (override with `LTNX_SD=/path`).
Set `LTNX_APPLET=1` to preview the applet-mode label.

## Install

Copy `TilesNX.nro` to `/switch/TilesNX/TilesNX.nro` on the SD card.

## What it writes

Only `/switch/TilesNX/` and `/config/TilesNX/`, with two exceptions:

- A launch with other cores or address space puts one `exefs.nsp` in a game's folder
  under `/atmosphere/contents/`, never over a mod, and removes it at that start.
- "TilesNX as the HOME menu" replaces the HOME menu's program. The old one is kept in
  `/config/TilesNX/home/` and comes back when you turn it off, or by itself when TilesNX
  fails to start twice. `docs/PLAN.md` section 0 says how to undo it on a PC.

All writes go through `source/core/fs.cpp`, which refuses everything else
(tests in `tests/test_fs_guard.cpp` and `tests/test_home_loader.cpp`).

## Internet

Only when you look for a tile picture: SteamGridDB, with your own key from `/config/TilesNX/steamgriddb.txt` (taken over from CardsNX or SwitchU if you had one there).

## Uninstall

Turn "TilesNX as the HOME menu" off first if you use it. Then delete `/switch/TilesNX/` and `/config/TilesNX/`.

## Licences

- TilesNX: GPL-3.0 (`LICENSE`). The launch code in `third_party/sphaira` is adapted from [sphaira](https://github.com/ITotalJustice/sphaira) (GPL-3.0) and nx-hbloader (ISC).
- `third_party/nanovg-deko3d`: zlib (NanoVG, deko3d framework, stb).
- The Switch build links libcurl (curl licence) and mbedTLS (Apache-2.0).
- `romfs/fonts`: Open Sans, SIL Open Font License 1.1 (`romfs/fonts/OFL.txt`).
  Cut down with `tools/make_fonts.py`.
