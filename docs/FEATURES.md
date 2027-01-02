# Everything HeliumNX does

[Pictures of every screen](SCREENSHOTS.md) · [Back to the README](../README.md)

- [Home screen](#home-screen)
- [Artwork and backgrounds](#artwork-and-backgrounds)
- [Starting games and homebrew](#starting-games-and-homebrew)
- [Managing games](#managing-games)
- [Play time](#play-time)
- [Quick settings](#quick-settings)
- [Screenshots and your phone](#screenshots-and-your-phone)
- [File transfer: the SD card on your PC or phone](#file-transfer-the-sd-card-on-your-pc-or-phone)
- [NSP Installer](#nsp-installer)
- [Updates](#updates)
- [Messages](#messages)
- [Lock screen, backup and more](#lock-screen-backup-and-more)
- [The console's settings](#the-consoles-settings)

## Home screen

- Four styles: **Cinema**, **Skyline**, **Arcade** and **Stage**
- Every installed game and every homebrew in `/switch`, found by itself
- Tabs: Games, Homebrew, and groups of your own
- What you install shows up in its tab by itself, what you take off stays off (can be turned off)
- Groups: make, rename, move, remove; an empty group disappears
- Order: your own, last played first, most played first, or A to Z
- Give any app or forwarder another name (Launch options > Name); only HeliumNX shows it
- All apps: everything in one list, with search
- Hide apps from All apps; a "New" flag on what was just installed
- Buttons and touch, everywhere: + for Settings, R for Quick settings, X for the options of an app
- Sounds made for the speakers of the Switch when you move, open something or start a game, in three styles: Default, 8-bit and the softer Mellow; style, volume and on or off under Settings > Launcher
- Background music: three songs of HeliumNX (Float, 8-bit and Night Drive), or your own MP3s. One after another, shuffled, or one song that repeats. With its own volume, silent on the lock screen and while a game is open, and off with one setting, or with Y at the first start
- Your own songs come from your phone (Settings > Launcher > Your own music), or go into `/config/HeliumNX/music/` on the SD card
- An open game glows orange and says "Open"
- With [Greeny](https://github.com/JhondyDario/Greeny) on the SD card: how many of its achievements (trophy) and stamps (stamp) you have in the selected game
- Sharp on a TV: drawn in 1080p when the console is docked

## Artwork and backgrounds

- A background, cover and logo for every game from [SteamGridDB](https://www.steamgriddb.com), found by itself, with your own free key
- Kept on the SD card, so it is downloaded once
- Add the key by scanning a code with your phone, or type it on the Switch. A key from CardsNX or SwitchU is only used after you say yes
- Pick another background, cover, logo or icon per app
- Wrong game? Pick the right one from a list with the years, best match first, or search under another name ("Need for Speed Most Wanted 2005")
- With the Stage style, a picture of its own on the big card, apart from the background behind it
- Adjust a background: move it and zoom in, to choose the part you see
- Use a picture of your own for each of them, from the SD card or from your phone
- Have many pictures? Put them in `backgrounds`, `covers`, `logos` or `icons` in `/config/HeliumNX/pictures/`, and each choice shows its own folder
- Behind the home screen: the artwork of the game, a picture of your own, or a plain colour
- Blur (sharp, soft, strong or what suits the style) and darkness; a game without artwork gets a plain colour when blur is off

## Starting games and homebrew

- Homebrew with 3 or 4 CPU cores and a 32, 36 or 39-bit address space, without a forwarder
- Arguments for homebrew that asks for them
- The same for installed games, when HeliumNX is the HOME menu. A game keeps its own settings until you change them, and few games need or accept others
- A forwarder that does not say what it opens: pick its homebrew once, and it has these options too
- One choice per app: Normal, Full power (4 cores, 39-bit), its forwarder, or Custom. Start uses what you saved; "Only this once" leaves that as it is
- A port that comes with a forwarder of its own starts in that one, until you choose something else
- Games made with Carafe should start like normal games (not tried on a console yet)
- The launch options of an app list its forwarders and can delete them (the homebrew stays)
- Delete a homebrew, or its whole folder with everything in it: Options > Space and delete. It shows what goes and asks once more
- Choose the game such apps start in, or leave it automatic
- Go back to an open game, or close it (as the HOME menu)
- What you see when a game starts: Black bars, Full picture, From the cover, Zoom, or Off (Settings > Launcher > Starting a game)

## Managing games

- A page per game: version, size, updates, save data
- Move it between the console and the SD card
- Archive it (the icon and save data stay), or delete it; deleting asks first
- Look for an update, and see how far a download is; pause it or go on
- All games and apps by size, and how full the console and the SD card are

## Play time

Press your name at the top left of the home screen, then Play time.

- Play time on every game and homebrew; it stays when you delete a forwarder
- Most played, with the hours in all: of one user, or of everyone together. The time the console sleeps does not count
- Set the play time of a homebrew back to 0: press X on it in the list
- **Pick for me**: suggests a game you have not played yet, or not for long. Start it, or find another

## Quick settings

Press R on the home screen.

- Brightness and volume
- Wi-Fi, Bluetooth, NFC, vibration, automatic brightness, stay awake, controllers
- Motion and blur of HeliumNX itself
- File transfer, NSP Installer, Album
- **Music**: which song plays, pause and the next song. Press the bar for the music settings
- **Album** opens Nintendo's own album, with videos and deleting; a game stays open behind it
- Close the open app, sleep, restart, power off

## Screenshots and your phone

- The quick way: Quick settings > File transfer > Screenshots and clips to your phone
- In Settings > Look > Screenshots: those of the system that runs (emuMMC or sysMMC), one button for the other
- Full screen, and use one as your background
- Scan a code, or type the address, to:
  - watch screenshots and videos on your phone and save them there ([how it looks](SCREENSHOTS.md#play-time-and-pictures-with-a-phone))
  - send a picture back, as your background or as artwork for a game
- No app or account needed, and nothing goes over the internet
- **Report a problem** (Settings > Launcher): opens a form with your versions filled in, with the log and the newest crash report to save and add

## File transfer: the SD card on your PC or phone

Quick settings > File transfer. Two ways, both without a restart.

**Over Wi-Fi**

- Scan a code or type the address: the SD card opens in the browser of your phone or PC. Nothing to install
- Send files and whole folders, save files, make folders, rename and delete. It asks before it replaces or deletes something, and you can cancel what is being sent
- Save a whole folder, or everything you picked, as one zip. It is made while it is sent, so it needs no space on the SD card
- Files over 4 GB work too, and a short gap in the Wi-Fi does no harm
- Only on your own network, and only while that page is open on the Switch. The address is a new one each time
- Nothing inside `Nintendo` and `emuMMC` can be changed

**USB cable (MTP)**

- The whole SD card as a drive on your PC. The fastest way for big files
- The Switch stays awake while a PC is connected and the launcher is on the screen; after sleep the connection comes back, after a restart it is off
- USB 3 for homebrew: one switch, off by default, with a warning first (it can disturb Wi-Fi, Bluetooth and Mission Control) and a restart when you want it

## NSP Installer

Quick settings > NSP Installer. For games, updates and DLC you dumped or made yourself, as NSP or NSZ.

- **Over Wi-Fi**: scan a code or type the address, and drop the files on the page, from a phone or a PC. A short gap in the Wi-Fi does no harm
- **USB cable**: a drive called "Install NSP here" on your PC; copy the files to it
- As many files as you like, one after another, with the progress of each
- To the SD card or the console's memory
- Every part is checked while it comes in. What is damaged, not complete or stopped is removed again, and an old update stays until the new one is in place
- Only on your own network and only while its page is open. Nothing is downloaded from the internet
- Files are installed as they are: it changes nothing in them, adds no patches, and does not take game card images (XCI)

## Updates

- Looks once a day for a new HeliumNX, and says so at the top of the screen
- "What's new" shows what changes, before you install it and afterwards
- Newer versions of your homebrew in the HB App Store
- Installs only when you press Update, and checks the download first. An update of HeliumNX itself must carry the signature of HeliumNX, or it is not installed
- Never puts an older version of a homebrew over a newer one

## Messages

Short, at the top of the screen: a game card in or out, a download that is done or has no room, a low battery, a controller that is gone, a console update.

## Lock screen, backup and more

- The first start asks for a style and, if you want, the key for the artwork. A short tour then shows how it works; see it again under Settings > Launcher > Welcome tour
- Starts on its lock screen after a restart of the console and after sleep (can be turned off)
- The lock screen can have its own background: the same as the home screen, the artwork of the game or a picture of your own, blurred or not
- Opens with your games, or with another group you choose; after sleep you are back where you were
- Pick who is playing at the top left: games start as that user
- One Joy-Con held sideways is a controller of its own: press SL + SR on it. L + R on two of them makes a pair again
- When the launcher is not used, it dims (1 minute), locks (2 minutes) and goes to sleep (5 minutes later): good for an OLED screen. Each time can be changed or set to Never, and nothing of it happens in a game. With a PC connected it only dims
- The battery glows and shows a bolt while it charges
- Lock screen with clock, date and battery; the artwork of the open game behind it
- 12 or 24 hours, seconds, order of the date, °C or °F
- Back up and restore your home screen, settings and launch options
- Which sysmodules are there and which run (view only)
- Optional: HeliumNX as the HOME menu ([how to turn it on](../README.md#make-it-your-home-menu-optional)). The old one is kept and comes back when you turn it off
- [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap) shows HeliumNX too, when it is the HOME menu. By itself where Frame Tap is on, with "Stream the HOME menu" on in Frame Tap; can be turned off under Settings > Launcher. It only costs something while somebody watches

## The console's settings

What the console refuses is hidden. A few things open Nintendo's own screens.

| Page | What is in it |
|---|---|
| Internet | Wi-Fi, networks nearby, saved networks, add one by name, connection test, airplane mode, IP address, DNS, proxy with a login, MTU |
| Bluetooth | Headphones and speakers: search, connect, forget |
| Controllers | Vibration, NFC, Pro Controller over USB; pairing, button mapping and updates (Nintendo's screens) |
| Screen and TV | Brightness, automatic brightness, resolution, colour range, TV power, burn-in, finger or stylus, theme of Nintendo's screens |
| Sound | Volume of the speaker, headphones, Bluetooth and TV; stereo or surround; mute when unplugged; headphone limit |
| Sleep | When, on the console and on the TV; during videos; wake with the charger; Nintendo's lock screen; when HeliumNX dims, locks and sleeps; Wi-Fi off in sleep (as the HOME menu, not while charging) |
| Storage | Space, games by size with the mods and folder of each, downloads, save data, where screenshots go |
| Users | A page per person: play activity, profile, name, picture and account (Nintendo's screens) |
| Date and time | Clock over the internet, sync now with a time server (not Nintendo's; done by itself at the very first start when the date is wrong), time zone, date and time |
| System | Console name, language, region, USB keyboard, automatic game updates, news, battery percentage, versions, serial number (hidden until you press it), temperature |
