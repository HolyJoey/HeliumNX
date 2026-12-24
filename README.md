# HolyLauncher

A light launcher for Nintendo Switch that puts your games' own artwork first. Pick one of four styles.

| Cinema | Skyline |
|---|---|
| ![Cinema with BioShock Remastered](docs/screenshots/cinema.jpg) | ![Skyline with Naughty Bear](docs/screenshots/skyline.jpg) |
| The game fills the screen, covers along the bottom | Icons along the top; play time, version or launch settings, and size below |
| **Arcade** | **Stage** |
| ![Arcade with twelve covers](docs/screenshots/arcade.jpg) | ![Stage with Call of Duty: Black Ops III](docs/screenshots/stage.jpg) |
| All covers in a grid, tabs at the side | One big card at a time, shortcuts below |

(Pictures from the PC version. The artwork comes from SteamGridDB and belongs to its owners; none of it is included.)

**[Download HolyLauncher.nro](https://github.com/HolyJoey/HolyLauncher/releases/latest)**

> **This is an early version.** Starting games and homebrew works on a real Switch, 4-core and 39-bit launches too. The four styles,
> the settings pages, moving and deleting games, "Connect to PC" and "HolyLauncher as the HOME menu" have only been tested on a PC so far.
> Back up your SD card before you use the last one.

## What it does

**Your games**
- Every installed game and every homebrew in `/switch`, in tabs: what you played last, Games, Homebrew, and groups of your own
- Make, rename, move and remove groups, and move an app to another group from its options
- Your own order, last played first or most played first, in every style
- Backgrounds, covers and logos from [SteamGridDB](https://www.steamgriddb.com), found by itself, downloaded once and kept on the SD card. Not happy with one? Pick another, or use your own picture
- Sharp or blurred backgrounds, how dark they are, or a picture of your own
- Play time, version, size on the SD card, search, hidden apps and a "New" flag

**Homebrew**
- Homebrew can get 3 or 4 CPU cores and a 32, 36 or 39-bit address space, saved per app or for one start. No forwarder needed
- Forwarders that are already installed can be used too, if you turn that on for an app

**The console**
- Quick settings: brightness, volume, Wi-Fi, Bluetooth, NFC, vibration, sleep, restart, power off and more
- The console's own settings: internet with the Wi-Fi networks nearby, a connection test and airplane mode, Bluetooth audio, controllers, screen and TV, sound, sleep, storage, users, parental controls, time, language
- A page per game: size, updates, download progress, save data; move it between the console and the SD card, archive or delete it
- Short messages: a game card, a download that is done or has no room, a low battery, a controller that is gone, a console update
- Connect to PC: the SD card over USB, without a restart
- Screenshots: those of the emuMMC when it runs from there, else the console's own; one button for the other
- Updates: once a day it looks for a new HolyLauncher (on GitHub) and for newer versions of your homebrew (in the HB App Store), and installs them when you say so
- Lock screen, clock styles, backup and restore
- Optional: replaces the HOME menu, with your old one kept

| Groups | Launch options: CPU cores and address space |
|---|---|
| ![Moving a game to another group](docs/screenshots/groups.jpg) | ![Launch options of Call of Duty: Black Ops III](docs/screenshots/app-options.jpg) |
| **Artwork** | **All apps** |
| ![Picking a background](docs/screenshots/artwork.jpg) | ![All apps](docs/screenshots/all-apps.jpg) |
| **Quick settings** | **Settings** |
| ![Quick settings](docs/screenshots/quick-settings.jpg) | ![Settings](docs/screenshots/settings-look.jpg) |

**[All pictures: every screen and settings page](docs/SCREENSHOTS.md)**

## Install

1. You need a Switch with [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere).
2. Download `HolyLauncher.nro` from the [latest release](https://github.com/HolyJoey/HolyLauncher/releases/latest).
3. Put it on the SD card as **`/switch/HolyLauncher/HolyLauncher.nro`** (make the folder). Updates only work from that place.
4. Open it from your homebrew menu. Start that menu over a game (hold R while you open the game): from the Album there is little memory.
5. For artwork, make a free key on steamgriddb.com (Preferences, API) and add it at the first start, or later under Settings > Look > "Your SteamGridDB key". Scan the code there to paste the key on your phone, or type it on the Switch. A key that is
   already there for CardsNX or SwitchU is taken over.

Updates: HolyLauncher looks for a new version once a day and shows it at the top of the screen. Install it under Settings > Updates.
Downloads need firmware 11.0.0 or newer: older ones do not know the certificates of the sites.

## Buttons on the home screen

| Button | Does |
|---|---|
| A | Start |
| X, or hold a finger on an app | Options of the app: launch options (cores, 39-bit), start once with others, artwork, move to a group, remove, close |
| Y | All apps |
| R | Quick settings, and from there all settings |
| ZL / ZR | Previous or next tab |
| Minus | Edit: add, move and remove apps, make, name, move and remove groups, change the order (ZR) |
| Plus | Closes HolyLauncher, only when it was opened as an app. As the HOME menu it does nothing |

Touch works everywhere, also on the labels at the bottom. Settings > Look has the styles.

## Light

- Pictures are shrunk once, to the size they are shown in, so they load fast and stay small: about 0.25 MB per game on the SD card
- At most 48 MB of pictures in memory; the ones not used for longest go first
- The screen is only drawn when something changes, and all loading happens on other CPU cores

## Internet

SteamGridDB, with your own key: for the artwork, and when you look for a picture. It gets the names of your games. Turn it off
under Settings > Look > "Get artwork from SteamGridDB". The key stays in `/config/HolyLauncher/steamgriddb.txt`. While the code to scan is on the screen, the Switch serves one small page on your own network that takes the key; it closes with that screen. The key crosses your network unencrypted, so use a network you trust.

GitHub and the HB App Store's list, once a day, to look for updates, and when you press Connection test. Nothing about you or your apps is sent. Turn it off under
Settings > Updates. Updates are only downloaded when you press Update, and checked before they replace the old file.

"Look for an update" on a game's page lets the console ask Nintendo, only when you press it.

## What it writes

Only `/switch/HolyLauncher/` and `/config/HolyLauncher/`, with five exceptions:

- A launch with other cores or address space puts one `exefs.nsp` in a game's folder
  under `/atmosphere/contents/`, never over a mod, and removes it at that start.
- "HolyLauncher as the HOME menu" replaces the HOME menu's program. The old one is kept in
  `/config/HolyLauncher/home/` and comes back when you turn it off, or by itself when HolyLauncher
  fails to start twice. [`docs/PLAN.md`](docs/PLAN.md) section 0 says how to undo it on a PC.
- "USB 3 for homebrew" sets one line in `/atmosphere/config/system_settings.ini`, only when
  you press the switch. Turn it off before you remove HolyLauncher if you do not want to keep it.
- "Connect to PC" gives a PC on the USB cable the whole SD card, to read and
  to change, while it is on. It shows up as "Nintendo Switch" (MTP), like a phone does.
- Updating a homebrew replaces that app's `.nro` in `/switch`, only when you press Update on it. The old one
  stays until the new one is complete. Never CardsNX, SwitchU or `hbmenu.nro`; apps with files for other folders are left to the HB App Store

Moving, archiving and deleting games or save data is done by the console itself, only after you press it; deleting asks first.

HolyLauncher's own writes go through `source/core/fs.cpp`, which refuses everything else
(tests in `tests/test_fs_guard.cpp` and `tests/test_home_loader.cpp`). What the PC asks for
goes through `source/core/mtp.cpp` (`tests/test_mtp.cpp`).

## Uninstall

Turn "HolyLauncher as the HOME menu" off first if you use it. Then delete `/switch/HolyLauncher/` and `/config/HolyLauncher/`.

## Build

How it works inside is in [`docs/PLAN.md`](docs/PLAN.md).

```sh
./build.sh switch   # build/switch/HolyLauncher.nro
./build.sh pc       # build/pc/holylauncher-pc, then runs the tests
```

The Switch build uses `$DEVKITPRO` if devkitPro is installed (needs `switch-dev deko3d switch-cmake switch-glm switch-zlib switch-curl`).
Otherwise it runs in the official `devkitpro/devkita64` container through podman or docker.
The PC build needs CMake, a C++20 compiler, OpenGL, GLFW and zlib (`libglfw3-dev zlib1g-dev` on Debian), and `libcurl4-openssl-dev` for artwork.

PC keys: arrows = d-pad, Enter = A, Backspace = B, Esc or `+` = Plus.
The PC build's SD card is `build/pc/sdcard/` (override with `LTNX_SD=/path`).

## Credits and licence

HolyLauncher is free software under the [GPL-3.0](LICENSE). It uses code from sphaira, nx-hbloader, nanovg-deko3d, NanoVG, stb and
yyjson and the Figtree font.
**[CREDITS.md](CREDITS.md)** names everyone, with their licences.

Not affiliated with Nintendo or SteamGridDB.
