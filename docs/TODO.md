# HolyLauncher to-do

Agreed with the user 2026-12-23. Sections 1 to 3 are built and tested on PC (some of it, such as tile colours and the zoomed-out view, went away again with the new look); the console tests are at the end.

## 1. Fixes (all approved)
- [x] Wrong icons: picture slot bookkeeping in `dk_renderer.cpp` (`m_last_image_descriptor` must never go down), with a test
- [x] Default launch from a 4-core app must stay a normal launch (use the host's own core count), with a test
- [x] Damaged `history.json` / `settings.json`: keep a `.bak` instead of overwriting
- [x] New pins must not land in System after Games or Homebrew is renamed
- [x] Power off and Bluetooth confirmations reset when the focus moves away
- [x] Triangles and Dots wallpapers: fill the whole 1440 px width
- [x] Play time on newly pinned tiles straight away
- [x] Check that the NRO still exists before launching it, with a clear message
- [x] Subtract special-launch time from the host game in HolyLauncher's own numbers
- [x] Show a message on the next start when a special launch failed at the last step
- [x] Failed launches do not count as opened
- [x] Brightness slider: save once, when released
- [x] Match forwarders by the NRO path inside them, not only by name

## 2. Improvements
- [x] ZL/ZR jump between groups (approved)
- [x] Remove leftover test logging and the Screen off code (approved)
- [x] Update the README (approved)
- [x] First commit, then push to a PRIVATE GitHub repo as HolyJoey; create it if missing (approved; noreply email, no Claude lines, check for keys and personal data first)
- [x] Button hints at the bottom tappable on every page (approved)
- [x] Choose the host game for special launches: Automatic, or a fixed game (approved)

## 3. Additions
- [x] Zoomed-out view of all groups, and moving whole groups in it: right stick click or pinch, A picks a group up, B goes back (approved)
- [x] Tile pictures from SteamGridDB, as CardsNX does; own picture and colour per tile
- [x] More tile pictures: the right game by name, icons and posters too, previews keep loading after a pick, no pictures of other apps
- [x] New groups ask for a name; no name is fine; tap a name in edit mode to change it
- [x] Quick settings without the double "More" and "Start" buttons; moving a tile sideways never gets stuck
- [x] Start opens at the left; only back from an app where you were
- [x] Every SteamGridDB picture: all pages, icons, banners, wide art, logos and other editions; previews load while scrolling
- [x] "Charms" is now "Quick settings"; labels in one order: page left, selected tile right, A last
- [x] Dark mode for Settings; L, R, ZL and ZR drawn as bumpers
      Key: read from the user's own CardsNX config, read only. Never in the code, the repo, the log or a release
- [x] Settings: back up and restore the layout, locally on the SD (`/config/HolyLauncher/backups`)
- [x] Settings: clock style (24-hour or 12-hour, date, seconds)
- [x] Return to HolyLauncher after a special launch closes, instead of CardsNX (approved)
- [x] Hide apps; "New" badge on new apps (approved)
- [x] Close open games and apps: from the tile options and the charms panel
- [x] Settings > Launcher > "HolyLauncher as the HOME menu (always on)": keeps the old HOME menu, exact undo, puts the old one back by itself after two failed starts
- [x] SonarQube check, all findings fixed. The local edition cannot read C++, so clang-tidy and cppcheck covered the code that builds on PC

## 4. Later: when HolyLauncher replaces the HOME menu
- [x] Lock screen after sleep (as the HOME menu)
- [x] All the settings the console itself has, written ourselves (no copied code; CardsNX only as a reference for what is needed).
      Check each against libnx first. Hide what the system refuses; open the system's own screen where that is the only way.
      Done below means built and tested on PC; none of it has run on a console yet.
  - [x] Internet: Wi-Fi, connection details, DNS, MTU, add a network by name, forget one, Nintendo's network screen when offline
  - [x] Internet: proxy, connection test (GitHub and the HB App Store, not Nintendo), airplane mode
  - [x] Bluetooth audio: search, pair, connect, disconnect, remove
  - [x] Controllers: pair and order, button mapping, update (Nintendo's screens), vibration, wired Pro Controller, blink its light, NFC
  - [x] Screen and TV: brightness, automatic, colours of Nintendo's screens, touch mode, resolution, RGB range, TV power, burn-in
  - [x] Sound: volume per output, TV stereo/surround/mono, mute on unplug
  - [x] Sound: headphone limit
  - [x] Sleep: handheld and TV times, media playback, wake on charger, Nintendo's lock screen
  - [x] Users: add, name, picture, link account (Nintendo's screens)
  - [x] Users: play activity, user page and friends
  - [x] Storage: console and SD card, size per game, where screenshots go
  - [x] Storage: a page per game to move it between console and SD, archive or delete it, and delete its save data; deleting asks first
  - [x] Notifications for downloads and news, automatic updates
  - [x] System: name, language, region, date, time zone, internet clock, battery %, serial number, firmware
  - [x] System: USB keyboard layout, Nintendo's user agreement
  - [x] Parental controls: set, change and unlock with Nintendo's PIN screens. HolyLauncher asks the PIN itself for games above the age limit (as the HOME menu),
        deleting, clock, region and loud headphones

- [x] What was still missing for a full HOME replacement (review of 2026-12-23):
  - [x] Album (the Screenshots page), and the user's own page
  - [x] Wi-Fi: join a network with the system's screen
  - [x] Game updates: say when a game needs one; downloads and their progress
  - [x] Game cards: show the inserted card, and say when it is removed
  - [x] New users, console update messages
  - [x] Messages for low battery, a removed SD card and controllers that disconnect
  - [x] Picture of the paused game behind its tile

Left to Nintendo's settings, or not possible:
- List of networks nearby: the console's scan data is documented nowhere. Add one by name, or use Nintendo's network screen
- Calibrating sticks and motion: the commands are not documented and they write into the controllers
- Removing a user, factory reset, format SD, initialise cache: cannot be undone, and cannot be tested safely
- Console lock PIN: its commands are not documented
- First start of a new console: done before Atmosphère is ever on it
- Turning sysmodules on and off: view only until M8, it writes to `/atmosphere/`

- [x] USB 3 for homebrew on or off, in Settings > System, with a restart button after a change (asked for by the user, 2026-12-23)
- [x] Connect to PC: the SD card over USB while HolyLauncher runs, in Quick settings and Settings > Storage (asked for by the user, 2026-12-23)
- [x] The new look: HolyLauncher with four styles, artwork from SteamGridDB, sharp or blurred backgrounds (2026-12-23, PLAN section 10)

## Not wanted
- Per-port options such as a 30 fps lock (user, 2026-12-23)
- eShop, news, Mii editor and amiibo screens (user, 2026-12-24)

## Console tests still open
- [x] 4-core/39-bit launches work on the console (confirmed by the user, 2026-12-23)
- [ ] Coming back to HolyLauncher after such a launch; closing a game (applet mode)
- [ ] The new look: all four styles, scrolling with buttons and fingers, how smooth it is, memory after a while (right stick click shows both)
- [ ] Settings taken over from TilesNX; artwork downloads on the console's Wi-Fi, also while a game is started
- [ ] SteamGridDB pictures, brightness kept after a restart
- [ ] HolyLauncher as the HOME menu, last and with a backup of the SD: start a game with and without a user, HOME button both ways, sleep and wake,
      close a game, a homebrew, power off and restart from the power menu, switch it off again
- [ ] USB 3 for homebrew: switch on, Restart the console now, the row says On; other lines in system_settings.ini unchanged
- [ ] Connect to PC: on with and without a cable, copy a big file both ways, replace HolyLauncher.nro, pull the cable halfway, HOME button
      during a copy, sleep, off and on again; the message while CardsNX's USB mode is on; Windows and Linux; USB 2 and 3
- [ ] Every page of the console's settings, first the harmless ones (sound, screen, sleep), then a network and Bluetooth
- [ ] Applet mode, homebrew play time, lock screen, edit mode, Bluetooth/NFC
- [ ] Updates: HolyLauncher's own (needs a public release first) and a homebrew's; screenshots of the emuMMC; groups and order
- [ ] A game's page: sizes, save data, look for an update. Then with a small game that can be missed: move, archive, delete
- [ ] A running download: progress, pause, go on, the message when it is done; whether the numbers match Nintendo's
- [ ] Messages: game card in and out, controller off, low battery, SD card out (last), and none of them after sleep without a reason
- [ ] Picture of the paused game; airplane mode on and off; connection test; proxy; headphone limit; USB keyboard layout
- [ ] Parental controls: the PIN before a game above the age limit, before deleting, and that a wrong PIN stops it
