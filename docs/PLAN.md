# HolyLauncher: build plan

A light launcher for Switch that shows games and homebrew with their own artwork, in one of four styles. It was called TilesNX and looked like Windows 8 until 2026-12-23. Section 10 has the design as it is now; sections 1 to 6 are the history, and still right about launching, scanning and forwarders.

**It starts as a normal app.** HolyLauncher is one `.nro` that you open yourself. It does not become the default for anything, and a reboot always brings you back to CardsNX, unless you turn on "HolyLauncher as the HOME menu" in Settings.

Items marked **[verify]** are from general knowledge, not checked against current headers or hardware. Check each one before building on it.

## 0. Safety rules while testing

CardsNX replaces the HOME menu. HolyLauncher runs as an app on top of it, so the two do not need to touch.

**HolyLauncher may write only to** (the old `/config/TilesNX/` is only read, once, to take over the settings):

- `/switch/HolyLauncher/`
- `/config/HolyLauncher/`

**HolyLauncher must never touch:**

- `/atmosphere/` (CardsNX and your sysmodules live here)
- `/hbmenu.nro`
- `/switch/CardsNX/`, `/switch/SwitchU/` and `/config/CardsNX/`, `/config/SwitchU/`
- `/bootloader/`

**One exception, from M6 (decided 2026-12-23):** a launch with other CPU cores or address space (first 39-bit only, widened by the user the same day) may create `/atmosphere/contents/<program id>/exefs.nsp` for the program HolyLauncher is running in or for another installed game (never a forwarder), the way sphaira does. Only if no `exefs.nsp` is already there (never replace a mod), only for one launch, and HolyLauncher deletes it afterwards, including on its next start if a launch was interrupted. Nothing else under `/atmosphere/` is ever written.

**Second exception (asked for by the user, 2026-12-23): HolyLauncher as the HOME menu.** Only when the user turns it on in Settings, with a second press to confirm:

- `exefs.nsp` and `exefs/` in `/atmosphere/contents/0100000000001000/` move to `/config/HolyLauncher/home/`, and HolyLauncher's loader takes their place. Other files there are not touched.
- Off puts them back exactly. If another program was put there since, HolyLauncher leaves it alone.
- An install or undo that was cut off is put right on the next start of HolyLauncher (`repairHomeMenu`).
- The loader counts its starts, and HolyLauncher clears the count once it runs. After two failed starts, or if the `.nro` is gone, the loader puts the old HOME menu back and restarts the console.
- By hand, on a PC: delete `exefs.nsp` in that folder, then move `/config/HolyLauncher/home/previous.nsp` there as `exefs.nsp` (and `previous-exefs` as `exefs`).
- Tests: `tests/test_fs_guard.cpp`, `tests/test_home_loader.cpp`.

**Third exception (asked for by the user, 2026-12-23): USB 3 for homebrew.** Only when the user presses the switch in Settings > System: the line `usb30_force_enabled` under `[usb]` in `/atmosphere/config/system_settings.ini`. Every other line stays as it is; the file is created if it is missing. The file from before the last change is kept as `/config/HolyLauncher/atmosphere/system_settings.before.ini`. Atmosphère reads it at startup, so it needs a restart. A change that was cut off is finished on the next start of HolyLauncher (`repairUsb3`). Tests: `tests/test_fs_guard.cpp`.

