// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "ui/chrome.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>

#include "core/log.hpp"
#include "gfx/pixels.hpp"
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
    const int cyrillic = nvgCreateFont(vg, "noto-cyrillic", p.romfsPath("fonts/NotoSans-Cyrillic.ttf").c_str());
    if (cyrillic >= 0) {
        for (const auto& f : kFonts) nvgAddFallbackFontId(vg, nvgFindFont(vg, f.name), cyrillic);
    } else {
        LOG("font: could not load Cyrillic fallback");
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

namespace {

// The logo with its glow (assets/logo.svg): 320 wide, its tile is the 208 in the middle. Drawn from a
// picture, so that the glow costs nothing. Read once, freed with the rest of NanoVG.
int logoImage(NVGcontext* vg) {
    static int image = -1;
    if (image >= 0) return image;
    image = 0;
    if (FILE* f = std::fopen(platform().romfsPath("pictures/logo.png").c_str(), "rb")) {
        std::vector<uint8_t> data(512 * size_t(1024));
        data.resize(std::fread(data.data(), 1, data.size(), f));
        std::fclose(f);
        const Pixels px = decodePicture(data.data(), data.size());
        if (!px.empty()) image = nvgCreateImageRGBA(vg, px.w, px.h, 0, px.rgba.data());
    }
    if (!image) LOG("start: no logo");
    return image;
}

}  // namespace

void drawStart(NVGcontext* vg, bool lock) {
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillPaint(vg, nvgLinearGradient(vg, 0, 0, 0, 720, nvgRGB(0x24, 0x27, 0x2c), nvgRGB(0x0c, 0x0d, 0x0f)));
    nvgFill(vg);
    // The elements: dark tiles, helium lit among them and warming those around it.
    const float cx = lock ? 956 : 640, cy = lock ? 346 : 360;
    constexpr float kPitch = 196, kSide = 180;
    const NVGpaint light = nvgRadialGradient(vg, cx, cy, 30, 430, nvgRGBA(0xff, 0x7a, 0x4d, 62), nvgRGBA(0xff, 0x7a, 0x4d, 0));
    for (int row = -2; row <= 2; ++row) {
        for (int col = lock ? -2 : -4; col <= (lock ? 2 : 4); ++col) {
            if (!row && !col) continue;
            const float x = cx + float(col) * kPitch - kSide / 2, y = cy + float(row) * kPitch - kSide / 2;
            float alpha = std::max(0.015f, 0.075f - 0.018f * float(std::abs(row) + std::abs(col)));
            if (lock && col == -2) alpha *= 0.35f;  // next to the clock
            nvgBeginPath(vg);
            nvgRoundedRect(vg, x, y, kSide, kSide, 20);
            nvgFillColor(vg, nvgRGBAf(1, 1, 1, alpha));
            nvgFill(vg);
            nvgFillPaint(vg, light);
            nvgFill(vg);
        }
    }
    if (const int logo = logoImage(vg)) {
        constexpr float kSize = 320 * 0.9f;
        nvgBeginPath(vg);
        nvgRect(vg, cx - kSize / 2, cy - kSize / 2, kSize, kSize);
        nvgFillPaint(vg, nvgImagePattern(vg, cx - kSize / 2, cy - kSize / 2, kSize, kSize, 0, logo, 1));
        nvgFill(vg);
    }
    if (lock) text(vg, theme::kMargin, 62, "HeliumNX", 30, theme::kBold, theme::white());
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

float drawHintAt(NVGcontext* vg, float right, float cy, const char* glyph, const char* label) {
    nvgSave(vg);
    nvgTranslate(vg, 0, cy - kFooterCy);
    const float next = drawHint(vg, right, glyph, label);
    nvgRestore(vg);
    return next;
}

Rect leftHints() {
    float x0 = 1280, x1 = 0;
    for (const auto& h : g_hints)
        if (h.x0 < 640 && h.cy > kFooterCy - 10) x0 = std::min(x0, h.x0), x1 = std::max(x1, h.x1);
    return x1 > x0 ? Rect {x0 - 12, kFooterCy - 24, x1 - x0 + 24, 48} : Rect {};
}

void drawHello(NVGcontext* vg, const char* title, const char* line, std::initializer_list<HintLabel> hints) {
    if (const int logo = logoImage(vg)) {
        constexpr float kSize = 230;
        nvgBeginPath(vg);
        nvgRect(vg, 640 - kSize / 2, 218 - kSize / 2, kSize, kSize);
        nvgFillPaint(vg, nvgImagePattern(vg, 640 - kSize / 2, 218 - kSize / 2, kSize, kSize, 0, logo, 1));
        nvgFill(vg);
    }
    text(vg, 640, 366, title, 48, theme::kBold, theme::white(), NVG_ALIGN_CENTER);
    text(vg, 640, 424, line, 22, theme::kMedium, theme::muted(), NVG_ALIGN_CENTER, 1100);
    float w = -28;
    for (const HintLabel& h : hints) w += buttonWidth(h.glyph) + 9 + textWidth(vg, h.label, 18, theme::kMedium) + 28;
    float x = 640 - w / 2;
    nvgSave(vg);
    nvgTranslate(vg, 0, 500 - kFooterCy);
    for (const HintLabel& h : hints) x = drawHintLeft(vg, x, h.glyph, h.label);
    nvgRestore(vg);
}

const char* musicHint(bool on) { return on ? "Music off" : "Music on"; }

void drawWelcome(NVGcontext* vg, bool music) {
    drawHello(vg, "Welcome to HeliumNX", "Thank you for using HeliumNX! Want a quick look around? It takes less than a minute.", {{"A", "Show me around"}, {"B", "Skip the tour"}, {"Y", musicHint(music)}});
}

void drawFooterNote(NVGcontext* vg, float x, const std::string& note, bool error, float maxW) {
    text(vg, x, kFooterCy, note, 18, theme::kMedium, error ? theme::warning() : theme::white(), NVG_ALIGN_LEFT, maxW);
}

}  // namespace ltnx::ui
