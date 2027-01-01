# Build HeliumNX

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

## Speed and memory

- Pictures are shrunk once, to the size they are shown in, so they load fast and stay small: about 0.25 MB per game on the SD card
- At most 48 MB of pictures in memory; the ones not used for longest go first
- The screen is only drawn when something changes, and all loading happens on other CPU cores
