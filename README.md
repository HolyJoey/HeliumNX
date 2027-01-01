# HeliumNX

[![HeliumNX in motion: the styles, the launch animations and a picture sent from a phone](assets/showcase.webp)](https://holyjoey.github.io/HeliumNX/#video)

**[Watch the video with sound](https://holyjoey.github.io/HeliumNX/#video)** (36 seconds)

A lightweight launcher for Nintendo Switch that puts your games' own artwork first. Pick one of four styles.

**[Try it in your browser](https://holyjoey.github.io/HeliumNX/)**, on your PC or phone.

| Cinema | Skyline |
|---|---|
| ![Cinema with BioShock Remastered](docs/screenshots/cinema.jpg) | ![Skyline with Naughty Bear](docs/screenshots/skyline.jpg) |
| The game fills the screen, covers along the bottom | Icons along the top; play time, version or launch settings, and size below |
| **Arcade** | **Stage** |
| ![Arcade with twelve covers](docs/screenshots/arcade.jpg) | ![Stage with Call of Duty: Black Ops III](docs/screenshots/stage.jpg) |
| All covers in a grid, tabs at the side | One big card at a time, shortcuts below |

(Pictures from the PC version. The artwork comes from SteamGridDB and belongs to its owners; none of it is included.)

**[Download HeliumNX.nro](https://github.com/HolyJoey/HeliumNX/releases/latest)**

> [!WARNING]
> This is an early version, so some bugs may occur.

## Highlights

- **Your games look good by themselves.** Backgrounds, covers and logos from [SteamGridDB](https://www.steamgriddb.com), or your own pictures, also just for the lock screen. Pick the right game yourself, and move or zoom its background
- **All your games and homebrew in one place**, in tabs and groups of your own
- **4 CPU cores, 39-bit and arguments for everything**: homebrew without a forwarder, forwarders and installed games, per app
- **Quick settings and the console's own settings** without leaving the launcher
- **NSP Installer**: your own games, updates and DLC over Wi-Fi or a USB cable, several at once
- **Screenshots and clips to your phone**, and pictures back for your background or lock screen, with a code to scan
- **Background music**: songs of HeliumNX or your own MP3s, also sent from your phone
- **Play time**, and "Pick for me" when you do not know what to play
- **File transfer**: the SD card in the browser of your phone or PC over Wi-Fi, or on your PC over USB, without a restart
- **Updates** for HeliumNX and your homebrew, looked for once a day
- **Optional: [replaces the HOME menu](#make-it-your-home-menu-optional)**, with your old one kept. Switch Frame Tap shows it on your PC too

**[The full list of features](docs/FEATURES.md)** · **[Pictures of every screen](docs/SCREENSHOTS.md)**

| Groups | Launch options: CPU cores and address space |
|---|---|
| ![Moving a game to another group](docs/screenshots/groups.jpg) | ![Launch options of Call of Duty: Black Ops III](docs/screenshots/app-options.jpg) |
| **Artwork** | **All apps** |
| ![Picking a background](docs/screenshots/artwork.jpg) | ![All apps](docs/screenshots/all-apps.jpg) |
| **Quick settings** | **Play time** |
| ![Quick settings](docs/screenshots/quick-settings.jpg) | ![Play time, and a game to play](docs/screenshots/play-time.jpg) |

## Install

1. You need a Switch with [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere).
2. Download `HeliumNX.nro` from the [latest release](https://github.com/HolyJoey/HeliumNX/releases/latest).
3. Put it on the SD card as **`/switch/HeliumNX/HeliumNX.nro`** (make the folder). Updates only work from that place.
4. Open it from your homebrew menu. Start that menu over a game (hold R while you open the game): from the Album there is little memory.
5. For artwork, make a free key on steamgriddb.com (Preferences, API). Add it at the first start or under Settings > Look:
   scan the code and paste it on your phone, or type it on the Switch. If CardsNX or SwitchU has your key already, HeliumNX asks if it may use that one.

### Make it your HOME menu (optional)

HeliumNX then opens by itself when the console starts, and the HOME button brings you back to it.

1. In HeliumNX, press **+** for the settings.
2. Go to **Launcher** and choose **HeliumNX as the HOME menu (always on)**.
3. Press **A**, and **A** again to confirm.
4. Restart the console.

![Settings, Launcher: HeliumNX as the HOME menu is on](docs/screenshots/home-menu.jpg)

Your old HOME menu is kept, so [you can always go back](#what-if-i-make-it-my-home-menu-and-dont-like-it).

### Updates

HeliumNX looks for a new version once a day and shows it at the top of the screen. Install it under Settings > Updates.
Downloads need firmware 11.0.0 or newer: older ones do not know the certificates of the sites.

## Buttons on the home screen

| Button | Does |
|---|---|
| A | Start |
| X, or hold a finger on an app | Options of the app: launch options (Normal, Full power, forwarder or Custom, kept or only once), another name, artwork, move to a group, remove, close |
| Y | All apps |
| R | Quick settings |
| ZL / ZR | Previous or next tab |
| Minus | Edit: add, move and remove apps, make, name, move and remove groups, change the order (ZR) |
| Plus | Settings |

To leave HeliumNX when it was opened as an app, press the HOME button.

Touch works everywhere, also on the labels at the bottom. Settings > Look has the styles.

## Speed and memory

- Pictures are shrunk once, to the size they are shown in, so they load fast and stay small: about 0.25 MB per game on the SD card
- At most 48 MB of pictures in memory; the ones not used for longest go first
- The screen is only drawn when something changes, and all loading happens on other CPU cores

## What goes over the internet

- **SteamGridDB**, with your own key: gets the names of your games (or the names you gave them), to find artwork. Off under Settings > Look. The key stays in `/config/HeliumNX/steamgriddb.txt`
- **GitHub and the HB App Store**, once a day, to look for updates, and when you press Connection test. Nothing about you or your apps is sent. Off under Settings > Updates
- **Nintendo**, only when you press "Look for an update" on a game's page

**Your phone** talks to the Switch over your own network, not the internet. That page is only there while its code is on the screen, at
an address that changes every time. It is not encrypted, so use a network you trust.

## What it writes

Only `/switch/HeliumNX/` and `/config/HeliumNX/`, with seven exceptions:

- A launch with other cores or address space puts one `exefs.nsp` in a game's folder
  under `/atmosphere/contents/`, never over a mod, and removes it at that start.
  For an installed game it is `exefs/main.npdm`: the game's own program is not touched.
  If there is no `/atmosphere/contents/` yet, HeliumNX makes that folder, for this and for the HOME menu.
- "HeliumNX as the HOME menu" replaces the HOME menu's program. The old one is kept in
  `/config/HeliumNX/home/` and comes back when you turn it off, or by itself when HeliumNX
  fails to start twice. To undo it on a PC: delete `exefs.nsp` in `/atmosphere/contents/0100000000001000/`, then move
  `previous.nsp` from `/config/HeliumNX/home/` there as `exefs.nsp`, and the folder `previous-exefs` as `exefs`, if they are there.
- "USB 3 for homebrew" sets one line in `/atmosphere/config/system_settings.ini`, only when
  you press the switch and confirm it. It can disturb Wi-Fi, Bluetooth and Mission Control. Turn it off before you remove HeliumNX if you do not want to keep it.
- "MTP" gives a PC on the USB cable the whole SD card, to read and
  to change, while it is on. It shows up as "Nintendo Switch", like a phone does.
- "File transfer" over Wi-Fi changes on the SD card what you ask for in the browser, only while its page is open. Nothing inside
  `Nintendo` and `emuMMC`, and your SteamGridDB key is not shown there.
- "NSP Installer" adds what you send it to the console's games, on the SD card or in its memory, only while its page is open.
  A new update takes the place of the old one, as with the console's own updates.
- "Space and delete" on a homebrew deletes that app's `.nro`, or the folder in `/switch` it is in too, only after you confirm it.
  Never CardsNX, SwitchU or HeliumNX itself.
- Updating a homebrew replaces that app's `.nro` in `/switch`, only when you press Update on it. The old one
  stays until the new one is complete. Never CardsNX, SwitchU or `hbmenu.nro`; apps with files for other folders are left to the HB App Store

Moving, archiving and deleting games or save data is done by the console itself, only after you press it; deleting asks first.

HeliumNX's own writes go through `source/core/fs.cpp`, which refuses everything else
(tests in `tests/test_fs_guard.cpp` and `tests/test_home_loader.cpp`). What the PC asks for
goes through `source/core/mtp.cpp` (`tests/test_mtp.cpp`), and what is installed through `source/platform/nx/install_nx.cpp`.

## Something wrong, or an idea?

Settings > Launcher > "Report a problem" on the Switch, or [open an issue](https://github.com/HolyJoey/HeliumNX/issues/new/choose).

## What if I make it my HOME menu and don't like it?

You can always go back. HeliumNX keeps the HOME menu you had before, Nintendo's own or another launcher.

- **On the Switch:** press **+** for the settings, go to **Launcher**, turn off **HeliumNX as the HOME menu (always on)** and restart. You can still open HeliumNX as an app.
- **If HeliumNX does not start:** after two failed starts, your old HOME menu comes back by itself.
- **On a PC:** if neither works, put it back by hand on the SD card. The steps are under [What it writes](#what-it-writes).

## Uninstall

If it is your HOME menu, turn that off first: Settings > Launcher > "HeliumNX as the HOME menu", then restart. Then delete `/switch/HeliumNX/` and `/config/HeliumNX/`.

## Build

```sh
./build.sh switch   # build/switch/HeliumNX.nro
./build.sh pc       # build/pc/heliumnx-pc, then runs the tests
```

The Switch build uses `$DEVKITPRO` if devkitPro is installed (needs `switch-dev deko3d switch-cmake switch-glm switch-zlib switch-zstd switch-curl`).
Otherwise it runs in the official `devkitpro/devkita64` container through podman or docker.
The PC build needs CMake, a C++20 compiler, OpenGL, GLFW, zlib and zstd (`libglfw3-dev zlib1g-dev libzstd-dev` on Debian), and `libcurl4-openssl-dev` for artwork.

PC keys: arrows = d-pad, Enter = A, Backspace = B, Esc or `+` = Plus.
The PC build's SD card is `build/pc/sdcard/` (override with `LTNX_SD=/path`).

| Folder | What is in it |
|---|---|
| `source/main.cpp`, `source/app*.cpp` | The start, and the loop with what each button does on each page |
| `source/screens` | The home screen, settings and every other screen |
| `source/ui`, `source/gfx` | Text, icons, backgrounds and the picture cache |
| `source/core` | Everything without a screen: apps, settings, artwork, updates, MTP, packages. Runs on a PC too |
| `source/platform` | What differs between the Switch (`nx`) and the PC (`pc`) |
| `tests` | The tests that `./build.sh pc` runs |

## Credits and licence

Copyright © 2026 [HolyJoey](https://github.com/HolyJoey). HeliumNX is free software under the [GPL-3.0](LICENSE): anyone may use, change and share it,
as long as the names stay and their version is shared under the same licence, with its source. It uses code from sphaira, nx-hbloader, nanovg-deko3d, NanoVG, stb,
yyjson, minimp3 and zstd and the Figtree font.
**[CREDITS.md](CREDITS.md)** names everyone, with their licences.

Not affiliated with Nintendo or SteamGridDB.
