#include "ui/chrome.hpp"
#include "ui/background.hpp"

#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>

#include "core/log.hpp"
#include "ui/theme.hpp"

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

void addHint(NVGcontext* vg, float x0, float x1, float cy, const char* glyph) {
    const uint32_t button = buttonOf(glyph);
    if (!button) return;
    float t[6], ax, ay, bx, by;  // where it really is on screen
    nvgCurrentTransform(vg, t);
    nvgTransformPoint(&ax, &ay, t, x0, cy);
    nvgTransformPoint(&bx, &by, t, x1, cy);
    g_hints.push_back({ax, bx, ay, button});
}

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

bool loadFonts(NVGcontext* vg, const Platform& p) {
    struct { const char* name; const char* file; } fonts[] = {
        {theme::kLight, "fonts/OpenSans-Light.ttf"},
        {theme::kRegular, "fonts/OpenSans-Regular.ttf"},
        {theme::kSemiBold, "fonts/OpenSans-SemiBold.ttf"},
    };
    bool ok = true;
    for (auto& f : fonts) {
        if (nvgCreateFont(vg, f.name, p.romfsPath(f.file).c_str()) < 0) {
            LOG("font: could not load %s", f.file);
            ok = false;
        }
    }
    // Characters outside the Open Sans subset (®, ™ are in it; Ⅲ, CJK, Nintendo
    // symbols are not) come from the console's fonts. NanoVG only reads this memory.
    int added = 0;
    for (const auto& sys : p.systemFonts()) {
        int id = nvgCreateFontMem(vg, sys.name, static_cast<unsigned char*>(const_cast<void*>(sys.data)),
                                  int(sys.size), 0);
        if (id < 0) continue;
        for (auto& f : fonts) nvgAddFallbackFontId(vg, nvgFindFont(vg, f.name), id);
        ++added;
    }
    if (added) LOG("font: %d system fallback fonts", added);
    return ok;
}

// The ground colour and the faint diagonal bands from the mockup's background SVG.
void drawBackground(NVGcontext* vg, float parallax) { drawBackgroundIn(vg, 0, 0, 1280, 720, parallax); }

// Header: left 72, top 30, height 76, centred vertically.
void drawTitle(NVGcontext* vg, const char* title) {
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 54);
    nvgTextLetterSpacing(vg, -1);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, theme::kMarginLeft, 30 + 76 / 2.0f, title, nullptr);
    nvgTextLetterSpacing(vg, 0);
}

namespace {
bool isShoulder(std::string_view glyph) { return glyph == "L" || glyph == "R" || glyph == "ZL" || glyph == "ZR"; }
}  // namespace

float buttonHalfWidth(const char* glyph) { return isShoulder(glyph) ? 18.0f : 13.0f; }

float drawButton(NVGcontext* vg, float cx, float cy, const char* glyph, NVGcolor fill, NVGcolor text) {
    const float half = buttonHalfWidth(glyph);
    const std::string_view name = glyph;
    nvgBeginPath(vg);
    if (isShoulder(name)) {  // the outer top corner is the round one, as on the console
        const bool left = name.back() == 'L';
        nvgRoundedRectVarying(vg, cx - half, cy - 11, half * 2, 22, left ? 12 : 4, left ? 4 : 12, 4, 4);
    } else {
        nvgCircle(vg, cx, cy, half);
    }
    nvgFillColor(vg, fill);
    nvgFill(vg);
    nvgFontFace(vg, theme::kSemiBold);
    nvgFontSize(vg, name == "+" ? 20 : name.size() == 2 && name[0] == 'Z' ? 14 : 15);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, text);
    nvgText(vg, cx, cy, glyph, nullptr);
    return half;
}

float drawHint(NVGcontext* vg, float right, const char* glyph, const char* label) {
    const float cy = kFooterCy;
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    float labelW = nvgTextBounds(vg, 0, 0, label, nullptr, nullptr);
    float labelX = right - labelW;
    const float half = buttonHalfWidth(glyph), cx = labelX - 9 - half;
    drawButton(vg, cx, cy, glyph, theme::white(), theme::ground());

    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, labelX, cy, label, nullptr);
    addHint(vg, cx - half, right, cy, glyph);
    return cx - half;
}

float drawHintLeft(NVGcontext* vg, float left, const char* glyph, const char* label) {
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    float labelW = nvgTextBounds(vg, 0, 0, label, nullptr, nullptr);
    float width = buttonHalfWidth(glyph) * 2 + 9 + labelW;
    return drawHint(vg, left + width, glyph, label) + width;
}

void drawFooterNote(NVGcontext* vg, const char* text, NVGcolor color) {
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 15);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, color);
    nvgText(vg, theme::kMarginLeft, kFooterCy, text, nullptr);
}

}  // namespace ltnx::ui
