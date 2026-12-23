// Colours, fonts and sizes from docs/tilesnx-mockup.html (1280x720, so px map 1:1).
#pragma once

#include <nanovg.h>

namespace ltnx::theme {

// The background colour: the mockup's teal unless the user picked another
// (Settings > Personalize). setGround() is called on the main thread only.
inline NVGcolor& groundRef() {
    static NVGcolor c = nvgRGB(0x03, 0x34, 0x3b);
    return c;
}
inline NVGcolor ground() { return groundRef(); }
inline void setGround(NVGcolor c) { groundRef() = c; }
// Shades of the chosen colour for panels and highlights, as Windows 8 does. With
// the mockup's teal they are the mockup's exact colours.
inline NVGcolor tone(NVGcolor mockup, float lightness, float maxSat) {
    const NVGcolor g = ground(), d = nvgRGB(0x03, 0x34, 0x3b);
    if (g.r == d.r && g.g == d.g && g.b == d.b) return mockup;
    const float hi = g.r > g.g ? (g.r > g.b ? g.r : g.b) : (g.g > g.b ? g.g : g.b);
    const float lo = g.r < g.g ? (g.r < g.b ? g.r : g.b) : (g.g < g.b ? g.g : g.b);
    const float c = hi - lo, sum = hi + lo;
    if (c < 0.01f) return nvgHSL(0, 0, lightness);  // a grey
    float h = hi == g.r ? (g.g - g.b) / c : hi == g.g ? 2 + (g.b - g.r) / c : 4 + (g.r - g.g) / c;
    if (h < 0) h += 6;
    const float s = c / (sum < 1 ? sum : 2 - sum);
    return nvgHSL(h / 6, s < maxSat ? s : maxSat, lightness);
}
inline NVGcolor bar() { return tone(nvgRGB(0x02, 0x19, 0x1d), 0.06f, 0.8f); }        // Tile options bar
inline NVGcolor deep() { return tone(nvgRGB(0x03, 0x34, 0x3b), 0.12f, 0.8f); }       // dark buttons, page sidebar
inline NVGcolor panel() { return tone(nvgRGB(0x07, 0x50, 0x58), 0.20f, 0.75f); }     // charms panel
inline NVGcolor chosen() { return tone(nvgRGB(0x0b, 0x71, 0x6c), 0.32f, 0.7f); }     // selected section, switches
inline NVGcolor track() { return tone(nvgRGB(0x5d, 0x8a, 0x8d), 0.46f, 0.25f); }     // slider track
inline NVGcolor highlight() { return tone(nvgRGB(0x8f, 0xe3, 0xda), 0.76f, 0.6f); }  // focus and accents
inline NVGcolor white() { return nvgRGB(0xff, 0xff, 0xff); }

// NanoVG font names, loaded by loadFonts().
constexpr const char* kLight = "light";        // Open Sans 300
constexpr const char* kRegular = "regular";    // Open Sans 400
constexpr const char* kSemiBold = "semibold";  // Open Sans 600

constexpr float kMarginLeft = 72;
constexpr float kMarginRight = 48;

}  // namespace ltnx::theme
