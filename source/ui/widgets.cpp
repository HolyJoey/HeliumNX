// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "ui/widgets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>

#include "core/clock.hpp"
#include "core/library.hpp"
#include "ui/theme.hpp"

namespace ltnx::ui {
namespace {

const LookStore* g_looks = nullptr;
const ArtStore* g_art = nullptr;

const AppLook& appLook(const AppEntry& e) {
    static const AppLook none;
    return g_looks ? g_looks->get(entryKey(e)) : none;
}

// First character of a name (one UTF-8 sequence).
std::string initial(const std::string& name) {
    if (name.empty()) return "?";
    const auto c = uint8_t(name[0]);
    const size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
    return name.substr(0, std::min(len, name.size()));
}

IconSource fileSource(const std::string& path) {
    IconSource src;
    src.realPath = path;
    return src;
}

}  // namespace

void setSources(const LookStore* looks, const ArtStore* art) { g_looks = looks, g_art = art; }

NVGcolor colorFor(const std::string& key) {
    static const NVGcolor kPalette[] = {
        nvgRGB(0x24, 0x4a, 0x6e), nvgRGB(0x8a, 0x43, 0x22), nvgRGB(0x3a, 0x42, 0x52), nvgRGB(0x8e, 0x2a, 0x35), nvgRGB(0x23, 0x62, 0x46),
        nvgRGB(0x4a, 0x3a, 0x86), nvgRGB(0x1d, 0x63, 0x69), nvgRGB(0x84, 0x2c, 0x5c), nvgRGB(0x5c, 0x55, 0x22),
    };
    uint32_t h = 2166136261u;
    for (const char c : key) h = (h ^ uint8_t(c)) * 16777619u;
    return kPalette[h % std::size(kPalette)];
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
        const std::string candidate = t + ell;
        if (nvgTextBounds(vg, 0, 0, candidate.c_str(), nullptr, nullptr) <= maxW) return candidate;
    }
    return ell;
}

float textWidth(NVGcontext* vg, const std::string& s, float size, const char* font) {
    nvgFontFace(vg, font);
    nvgFontSize(vg, size);
    return nvgTextBounds(vg, 0, 0, s.c_str(), nullptr, nullptr);
}

float text(NVGcontext* vg, float x, float y, const std::string& s, float size, const char* font, NVGcolor color, int align, float maxW) {
    nvgFontFace(vg, font);
    nvgFontSize(vg, size);
    nvgTextAlign(vg, align | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, color);
    const std::string shown = maxW > 0 ? fitText(vg, s, maxW) : s;
    nvgText(vg, x, y, shown.c_str(), nullptr);
    return nvgTextBounds(vg, 0, 0, shown.c_str(), nullptr, nullptr);
}

namespace {
// Draws them, or only measures (shown = false). Returns the width.
float counts(NVGcontext* vg, float x, float cy, float size, const GreenyCounts& c, NVGcolor color, bool shown) {
    float w = 0;
    for (const auto& [symbol, n] : {std::pair {Symbol::Trophy, c.live}, std::pair {Symbol::Stamp, c.stamps}}) {
        if (!n.total) continue;
        if (w > 0) w += size;
        const std::string s = std::to_string(n.earned) + "/" + std::to_string(n.total);
        const float icon = size * 1.1f;
        if (shown) {
            drawSymbol(vg, symbol, x + w + icon / 2, cy - 1, icon, color);
            text(vg, x + w + icon + size * 0.35f, cy, s, size, theme::kMedium, color);
        }
        w += icon + size * 0.35f + textWidth(vg, s, size, theme::kMedium);
    }
    return w;
}
}  // namespace

void drawCounts(NVGcontext* vg, float x, float cy, float size, const GreenyCounts& c, NVGcolor color) { counts(vg, x, cy, size, c, color, true); }
float countsWidth(NVGcontext* vg, float size, const GreenyCounts& c) { return counts(vg, 0, 0, size, c, {}, false); }

float textBox(NVGcontext* vg, float x, float y, float w, const char* s, float size, NVGcolor color, bool shown) {
    nvgFontFace(vg, theme::kMedium);
    nvgFontSize(vg, size);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    nvgTextLineHeight(vg, 1.3f);
    std::array<float, 4> b {};
    nvgTextBoxBounds(vg, x, y, w, s, nullptr, b.data());
    if (shown) {
        nvgFillColor(vg, color);
        nvgTextBox(vg, x, y, w, s, nullptr);
    }
    nvgTextLineHeight(vg, 1);
    return b[3] - b[1];
}

