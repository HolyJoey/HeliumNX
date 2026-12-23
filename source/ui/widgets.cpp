#include "ui/widgets.hpp"

#include <algorithm>
#include <cmath>

#include "core/config.hpp"
#include "core/library.hpp"
#include "ui/theme.hpp"

namespace ltnx::ui {

NVGcolor colorFor(const std::string& key) {
    static const NVGcolor kPalette[] = {
        nvgRGB(0x23, 0x48, 0x3a), nvgRGB(0xa8, 0x48, 0x0b), nvgRGB(0x38, 0x41, 0x4e), nvgRGB(0xb3, 0x26, 0x1e),
        nvgRGB(0x1f, 0x6f, 0x3a), nvgRGB(0x16, 0x68, 0xb8), nvgRGB(0x3a, 0x4a, 0x52), nvgRGB(0x0b, 0x71, 0x6c),
        nvgRGB(0xb4, 0x23, 0x5f), nvgRGB(0x6a, 0x3a, 0xb2), nvgRGB(0x4c, 0x5b, 0x12),
    };
    uint32_t h = 2166136261u;
    for (char c : key) h = (h ^ uint8_t(c)) * 16777619u;
    return kPalette[h % (sizeof kPalette / sizeof kPalette[0])];
}

std::string initial(const std::string& name) {
    if (name.empty()) return "?";
    unsigned char c = uint8_t(name[0]);
    size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
    return name.substr(0, std::min(len, name.size()));
}

std::string fitText(NVGcontext* vg, const std::string& text, float maxW) {
    if (nvgTextBounds(vg, 0, 0, text.c_str(), nullptr, nullptr) <= maxW) return text;
    const char* ell = "\xE2\x80\xA6";
    std::string t = text;
    while (!t.empty()) {
        // Drop one whole UTF-8 character: continuation bytes, then the lead byte.
        while (!t.empty() && (uint8_t(t.back()) & 0xC0) == 0x80) t.pop_back();
        if (!t.empty()) t.pop_back();
        while (!t.empty() && t.back() == ' ') t.pop_back();
        std::string candidate = t + ell;
        if (nvgTextBounds(vg, 0, 0, candidate.c_str(), nullptr, nullptr) <= maxW) return candidate;
    }
    return ell;
}

namespace {
const LookStore* g_looks = nullptr;
const AppLook& appLook(const AppEntry& e) {
    static const AppLook none;
    return g_looks ? g_looks->get(entryKey(e)) : none;
}
}  // namespace

void setLooks(const LookStore* looks) { g_looks = looks; }

EntryLook lookOf(IconCache& icons, const Platform& p, const AppEntry& e, int px) {
    const std::string key = entryKey(e);
    const AppLook& look = appLook(e);
    EntryLook out {};
    IconSource src;
    if (iconSourceFor(p, e, src)) out.icon = icons.get(look.picture.empty() ? key : key + "|" + look.picture, src, px);
    uint8_t r, g, b;
    if (parseHexColour(look.colour, r, g, b)) out.colour = nvgRGB(r, g, b);
    else out.colour = out.icon.image ? out.icon.edge : colorFor(key);
    return out;
}

void drawNewBadge(NVGcontext* vg, float right, float y) {
    nvgBeginPath(vg);
    nvgRect(vg, right - 38, y, 38, 20);
    nvgFillColor(vg, theme::highlight());
    nvgFill(vg);
    nvgFontFace(vg, theme::kSemiBold);
    nvgFontSize(vg, 13);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::deep());
    nvgText(vg, right - 19, y + 10, "New", nullptr);
}

bool iconSourceFor(const Platform& p, const AppEntry& e, IconSource& out) {
    if (const std::string& picture = appLook(e).picture; !picture.empty()) {
        out.realPath = p.sdRoot() + "/config/TilesNX/pictures/" + picture;
        return true;
    }
    return ownIconSource(p, e, out);
}

