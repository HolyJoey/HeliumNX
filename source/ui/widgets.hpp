// Small drawing helpers shared by the screens.
#pragma once

#include <nanovg.h>

#include <string>

#include "core/catalog.hpp"
#include "core/looks.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"

namespace ltnx::ui {

// Mockup tile colour for a key, for tiles and rows without an icon.
NVGcolor colorFor(const std::string& key);
// First character of a name (one UTF-8 sequence).
std::string initial(const std::string& name);
// `text` shortened with "…" to fit `maxW` in the current font.
std::string fitText(NVGcontext* vg, const std::string& text, float maxW);

// What the user changed about each app (picture, colour), used by everything below. Must stay valid.
void setLooks(const LookStore* looks);
// The picture and the colour to show an entry with. icon.image is 0 while it loads or if there is none.
struct EntryLook {
    Icon icon;
    NVGcolor colour;
};
EntryLook lookOf(IconCache& icons, const Platform& p, const AppEntry& e, int px);
// A small "New" flag with its right top corner at (right, y).
void drawNewBadge(NVGcontext* vg, float right, float y);

// Where an entry's icon comes from. False if it has none.
bool iconSourceFor(const Platform& p, const AppEntry& e, IconSource& out);
// The app's own icon, even when the user picked another picture.
bool ownIconSource(const Platform& p, const AppEntry& e, IconSource& out);

// An icon square: the picture if loaded, else a colour with the initial.
void drawIconSquare(NVGcontext* vg, IconCache& icons, const Platform& p, const AppEntry& e, float x, float y,
                    float side, int px);

// Line icons from the mockup (46 x 46 viewBox, 2 px white stroke) drawn in a circle.
enum class Glyph { Resize, Unpin, Pin, Reset, Details, Play, PlayOnce, Forwarder, Back, Picture, Close };
void drawGlyph(NVGcontext* vg, Glyph g, float x, float y, float size, NVGcolor color);

// Filled-in line symbols from the mockup's 24 x 24 icon set (no circle),
// centred on (cx, cy), `size` px square.
enum class Symbol {
    Sd, Temp, Wifi, Gear, Search, StartLogo, Sliders, Power, Moon, Sun, Motion, Tiles,
    Bluetooth, Nfc, Vibration, Controller, Cross, Usb
};
void drawSymbol(NVGcontext* vg, Symbol s, float cx, float cy, float size, NVGcolor color, float stroke = 1.5f);

// The built-in tiles' look.
NVGcolor builtinColor(const std::string& id);
Symbol builtinSymbol(const std::string& id);

// Launch splash, as in the mockup: the tile colour fills the screen and the
// icon grows from a quarter size. t runs 0..1.
void drawSplash(NVGcontext* vg, IconCache& icons, const Platform& p, const AppEntry& e, float t);

// The kind of entry, as shown to the user.
const char* kindLabel(const AppEntry& e);

}  // namespace ltnx::ui