void fillRound(NVGcontext* vg, float x, float y, float w, float h, float r, NVGcolor color) {
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, w, h, std::min(r, std::min(w, h) / 2));
    nvgFillColor(vg, color);
    nvgFill(vg);
}

void focusRing(NVGcontext* vg, float x, float y, float w, float h, float r) {
    for (const auto& [off, width, color] : {std::tuple {1.5f, 4.0f, theme::shade(0.75f)}, {5.0f, 3.5f, theme::white()}}) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x - off, y - off, w + 2 * off, h + 2 * off, std::min(r, std::min(w, h) / 2) + off);
        nvgStrokeColor(vg, color);
        nvgStrokeWidth(vg, width);
        nvgStroke(vg);
    }
}

// Helium light round a rounded shape, nothing inside it: `reach` past the edge, `soft` wide.
static void glowRound(NVGcontext* vg, const Rect& s, float r, float reach, float soft, float alpha) {
    const float out = reach + soft / 2;
    nvgBeginPath(vg);
    nvgRect(vg, s.x - out, s.y - out, s.w + 2 * out, s.h + 2 * out);
    nvgRoundedRect(vg, s.x, s.y, s.w, s.h, r);
    nvgPathWinding(vg, NVG_HOLE);
    nvgFillPaint(vg, nvgBoxGradient(vg, s.x - reach, s.y - reach, s.w + 2 * reach, s.h + 2 * reach, r + reach, soft,
                                    theme::helium(alpha), theme::helium(0)));
    nvgFill(vg);
}

void openGlow(NVGcontext* vg, Rect cover, float r, bool selected) {
    if (selected) {
        constexpr float kFrame = 6.5f;  // focusRing() reaches this far
        cover = {cover.x - kFrame, cover.y - kFrame, cover.w + 2 * kFrame, cover.h + 2 * kFrame};
        r += kFrame;
    }
    glowRound(vg, cover, r, 11, 38, 0.6f);
    glowRound(vg, cover, r, 4.5f, 12, 1);
    constexpr float kLine = 3.5f;
    nvgBeginPath(vg);
    nvgRoundedRect(vg, cover.x - kLine / 2, cover.y - kLine / 2, cover.w + kLine, cover.h + kLine, r + kLine / 2);
    nvgStrokeColor(vg, theme::heliumLight());
    nvgStrokeWidth(vg, kLine);
    nvgStroke(vg);
}

void fillImageAt(NVGcontext* vg, int image, const Rect& shape, float r, const Rect& picture, float alpha) {
    nvgBeginPath(vg);
    if (r > 0) nvgRoundedRect(vg, shape.x, shape.y, shape.w, shape.h, r);
    else nvgRect(vg, shape.x, shape.y, shape.w, shape.h);
    nvgFillPaint(vg, nvgImagePattern(vg, picture.x, picture.y, picture.w, picture.h, 0, image, alpha));
    nvgFill(vg);
}

void fillImage(NVGcontext* vg, int image, float x, float y, float w, float h, float r, float alpha) {
    fillImageAt(vg, image, {x, y, w, h}, r, {x, y, w, h}, alpha);
}

float pill(NVGcontext* vg, float x, float y, const char* label, bool main, bool focused, float w) {
    const char* font = main ? theme::kBold : theme::kSemiBold;
    if (w <= 0) w = textWidth(vg, label, 20, font) + (main ? 76 : 52);
    fillRound(vg, x, y, w, kPillH, kPillH / 2, main ? theme::white() : theme::card());
    text(vg, x + w / 2, y + kPillH / 2, label, 20, font, main ? theme::ink() : theme::white(), NVG_ALIGN_CENTER);
    if (focused) focusRing(vg, x, y, w, kPillH, kPillH / 2);
    return w;
}