bool ownIconSource(const Platform& p, const AppEntry& e, IconSource& out) {
    if (e.kind == AppEntry::Kind::Homebrew && e.icon.iconSize) {
        out.realPath = p.sdRoot() + e.nroPath;
        out.offset = e.icon.iconOffset;
        out.size = e.icon.iconSize;
        return true;
    }
    if (e.kind == AppEntry::Kind::Game) {
        out.realPath = p.sdRoot() + Library::gameIconPath(e.appId);
        return true;
    }
    return false;
}

void drawIconSquare(NVGcontext* vg, IconCache& icons, const Platform& p, const AppEntry& e, float x, float y,
                    float side, int px) {
    if (e.kind == AppEntry::Kind::Builtin) {
        nvgBeginPath(vg);
        nvgRect(vg, x, y, side, side);
        nvgFillColor(vg, builtinColor(e.nroPath));
        nvgFill(vg);
        drawSymbol(vg, builtinSymbol(e.nroPath), x + side / 2, y + side / 2, side * 0.62f, theme::white());
        return;
    }
    const auto [icon, colour] = lookOf(icons, p, e, px);
    nvgBeginPath(vg);
    nvgRect(vg, x, y, side, side);
    if (icon.image) {
        nvgFillPaint(vg, nvgImagePattern(vg, x, y, side, side, 0, icon.image, 1));
        nvgFill(vg);
        return;
    }
    nvgFillColor(vg, colour);
    nvgFill(vg);
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, side * 0.5f);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, x + side / 2, y + side / 2, initial(e.name).c_str(), nullptr);
}

void drawGlyph(NVGcontext* vg, Glyph g, float x, float y, float size, NVGcolor color) {
    nvgSave(vg);
    nvgTranslate(vg, x, y);
    nvgScale(vg, size / 46.0f, size / 46.0f);
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 2);
    nvgLineCap(vg, NVG_ROUND);
    nvgLineJoin(vg, NVG_ROUND);
    nvgBeginPath(vg);
    nvgCircle(vg, 23, 23, 21);
    nvgStroke(vg);
    nvgBeginPath(vg);
    auto line = [&](float x0, float y0, float x1, float y1) {
        nvgMoveTo(vg, x0, y0);
        nvgLineTo(vg, x1, y1);
    };
    switch (g) {
        case Glyph::Resize:  // M14 32l18-18 M22 14h10v10 M24 32H14V22
            line(14, 32, 32, 14);
            nvgMoveTo(vg, 22, 14), nvgLineTo(vg, 32, 14), nvgLineTo(vg, 32, 24);
            nvgMoveTo(vg, 24, 32), nvgLineTo(vg, 14, 32), nvgLineTo(vg, 14, 22);
            break;
        case Glyph::Picture:  // a frame with hills and a sun
            nvgRect(vg, 12, 14, 22, 18);
            nvgMoveTo(vg, 13, 30), nvgLineTo(vg, 20, 22), nvgLineTo(vg, 25, 27), nvgLineTo(vg, 28, 24), nvgLineTo(vg, 33, 30);
            nvgMoveTo(vg, 30.5f, 19), nvgCircle(vg, 29, 19, 1.5f);
            break;
        case Glyph::Close:
            line(15, 15, 31, 31), line(31, 15, 15, 31);
            break;
        case Glyph::Unpin:
        case Glyph::Pin:  // M17 13h12 M19 13v9l-4 5h16l-4-5v-9 M23 27v8 (+ M13 11l20 24 when unpinning)
            line(17, 13, 29, 13);
            nvgMoveTo(vg, 19, 13), nvgLineTo(vg, 19, 22), nvgLineTo(vg, 15, 27), nvgLineTo(vg, 31, 27),
                nvgLineTo(vg, 27, 22), nvgLineTo(vg, 27, 13);
            line(23, 27, 23, 35);
            if (g == Glyph::Unpin) line(13, 11, 33, 35);
            break;
        case Glyph::Reset:  // M15 17 a10 10 0 1 1 -2 7 M14 11v7h7: an open circle with an arrow head
            nvgArc(vg, 23, 23, 10, -2.55f, 2.95f, NVG_CW);
            nvgMoveTo(vg, 14, 11), nvgLineTo(vg, 14, 18), nvgLineTo(vg, 21, 18);
            break;
        case Glyph::Details:  // M23 21v12 M23 13v3
            line(23, 21, 23, 33);
            line(23, 13, 23, 16);
            break;
        case Glyph::Play:
        case Glyph::PlayOnce:
            nvgMoveTo(vg, 19, 15), nvgLineTo(vg, 31, 23), nvgLineTo(vg, 19, 31), nvgClosePath(vg);
            if (g == Glyph::PlayOnce) line(12, 15, 12, 31);
            break;
        case Glyph::Forwarder:  // a square with an arrow out of it
            nvgMoveTo(vg, 24, 14), nvgLineTo(vg, 14, 14), nvgLineTo(vg, 14, 32), nvgLineTo(vg, 32, 32),
                nvgLineTo(vg, 32, 22);
            line(21, 25, 33, 13);
            nvgMoveTo(vg, 26, 13), nvgLineTo(vg, 33, 13), nvgLineTo(vg, 33, 20);
            break;
        case Glyph::Back:  // M39 26H14 M24 16L14 26l10 10, scaled from the 52 px button
            line(34, 23, 12, 23);
            nvgMoveTo(vg, 21, 14), nvgLineTo(vg, 12, 23), nvgLineTo(vg, 21, 32);
            break;
    }
    nvgStroke(vg);
    nvgRestore(vg);
}