**Fourth exception (asked for by the user, 2026-12-23): Connect to PC.** While the user has it on, a PC on the USB cable can read, add, replace, rename and delete anything on the SD card, like a USB drive. HolyLauncher does only what the PC asks (MTP, `source/core/mtp.cpp`, our own code) and never deletes the whole card. An upload goes to `/config/HolyLauncher/usb/` first and takes the place of the old file when it is complete, so a pulled cable leaves the old file. Off by default; the choice is kept. The USB port has one owner: it does not start while another app (CardsNX's own USB mode) has it. Tests: `tests/test_mtp.cpp`, and `tools/mtp_test.sh` with a real client on Linux.

**Fifth exception (allowed by the user, 2026-12-24): updating homebrew.** Only when the user presses Update on that app in Settings > Updates: its one `.nro` inside `/switch/` is replaced (`fs::replaceHomebrew`). It must be there already. Never in `/switch/CardsNX/` or `/switch/SwitchU/`, never `/hbmenu.nro`. The package must match the store's MD5 and hold nothing but the app; one with more files is left to the HB App Store. The new file is written next to the old one, read back, and then swapped in; a swap that was cut off is put right on the next start (`repairHomebrew`). Tests: `tests/test_fs_guard.cpp`, `tests/test_extras.cpp`.

The SteamGridDB key lives in `/config/HolyLauncher/steamgriddb.txt`. If that is missing, it is copied once from the settings of CardsNX or SwitchU (read only). Never logged, backed up or shipped.

Put this check in one file-writing function that everything uses, and test it on PC.

**To stop using it:** press `+`, or reboot. **To remove it:** delete the two HolyLauncher folders.

A reboot does not undo system settings. Brightness, volume and Wi-Fi changes made in HolyLauncher stay, as they would from the normal menu. Sysmodule toggles are read-only until M8 because they write to `/atmosphere/`.

## 1. Scope

**v1**

- Start screen: groups, four tile sizes, d-pad and touch, resize, unpin
- All apps: sort by name or type, filter, pin
- App details: path, version, author, pin, launch
- Launch any `.nro`
- Installed games: list them with their icons, launch them, pin them as tiles
- HOME Menu forwarders show as the homebrew they open: one entry, launched directly
- Launch options per app, saved, or used for one launch only (M3 stores them, M6 adds 4th core and 39-bit)
- Charms: brightness, volume, Wi-Fi, sleep, reboot
- Settings: sysmodule list (view only), system info
- Live tiles: SD space, temperature, IP address

**Later**

- 4th CPU core and 39-bit launches for homebrew, without a forwarder (M6)
- Making HolyLauncher the default (M8, only if you want it)
- Reboot to hekate, nxlink receiver (the lock screen is built, see the extras)
- HOME Menu forwarders: installing NSPs is still out of scope
- Update badges: needs a source of version data
- Per-game options such as Buckshot's 30 fps lock: the port must expose them first (section 8)

**Not planned**

- sys-clk controls
- (Replacing the HOME menu was here. The user asked for it on 2026-12-23; what is still missing is in `TODO.md`, section 4.)
- An Ultrahand on/off button. It is an overlay with its own button combo.
- Installing NSPs, or any store features

## 2. Stack

| Part | Choice | Why |
|---|---|---|
| Language | C++20, devkitA64, libnx | Standard Switch homebrew toolchain |
| Drawing | NanoVG on deko3d | Tiles are rectangles, text and images |
| UI toolkit | Own small one | The tile grid and motion are custom anyway |
| JSON | yyjson | Small C library |
| Images | stb_image | Decodes the JPEG icons in NROs |
| Compression | zlib (switch-zlib) | Game names in the NACP are deflate-compressed since HOS 21.0.0 |
| Font | Open Sans (OFL) in romfs | Same as the mockup. Fall back to the system shared font for CJK |
| Build | CMake with devkitPro's Switch toolchain | Same project can build the PC target |

**Fork sphaira or start fresh?** Start fresh, and read sphaira when stuck. It already solves many of these problems, but its UI is the part being replaced.

**Licence: GPL-3.0 (decided 2026-12-23).** Code may be adapted from sphaira (GPL-3.0). Each adapted file keeps a header naming the sphaira file it came from, and the README credits sphaira.

**Build a PC target from day one.** Put all system calls behind one interface, with a fake version for desktop. Layout and animation work then needs no SD card swaps.

## 3. Structure

```
HolyLauncher/
  CMakeLists.txt
  romfs/            fonts, glyphs, default start.json
  source/
    main.cpp        init, main loop, exit
    gfx/            deko3d setup, NanoVG, texture cache
    ui/             focus, animation, tile, toggle, slider, app bar
    screens/        start, apps, details, charms, settings
    core/           nro scanner, tile layout, config, launcher
    platform/
      platform.hpp  the interface
      nx/           libnx implementation
      pc/           fake data for desktop
  tests/            NRO parser and tile layout, run on PC
```

## 4. Core design

### Launching

To launch an app:

1. Save state (selected tile, scroll position).
2. Call `envSetNextLoad("sdmc:/switch/app/app.nro", argv)`.
3. Leave the main loop and shut everything down cleanly.

hbloader then loads the app. **When that app exits you land in your usual homebrew menu or CardsNX, not in HolyLauncher**, because HolyLauncher is not the default. Open HolyLauncher again to continue. Checked on the console (2026-12-23): opened from CardsNX's homebrew tab, HolyLauncher runs as an Application with full memory, and a homebrew launched from it returns to CardsNX when it exits.

- Path buffer is 512 bytes and argv is 2048. Reject anything longer.
- argv[0] must be the NRO path. Quote it, because paths can contain spaces.
- Check `envHasNextLoad()` first and show an error if it is false.

### Launching an installed game

1. Save state, then `appletRequestLaunchApplication(application_id, NULL)`.
2. Leave the main loop and exit cleanly. The system closes HolyLauncher and starts the game.

This works in application mode (how CardsNX opens homebrew, checked in M0) and, on 5.0.0+, in applet mode. If it fails, show the error and stay on Start.

### Launch options

Stored per app in `/config/HolyLauncher/options.json`, keyed by NRO path or application ID. The details page shows them, and X on a tile offers "Launch once with…", which uses the chosen options for that launch only and saves nothing.

- `args`: extra argv for homebrew
- `cores`: 3 (default) or 4. Homebrew only
- `addressSpace`: default or 39-bit. Homebrew only

Installed games always start with their own settings: the system does not allow changing them.

**How 4th core and 39-bit work (M6, adapted from sphaira's `owo.cpp` and `nro.cpp`).** A process's core mask and address space are fixed when it is created, so `envSetNextLoad` cannot change them. Instead:

1. Build an `exefs.nsp` holding hbl with a patched `main.npdm` (core mask, address space type).
2. Write `/config/HolyLauncher/launch/<program id>.cfg` (NRO path, argv, what to do on exit), then move the nsp to `/atmosphere/contents/<program id>/exefs.nsp`: the exception in section 0, made only by `fs::stageLaunchOverride` and, as the last step of closing, `fs::publishLaunchOverride`.
3. Restart the program with `appletRequestLaunchApplication(0, NULL)`. hbl deletes the nsp and the cfg before it starts the NRO.
4. If a launch was interrupted, HolyLauncher removes both on its next start (`fs::cleanLaunchOverrides`). Without the cfg, an `exefs.nsp` is not ours and stays.

Which program: the app HolyLauncher runs in, else the most recent installed game, first those that do not ask for a user; it must pass `fs::canHostLaunch`. Never a forwarder: those start only when "Start through the forwarder" is on (user's rule, 2026-12-23). The system counts the play time for the host game. Loose files in `/atmosphere/contents/<id>/exefs/` win over anything we put there, so a title with a loose `main` cannot be used. A lone `main.npdm` is fine when it asks for the same cores and address space.

The first version used sphaira's other method (program NCA and `lr` redirect). On console (2026-12-23) it opened GTA V: CardsNX runs homebrew in place of GTA V (`0100B00B51230000`, its automatic choice), and the GTA V port keeps its program as a loose `exefs/main`, which wins.

### Applet mode

Opened as an applet (from Album, and possibly from CardsNX **[verify]**), homebrew gets far less memory than when opened over a game. Large ports will fail there.

- Detect it with `appletGetAppletType()`.
- Show an "Applet mode" label on Start.
- Let an app be marked "needs full memory". Launching it in applet mode shows a message: hold R while opening a game.

HolyLauncher cannot switch modes itself in v1, so the mockup's "Full memory" idea is a warning, not a switch.

### Scanning

- Look for `/switch/*.nro` and `/switch/*/*.nro`.
- Read the header, then the `ASET` section for icon and NACP (name, author, version). `nro_icons.py` already has the working offsets.
- Treat every size and offset as untrusted: check them against the file size.
- Cache results in `/config/HolyLauncher/cache.json`, keyed on path, size and modified time.
- Scan on a worker thread. Show cached tiles immediately.
- Installed games: `nsListApplicationRecord`, then `nsGetApplicationControlData` for name, author, version and the JPEG icon. Cache like NROs, keyed on application ID and version.

### Forwarders

HOME Menu forwarders (sphaira's and other hbl ones) have application IDs starting with `05`. Each stores the NRO it opens in `romfs:/nextNroPath` inside its program NCA. HolyLauncher merges a forwarder with that NRO: one entry, launched directly through `envSetNextLoad` with HolyLauncher's own options, not through the forwarder.

Finding the target, in order:

1. From M6 (which brings NCA code and keys): read `nextNroPath` the way sphaira does (`exefs32.cpp` `ReadNextNroPath`).
2. Until then, and as a fallback: match by the NACP name. A forwarder that matches nothing stays a normal game entry.

Checked against libnx 4.12 headers (2026-12-23): `fsOpenFileSystemWithId` has no filesystem type for a program NCA's romfs, so the system's FS cannot read `nextNroPath` for us.

Cache the result keyed on application ID and version.

### Tile layout

- Base cell 70 px, gap 8 px, 6 rows
- Small 1x1, medium 2x2, wide 4x2, large 4x4
- Fill column by column, placing each tile in the first free spot. This matches the mockup's CSS `grid-auto-flow: column dense`.
- Focus moves to the nearest tile in the pressed direction. The mockup's `onKey` function has the scoring.

NRO icons are 256x256. On a large tile (304 px) they are scaled up slightly. On wide tiles, centre the icon on a solid colour taken from the icon instead of cropping it.

### Config: `/config/HolyLauncher/start.json`

```json
{
  "version": 1,
  "ground": "#03343b",
  "groups": [
    {
      "name": "Games",
      "tiles": [
        { "nro": "/switch/buckshot_roulette/<name>.nro", "size": "large" },
        { "game": "0100000000010000", "size": "medium" },
        { "builtin": "sdcard", "size": "wide" }
      ]
    }
  ]
}
```

Write to a temp file, then rename, so a crash cannot wipe the layout. If the JSON is broken, keep it as `.bak` and load the default.

### Light but good looking

These are targets to measure against, not measured results. Adjust them once M2 runs on the console.

| What | Target |
|---|---|
| `.nro` size | Under 5 MB, font included |
| Memory in use | Under 100 MB, so it is comfortable in applet mode |
| Open to usable Start screen | Under 1 second with a warm cache |
| Frame rate | 60 fps while scrolling, at stock clocks |
| Idle | No redraws when nothing changes |
| Background | Nothing keeps running after exit. No sysmodule |

**How it stays light**

- Draw only when something changes: input, an animation, a live tile or the clock. Otherwise wait for input.
- Draw only tiles on screen, plus one column either side.
- Load icons at the size they are shown. Drop the least recently used ones.
- Live tiles update every few seconds, and only when visible.
- Ship only the font weights used (300, 400, 600), cut down to the characters needed.
- No web views, video backgrounds, blur or particle effects.
- No new library without a reason written in the pull request.

**Where the looks come from**

- Exact spacing: 8 px gaps, 48 px between groups, and text on a shared baseline
- Large light text for titles, and few text sizes overall
- Flat, solid tile colours, with the real game icons as the only pictures
- One easing curve everywhere, `cubic-bezier(.1, .9, .2, 1)`, 150 to 350 ms
- Four motions only: tile press, launch splash, live tile slide, panel slide
- Focus is a clean 4 px white outline that moves instantly, so it never feels slow

If looks and speed conflict, input response wins: a button press must show a result on the next frame.

## 5. System features

| Feature | Likely API | Notes |
|---|---|---|
| Battery | `psmGetBatteryChargePercentage` | |
| Wi-Fi state, IP | `nifmGetInternetConnectionStatus`, `nifmGetCurrentIpAddress` | |
| Wi-Fi on/off | `nifmSetWirelessCommunicationEnabled` | **[verify]** needs the admin service type |
| Brightness | `lblSetCurrentBrightnessSetting` | **[verify]** turn off auto-brightness first |
| Volume | `audctl` | **[verify]** |
| Temperature | `ts` | **[verify]** calls differ between firmware versions |
| SD space | `statvfs("sdmc:/")` or `nsGetFreeSpaceSize` | |
| Firmware | `setsysGetFirmwareVersion` | |
| Atmosphère version, emuMMC | `splGetConfig` with Exosphere's extra items | **[verify]** |
| Installed games | `nsListApplicationRecord`, `nsGetApplicationControlData` | |
| Launch a game | `appletRequestLaunchApplication` | Application mode, or applet mode on 5.0.0+ |
| 4th core, 39-bit launch | one-start `exefs.nsp` override, patched NPDM | M6. No keys needed |
| Sysmodule running | `pmdmntGetProcessId` | |
| Sysmodule at boot | `/atmosphere/contents/<id>/flags/boot2.flag` | Read only until M8 |
| Sleep, reboot | `appletStartSleepSequence`, `spsm` | **[verify]** in applet mode |
| Reboot to hekate | Atmosphère's payload reboot | Later. **[verify]** behaviour differs on Mariko |

Rules:

- If a service fails to open, hide that control. Never crash.
- Poll slow values every few seconds on a worker thread, not every frame.
- List sysmodules by scanning `/atmosphere/contents`, reading `toolbox.json` for the name where it exists. Do not hardcode title IDs.
- Do not offer a toggle for a folder without a `flags` directory or `toolbox.json`: it may be a game mod.

## 6. Milestones

Each one ends with something that runs on the console.

### M0: Project boots
- [x] CMake builds `HolyLauncher.nro` and a PC binary
- [x] Teal screen, "Start" in Open Sans, `+` exits
- [x] Log to `/config/HolyLauncher/log.txt`

**Done when:** it opens and exits 20 times in a row without a crash.

### M1: Launch loop
- [x] Scanner and NRO parser, with tests for truncated and corrupt files
- [x] Installed games through `ns`
- [x] Forwarders merged with their NRO by name (exact path through the NCA comes with M6)
- [x] Plain text list of apps and games
- [x] Launch homebrew through `envSetNextLoad`, games through `appletRequestLaunchApplication`

- [x] Write guard from section 0, with tests

**Done when:**

- HolyLauncher opens from CardsNX's homebrew page and from your homebrew menu
- Buckshot, Naughty Bear and BO3 each launch from it
- An installed game launches from it
- A forwarder shows once, as its homebrew, and launches that NRO directly
- After a reboot, CardsNX is still your HOME menu and nothing outside the two HolyLauncher folders has changed

Do this before any visual work. It is the part that can sink the project.

### M2: Start screen
- [x] Tile grid, groups, horizontal scroll
- [x] Real icons through the texture cache
- [x] D-pad, stick and touch focus (a press selects the tile, lifting on it launches)
- [x] `start.json` load and save (plus `state.json` for the selection, `cache.json` and `icons/` for a fast start)

- [x] Debug overlay: frame time, memory, loaded icons (Minus)

**Done when:** it matches `2-start.png` with real icons and meets the targets in "Light but good looking", in applet mode too.

Checked on console 2026-12-23 (full memory, from CardsNX): first frame 70 ms with 29 tiles from the cache, frames 1-5 ms, heap 26 MB, 30 icons in 1.8 MB, touch fixed. Still to check: applet mode (opened from the Album).

### M3: Tile options and All apps
- [x] App bar: resize, unpin, reset, details (X on a tile, or hold it; also "Launch once" and "Forwarder")
- [x] All apps list, sort, filter with the system keyboard (L sort, R filter, Y pin, X details)
- [x] Details page
- [x] Launch options per app (args, plus "start through the forwarder"), saved, plus "Launch once with…"

**Done when:** changes survive a restart.

Checked on PC 2026-12-23: resize, unpin, reset (two presses), pin from All apps, options and layout reloaded after restart, Launch once leaves options.json untouched. Switch test after M5.

**[verify] resolved:** swkbd in libnx 4.12.0: `swkbdCreate`, `swkbdConfigMakePresetDefault`, `swkbdConfigSetGuideText`, `swkbdConfigSetInitialText`, `swkbdConfigSetStringLenMax`, `swkbdShow` (returns an error result when cancelled), `swkbdClose`.

### M4: Motion and live tiles
- [x] Tile press, launch splash, live tile slide
- [x] SD, temperature and IP tiles
- [x] Setting to turn motion off

Checked on PC 2026-12-23: the tile press sinks to 96% and comes back (100 ms), then the splash fades in over 350 ms in the tile's colour. Live tiles change face every 3.5 s with the mockup's rhythm, sliding over 350 ms on screen and swapping instantly off screen. Motion off: no slides or splash, and live tiles stay on their live face. Live tiles off: front faces only. The System group (SD card wide, Temperature, Network, Settings) is added to an existing start.json once (layout version 2). Built-in tiles open Settings and have no Details or Launch once.

### M5: Charms and Settings
- [x] Status bar and quick settings
- [x] Sysmodule list, view only
- [x] System info

**Done when:** every control works or hides itself, in both applet and full-memory mode.

Checked on PC 2026-12-23: R opens the charms (clock panel, Quick settings, charms bar). Brightness and volume sliders work with the D-pad (5% steps) and by dragging. Wi-Fi, Auto brightness, Motion and Live tiles toggles work; Motion and Live tiles are saved to settings.json and shown in Settings > Launcher. Sleep, and Reboot (needs a second press). Search opens All apps with the keyboard; More and Settings open Settings. With no system services (`LTNX_NO_SYSTEM=1`) only Motion and Live tiles remain. Settings shows sysmodules from `/atmosphere/contents` (exefs.nsp plus flags or toolbox.json; mods without either are left out) with their boot2.flag and running state, greyed switches, and System and Launcher tabs. Switch test still to do, in applet mode as well.

**[verify] resolved from libnx 4.12.0 headers:** temperature `tsOpenSession` + `tsSessionGetTemperature` (10.0.0+), else `tsGetTemperature`; brightness `lblGet/SetCurrentBrightnessSetting`, `lblIs/Enable/DisableAutoBrightnessControl`, `lblIsAmbientLightSensorAvailable`, `lblSaveCurrentSetting`; volume `audctlGetActiveOutputTarget`, `audctlGet/SetTargetVolume`, `audctlGetTargetVolumeMin/Max`; Wi-Fi `nifmSet/IsWirelessCommunicationEnabled` (needs the Admin service, falls back to User and hides the toggle); sleep `appletRequestToSleep` (Application, 10.0.0+) or `appletStartSleepSequence` (LibraryApplet, 15.0.0+); reboot `spsmShutdown(true)`, else `bpcRebootSystem`; firmware `setsysGetFirmwareVersion`; running state `pmdmntGetProcessId`.
**Still [verify] on console:** the Exosphère config items are not in libnx: 65000 (Atmosphère version) and 65007 (emuMMC) are taken from Atmosphère's sources.

### Extras added 2026-12-23 (user requests, PC-checked, console test pending)
- Settings > Personalize: 20 colours, 18 drawn wallpapers that follow the colour (Bands, Gradient, Aurora, Mountains, Low poly, ...), or a picture from `/config/HolyLauncher/backgrounds` (.jpg/.png, scaled to 1440x810, tinted, slight parallax). Saved in settings.json.
- Quick settings 3x3: Wi-Fi, Bluetooth (second press to turn off: wireless controllers drop), Auto light, NFC, Vibration, Stay awake (sleep timers to Never; old ones kept in settings.json and put back), Motion, Live tiles, Controllers (system applet). Buttons: Sleep, Reboot, Power off (second press). Each hides itself when the system refuses. **[verify]** on console that Bluetooth and NFC flags take effect without a reboot.
- Live faces for app tiles: play time and last played from `pdm:qry` for games; opens counted in history.json for homebrew.
- Footer hints on Start can be tapped.
- Lock screen from the mockup: once per console boot when turned on in Settings > Launcher (off by default), or by tapping the user's name. Any button, tap or swipe up opens Start. It protects nothing. Showing it after sleep is not built.
- Personalize: thumbnail gallery for patterns, pictures and the lock screen picture (`romfs/thumbs`, `tools/make_thumbs.py`).
- Pages slide and fade in (off with Motion); panels and highlights take shades of the chosen colour (`theme::tone`).
- Edit mode (Minus or the Edit hint on Start, `start_edit.cpp`): drag or A to move, corner buttons or X/Y to resize/remove, L adds tiles through All apps, R names the group. The debug overlay's Minus now works on the other pages only.
- Tile order in Personalize: My layout, Latest played, Most played. Sorts within groups when shown; start.json is never changed by it.
- Homebrew play time: HolyLauncher notes the start and, when it opens next, reads the system's focus log (`focusEvents`, `sessionSeconds`). **[verify]** on console. Time spent in the homebrew menu in the same session counts too.
- Start header: a generic user tile and the name instead of "Start" and the Switch profile picture; only applet mode is mentioned.
- 12 drawn scenes in the mockup's flat style, the first being its own lighthouse (`tools/make_scenes.py`, `tools/render_scenes.py`; art in `assets/scenes`).
- 21 built-in photos (`romfs/wallpapers`, 5 MB) from Wikimedia Commons, CC0 / CC BY / CC BY-SA; credits in `CREDITS.txt` and shown in Personalize. No Microsoft wallpapers.
- L on Start = App options (the app page); the Tile options item has the same name. Screen off was dropped so the grid is 3x3.
- Volume: a muted output reads as 0 (`audctlIsTargetMute`); it showed 7% (step 1 of 15). **[verify]** on console with the `nx: volume` log line.

### M6: 4th core and 39-bit launches
- [x] Adapt sphaira's NCA building and NPDM patch, with credit (`third_party/sphaira`, sphaira 1.1.5 commit 201445a; its hbl built by `tools/build_hbl.sh`)
- [x] ~~Find `prod.keys`~~ Not needed: the only key used, the NCA header key, is derived by the console through `spl` (as sphaira's `parse_keys(keys, false)`)
- [x] 39-bit launch, with or without the 4th core, through a one-start `exefs.nsp` (the `lr` redirect opened the host game)
- [x] 4th core without 39-bit, and the other address spaces: same method
- [x] Address space (default, 39, 36 or 32-bit) in the same patched `main.npdm`
- [x] Going back: `launch/host.json` remembers the app's own settings; a default launch from a 4-core process relaunches with them; Exit there goes to `/hbmenu.nro` (hbl would otherwise reopen HolyLauncher)
- [ ] Console test (below)

Renamed to HolyLauncher on 2026-12-23 (user's choice): `/switch/HolyLauncher/`, `/config/HolyLauncher/`.

**Done when:** a homebrew reports 4 cores and the chosen address space (log `svcGetInfo` from a small test NRO), the next normal launch is back to 3 cores, and nothing is left in `/atmosphere/contents`.

### M7: Release
- [ ] Check every target in "Light but good looking" again
- [ ] Test on emuMMC in handheld, docked and applet mode
- [ ] README with install and uninstall steps
- [ ] Zip that unpacks to the SD root

### M8: Make it the default (optional)
Only when you decide to. Two separate choices:

- [ ] **Homebrew menu:** an "Install as homebrew menu" button that backs up `/hbmenu.nro`, then copies HolyLauncher there. Launched apps then return to HolyLauncher. CardsNX stays your HOME menu. Add a matching "Undo" button.
- [ ] **Sysmodule toggles:** allow writing `boot2.flag`, behind a confirmation.

**Done when:** Undo puts the old file back exactly, checked by hash.

## 7. Risks

| Risk | What to do |
|---|---|
| A bad build locks you out | It cannot in M0 to M7: HolyLauncher is never loaded at boot. If it hangs, hold the power button and restart into CardsNX |
| Opening it under CardsNX crashes or runs out of memory | Test this in M0. If it fails, open HolyLauncher over a game with R held |
| Not exiting cleanly breaks the next app | Close every service, thread and GPU queue. Test launch and return repeatedly |
| Icons fill memory in applet mode | Limit the texture cache and load only what is near the screen |
| A 4th core or 39-bit launch fails halfway | Write files before redirecting, undo the redirect on failure, clean up leftovers on the next start (as sphaira does) |
| `prod.keys` missing or old | Hide the 4th core and 39-bit options and say why |
| Homebrew misbehaves on 4 cores | Core 3 is shared with the system: the option says so, and it is off by default |
| A firmware update breaks a service call | Feature checks, and hide on failure |
| Release contains someone else's artwork | Read icons from the user's own NROs at runtime. Ship none in the repo |
| "Windows 8" branding | Use your own name, logo and glyphs. Do not ship Segoe UI |

## 8. Optional: options for your own ports

Since you control the ports, HolyLauncher can read a small file next to the NRO:

```json
{
  "tilesnx": 1,
  "needsFullMemory": true,
  "options": [
    { "key": "lock30", "label": "Lock to 30 fps", "type": "bool", "default": true }
  ]
}
```

HolyLauncher shows these as switches and passes them as arguments, for example `--lock30=1`. Each port then needs a few lines to read them. Any port without the file just gets a normal details page.

## 9. Start here

1. Install devkitPro, then: `sudo dkp-pacman -S switch-dev deko3d switch-cmake switch-glm`
2. Build and run a deko3d example from `switch-examples` on the console.
3. Copy test builds to `/switch/HolyLauncher/HolyLauncher.nro`, or send them with nxlink.
4. Create the repo with this file and the mockup in `docs/`.
5. Do M0, then M1.

Prompt for Claude Code:

> Read docs/PLAN.md. Build milestone M0 only. Keep it lightweight: follow the targets in "Light but good looking" and add no extra libraries. Follow the safety rules in section 0: this is a normal .nro and must not touch /atmosphere, /hbmenu.nro or anything from CardsNX. Resolve any [verify] item you touch by reading the installed libnx headers, and tell me what you found. Stop when it builds, and give me the steps to test it on my Switch.

## 10. The design since 2026-12-23

**Principle:** the artwork brings the colour, so everything else is white on near-black (`ui/theme.hpp`). One font, Figtree. Rounded shapes, one white ring for the focus.

**Home screen** (`screens/home_screen.cpp`): a tab per group, ZL and ZR between them, and "Recent" first. Four styles, `AppSettings::style`:

| Style | Layout |
|---|---|
| Cinema | Sharp background, logo and buttons at the left, covers along the bottom |
| Skyline | Icons along the top, logo, then cards for play time, version (homebrew: how it starts) and size |
| Arcade | Blurred background, a grid of covers, a rail at the left |
| Stage | One large card in the middle, shortcuts under it |

All four share the input, the tabs and the options panel (X). A style only draws and says where things are, so a new one is one more `draw` function.

**Edit** (`arrange_screen.cpp`) is the same for all styles: the groups below each other, pick up and put down. Also a new group, rename, remove, and the order (ZR); an app put down by hand switches to "My own order". The options panel (X) can move an app to another group too. A group exists only while it has an app.

**Size** (`core/space.cpp`), on Skyline: games ask the system, homebrew adds up its folder on a worker thread, once per app and only for the selected one.

 **All apps** is a cover grid. **Launch options**, **Artwork and icon** and **Settings** show the app's background, strongly blurred.

**Artwork** (`core/art.cpp`): one background, cover and logo per app from SteamGridDB, by itself, one app at a time, what was played last first. Shrunk to 1280x720, 304x456 and 640x260 before it is saved in `/config/HolyLauncher/art`, so showing it is cheap. The index `art.json` says what was tried; nothing found is tried again after 30 days. "Again" keeps the old pictures until new ones are there. Homebrew without a forwarder only gets art when its name is exactly that of a game (or a long name is part of one). What the user picks is in `apps.json` and wins.

**Backgrounds** (`ui/background.cpp`): sharp, soft or strong blur (made once on the CPU at 160 pixels wide, not every frame), or a picture of the user's own, or plain. No wallpapers come with it. A selection that only passes by loads nothing: the background waits 140 ms.

**Lock screen** (`lock_screen.cpp`): the background of the home screen, blurred; with a game open, that game's artwork as it is.

**Updates** (`core/updates.cpp`): once per calendar day, when there is a connection. HolyLauncher: `releases/latest` of the GitHub repo, an asset named `HolyLauncher.nro` with GitHub's SHA-256. It is downloaded next to the old one, checked, and swapped in; the old one goes at the next start. This needs a public repo: a private one answers 404, "no release". To release: raise `VERSION` in CMakeLists.txt, tag `v<version>`, attach the .nro. Homebrew: the HB App Store's list, by path or by file name and title; what the store noted about its own installs wins. Versions that cannot be compared count as no update. Installing one is the fifth exception in section 0.

**Screenshots** (`core/screenshots.cpp`): read only, from `Nintendo/Album` or the folder `nintendo_path` in `/emuMMC/emummc.ini` names. The running system's first.

**Left out on purpose:** tile sizes and colours, live tiles, the System group with temperature and IP (all of it is in Settings), a light mode, a separate overview of groups.
