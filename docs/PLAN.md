# HeliumNX: design

A light launcher for Switch that shows games and homebrew with their own artwork, in one of four styles.

**It starts as a normal app.** HeliumNX is one `.nro` that you open yourself. A reboot always brings you back to your own HOME menu, unless you turn on "HeliumNX as the HOME menu" in Settings.

## 0. Safety rules while testing

CardsNX replaces the HOME menu. HeliumNX runs as an app on top of it, so the two do not need to touch.

**HeliumNX may write only to** (`/config/HolyLauncher/`, from before the name changed on 2026-12-25, is only read, to take over the settings and the HOME menu it kept):

- `/switch/HeliumNX/`
- `/config/HeliumNX/`

**HeliumNX must never touch:**

- `/atmosphere/` (CardsNX and your sysmodules live here)
- `/hbmenu.nro`
- `/switch/CardsNX/`, `/switch/SwitchU/` and `/config/CardsNX/`, `/config/SwitchU/`
- `/bootloader/`

**One exception, decided 2026-12-23:** a launch with other CPU cores or address space (first 39-bit only, widened by the user the same day) may create `/atmosphere/contents/<program id>/exefs.nsp` for the program HeliumNX is running in or for another installed game (never a forwarder), the way sphaira does. Only if no `exefs.nsp` is already there (never replace a mod), only for one launch, and HeliumNX deletes it afterwards, including on its next start if a launch was interrupted. Nothing else under `/atmosphere/` is ever written.

**Second exception (asked for by the user, 2026-12-23): HeliumNX as the HOME menu.** Only when the user turns it on in Settings, with a second press to confirm:

- `exefs.nsp` and `exefs/` in `/atmosphere/contents/0100000000001000/` move to `/config/HeliumNX/home/`, and HeliumNX's loader takes their place. Other files there are not touched.
- Off puts them back exactly. If another program was put there since, HeliumNX leaves it alone.
- If HolyLauncher (the old name) is the HOME menu, turning HeliumNX on takes its place and copies what it kept. Off then gives the menu from before both.
- An install or undo that was cut off is put right on the next start of HeliumNX (`repairHomeMenu`).
- The loader counts its starts, and HeliumNX clears the count once it runs. After two failed starts, or if the `.nro` is gone, the loader puts the old HOME menu back and restarts the console.
- By hand, on a PC: delete `exefs.nsp` in that folder, then move `/config/HeliumNX/home/previous.nsp` there as `exefs.nsp` (and `previous-exefs` as `exefs`).
- Tests: `tests/test_fs_guard.cpp`, `tests/test_home_loader.cpp`.

**Third exception (asked for by the user, 2026-12-23): USB 3 for homebrew.** Only when the user presses the switch in Settings > System (turning it on asks for a second press, with a warning about Wi-Fi, Bluetooth and Mission Control): the line `usb30_force_enabled` under `[usb]` in `/atmosphere/config/system_settings.ini`. Every other line stays as it is; the file is created if it is missing. The file from before the last change is kept as `/config/HeliumNX/atmosphere/system_settings.before.ini`, and the one from before the first change as `system_settings.original.ini`, which is never replaced. Atmosphère reads it at startup, so it needs a restart. A change that was cut off is finished on the next start of HeliumNX (`repairUsb3`). Tests: `tests/test_fs_guard.cpp`.

