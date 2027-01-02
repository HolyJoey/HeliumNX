# Credits

HeliumNX is made by [HolyJoey](https://github.com/HolyJoey) and stands on the work of the people below. Thank you!

HeliumNX itself is Copyright © 2026 HolyJoey, under the [GPL-3.0](LICENSE). The parts below keep their own makers and licences.

The full licence texts are in `romfs/licenses`, so they are also inside `HeliumNX.nro`.

## Code in HeliumNX

| Project | By | Licence | Used for |
|---|---|---|---|
| [sphaira](https://github.com/ITotalJustice/sphaira) | ITotalJustice, NaGaa95 and contributors | GPL-3.0 | Starting homebrew with 4 cores or another address space, reading newer game names, and how the console wants packages installed (`install_nx.cpp`, written for HeliumNX after its yati). Adapted; its program builder is itself based on hacbrewpack and yati. What was changed: `third_party/sphaira/VENDORED.txt` |
| [nx-hbloader](https://github.com/switchbrew/nx-hbloader) | nx-hbloader Authors (switchbrew) | ISC | The loader that starts homebrew, by way of sphaira. Adapted |
| [nanovg-deko3d](https://github.com/Adubbz/nanovg-deko3d) | Adubbz | zlib | Drawing on the Switch. Changed, see `third_party/nanovg-deko3d/VENDORED.txt` |
| [NanoVG](https://github.com/memononen/nanovg) and fontstash | Mikko Mononen | zlib | Drawing and text |
| deko3d sample framework | fincs, with a tree based on mtheall's work | zlib | Graphics memory |
| [stb_image, stb_image_write, stb_truetype](https://github.com/nothings/stb) | Sean Barrett and contributors | MIT or public domain | Pictures and fonts |
| [yyjson](https://github.com/ibireme/yyjson) | YaoYuan (ibireme) | MIT | Settings files |
| [Monocypher](https://monocypher.org) | Loup Vaillant and contributors | BSD-2-Clause or CC0 | Checking the signature of updates |
| [minimp3](https://github.com/lieff/minimp3) | lieff and contributors | CC0-1.0 | Playing MP3 files |
| [QR Code generator](https://www.nayuki.io/page/qr-code-generator-library) | Project Nayuki | MIT | The code to scan with a phone |

## Libraries linked in

| Project | By | Licence |
|---|---|---|
| [libnx](https://github.com/switchbrew/libnx) | libnx Authors (switchbrew) | ISC |
| [deko3d](https://github.com/devkitPro/deko3d) | fincs | zlib |
| [GLM](https://github.com/g-truc/glm) | G-Truc Creation | MIT |
| [zlib](https://zlib.net) | Jean-loup Gailly and Mark Adler | zlib |
| [zstd](https://github.com/facebook/zstd) | Yann Collet, Meta and contributors | BSD |
| [curl](https://curl.se) | Daniel Stenberg and contributors | curl |

The PC build uses [GLFW](https://www.glfw.org) (zlib). Everything is built with [devkitPro](https://devkitpro.org)'s devkitA64.

## Pictures and fonts

- **Font:** [Figtree](https://github.com/erikdkennedy/figtree) by Erik Kennedy and The Figtree Project Authors, SIL Open Font License 1.1 (`romfs/fonts/OFL.txt`), cut down with `tools/make_fonts.py`.
- **Cyrillic fallback font:** [Noto Sans](https://github.com/notofonts/latin-greek-cyrillic) by Google, SIL Open Font License 1.1 (`romfs/fonts/NotoSans-OFL.txt`), subsetted as `romfs/fonts/NotoSans-Cyrillic.ttf`.
- **Artwork of games:** [SteamGridDB](https://www.steamgriddb.com) and the artists who share their work there. None are included in HeliumNX.
- **Homebrew icons in the pictures:** from the apps themselves, by way of the [Homebrew App Store](https://hb-app.store); each belongs to its maker.
- **Pictures in the README:** artwork of the games shown, by way of SteamGridDB. It belongs to the owners of those games and to the artists, and is not covered by HeliumNX's licence.

- **Music and sounds:** Float, 8-bit and Night Drive, and the Mellow sound effects, were made for HeliumNX.

## Services

- **Homebrew updates:** the package list of the [Homebrew App Store](https://hb-app.store) by ForTheUsers.

## Thanks to

- [alessandromrc](https://github.com/alessandromrc): made the sound effects (Default and 8-bit), read the code and suggested improvements to it

## Learned from

No code was copied from these:

- [switchbrew.org](https://switchbrew.org): documentation of the Switch's system services
- [nsz](https://github.com/nicoboss/nsz) by nicoboss and contributors: the format of compressed packages
- [CyberFoil](https://github.com/luketanti/CyberFoil), from Awoo Installer and Tinfoil by Adubbz: how it cleans up after an install that fails
- [uLaunch](https://github.com/XorTroll/uLaunch) by XorTroll: read to learn how a HOME menu starts games, makes their save data and answers the system
- [CardsNX](https://github.com/ad3333m/CardsNX) by ad3333m: the HOME menu HeliumNX was made to run on, and the example for pictures from SteamGridDB
- [fefw](https://github.com/vexcited/fefw) by vexcited and [Eden](https://github.com/eden-emulator/mirror): how the console describes the Wi-Fi networks it finds
- [NXShare](https://github.com/musebrot1/NXShare) by musebrot1 and [ShareNX](https://github.com/HookedBehemoth/ShareNX) by HookedBehemoth: other ways to get screenshots off the console
- [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap) by TomasUribe: how it finds the picture of the HOME menu
- [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere): the custom firmware that makes all of this possible

## Not affiliated

HeliumNX is a fan project. It is not made, approved or supported by Nintendo or SteamGridDB. Names and trademarks belong to their owners.
