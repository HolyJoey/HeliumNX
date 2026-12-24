# HolyLauncher

A light launcher for Nintendo Switch that puts your games' own artwork first. Pick one of four styles.

| Spotlight | Horizon |
|---|---|
| ![Spotlight with BioShock Remastered](docs/screenshots/spotlight.jpg) | ![Horizon with Buckshot Roulette](docs/screenshots/horizon.jpg) |
| The game fills the screen, covers along the bottom | Icons along the top, play time and more below |
| **Gallery** | **Showcase** |
| ![Gallery with ten covers](docs/screenshots/gallery.jpg) | ![Showcase with Call of Duty: Black Ops III](docs/screenshots/showcase.jpg) |
| All covers in a grid, tabs at the side | One big card at a time, shortcuts below |

(Pictures from the PC version. The artwork comes from SteamGridDB and belongs to its owners; none of it is included.)

**Status:** in development. Starting games and homebrew works on a real Switch, 4-core and 39-bit launches too. The new look, the
settings pages, "Connect to PC" and "HolyLauncher as the HOME menu" are only tested on a PC so far. [`docs/TODO.md`](docs/TODO.md)
has the full list.

## What it does

**Your games**
- Every installed game and every homebrew in `/switch`, in groups you name and arrange yourself, with a tab for what you played last
- Backgrounds, covers and logos from [SteamGridDB](https://www.steamgriddb.com), found by itself, downloaded once and kept on the SD card. Not happy with one? Pick another, or use your own picture
- Sharp or blurred backgrounds, how dark they are, or a wallpaper instead
- Play time, sorting, search, hidden apps and a "New" flag

**Homebrew**
- Homebrew can get 3 or 4 CPU cores and a 32, 36 or 39-bit address space, saved per app or for one start. No forwarder needed
- Forwarders that are already installed can be used too, if you turn that on for an app

**The console**
- Quick settings: brightness, volume, Wi-Fi, Bluetooth, NFC, vibration, sleep, restart, power off and more
- The console's own settings: internet, Bluetooth audio, controllers, screen and TV, sound, sleep, storage, users, time, language
- Connect to PC: the SD card over USB, without a restart
- Lock screen, clock styles, backup and restore
- Optional: replaces the HOME menu, with your old one kept

| All apps | Quick settings |
|---|---|
| ![All apps](docs/screenshots/all-apps.jpg) | ![Quick settings](docs/screenshots/quick-settings.jpg) |
| **Settings** | **Lock screen** |
| ![Settings](docs/screenshots/settings.jpg) | ![Lock screen](docs/screenshots/lock-screen.jpg) |

## Install

1. You need a Switch with [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere).
2. Copy `HolyLauncher.nro` to `/switch/HolyLauncher/HolyLauncher.nro` on the SD card and open it from your homebrew menu.
3. For artwork, make a free key on steamgriddb.com (Preferences, API) and type it in under Settings > Look. A key that is
   already there for CardsNX or SwitchU is taken over.

## Buttons on the home screen

| Button | Does |
|---|---|
| A | Start |
| X, or hold a finger on an app | Options of the app: start once with other settings, artwork, remove, close |
| Y | All apps |
| R | Quick settings, and from there all settings |
| ZL / ZR | Previous or next tab |
| Minus | Edit: add, move and remove apps, name and move groups |
| Plus | Exit |

Touch works everywhere, also on the labels at the bottom. Settings > Look has the styles.

## Light

- Pictures are shrunk once, to the size they are shown in, so they load fast and stay small: about 0.25 MB per game on the SD card
- At most 48 MB of pictures in memory; the ones not used for longest go first
- The screen is only drawn when something changes, and all loading happens on other CPU cores

## Internet

Only SteamGridDB, with your own key: for the artwork, and when you look for a picture. It gets the names of your games. Turn it off
under Settings > Look > "Get artwork from SteamGridDB". The key stays in `/config/HolyLauncher/steamgriddb.txt`.

## What it writes

Only `/switch/HolyLauncher/` and `/config/HolyLauncher/`, with four exceptions:

- A launch with other cores or address space puts one `exefs.nsp` in a game's folder
  under `/atmosphere/contents/`, never over a mod, and removes it at that start.
- "HolyLauncher as the HOME menu" replaces the HOME menu's program. The old one is kept in
  `/config/HolyLauncher/home/` and comes back when you turn it off, or by itself when HolyLauncher
  fails to start twice. `docs/PLAN.md` section 0 says how to undo it on a PC.
- "USB 3 for homebrew" sets one line in `/atmosphere/config/system_settings.ini`, only when
  you press the switch. Turn it off before you remove HolyLauncher if you do not want to keep it.
- "Connect to PC" gives a PC on the USB cable the whole SD card, to read and
  to change, while it is on. It shows up as "Nintendo Switch" (MTP), like a phone does.

HolyLauncher's own writes go through `source/core/fs.cpp`, which refuses everything else
(tests in `tests/test_fs_guard.cpp` and `tests/test_home_loader.cpp`). What the PC asks for
goes through `source/core/mtp.cpp` (`tests/test_mtp.cpp`).

## Uninstall

Turn "HolyLauncher as the HOME menu" off first if you use it. Then delete `/switch/HolyLauncher/` and `/config/HolyLauncher/`.

## Build

The design is in [`docs/PLAN.md`](docs/PLAN.md).

```sh
./build.sh switch   # build/switch/HolyLauncher.nro
./build.sh pc       # build/pc/holylauncher-pc, then runs the tests
```

The Switch build uses `$DEVKITPRO` if devkitPro is installed (needs `switch-dev deko3d switch-cmake switch-glm switch-zlib switch-curl switch-mbedtls`).
Otherwise it runs in the official `devkitpro/devkita64` container through podman or docker.
The PC build needs CMake, a C++20 compiler, OpenGL, GLFW and zlib (`libglfw3-dev zlib1g-dev` on Debian), and `libcurl4-openssl-dev` for artwork.

PC keys: arrows = d-pad, Enter = A, Backspace = B, Esc or `+` = Plus.
The PC build's SD card is `build/pc/sdcard/` (override with `LTNX_SD=/path`).

## Credits and licence

HolyLauncher is free software under the [GPL-3.0](LICENSE). It uses code from sphaira, nx-hbloader, nanovg-deko3d, NanoVG, stb and
yyjson, the Figtree font, and photos from Wikimedia Commons.
**[CREDITS.md](CREDITS.md)** names everyone, with their licences.

Not affiliated with Nintendo or SteamGridDB.