void drawSymbol(NVGcontext* vg, Symbol sym, float cx, float cy, float size, NVGcolor color, float stroke) {
    nvgSave(vg);
    nvgTranslate(vg, cx - size / 2, cy - size / 2);
    nvgScale(vg, size / 24.0f, size / 24.0f);
    nvgStrokeColor(vg, color);
    nvgFillColor(vg, color);
    nvgStrokeWidth(vg, stroke);
    nvgLineCap(vg, NVG_ROUND);
    nvgLineJoin(vg, NVG_ROUND);
    nvgBeginPath(vg);
    auto line = [&](float x0, float y0, float x1, float y1) {
        nvgMoveTo(vg, x0, y0);
        nvgLineTo(vg, x1, y1);
    };
    const float pi = 3.14159265f;
    bool fill = false;
    switch (sym) {
        case Symbol::Sd:  // M6 3h9l4 4v14H6z M9 6v3 M12 6v3 M15 7v2
            nvgMoveTo(vg, 6, 3), nvgLineTo(vg, 15, 3), nvgLineTo(vg, 19, 7), nvgLineTo(vg, 19, 21), nvgLineTo(vg, 6, 21),
                nvgClosePath(vg);
            line(9, 6, 9, 9), line(12, 6, 12, 9), line(15, 7, 15, 9);
            break;
        case Symbol::Temp:  // a thermometer
            nvgMoveTo(vg, 10, 14), nvgLineTo(vg, 10, 5);
            nvgArc(vg, 12, 5, 2, pi, 0, NVG_CW);
            nvgLineTo(vg, 14, 14);
            nvgArc(vg, 12, 17.6f, 4.1f, -1.06f, pi + 1.06f, NVG_CW);
            line(12, 9, 12, 17);
            break;
        case Symbol::Wifi:  // three arcs and a dot
            nvgArc(vg, 12, 21.5f, 12.5f, -pi * 0.79f, -pi * 0.21f, NVG_CW);
            nvgMoveTo(vg, 5.5f, 13);
            nvgArc(vg, 12, 21.2f, 8.2f, -pi * 0.79f, -pi * 0.21f, NVG_CW);
            nvgMoveTo(vg, 9, 16.8f);
            nvgArc(vg, 12, 21, 4.4f, -pi * 0.79f, -pi * 0.21f, NVG_CW);
            line(12, 20, 12, 20.1f);
            break;
        case Symbol::Gear:
            nvgCircle(vg, 12, 12, 3);
            line(12, 2, 12, 6), line(12, 18, 12, 22), line(2, 12, 6, 12), line(18, 12, 22, 12);
            line(5, 5, 7.8f, 7.8f), line(16.2f, 16.2f, 19, 19), line(19, 5, 16.2f, 7.8f), line(7.8f, 16.2f, 5, 19);
            break;
        case Symbol::Search:  // M10 4a6 6 0 1 0 .1 0 M14.5 14.5L21 21
            nvgCircle(vg, 10, 10, 6);
            line(14.5f, 14.5f, 21, 21);
            break;
        case Symbol::StartLogo:  // the mockup's filled Start mark
            nvgRect(vg, 3, 3, 11, 11), nvgRect(vg, 16, 3, 5, 5), nvgRect(vg, 16, 10, 5, 11), nvgRect(vg, 3, 16, 5, 5),
                nvgRect(vg, 10, 16, 4, 5);
            fill = true;
            break;
        case Symbol::Sliders:  // M4 7h9 M17 7h3 M4 17h3 M11 17h9, knobs at (15,7) and (9,17)
            line(4, 7, 13, 7), line(17, 7, 20, 7), line(4, 17, 7, 17), line(11, 17, 20, 17);
            nvgCircle(vg, 15, 7, 2), nvgCircle(vg, 9, 17, 2);
            break;
        case Symbol::Power:  // M12 3v9 M6.5 6.5a8 8 0 1 0 11 0
            line(12, 3, 12, 12);
            nvgArc(vg, 12, 13, 8, -pi * 0.27f, -pi * 0.73f, NVG_CW);
            break;
        case Symbol::Moon:  // M19 15A8 8 0 1 1 10 4a7 7 0 0 0 9 11z
            nvgArc(vg, 11, 13, 8, -0.15f * pi + 0.4f, -0.5f * pi - 0.27f, NVG_CW);
            nvgArc(vg, 16.5f, 9, 6.6f, pi * 1.05f, pi * 0.42f, NVG_CCW);
            nvgClosePath(vg);
            break;
        case Symbol::Sun:
            nvgCircle(vg, 12, 12, 4);
            for (int i = 0; i < 8; ++i) {
                float a = float(i) * pi / 4;
                line(12 + 7 * std::cos(a), 12 + 7 * std::sin(a), 12 + 9.5f * std::cos(a), 12 + 9.5f * std::sin(a));
            }
            break;
        case Symbol::Bluetooth:  // the rune: M7 7l10 10-5 5V2l5 5L7 17
            nvgMoveTo(vg, 7, 7), nvgLineTo(vg, 17, 17), nvgLineTo(vg, 12, 22), nvgLineTo(vg, 12, 2), nvgLineTo(vg, 17, 7),
                nvgLineTo(vg, 7, 17);
            break;
        case Symbol::Usb:  // the trident
            line(12, 5, 12, 17), line(12, 15, 7, 12), line(7, 12, 7, 9), line(12, 13, 17, 10), line(17, 10, 17, 7);
            line(9.5f, 6, 12, 2.5f), line(12, 2.5f, 14.5f, 6);
            nvgCircle(vg, 12, 19, 2);
            nvgCircle(vg, 7, 8, 1);
            nvgRect(vg, 16, 5, 2, 2);
            break;
        case Symbol::Nfc:  // a card with waves
            nvgRect(vg, 3, 6, 11, 14);
            nvgArc(vg, 14, 13, 4, -0.35f * pi, 0.35f * pi, NVG_CW);
            nvgMoveTo(vg, 14 + 7.5f * std::cos(-0.35f * pi), 13 + 7.5f * std::sin(-0.35f * pi));
            nvgArc(vg, 14, 13, 7.5f, -0.35f * pi, 0.35f * pi, NVG_CW);
            break;
        case Symbol::Vibration:  // a phone with shake marks
            nvgRect(vg, 8, 4, 8, 16);
            line(4, 8, 4, 16), line(20, 8, 20, 16), line(1.5f, 10, 1.5f, 14), line(22.5f, 10, 22.5f, 14);
            break;
        case Symbol::Cross:
            line(5, 5, 19, 19), line(19, 5, 5, 19);
            break;
        case Symbol::Controller:  // a pad: body, d-pad, two buttons
            nvgRoundedRect(vg, 2, 7, 20, 11, 5);
            line(6, 12.5f, 10, 12.5f), line(8, 10.5f, 8, 14.5f);
            nvgMoveTo(vg, 16.6f, 11), nvgCircle(vg, 16, 11, 0.6f);
            nvgMoveTo(vg, 18.6f, 14), nvgCircle(vg, 18, 14, 0.6f);
            break;
        case Symbol::Motion:  // a tile with motion lines
            nvgRect(vg, 9, 6, 12, 12);
            line(3, 9, 6, 9), line(2, 12, 6, 12), line(3, 15, 6, 15);
            break;
        case Symbol::Tiles:  // two tiles, one flipping
            nvgRect(vg, 3, 4, 8, 8), nvgRect(vg, 13, 4, 8, 8), nvgRect(vg, 3, 14, 18, 6);
            break;
    }
    if (fill) nvgFill(vg);
    else nvgStroke(vg);
    nvgRestore(vg);
}

