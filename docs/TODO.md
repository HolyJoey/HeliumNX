# TilesNX to-do

Agreed with the user 2026-12-23. Nothing here is started yet: waiting for the user's go-ahead and two answers (tappable hints, host game setting).

## 1. Fixes (all approved)
- [ ] Wrong icons: picture slot bookkeeping in `dk_renderer.cpp` (`m_last_image_descriptor` must never go down), with a test
- [ ] Default launch from a 4-core app must stay a normal launch (use the host's own core count), with a test
- [ ] Damaged `history.json` / `settings.json`: keep a `.bak` instead of overwriting
- [ ] New pins must not land in System after Games or Homebrew is renamed
- [ ] Power off and Bluetooth confirmations reset when the focus moves away
- [ ] Triangles and Dots wallpapers: fill the whole 1440 px width
- [ ] Play time on newly pinned tiles straight away
- [ ] Check that the NRO still exists before launching it, with a clear message
- [ ] Subtract special-launch time from the host game in TilesNX's own numbers
- [ ] Show a message on the next start when a special launch failed at the last step
- [ ] Failed launches do not count as opened
- [ ] Brightness slider: save once, when released
- [ ] Match forwarders by the NRO path inside them, not only by name

## 2. Improvements
- [ ] ZL/ZR jump between groups (approved)
- [ ] Remove leftover test logging and the Screen off code (approved)
- [ ] Update the README (approved)
- [ ] First commit, then push to a PRIVATE GitHub repo as HolyJoey; create it if missing (approved; noreply email, no Claude lines, check for keys and personal data first)
- [ ] Button hints at the bottom tappable on every page (question open)
- [ ] Choose the host game for special launches: Automatic, or a fixed game (question open)

## 3. Additions
- [ ] Zoomed-out view of all groups, and moving whole groups in it: right stick click or pinch, A picks a group up, B goes back (approved)
- [ ] Tile pictures from SteamGridDB, as CardsNX does; own picture and colour per tile
      Key: read from the user's own CardsNX config, read only. Never in the code, the repo, the log or a release
- [ ] Settings: back up and restore the layout, locally on the SD (`/config/TilesNX/backups`)
- [ ] Settings: clock style (24-hour or 12-hour, date, seconds)
- [ ] Return to TilesNX after a special launch closes, instead of CardsNX (approved)
- [ ] Hide apps; "New" badge on new apps (approved)

## 4. Later: when TilesNX replaces the HOME menu
- [ ] Lock screen after sleep
- [ ] All the settings the console itself has, written ourselves (no copied code; CardsNX only as a reference for what is needed).
      Check each against libnx first. Hide what the system refuses; open the system's own screen where that is the only way.
  - [ ] Internet: scan, join, forget networks; IP, DNS, proxy, MTU; connection test; airplane mode
  - [ ] Bluetooth: audio devices, pair and remove
  - [ ] Controllers and sensors: pair, order, find, update, calibrate sticks and motion, button mapping, vibration, Pro Controller wired
  - [ ] Screen: brightness, auto-brightness, console colour theme
  - [ ] TV: resolution, RGB range, sound (stereo/surround), match TV power, screen burn-in reduction
  - [ ] Sound: volume per output, headphone limit, mono
  - [ ] Sleep: handheld and docked times, media playback, wake on AC
  - [ ] Users: add, edit, picture, remove, link account, play activity
  - [ ] Data: storage per game, move between console and SD, archive, delete, saves, screenshots and video
  - [ ] Notifications
  - [ ] amiibo and NFC
  - [ ] System: name, language, region, date, time zone, internet clock, battery %, keyboards, serial number, firmware, licences
  - [ ] Console lock PIN and parental controls: see what is possible; never bypass them
  - [ ] Dangerous, with a clear confirmation or left to the system: factory reset, format SD, initialise cache

## Not wanted
- Per-port options such as a 30 fps lock (user, 2026-12-23)

## Console tests still open
- [ ] 4-core/39-bit launches (BO3, Naughty Bear), applet mode, homebrew play time, lock screen, edit mode, Bluetooth/NFC