**Fourth exception (asked for by the user, 2026-12-23): MTP (called "Connect to PC" up to 0.9.8).** While the user has it on, a PC on the USB cable can read, add, replace, rename and delete anything on the SD card, like a USB drive. HeliumNX does only what the PC asks (MTP, `source/core/mtp.cpp`, our own code) and never deletes the whole card. An upload goes to `/config/HeliumNX/usb/` first and takes the place of the old file when it is complete, so a pulled cable leaves the old file. Off by default; the choice is kept. The USB port has one owner: it does not start while another app (CardsNX's own USB mode) has it. Tests: `tests/test_mtp.cpp`, and `tools/mtp_test.sh` with a real client on Linux.

**Fifth exception (allowed by the user, 2026-12-24): updating homebrew.** Only when the user presses Update on that app in Settings > Updates: its one `.nro` inside `/switch/` is replaced (`fs::replaceHomebrew`). It must be there already. Never in `/switch/CardsNX/` or `/switch/SwitchU/`, never `/hbmenu.nro`. The package must match the store's MD5 and hold nothing but the app; one with more files is left to the HB App Store. The new file is written next to the old one, read back, and then swapped in; a swap that was cut off is put right on the next start (`repairHomebrew`). Tests: `tests/test_fs_guard.cpp`, `tests/test_extras.cpp`.

**Sixth exception (asked for by the user, 2026-12-24): NSP Installer.** Games, updates and DLC the user sends while its page is open go into the console's own content storage, through the console's services (ncm, ns, es), never as files on the SD card. Rules:

- Only what the user sends, over USB or from a page on the local network with a random address. Both exist only while the installer's page is open. Nothing comes from the internet.
- Packages stay as they are: no part or required system version is changed, no signature patches, no game card images (they would have to be changed). An NSZ is unpacked, and has to have the checksum of its original.
- Every part goes to a placeholder first and is checked (SHA-256 against its name and the package's own list). Anything missing, damaged or stopped: all placeholders are deleted.
- Then the new version is registered, and only after that the one it replaces is removed. A newer update is never replaced by an older one. System titles are refused. A game that is open is left alone.
- Code: `core/nsp`, `core/ncz` (packages), `core/installer` (one after another), `core/nsp_page` with `core/phone_link` (Wi-Fi), `core/mtp` with an `Inbox` (USB), `platform/nx/install_nx.cpp` (the console). Tests: `tests/test_install.cpp`, `tests/test_mtp.cpp`; the console's part can only be tried on a Switch.

The SteamGridDB key lives in `/config/HeliumNX/steamgriddb.txt`. If that is missing, it is copied once from the settings of CardsNX or SwitchU (read only). Never logged, backed up or shipped. It can be typed, or sent from a phone: `core/phone_link.cpp` serves one page (port 8090 to 8094, random address each time) only while the QR code is on the screen.

Put this check in one file-writing function that everything uses, and test it on PC.

**To stop using it:** press `+`, or reboot. **To remove it:** delete the two HeliumNX folders.

A reboot does not undo system settings. Brightness, volume and Wi-Fi changes made in HeliumNX stay, as they would from the normal menu. Sysmodules are only shown: overlays already switch them, and it would write to `/atmosphere/`.

## 1. Code

C++20 with devkitA64 and libnx; NanoVG on deko3d; yyjson, stb, zlib, zstd and libcurl. GPL-3.0: each file adapted from sphaira names the file it came from.

| Folder | What |
|---|---|
| `source/core` | Scanning, settings, launching, artwork, updates, USB. Runs and is tested on a PC too |
| `source/gfx`, `source/ui` | Drawing, pictures, animation, shared pieces of the interface |
| `source/screens` | One file per screen |
| `source/platform` | `platform.hpp` and `console.hpp` are the interface to the system, `nx/` the Switch, `pc/` stand-ins for a PC |
| `third_party` | Code by others, see `CREDITS.md` |
| `tests` | Run by `./build.sh pc` |

**Light:** draw only when something changes; load pictures at the size they are shown and drop the ones not used for longest; all loading on worker threads; nothing keeps running after exit; no new library without a good reason.

## 2. Launching

To launch an app:

1. Save state.
2. Call `envSetNextLoad("sdmc:/switch/app/app.nro", argv)`.
3. Leave the main loop and shut everything down cleanly.

hbloader then loads the app. **When that app exits you land in your usual homebrew menu or CardsNX, not in HeliumNX**, because HeliumNX is not the default. Open HeliumNX again to continue. Checked on the console (2026-12-23): opened from CardsNX's homebrew tab, HeliumNX runs as an Application with full memory, and a homebrew launched from it returns to CardsNX when it exits.

- Path buffer is 512 bytes and argv is 2048. Reject anything longer.
- argv[0] must be the NRO path. Quote it, because paths can contain spaces.
- Check `envHasNextLoad()` first and show an error if it is false.

### Launching an installed game

1. Save state, then `appletRequestLaunchApplication(application_id, NULL)`.
2. Leave the main loop and exit cleanly. The system closes HeliumNX and starts the game.

This works in application mode (how CardsNX opens homebrew) and, on 5.0.0+, in applet mode. If it fails, show the error.

### Launch options

Stored per app in `/config/HeliumNX/options.json`, keyed by NRO path or application ID. The details page shows them, and "Start once with others" uses the chosen options for that launch only and saves nothing.

- `args`: extra argv for homebrew
- `cores`: 3 (default) or 4. Homebrew only
- `addressSpace`: default or 39-bit. Homebrew only

Installed games always start with their own settings: the system does not allow changing them.

**How 4th core and 39-bit work (adapted from sphaira's `owo.cpp` and `nro.cpp`).** A process's core mask and address space are fixed when it is created, so `envSetNextLoad` cannot change them. Instead:

1. Build an `exefs.nsp` holding hbl with a patched `main.npdm` (core mask, address space type).
2. Write `/config/HeliumNX/launch/<program id>.cfg` (NRO path, argv, what to do on exit), then move the nsp to `/atmosphere/contents/<program id>/exefs.nsp`: the exception in section 0, made only by `fs::stageLaunchOverride` and, as the last step of closing, `fs::publishLaunchOverride`.
3. Restart the program with `appletRequestLaunchApplication(0, NULL)`. hbl deletes the nsp and the cfg before it starts the NRO.
4. If a launch was interrupted, HeliumNX removes both on its next start (`fs::cleanLaunchOverrides`). Without the cfg, an `exefs.nsp` is not ours and stays.

Which program: the app HeliumNX runs in, else the most recent installed game, first those that do not ask for a user; it must pass `fs::canHostLaunch`. Never a forwarder: those start only when "Start through the forwarder" is on (user's rule, 2026-12-23). The system counts the play time for the host game. Loose files in `/atmosphere/contents/<id>/exefs/` win over anything we put there, so a title with a loose `main` cannot be used. A lone `main.npdm` is fine when it asks for the same cores and address space.

The first version used sphaira's other method (program NCA and `lr` redirect). On console (2026-12-23) it opened GTA V: CardsNX runs homebrew in place of GTA V (`0100B00B51230000`, its automatic choice), and the GTA V port keeps its program as a loose `exefs/main`, which wins.

**Applet mode:** opened from the Album, homebrew gets far less memory. HeliumNX says so; opening it over a game (hold R) gives it all.

## 3. Finding apps

- Look for `/switch/*.nro` and `/switch/*/*.nro`.
- Read the header, then the `ASET` section for icon and NACP (name, author, version).
- Treat every size and offset as untrusted: check them against the file size.
- Cache results in `/config/HeliumNX/cache.json`, keyed on path, size and modified time.
- Scan on a worker thread. Show what is cached immediately.
- Installed games: `nsListApplicationRecord`, then `nsGetApplicationControlData` for name, author, version and the JPEG icon. Cache like NROs, keyed on application ID and version.

### Forwarders

HOME Menu forwarders (sphaira's and other hbl ones) have application IDs starting with `05`. Each stores the NRO it opens in `romfs:/nextNroPath` inside its program NCA. HeliumNX merges a forwarder with that NRO: one entry, launched directly through `envSetNextLoad` with HeliumNX's own options, not through the forwarder.

The target is `nextNroPath`, read the way sphaira does (`exefs32.cpp`), else the entry with the same name. A forwarder that matches nothing stays a normal game entry.

Cache the result keyed on application ID and version.

## 4. Look

**Principle:** the artwork brings the colour, so everything else is white on near-black (`ui/theme.hpp`). One font, Figtree. Rounded shapes, one white ring for the focus.

**Home screen** (`screens/home_screen.cpp`): a tab per group, ZL and ZR between them, and "Recent" first. Four styles, `AppSettings::style`:

| Style | Layout |
|---|---|
| Cinema | Sharp background, logo and buttons at the left, covers along the bottom |
| Skyline | Icons along the top, logo, then cards for play time, version (homebrew: how it starts) and size |
| Arcade | Blurred background, a grid of covers, a rail at the left |
| Stage | One large card in the middle, shortcuts under it |

All four share the input, the tabs and the options panel (X). A style only draws and says where things are, so a new one is one more `draw` function.

**Edit** (`arrange_screen.cpp`) is the same for all styles: the groups below each other, pick up and put down. Also a new group, rename, remove, and the order (ZR: own, last played, most played, A to Z); an app put down by hand switches to "My own order". The options panel (X) can move an app to another group too. A group exists only while it has an app.

**Size** (`core/space.cpp`), on Skyline: games ask the system, homebrew adds up its folder on a worker thread, once per app and only for the selected one.

**All apps** is a cover grid. **Launch options**, **Artwork and icon** and **Settings** show the app's background, strongly blurred.

**Artwork** (`core/art.cpp`): one background, cover and logo per app from SteamGridDB, by itself, one app at a time, what was played last first. Shrunk to 1280x720, 304x456 and 640x260 before it is saved in `/config/HeliumNX/art`, so showing it is cheap. The index `art.json` says what was tried; nothing found is tried again after 30 days. "Again" keeps the old pictures until new ones are there. Homebrew without a forwarder only gets art when its name is exactly that of a game (or a long name is part of one). What the user picks is in `apps.json` and wins.

**Which game** (Y in Artwork and icon): the games SteamGridDB finds for a name, with their years; those that fit come first (`matchGames`). A year at the end that no game has in its name is read as the year of its release. The game that is picked is kept as `steamGridGame` in `apps.json`, and the artwork that is found by itself is of that one from then on.

**Adjust** (ZR, backgrounds only): SteamGridDB's backgrounds are wider than the screen and only the part that is shown is on the SD card, so the whole picture is downloaded again; offline it works with the part that is there. The result is saved as a new picture. Its name, `cut-<zoom>-<x>-<y>-<picture>.jpg`, says which part of what it is, so it can be adjusted again.

**Names** (Launch options > Name): kept in `apps.json`, put over the catalog by `applyNames`. The app and its forwarder are not changed. An empty name gives back its own.

**Backgrounds** (`ui/background.cpp`): sharp, soft or strong blur (made once on the CPU at 160 pixels wide, not every frame), or a picture of the user's own, or plain. No wallpapers come with it. The backgrounds next to the selection are loaded before they are needed, and one that is passed by leaves the queue, so a change is instant.

**Lock screen** (`lock_screen.cpp`): the background of the home screen, blurred; with a game open, that game's artwork as it is.

**Not used** (`ui/idle.hpp`, `whenIdle` in `main.cpp`): the screen dims after `dimAfter` minutes, the lock screen comes down after `lockAfter`, and the console sleeps `sleepAfter` minutes later. A dim screen stays dim when it locks; the first press only makes it bright again. Dimming is a dark layer over the picture, the console's brightness is never touched. Counted only while HeliumNX is on screen, not behind a game, and not on the pages with a code for a phone. With a PC connected it only dims; with "Stay awake" on or an update on its way it does not sleep. The console's own sleep timers go on beside it.

**Updates** (`core/updates.cpp`): once per calendar day, when there is a connection. HeliumNX: `releases/latest` of the GitHub repo, an asset named `HeliumNX.nro` with GitHub's SHA-256. It is downloaded next to the old one, checked, and swapped in; the old one goes at the next start. This needs a public repo: a private one answers 404, "no release". "What's new" is the text of the release from the same answer (`releaseNotes`), up to its "Install" heading and without markup, kept in `updates.json`. To release: raise `VERSION` in CMakeLists.txt, tag `v<version>`, attach the .nro. Homebrew: the HB App Store's list, by path or by file name and title; what the store noted about its own installs wins. Versions that cannot be compared count as no update. Installing one is the fifth exception in section 0.

**Screenshots** (`core/screenshots.cpp`): read only, from `Nintendo/Album` or the folder `nintendo_path` in `/emuMMC/emummc.ini` names. The running system's first.

**With a phone** (`core/phone_link.cpp`, `phone_screen.cpp`): a small web page on the console, only while the screen with the code is open, only on the home network. The address ends in six random characters, another one every time; everything else answers 404 and after 40 wrong ones the page closes. The address is never logged. It serves the key for SteamGridDB, the album (to save, videos too), a picture back (at most 4 MB, made smaller on the phone, only a JPEG or PNG that can be read) and the log. Pictures go to `/config/HeliumNX/backgrounds` or `pictures`.

**Report a problem** (`core/report.cpp`): opens `.github/ISSUE_TEMPLATE/problem.yml` with the versions filled in. The log and Atmosphere's newest crash report (read only, at most two days old) are for the user to save, look at and add. Nothing is sent by HeliumNX.

**Play time** (`core/play.cpp`): the picker prefers what was not played yet, then what was not played for long. It only suggests; starting is a button.

**Left out on purpose:** tile sizes and colours, live tiles, the System group with temperature and IP (all of it is in Settings), a light mode, a separate overview of groups.

**Messages** (`core/watch.cpp`): made from the status that is read every five seconds. None about controllers in the first 20 seconds after sleep.

## 5. System settings

- If a service fails to open, hide that control. Never crash.
- Written with libnx and the documentation on switchbrew.org; what is documented nowhere is left to Nintendo's own screens.
- With parental controls on, HeliumNX asks for the PIN where the console would.
- Sysmodules: found in `/atmosphere/contents`, named by `toolbox.json`. A folder without `flags` or `toolbox.json` may be a game mod and is left out.
