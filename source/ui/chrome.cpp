// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "ui/chrome.hpp"

#include <algorithm>
#include <iterator>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>

#include "core/log.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx::ui {
namespace {

struct TapHint {
    float x0, x1, cy;
    uint32_t button;
};
std::vector<TapHint> g_hints;  // as drawn in the last frame; main thread only
uint32_t g_tapped = 0;         // the hint a finger is on

uint32_t buttonOf(std::string_view glyph) {
    static constexpr std::pair<std::string_view, uint32_t> kButtons[] = {
        {"A", BtnA}, {"B", BtnB}, {"X", BtnX}, {"Y", BtnY}, {"L", BtnL}, {"R", BtnR},
        {"ZL", BtnZL}, {"ZR", BtnZR}, {"+", BtnPlus}, {"\xE2\x80\x93", BtnMinus}};
    for (const auto& [name, button] : kButtons)
        if (name == glyph) return button;
    return 0;
}

}  // namespace

void clearHints() { g_hints.clear(); }

bool tapHints(Input& in) {
    if (in.touchBegan) {
        g_tapped = 0;
        for (const auto& h : g_hints)
            if (in.tx >= h.x0 - 10 && in.tx <= h.x1 + 10 && in.ty >= h.cy - 30 && in.ty <= h.cy + 30) g_tapped = h.button;
    }
    if (!g_tapped) return false;
    if (!in.touchEnded) return true;
    const uint32_t button = g_tapped;
    g_tapped = 0;
    const bool over = std::any_of(g_hints.begin(), g_hints.end(), [&](const TapHint& h) {
        return h.button == button && in.tx >= h.x0 - 10 && in.tx <= h.x1 + 10 && in.ty >= h.cy - 30 && in.ty <= h.cy + 30;
    });
    in = Input {};
    if (over) in.down = button;
    return !over;
}

static constexpr struct { const char* name; const char* file; } kFonts[] = {
    {theme::kRegular, "fonts/Figtree-Regular.ttf"},
    {theme::kMedium, "fonts/Figtree-Medium.ttf"},
    {theme::kSemiBold, "fonts/Figtree-SemiBold.ttf"},
    {theme::kBold, "fonts/Figtree-Bold.ttf"},
};

bool loadFonts(NVGcontext* vg, const Platform& p) {
    bool ok = true;
    for (const auto& f : kFonts) {
        if (nvgCreateFont(vg, f.name, p.romfsPath(f.file).c_str()) < 0) {
            LOG("font: could not load %s", f.file);
            ok = false;
        }
    }
    return ok;
}

void addSystemFonts(NVGcontext* vg, const Platform& p) {
    // Characters outside the Figtree subset (®, ™ are in it; Ⅲ, CJK, Nintendo
    // symbols are not) come from the console's fonts. NanoVG only reads this memory.
    int added = 0;
    for (const auto& sys : p.systemFonts()) {
        int id = nvgCreateFontMem(vg, sys.name, static_cast<unsigned char*>(const_cast<void*>(sys.data)),
                                  int(sys.size), 0);
        if (id < 0) continue;
        for (const auto& f : kFonts) nvgAddFallbackFontId(vg, nvgFindFont(vg, f.name), id);
        ++added;
    }
    if (added) LOG("font: %d system fallback fonts", added);
}

