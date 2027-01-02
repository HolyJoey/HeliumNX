// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Drawing helpers shared by the screens.
#pragma once

#include <nanovg.h>

#include <string>

#include "core/art.hpp"
#include "core/catalog.hpp"
#include "core/config.hpp"
#include "core/looks.hpp"
#include "gfx/icon_cache.hpp"
#include "core/greeny.hpp"
#include "platform/platform.hpp"
#include "ui/icons.hpp"

namespace ltnx::ui {

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool has(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// `text` shortened with "…" to fit `maxW` in the current font.
std::string fitText(NVGcontext* vg, const std::string& text, float maxW);
// One line, centred on y. align: NVG_ALIGN_LEFT, _CENTER or _RIGHT. maxW > 0 shortens it. Returns its width.
float text(NVGcontext* vg, float x, float y, const std::string& s, float size, const char* font, NVGcolor color,
           int align = NVG_ALIGN_LEFT, float maxW = 0);
// Text over as many lines as it needs, from the top. Returns how high it is; shown = false only measures.
float textBox(NVGcontext* vg, float x, float y, float w, const char* s, float size, NVGcolor color, bool shown);
float textWidth(NVGcontext* vg, const std::string& s, float size, const char* font);

// Greeny's achievements of a game: a trophy, a stamp, each with "12/40". Nothing for a list it does not have.
void drawCounts(NVGcontext* vg, float x, float cy, float size, const GreenyCounts& counts, NVGcolor color);
float countsWidth(NVGcontext* vg, float size, const GreenyCounts& counts);

void fillRound(NVGcontext* vg, float x, float y, float w, float h, float r, NVGcolor color);
// The focus: a white ring outside the shape, with a dark gap.
void focusRing(NVGcontext* vg, float x, float y, float w, float h, float r);
// Round the cover of the app that is open, or round its white frame when it is selected. It stands still.
void openGlow(NVGcontext* vg, Rect cover, float r, bool selected);
// A picture (or part of one: px.. is where the whole picture goes) in a rounded shape.
void fillImage(NVGcontext* vg, int image, float x, float y, float w, float h, float r, float alpha = 1);
void fillImageAt(NVGcontext* vg, int image, const Rect& shape, float r, const Rect& picture, float alpha = 1);
// A rounded button with text (and an icon). Returns its width; w = 0 fits it to the text.
constexpr float kPillH = 54;
float pill(NVGcontext* vg, float x, float y, const char* label, bool main, bool focused, float w = 0);
constexpr float kRowPitch = 63;  // from one row of a side panel to the next
void panelRow(NVGcontext* vg, float x, float y, float w, Symbol symbol, const std::string& label, bool faint, bool focused);
void drawSwitch(NVGcontext* vg, float right, float cy, bool on);
// "<  value  >", right aligned: Left and Right change it. Returns the left edge.
float drawChoice(NVGcontext* vg, float right, float cy, const std::string& value, float maxW);

// Wi-Fi, battery and clock, right aligned. Returns the left edge.
float drawStatus(NVGcontext* vg, float right, float cy, const SystemStatus& sys, int battery, const AppSettings& s);
void drawBattery(NVGcontext* vg, float x, float cy, int battery, bool charging);

// What the user changed about each app and the artwork that was found. Must stay valid.
void setSources(const LookStore* looks, const ArtStore* art);
// The app's own icon, even when the user picked another picture. False if it has none.
bool ownIconSource(const Platform& p, const AppEntry& e, IconSource& out);
Icon iconOf(IconCache& icons, const Platform& p, const AppEntry& e, int px);
// The path of its background, cover or logo: what the user picked, else what was found. Empty if none.
std::string artOf(const Platform& p, const AppEntry& e, ArtKind kind);
// What was found, even when the user picked something else.
std::string foundArtOf(const AppEntry& e, ArtKind kind);
int64_t foundBackId(const AppEntry& e);     // the number of that background on SteamGridDB; 0 = not known
// A colour for an app without an icon.
NVGcolor colorFor(const std::string& key);

// The icon in a rounded square.
void drawIcon(NVGcontext* vg, IconCache& icons, const Platform& p, const AppEntry& e, float x, float y, float side, float r);
// The cover, or a card with the icon and the name if there is none.
void drawCover(NVGcontext* vg, IconCache& icons, const Platform& p, const AppEntry& e, float x, float y, float w, float h, float r);
// The logo at most maxW x maxH with its left bottom corner at (x, bottom), or the name in large text.
// Returns the height it took.
float drawLogo(NVGcontext* vg, IconCache& icons, const Platform& p, const AppEntry& e, float x, float bottom, float maxW, float maxH,
               bool centred = false);
// On a cover, with the right top corner at (right, y): a small "New" flag.
void drawNewBadge(NVGcontext* vg, float right, float y);
void drawOpenBadge(NVGcontext* vg, float x, float y, float size);  // left and top; size: of the text
float openBadgeH(float size);

// The kind of entry, as shown to the user.
const char* kindLabel(const AppEntry& e);

// The row of a grid that item `i` is in, for its place on the screen.
inline float rowOf(size_t i, int columns) {
    const size_t row = i / size_t(columns);
    return float(row);
}

}  // namespace ltnx::ui