void panelRow(NVGcontext* vg, float x, float y, float w, Symbol symbol, const std::string& label, bool faint, bool focused) {
    fillRound(vg, x, y, w, 56, 16, theme::soft());
    drawSymbol(vg, symbol, x + 30, y + 28, 24, theme::white());
    text(vg, x + 58, y + 28, label, 18, theme::kSemiBold, theme::white(faint ? 0.6f : 1), NVG_ALIGN_LEFT, w - 70);
    if (focused) focusRing(vg, x, y, w, 56, 16);
}

void drawSwitch(NVGcontext* vg, float right, float cy, bool on) {
    const float w = 52, h = 30, x = right - w;
    fillRound(vg, x, cy - h / 2, w, h, h / 2, on ? theme::white() : theme::white(0.22f));
    nvgBeginPath(vg);
    nvgCircle(vg, on ? right - h / 2 : x + h / 2, cy, 11);
    nvgFillColor(vg, on ? theme::ink() : theme::white());
    nvgFill(vg);
}

float drawChoice(NVGcontext* vg, float right, float cy, const std::string& value, float maxW) {
    auto arrow = [&](float x, float d) {
        nvgBeginPath(vg);
        nvgMoveTo(vg, x, cy - 6), nvgLineTo(vg, x + d, cy), nvgLineTo(vg, x, cy + 6);
        nvgStrokeColor(vg, theme::white(0.8f));
        nvgStrokeWidth(vg, 2);
        nvgLineCap(vg, NVG_ROUND);
        nvgStroke(vg);
    };
    arrow(right - 6, 6);
    const float w = text(vg, right - 20, cy, value, 19, theme::kMedium, theme::white(), NVG_ALIGN_RIGHT, maxW - 40);
    arrow(right - 20 - w - 14, -6);
    return right - 20 - w - 20;
}

void drawBattery(NVGcontext* vg, float x, float cy, int battery, bool charging) {
    const Rect body {x + 1, cy - 7, 25, 14};
    const NVGcolor line = charging ? theme::heliumLight() : theme::white();
    if (charging) {
        glowRound(vg, body, 4, 3.5f, 14, 0.65f);
        glowRound(vg, body, 4, 1.5f, 5, 1);
        fillRound(vg, body.x, body.y, body.w, body.h, 4, theme::helium(0.25f));
    }
    nvgBeginPath(vg);
    nvgRoundedRect(vg, body.x, body.y, body.w, body.h, 4);
    nvgStrokeColor(vg, line);
    nvgStrokeWidth(vg, 1.7f);
    nvgStroke(vg);
    const float level = float(std::clamp(battery, 0, 100)) / 100;
    const NVGcolor low = battery <= 15 ? nvgRGB(0xff, 0x6b, 0x5e) : theme::white();
    fillRound(vg, x + 3.5f, cy - 4.5f, std::max(3.0f, 20 * level), 9, 2, charging ? theme::helium() : low);
    fillRound(vg, x + 27.5f, cy - 3, 2, 6, 1, line);
    if (!charging) return;
    nvgBeginPath(vg);  // the bolt, with a dark edge so it stands out at any level
    nvgMoveTo(vg, x + 15.3f, cy - 6.8f);
    nvgLineTo(vg, x + 9.1f, cy + 0.9f);
    nvgLineTo(vg, x + 13.2f, cy + 0.9f);
    nvgLineTo(vg, x + 11.9f, cy + 6.8f);
    nvgLineTo(vg, x + 18.1f, cy - 0.9f);
    nvgLineTo(vg, x + 14, cy - 0.9f);
    nvgClosePath(vg);
    nvgLineJoin(vg, NVG_ROUND);
    nvgStrokeColor(vg, nvgRGB(0x14, 0x0d, 0x0b));
    nvgStrokeWidth(vg, 2);
    nvgStroke(vg);
    nvgFillColor(vg, theme::white());
    nvgFill(vg);
    nvgLineJoin(vg, NVG_MITER);
}

