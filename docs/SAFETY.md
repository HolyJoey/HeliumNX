# What HeliumNX writes and sends

## What it writes

Only `/switch/HeliumNX/` and `/config/HeliumNX/`, with seven exceptions:

- A launch with other cores or address space puts one `exefs.nsp` in a game's folder
  under `/atmosphere/contents/`, never over a mod, and removes it at that start.
  For an installed game it is `exefs/main.npdm`: the game's own program is not touched.
  If there is no `/atmosphere/contents/` yet, HeliumNX makes that folder, for this and for the HOME menu.
- "HeliumNX as the HOME menu" replaces the HOME menu's program. The old one is kept in
  `/config/HeliumNX/home/` and comes back when you turn it off, or by itself when HeliumNX
  fails to start twice. [To undo it on a PC](#put-the-home-menu-back-on-a-pc).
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

## Put the HOME menu back on a PC

Only needed if turning it off on the Switch does not work, and it did not come back by itself after two failed starts.

1. On the SD card, delete `exefs.nsp` in `/atmosphere/contents/0100000000001000/`.
2. If `/config/HeliumNX/home/` has a `previous.nsp`, move it to `/atmosphere/contents/0100000000001000/` and name it `exefs.nsp`.
3. If `/config/HeliumNX/home/` has a folder `previous-exefs`, move that to the same place and name it `exefs`.

## What goes over the internet

- **SteamGridDB**, with your own key: gets the names of your games (or the names you gave them), to find artwork. Off under Settings > Look. The key stays in `/config/HeliumNX/steamgriddb.txt`
- **GitHub and the HB App Store**, once a day, to look for updates, and when you press Connection test. Nothing about you or your apps is sent. Off under Settings > Updates
- **Nintendo**, only when you press "Look for an update" on a game's page

**Your phone** talks to the Switch over your own network, not the internet. That page is only there while its code is on the screen, at
an address that changes every time. It is not encrypted, so use a network you trust.
