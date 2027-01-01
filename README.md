# HeliumNX

[![Watch the HeliumNX video](assets/video.jpg)](https://holyjoey.github.io/HeliumNX/#video)

A lightweight launcher for Nintendo Switch that puts your games' own artwork first.

**[Download](https://github.com/HolyJoey/HeliumNX/releases/latest)** · **[Try it in your browser](https://holyjoey.github.io/HeliumNX/)** · **[All features](docs/FEATURES.md)** · **[More pictures](docs/SCREENSHOTS.md)**

> [!WARNING]
> This is an early version, so some bugs may occur.

## Four styles

| Cinema | Skyline |
|:---:|:---:|
| ![Cinema with BioShock Remastered](docs/screenshots/cinema.jpg) | ![Skyline with Naughty Bear](docs/screenshots/skyline.jpg) |
| **Arcade** | **Stage** |
| ![Arcade with twelve covers](docs/screenshots/arcade.jpg) | ![Stage with Call of Duty: Black Ops III](docs/screenshots/stage.jpg) |

## What it does

- **Artwork by itself:** backgrounds, covers and logos from [SteamGridDB](https://www.steamgriddb.com), or your own pictures
- **Games and homebrew together**, in tabs and groups of your own
- **4 CPU cores, 39-bit and launch arguments** per app, without a forwarder
- **Quick settings** and the console's own settings
- **NSP Installer:** your own games, updates and DLC, over Wi-Fi or USB
- **File transfer:** the SD card on your phone or PC, over Wi-Fi or USB
- **Your phone:** screenshots and clips to it, pictures and music from it
- **Play time**, and "Pick for me" when you can't decide
- **Background music:** songs of HeliumNX or your own MP3s
- **HOME menu:** HeliumNX can [take its place](#make-it-your-home-menu-optional), and you can always go back

| Artwork | Launch options |
|:---:|:---:|
| ![Picking a background](docs/screenshots/artwork.jpg) | ![Launch options of Call of Duty: Black Ops III](docs/screenshots/app-options.jpg) |
| **Quick settings** | **Play time** |
| ![Quick settings](docs/screenshots/quick-settings.jpg) | ![Play time, and a game to play](docs/screenshots/play-time.jpg) |

## Install

You need a Switch with [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere).

1. Download `HeliumNX.nro` from the [latest release](https://github.com/HolyJoey/HeliumNX/releases/latest).
2. Put it on the SD card as `/switch/HeliumNX/HeliumNX.nro`. Updates only work from that place.
3. Hold **R** while you open a game, and start HeliumNX from the homebrew menu. From the Album there is little memory.
4. For artwork, make a free key on steamgriddb.com (Preferences, API) and add it at the first start, with your phone or on the Switch.

HeliumNX looks for a new version once a day. Install it under Settings > Updates (needs firmware 11.0.0 or newer).

### Make it your HOME menu (optional)

HeliumNX then opens when the console starts, and the HOME button brings you back to it.

1. Press **+** for the settings and go to **Launcher**.
2. Choose **HeliumNX as the HOME menu (always on)**, and press **A** again to confirm.
3. Restart the console.

### What if I make it my HOME menu and don't like it?

You can always go back. HeliumNX keeps the HOME menu you had before, Nintendo's own or another launcher.

- **On the Switch:** turn the same setting off and restart. You can still open HeliumNX as an app.
- **If HeliumNX does not start:** after two failed starts, your old HOME menu comes back by itself.
- **On a PC:** if neither works, [put it back by hand](docs/SAFETY.md#put-the-home-menu-back-on-a-pc).

### Uninstall

If it is your HOME menu, turn that off first and restart. Then delete `/switch/HeliumNX/` and `/config/HeliumNX/`.

## Buttons

| Button | On the home screen |
|---|---|
| **A** | Start |
| **X** | Options of the app (or hold a finger on it) |
| **Y** | All apps |
| **R** | Quick settings |
| **ZL / ZR** | Previous or next tab |
| **-** | Edit: add, move and remove apps and groups |
| **+** | Settings |

Touch works everywhere. To leave HeliumNX when it was opened as an app, press the HOME button.

## What it writes

HeliumNX writes to its own folders, `/switch/HeliumNX/` and `/config/HeliumNX/`. It only touches anything else for things you turn on or ask for.

**[Every exception, and what goes over the internet](docs/SAFETY.md)**

## Something wrong, or an idea?

[Open an issue](https://github.com/HolyJoey/HeliumNX/issues/new/choose), or use Settings > Launcher > "Report a problem" on the Switch.

## Credits and licence

Copyright © 2026 [HolyJoey](https://github.com/HolyJoey). HeliumNX is free software under the [GPL-3.0](LICENSE): anyone may use, change and share it,
as long as the names stay and their version is shared under the same licence, with its source.

**[Credits](CREDITS.md)** · **[Build it yourself](docs/BUILD.md)**

The pictures are from the PC version. The artwork in them comes from SteamGridDB and belongs to its owners; none of it is included.
Not affiliated with Nintendo or SteamGridDB.