float drawStatus(NVGcontext* vg, float right, float cy, const SystemStatus& sys, int battery, const AppSettings& s) {
    const std::time_t now = std::time(nullptr);
    std::tm tm {};
    localtime_r(&now, &tm);
    const ClockText parts = clockText(tm, s, true);
    float x = right - text(vg, right, cy, parts.suffix.empty() ? parts.time : parts.time + " " + parts.suffix, 24, theme::kSemiBold,
                           theme::white(), NVG_ALIGN_RIGHT);
    if (battery >= 0) {
        x -= 16 + 30;
        drawBattery(vg, x, cy, battery, sys.charging);
        x -= 8 + text(vg, x - 8, cy, std::to_string(std::clamp(battery, 0, 100)) + "%", 20, theme::kMedium, theme::white(), NVG_ALIGN_RIGHT);
    }
    if (sys.hasNet) {
        x -= 16 + 24;
        drawSymbol(vg, sys.wired ? Symbol::Tv : Symbol::Wifi, x + 12, cy, 24, theme::white(sys.connected ? 1 : 0.35f), 2);
    }
    return x;
}

bool ownIconSource(const Platform& p, const AppEntry& e, IconSource& out) {
    if (e.kind == AppEntry::Kind::Homebrew) {
        if (!e.icon.iconSize) return false;
        out.realPath = p.sdRoot() + e.nroPath;
        out.offset = e.icon.iconOffset;
        out.size = e.icon.iconSize;
        return true;
    }
    out.realPath = p.sdRoot() + Library::gameIconPath(e.appId);
    return true;
}

Icon iconOf(IconCache& icons, const Platform& p, const AppEntry& e, int px) {
    if (const std::string& picture = appLook(e).picture; !picture.empty()) {
        const Fit fit = picture.starts_with("sgdb-logo-") ? Fit::Whole : Fit::Square;
        const Icon icon = icons.get("picture:" + picture, fileSource(p.sdRoot() + "/config/HeliumNX/pictures/" + picture), px, fit);
        if (!icon.failed) return icon;
    }
    IconSource src;
    return ownIconSource(p, e, src) ? icons.get(entryKey(e), src, px) : Icon {};
}

std::string artOf(const Platform& p, const AppEntry& e, ArtKind kind) {
    if (const std::string& own = appLook(e).art(kind); !own.empty()) return p.sdRoot() + "/config/HeliumNX/pictures/" + own;
    if (kind == ArtKind::Card) return artOf(p, e, ArtKind::Hero);
    return foundArtOf(e, kind);
}

std::string foundArtOf(const AppEntry& e, ArtKind kind) { return g_art ? g_art->file(entryKey(e), kind) : std::string(); }

int64_t foundBackId(const AppEntry& e) {
    if (!g_art) return 0;
    const auto it = g_art->index().find(entryKey(e));
    return it == g_art->index().end() ? 0 : it->second.backId;
}

void drawIcon(NVGcontext* vg, IconCache& icons, const Platform& p, const AppEntry& e, float x, float y, float side, float r) {
    const Icon icon = iconOf(icons, p, e, side * p.pixelScale() > 128 ? 256 : 128);
    if (icon.image) return fillImage(vg, icon.image, x, y, side, side, r);
    fillRound(vg, x, y, side, side, r, colorFor(entryKey(e)));
    text(vg, x + side / 2, y + side / 2, initial(e.name), side * 0.46f, theme::kBold, theme::white(), NVG_ALIGN_CENTER);
}

