# Credits

HolyLauncher is made by [HolyJoey](https://github.com/HolyJoey) and stands on the work of the people below. Thank you!

The full licence texts are in `romfs/licenses`, so they are also inside `HolyLauncher.nro`.

## Code in HolyLauncher

| Project | By | Licence | Used for |
|---|---|---|---|
| [sphaira](https://github.com/ITotalJustice/sphaira) | ITotalJustice, NaGaa95 and contributors | GPL-3.0 | Starting homebrew with 4 cores or another address space, reading newer game names. Adapted; its program builder is itself based on hacbrewpack and yati |
| [nx-hbloader](https://github.com/switchbrew/nx-hbloader) | nx-hbloader Authors (switchbrew) | ISC | The loader that starts homebrew, by way of sphaira. Adapted |
| [nanovg-deko3d](https://github.com/Adubbz/nanovg-deko3d) | Adubbz | zlib | Drawing on the Switch. Changed, see `third_party/nanovg-deko3d/VENDORED.txt` |
| [NanoVG](https://github.com/memononen/nanovg) and fontstash | Mikko Mononen | zlib | Drawing and text |
| deko3d sample framework | fincs, with a tree based on mtheall's work | zlib | Graphics memory |
| [stb_image, stb_image_write, stb_truetype](https://github.com/nothings/stb) | Sean Barrett and contributors | MIT or public domain | Pictures and fonts |
| [yyjson](https://github.com/ibireme/yyjson) | YaoYuan (ibireme) | MIT | Settings files |

## Libraries linked in

| Project | By | Licence |
|---|---|---|
| [libnx](https://github.com/switchbrew/libnx) | libnx Authors (switchbrew) | ISC |
| [deko3d](https://github.com/devkitPro/deko3d) | fincs | zlib |
| [GLM](https://github.com/g-truc/glm) | G-Truc Creation | MIT |
| [zlib](https://zlib.net) | Jean-loup Gailly and Mark Adler | zlib |
| [curl](https://curl.se) | Daniel Stenberg and contributors | curl |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | Mbed TLS contributors | Apache-2.0 or GPL-2.0-or-later |

The PC build uses [GLFW](https://www.glfw.org) (zlib). Everything is built with [devkitPro](https://devkitpro.org)'s devkitA64.

## Pictures and fonts

- **Photos:** 21 photos from Wikimedia Commons, cropped and resized. Each keeps its own licence (CC BY-SA, CC BY or CC0); photographer, licence and source of every one are in [`romfs/wallpapers/CREDITS.txt`](romfs/wallpapers/CREDITS.txt).
  By Gordon Leggett, Ansgar Koreng, Richard Bartz, Diego Delso, Antoine Lamielle, Maxime Raynal, Wilnel José Verdú Guerrero, Vyacheslav Argenberg, Didier Baertschiger, Ximonic (Simo Räsänen), Chensiyuan, Jakub Fryš, Tyler Cipriani, Diliff, Basile Morin, Martin Falbisoner and David Marcu.
- **Drawn wallpapers:** made for HolyLauncher with `tools/make_scenes.py`.
- **Font:** [Figtree](https://github.com/erikdkennedy/figtree) by Erik Kennedy and The Figtree Project Authors, SIL Open Font License 1.1 (`romfs/fonts/OFL.txt`), cut down with `tools/make_fonts.py`.
- **Artwork of games:** [SteamGridDB](https://www.steamgriddb.com) and the artists who share their work there. None are included in HolyLauncher.
- **Homebrew icons in the pictures:** from the apps themselves, by way of the [Homebrew App Store](https://hb-app.store); each belongs to its maker.
- **Pictures in the README:** artwork of the games shown, by way of SteamGridDB. It belongs to the owners of those games and to the artists, and is not covered by HolyLauncher's licence.

## Learned from

No code was copied from these:

- [switchbrew.org](https://switchbrew.org): documentation of the Switch's system services
- [uLaunch](https://github.com/XorTroll/uLaunch) by XorTroll: read to learn how a HOME menu starts games, makes their save data and answers the system
- [CardsNX](https://github.com/ad3333m/CardsNX) by ad3333m: the HOME menu HolyLauncher was made to run on, and the example for pictures from SteamGridDB
- [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere): the custom firmware that makes all of this possible

## Not affiliated

HolyLauncher is a fan project. It is not made, approved or supported by Nintendo or SteamGridDB. Names and trademarks belong to their owners.
