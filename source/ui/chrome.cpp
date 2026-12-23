#include "ui/chrome.hpp"
#include "ui/background.hpp"

#include <initializer_list>

#include "core/log.hpp"
#include "ui/theme.hpp"

namespace ltnx::ui {
namespace {


}  // namespace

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

float drawHint(NVGcontext* vg, float right, const char* glyph, const char* label) {
    const float cy = kFooterCy;
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    float labelW = nvgTextBounds(vg, 0, 0, label, nullptr, nullptr);
    float labelX = right - labelW;
    float circleCx = labelX - 9 - 13;

    nvgBeginPath(vg);
    nvgCircle(vg, circleCx, cy, 13);
    nvgFillColor(vg, theme::white());
    nvgFill(vg);

    nvgFontFace(vg, theme::kSemiBold);
    nvgFontSize(vg, glyph[0] == '+' ? 20 : 15);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::ground());
    nvgText(vg, circleCx, cy, glyph, nullptr);

    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, labelX, cy, label, nullptr);
    return circleCx - 13;
}

float drawHintLeft(NVGcontext* vg, float left, const char* glyph, const char* label) {
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    float labelW = nvgTextBounds(vg, 0, 0, label, nullptr, nullptr);
    float width = 26 + 9 + labelW;
    return drawHint(vg, left + width, glyph, label) + width;
}

void drawFooterNote(NVGcontext* vg, const char* text, NVGcolor color) {
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 15);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, color);
    nvgText(vg, theme::kMarginLeft, kFooterCy, text, nullptr);
}

void drawMessageScreen(NVGcontext* vg, const char* title, const char* line) {
    drawBackground(vg);
    drawTitle(vg, title);
    if (line && *line) {
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 20);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        nvgText(vg, theme::kMarginLeft, 138, line, nullptr);
    }
}

}  // namespace ltnx::ui