NVGcolor builtinColor(const std::string& id) {
    if (id == "sdcard") return nvgRGB(0x16, 0x68, 0xb8);
    if (id == "temperature") return nvgRGB(0x0b, 0x71, 0x6c);
    if (id == "network") return nvgRGB(0x4c, 0x5b, 0x12);
    return nvgRGB(0x3a, 0x4a, 0x52);  // settings
}

Symbol builtinSymbol(const std::string& id) {
    if (id == "sdcard") return Symbol::Sd;
    if (id == "temperature") return Symbol::Temp;
    if (id == "network") return Symbol::Wifi;
    return Symbol::Gear;
}

void drawSplash(NVGcontext* vg, IconCache& icons, const Platform& p, const AppEntry& e, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const EntryLook look = lookOf(icons, p, e, 256);
    const Icon& icon = look.icon;
    NVGcolor bg = look.colour;
    bg.a = t;
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, bg);
    nvgFill(vg);
    const float side = 160 * (0.25f + 0.75f * t);
    const float x = 640 - side / 2, y = 340 - side / 2;
    nvgGlobalAlpha(vg, t);
    if (icon.image) {
        nvgBeginPath(vg);
        nvgRect(vg, x, y, side, side);
        nvgFillPaint(vg, nvgImagePattern(vg, x, y, side, side, 0, icon.image, 1));
        nvgFill(vg);
    } else {
        nvgFontFace(vg, theme::kLight);
        nvgFontSize(vg, side * 0.8f);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        nvgText(vg, 640, 340, initial(e.name).c_str(), nullptr);
    }
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 28);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
    nvgFillColor(vg, theme::white());
    nvgText(vg, 640, 340 + 80 + 24, fitText(vg, e.name, 1000).c_str(), nullptr);
    nvgGlobalAlpha(vg, 1);
}

const char* kindLabel(const AppEntry& e) {
    if (e.kind == AppEntry::Kind::Builtin) return "System";
    if (e.kind == AppEntry::Kind::Game) return e.forwarder ? "Forwarder" : "Game";
    return e.appId ? "Homebrew + forwarder" : "Homebrew";
}

}  // namespace ltnx::ui
