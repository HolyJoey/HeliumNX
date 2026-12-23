# TilesNX

A Windows 8 style launcher for Nintendo Switch: your games and homebrew as live tiles.

![The Start screen](docs/screenshots/start.jpg)

| All apps | Quick settings | Lock screen |
|---|---|---|
| ![All apps](docs/screenshots/all-apps.jpg) | ![Quick settings](docs/screenshots/quick-settings.jpg) | ![Lock screen](docs/screenshots/lock-screen.jpg) |

(Pictures from the PC version, with made-up apps.)

**Status:** in development. The basics run on a real Switch. 4-core and 39-bit launches work too. The newest parts, such as the settings pages and
"TilesNX as the HOME menu", are only tested on a PC so far. `docs/TODO.md` has the full list.

## What it does

- Start screen with groups, four tile sizes, touch, and an overview of all groups to move them
- All apps with search, sorting, hidden apps and a "New" flag
- Your own picture and colour per tile, also from SteamGridDB
- Starts games and homebrew. Homebrew can get 3 or 4 CPU cores and a 32, 36 or 39-bit address space, saved per app or once
- The console's own settings: internet, Bluetooth audio, controllers, screen and TV, sound, sleep, storage, users, time, language
- Quick settings, dark mode for Settings, lock screen, wallpapers, clock styles, backup and restore
- Closes the game that is open behind it
- Optional: replaces the HOME menu, with your old one kept

## Install

You need a Switch with [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere).
Copy `TilesNX.nro` to `/switch/TilesNX/TilesNX.nro` on the SD card and open it from your homebrew menu.

## Buttons on Start

| Button | Does |
|---|---|
| A | Launch |
| X | Tile options: size, unpin, picture, launch once, close |
| L | App options |
| Y | All apps |
| R | Quick settings, search and settings |
| ZL / ZR | Previous or next group |
| Right stick click, or pinch | All groups; A picks one up |
| Minus | Edit |
| Plus | Exit |

You can also tap the labels at the bottom of the screen.

## Build

The design is in `docs/PLAN.md` and `docs/tilesnx-mockup.html`.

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

## What it writes

Only `/switch/TilesNX/` and `/config/TilesNX/`, with four exceptions:

- A launch with other cores or address space puts one `exefs.nsp` in a game's folder
  under `/atmosphere/contents/`, never over a mod, and removes it at that start.
- "TilesNX as the HOME menu" replaces the HOME menu's program. The old one is kept in
  `/config/TilesNX/home/` and comes back when you turn it off, or by itself when TilesNX
  fails to start twice. `docs/PLAN.md` section 0 says how to undo it on a PC.
- "USB 3 for homebrew" sets one line in `/atmosphere/config/system_settings.ini`, only when
  you press the switch. Turn it off before you remove TilesNX if you do not want to keep it.
- "Connect to PC" (Quick settings) gives a PC on the USB cable the whole SD card, to read and
  to change, while it is on. It shows up as "Nintendo Switch" (MTP), like a phone does.

TilesNX's own writes go through `source/core/fs.cpp`, which refuses everything else
(tests in `tests/test_fs_guard.cpp` and `tests/test_home_loader.cpp`). What the PC asks for
goes through `source/core/mtp.cpp` (`tests/test_mtp.cpp`).

## Internet

Only when you look for a tile picture: SteamGridDB, with your own key from `/config/TilesNX/steamgriddb.txt` (taken over from CardsNX or SwitchU if you had one there).

## Uninstall

Turn "TilesNX as the HOME menu" off first if you use it. Then delete `/switch/TilesNX/` and `/config/TilesNX/`.

## Credits and licence

TilesNX is free software under the [GPL-3.0](LICENSE). It uses code from sphaira, nx-hbloader, nanovg-deko3d, NanoVG, stb and
yyjson, the Open Sans font, and photos from Wikimedia Commons.
**[CREDITS.md](CREDITS.md)** names everyone, with their licences.

Not affiliated with Nintendo, Microsoft or SteamGridDB.