void drawCover(NVGcontext* vg, IconCache& icons, const Platform& p, const AppEntry& e, float x, float y, float w, float h, float r) {
    if (const std::string path = artOf(p, e, ArtKind::Cover); !path.empty()) {
        const Icon art = icons.get(path, fileSource(path), kCoverW, kCoverH, Fit::Crop);
        if (art.image) {  // a picture of another shape was cropped to this one, or is smaller
            const float k = std::max(w / float(art.w), h / float(art.h)), pw = float(art.w) * k, ph = float(art.h) * k;
            return fillImageAt(vg, art.image, {x, y, w, h}, r, {x + (w - pw) / 2, y + (h - ph) / 2, pw, ph});
        }
        if (!art.failed) return fillRound(vg, x, y, w, h, r, theme::white(0.08f));  // on its way
    }
    // A card in the icon's own colour.
    const Icon icon = iconOf(icons, p, e, w * p.pixelScale() > 128 ? 256 : 128);
    NVGcolor top = icon.image ? icon.edge : colorFor(entryKey(e));
    top = nvgLerpRGBA(top, nvgRGB(0x2a, 0x2f, 0x3c), 0.35f);
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, w, h, r);
    nvgFillPaint(vg, nvgLinearGradient(vg, x, y, x, y + h, top, nvgLerpRGBA(top, nvgRGB(0x0c, 0x0e, 0x13), 0.7f)));
    nvgFill(vg);
    const float side = w * 0.62f;
    drawIcon(vg, icons, p, e, x + (w - side) / 2, y + h * 0.17f, side, side * 0.18f);
    // The name on up to two lines.
    nvgFontFace(vg, theme::kSemiBold);
    nvgFontSize(vg, w > 140 ? 17 : 15);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    NVGtextRow rows[2];
    const int n = nvgTextBreakLines(vg, e.name.c_str(), nullptr, w - 16, rows, 2);
    const float line = w > 140 ? 21 : 19, cy = y + h * 0.17f + side + (h * 0.83f - side) / 2;
    nvgFillColor(vg, theme::white());
    for (int i = 0; i < n; ++i) {
        std::string s(rows[i].start, rows[i].end);
        if (i == 1 && *rows[i].next) s = fitText(vg, s.append(" ").append(rows[i].next), w - 16);
        else s = fitText(vg, s, w - 12);
        nvgText(vg, x + w / 2, cy + (float(i) - float(n - 1) / 2) * line, s.c_str(), nullptr);
    }
}

float drawLogo(NVGcontext* vg, IconCache& icons, const Platform& p, const AppEntry& e, float x, float bottom, float maxW, float maxH, bool centred) {
    if (const std::string path = artOf(p, e, ArtKind::Logo); !path.empty()) {
        const Icon art = icons.get(path, fileSource(path), kLogoW, kLogoH, Fit::Logo);
        if (art.image) {
            const float k = std::min(maxW / float(art.w), maxH / float(art.h)), w = float(art.w) * k, h = float(art.h) * k;
            fillImage(vg, art.image, centred ? x - w / 2 : x, bottom - h, w, h, 0);
            return h;
        }
        if (!art.failed) return maxH;  // on its way: no name that flashes by
    }
    // The name: up to two lines, smaller until it fits.
    nvgFontFace(vg, theme::kBold);
    nvgTextAlign(vg, (centred ? NVG_ALIGN_CENTER : NVG_ALIGN_LEFT) | NVG_ALIGN_MIDDLE);
    NVGtextRow rows[3];
    float size = 60;
    int n = 0;
    for (int step = 0; step < 6; ++step) {
        size = 60 - 6 * float(step);
        nvgFontSize(vg, size);
        n = nvgTextBreakLines(vg, e.name.c_str(), nullptr, maxW, rows, 3);
        // A last word alone on a line looks odd: a little smaller, and it is one line.
        const bool lonely = n == 2 && size > 42 && rows[1].width < rows[0].width * 0.35f;
        if (n <= 2 && !lonely && float(n) * size * 1.1f <= maxH) break;
    }
    n = std::min(n, 2);
    const float line = size * 1.1f, h = line * float(n);
    nvgFillColor(vg, theme::white());
    for (int i = 0; i < n; ++i) {
        const std::string s = fitText(vg, std::string(rows[i].start, rows[i].end), maxW);
        nvgText(vg, x, bottom - h + line * (float(i) + 0.5f), s.c_str(), nullptr);
    }
    return h;
}

void drawNewBadge(NVGcontext* vg, float right, float y) {
    fillRound(vg, right - 46, y, 46, 24, 12, theme::white());
    text(vg, right - 23, y + 12, "New", 14, theme::kBold, theme::ink(), NVG_ALIGN_CENTER);
}

float openBadgeH(float size) { return size * 1.7f; }

void drawOpenBadge(NVGcontext* vg, float x, float y, float size) {
    const float w = textWidth(vg, "Open", size, theme::kBold) + 1.2f * size, h = openBadgeH(size);
    fillRound(vg, x, y, w, h, h / 2, theme::helium());
    text(vg, x + w / 2, y + h / 2, "Open", size, theme::kBold, nvgRGB(0x14, 0x0d, 0x0b), NVG_ALIGN_CENTER);
}

const char* kindLabel(const AppEntry& e) {
    if (e.kind == AppEntry::Kind::Game) return e.forwarder ? "Forwarder" : "Game";
    return "Homebrew";
}

}  // namespace ltnx::ui