void drawStart(NVGcontext* vg, bool lock) {
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillPaint(vg, nvgLinearGradient(vg, 0, 0, 0, 720, nvgRGB(0x24, 0x27, 0x2c), nvgRGB(0x0c, 0x0d, 0x0f)));
    nvgFill(vg);
    // Stripes that lean like the logo, the brightest one behind it.
    static constexpr struct { float x; unsigned char alpha; } kStripes[] = {{330, 6}, {520, 13}, {710, 20}, {900, 13}, {1090, 6}};
    for (const auto& stripe : kStripes) {
        const float x = lock ? stripe.x : stripe.x - 320;
        nvgBeginPath(vg);
        nvgMoveTo(vg, x, 720);
        nvgLineTo(vg, x + 307, 0);
        nvgLineTo(vg, x + 457, 0);
        nvgLineTo(vg, x + 150, 720);
        nvgClosePath(vg);
        nvgFillColor(vg, nvgRGBA(255, 255, 255, stripe.alpha));
        nvgFill(vg);
    }
    const float cx = lock ? 960 : 640, cy = lock ? 330 : 360, size = lock ? 360 : 256;
    // The same outline as assets/icon.svg.
    static constexpr float kH[][2] = {{105.2f, 33.4f}, {142.4f, 33.4f}, {121.8f, 82.8f}, {104.5f, 82.8f}, {113.6f, 100.5f}, {151.1f, 100.5f},
                                      {180.3f, 33.4f}, {216.6f, 33.4f}, {195.3f, 82.8f}, {179.5f, 82.8f}, {187.4f, 100.5f}, {135.3f, 222.6f},
                                      {113.9f, 186.9f}, {129.4f, 151.2f}, {91.8f, 151.2f}, {60.2f, 222.6f}, {39.4f, 186.9f}};
    nvgSave(vg);
    nvgTranslate(vg, cx - size / 2, cy - size / 2);
    nvgScale(vg, size / 256, size / 256);
    nvgBeginPath(vg);
    for (size_t i = 0; i < std::size(kH); ++i) i ? nvgLineTo(vg, kH[i][0], kH[i][1]) : nvgMoveTo(vg, kH[i][0], kH[i][1]);
    nvgClosePath(vg);
    nvgLineJoin(vg, NVG_ROUND);
    nvgStrokeWidth(vg, 10);
    nvgStrokeColor(vg, theme::white());
    nvgStroke(vg);
    nvgRestore(vg);
}

float drawTitle(NVGcontext* vg, const char* title, float x) { return x + text(vg, x, kTitleCy, title, 34, theme::kBold, theme::white()); }

namespace {

bool isShoulder(std::string_view g) { return g == "L" || g == "R" || g == "ZL" || g == "ZR"; }
float buttonWidth(std::string_view g) { return isShoulder(g) ? (g.size() > 1 ? 34.0f : 30.0f) : 26.0f; }

void drawButton(NVGcontext* vg, float x, float cy, const char* glyph) {
    const std::string_view name = glyph;
    const float w = buttonWidth(name);
    nvgBeginPath(vg);
    if (isShoulder(name)) {  // the outer top corner is the round one, as on the console
        const bool left = name.back() == 'L';
        nvgRoundedRectVarying(vg, x, cy - 12, w, 24, left ? 12 : 5, left ? 5 : 12, 5, 5);
    } else {
        nvgCircle(vg, x + w / 2, cy, 13);
    }
    nvgFillColor(vg, theme::white());
    nvgFill(vg);
    text(vg, x + w / 2, cy, glyph, name == "+" ? 20 : 15, theme::kBold, theme::ink(), NVG_ALIGN_CENTER);
}

}  // namespace

float drawHintLeft(NVGcontext* vg, float left, const char* glyph, const char* label) {
    drawButton(vg, left, kFooterCy, glyph);
    const float lx = left + buttonWidth(glyph) + 9;
    const float right = lx + text(vg, lx, kFooterCy, label, 18, theme::kMedium, theme::white());
    if (const uint32_t button = buttonOf(glyph)) {
        float t[6], ax, ay, bx, by;  // where it really is on screen
        nvgCurrentTransform(vg, t);
        nvgTransformPoint(&ax, &ay, t, left, kFooterCy);
        nvgTransformPoint(&bx, &by, t, right, kFooterCy);
        g_hints.push_back({ax, bx, ay, button});
    }
    return right + 28;
}

float drawHint(NVGcontext* vg, float right, const char* glyph, const char* label) {
    const float left = right - textWidth(vg, label, 18, theme::kMedium) - 9 - buttonWidth(glyph);
    drawHintLeft(vg, left, glyph, label);
    return left - 28;
}

void drawFooterNote(NVGcontext* vg, float x, const std::string& note, bool error, float maxW) {
    text(vg, x, kFooterCy, note, 18, theme::kMedium, error ? theme::warning() : theme::white(), NVG_ALIGN_LEFT, maxW);
}

}  // namespace ltnx::ui
