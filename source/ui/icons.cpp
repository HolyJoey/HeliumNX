// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "ui/icons.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ltnx::ui {
namespace {

constexpr float kPi = 3.14159265f;

// SVG path commands M L H V Z A C (and lower case), plus "O cx cy r" for a circle.
const char* pathOf(Symbol s) {
    switch (s) {
        case Symbol::Folder: return "M3 6h6l2 3h10v10H3z";
        case Symbol::Store: return "M5 8h14l1 12H4zM9 8a3 3 0 0 1 6 0";
        case Symbol::Save: return "M12 4v11M7.5 11l4.5 4.5 4.5-4.5M5 20h14";
        case Symbol::Sd: return "M6 3h9l4 4v14H6zM10 3v4M13 3v4";
        case Symbol::Wifi: return "M3 9.5a13 13 0 0 1 18 0M6.5 13a8 8 0 0 1 11 0M10 16.5a3 3 0 0 1 4 0M12 19.6v.1";
        case Symbol::Gear: return "M4 7h9M17 7h3M4 17h3M11 17h9O15 7 2O9 17 2";
        case Symbol::Grid: return "M4 4h7v7H4zM13 4h7v7h-7zM4 13h7v7H4zM13 13h7v7h-7z";
        case Symbol::Search: return "O10.5 10.5 6M15 15l5.5 5.5";
        case Symbol::Home: return "M4 11l8-7 8 7v9h-5v-6H9v6H4z";
        case Symbol::Controller: return "M7 8h10a5 5 0 0 1 4.5 6.5c-.8 2.3-3 2.3-4.5.5l-1-1H8l-1 1c-1.5 1.8-3.7 1.8-4.5-.5A5 5 0 0 1 7 8zM7.5 10v3M6 11.5h3M15.5 10.5h.1M17.5 12.5h.1";
        case Symbol::Download: return "M12 4v10M8 10.5l4 4 4-4M5 15v4h14v-4";
        case Symbol::Usb: return "M12 4v13M12 14.5l-5-3V9M12 12.5l5-3V7M10 5.5l2-2.5 2 2.5O12 19 2O7 8 1M16 5h2v2h-2z";
        case Symbol::Bluetooth: return "M7 7l10 10-5 4V3l5 4L7 17";
        case Symbol::Sun: return "O12 12 4M12 3v2M12 19v2M3 12h2M19 12h2M5.6 5.6L7 7M17 17l1.4 1.4M18.4 5.6L17 7M7 17l-1.4 1.4";
        case Symbol::Volume: return "M4 9h4l5-4v14l-5-4H4zM16.5 9a4 4 0 0 1 0 6M19 6.5a8 8 0 0 1 0 11";
        case Symbol::Vibration: return "M8 4h8v16H8zM4.5 8v8M19.5 8v8";
        case Symbol::Moon: return "M19 14.5A8 8 0 1 1 9.5 5a6.5 6.5 0 0 0 9.5 9.5z";
        case Symbol::Motion: return "M10 6h10v12H10zM3 9h4M2 12h5M3 15h4";
        case Symbol::Nfc: return "M5 18V6l14 12V6";
        case Symbol::Power: return "M12 3v9M7 6a8 8 0 1 0 10 0";
        case Symbol::Cpu: return "M7 7h10v10H7zM10 3v4M14 3v4M10 17v4M14 17v4M3 10h4M3 14h4M17 10h4M17 14h4";
        case Symbol::Clock: return "O12 12 8.5M12 7v5l3.5 2";
        case Symbol::Picture: return "M4 5h16v14H4zM4 16l5-5 4 4 3-2 4 3O15.5 9 1.3";
        case Symbol::Cross: return "M6 6l12 12M18 6L6 18";
        case Symbol::Play: return "M8 5l11 7-11 7z";
        case Symbol::Pause: return "M9 5v14M15 5v14";
        case Symbol::Next: return "M6 5l10 7-10 7zM19 5v14";
        case Symbol::Repeat: return "M5 5v14M9 5l11 7-11 7z";
        case Symbol::Forwarder: return "M12 5H5v14h14v-7M11 13l9-9M14 4h6v6";
        case Symbol::Pin: return "M8 4h8M9.500 4v7L7 14h10l-2.500-3V4M12 14v6";
        case Symbol::Unpin: return "M8 4h8M9.500 4v7L7 14h10l-2.500-3V4M12 14v6M4 4l16 16";
        case Symbol::Pencil: return "M5 19l1-4L16.500 4.500l3 3L9 18zM14 7l3 3";
        case Symbol::Eye: return "M2.500 12a11 11 0 0 1 19 0a11 11 0 0 1-19 0zO12 12 3";
        case Symbol::Back: return "M20 12H5M11 6l-6 6 6 6";
        case Symbol::Lock: return "M5 11h14v9H5zM8 11V8a4 4 0 0 1 8 0v3";
        case Symbol::Blur: return "M12 3.500l5 6.500a6.300 6.300 0 1 1-10 0zM9 14.500a3 3 0 0 0 3 3";
        case Symbol::User: return "O12 8 4M4.500 20.500a7.500 7.500 0 0 1 15 0";
        case Symbol::Info: return "O12 12 8.5M12 11v5.500M12 7.500v.1";
        case Symbol::Thermometer: return "M10 13V5.500a2 2 0 0 1 4 0V13a4.200 4.200 0 1 1-4 0zM12 9v7";
        case Symbol::Tv: return "M3 5h18v12H3zM8 21h8M12 17v4";
        case Symbol::Restore: return "M4 5v5h5M4.500 10a8 8 0 1 1-.4 4M12 8v4.500l3 2";
        case Symbol::Module: return "M12 3l8 4.500v9L12 21l-8-4.500v-9zM4 7.500l8 4.500 8-4.500M12 12v9";
        case Symbol::Check: return "M5 12.500l4.500 4.500L19 7.500";
        case Symbol::Plus: return "M12 5v14M5 12h14";
        case Symbol::Trophy: return "M7 4h10v5a5 5 0 0 1-10 0zM7 5.500H3.500V7A3.500 3.500 0 0 0 7 10.500M17 5.500h3.500V7a3.500 3.500 0 0 1-3.500 3.500M12 14v4M8 20h8";
        case Symbol::Stamp: return "M5 20.500h14M4.500 17v-2.500h15V17zM10 14.500c0-2.500-2-3.500-2-6.500a4 4 0 0 1 8 0c0 3-2 4-2 6.500";
        case Symbol::Exit: return "M13 4H5v16h8M10 12h10M16 8l4 4-4 4";
    }
    return "";
}

// An SVG arc from (x1, y1), circles only (all icons use rx = ry), as Bezier curves.
void arcTo(NVGcontext* vg, float x1, float y1, float r, bool large, bool sweep, float x2, float y2) {
    const float dx = (x1 - x2) / 2, dy = (y1 - y2) / 2, d2 = dx * dx + dy * dy;
    if (d2 < 1e-9f) return;
    r = std::max(r, std::sqrt(d2));
    const float k = std::sqrt(std::max(0.0f, r * r / d2 - 1)) * (large == sweep ? -1.0f : 1.0f);
    const float cx = (x1 + x2) / 2 + k * dy, cy = (y1 + y2) / 2 - k * dx;
    const float a0 = std::atan2(y1 - cy, x1 - cx);
    float da = std::atan2(y2 - cy, x2 - cx) - a0;
    if (sweep && da < 0) da += 2 * kPi;
    if (!sweep && da > 0) da -= 2 * kPi;
    const int n = std::max(1, int(std::ceil(std::fabs(da) / (kPi / 2))));
    const float step = da / float(n), t = 4.0f / 3 * std::tan(step / 4) * r;
    for (int i = 0; i < n; ++i) {
        const float a = a0 + step * float(i), b = a + step;
        const float ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
        nvgBezierTo(vg, cx + r * ca - t * sa, cy + r * sa + t * ca, cx + r * cb + t * sb, cy + r * sb - t * cb, cx + r * cb, cy + r * sb);
    }
}

void drawPath(NVGcontext* vg, const char* p) {
    float x = 0, y = 0, x0 = 0, y0 = 0;
    char cmd = 0;
    auto number = [&] {
        while (*p == ' ' || *p == ',') ++p;
        // By hand: strtof would read "0" and "01" of an arc's flags together, and needs a locale.
        float sign = 1, v = 0;
        if (*p == '-') sign = -1, ++p;
        while (*p >= '0' && *p <= '9') v = v * 10 + float(*p++ - '0');
        if (*p == '.') {
            float place = 0.1f;
            for (++p; *p >= '0' && *p <= '9'; place /= 10) v += place * float(*p++ - '0');
        }
        return sign * v;
    };
    while (*p) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) cmd = *p++;
        const bool rel = cmd >= 'a';
        const float bx = rel ? x : 0, by = rel ? y : 0;
        switch (rel ? char(cmd - 'a' + 'A') : cmd) {
            case 'M':
                x = bx + number(), y = by + number();
                x0 = x, y0 = y;
                nvgMoveTo(vg, x, y);
                cmd = rel ? 'l' : 'L';  // more pairs are lines
                break;
            case 'L': x = bx + number(), y = by + number(), nvgLineTo(vg, x, y); break;
            case 'H': x = bx + number(), nvgLineTo(vg, x, y); break;
            case 'V': y = by + number(), nvgLineTo(vg, x, y); break;
            case 'C': {
                float c[6];
                for (int i = 0; i < 6; ++i) c[i] = (i % 2 ? by : bx) + number();
                nvgBezierTo(vg, c[0], c[1], c[2], c[3], c[4], c[5]);
                x = c[4], y = c[5];
                break;
            }
            case 'A': {
                const float r = number();
                number(), number();  // ry and the rotation
                const bool large = number() > 0, sweep = number() > 0;
                const float tx = bx + number(), ty = by + number();
                arcTo(vg, x, y, r, large, sweep, tx, ty);
                x = tx, y = ty;
                break;
            }
            case 'O': {
                const float cx = number(), cy = number();
                nvgCircle(vg, cx, cy, number());
                break;
            }
            case 'Z':
                nvgClosePath(vg);
                x = x0, y = y0;
                break;
            default: return;
        }
    }
}

}  // namespace

void drawSymbol(NVGcontext* vg, Symbol s, float cx, float cy, float size, NVGcolor color, float stroke) {
    nvgSave(vg);
    nvgTranslate(vg, cx - size / 2, cy - size / 2);
    nvgScale(vg, size / 24, size / 24);
    nvgLineCap(vg, NVG_ROUND);
    nvgLineJoin(vg, NVG_ROUND);
    nvgBeginPath(vg);
    drawPath(vg, pathOf(s));
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, stroke);
    nvgStroke(vg);
    nvgRestore(vg);
}

}  // namespace ltnx::ui
