// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The one easing curve HolyLauncher uses: cubic-bezier(.1, .9, .2, 1).
#pragma once

#include <nanovg.h>

#include <algorithm>
#include <cstdint>

namespace ltnx::ui {

// y for x in [0, 1] on cubic-bezier(x1, y1, x2, y2).
float cubicBezier(float x1, float y1, float x2, float y2, float x);
inline float ease(float t) { return cubicBezier(0.1f, 0.9f, 0.2f, 1.0f, t); }

struct Tween {
    float from = 0, to = 0;
    uint64_t start = 0, duration = 0;  // ms

    void set(float value) { from = to = value, duration = 0; }
    void animate(float fromValue, float toValue, uint64_t now, uint64_t ms) {
        from = fromValue, to = toValue, start = now, duration = ms;
    }
    bool running(uint64_t now) const { return duration && now < start + duration; }
    float value(uint64_t now) const {
        if (!running(now)) return to;
        float t = float(now - start) / float(duration);
        return from + (to - from) * ease(t);
    }
};

// Page entrance, as in Windows 8: a page's content slides in from the right and
// fades in. The main loop sets how long the page has been open before each draw.
constexpr float kEnterMs = 480, kEnterStaggerMs = 160;
inline float& pageAgeMs() {
    static float ms = 1e6f;
    return ms;
}
// 1 when the page opens, 0 once the content has arrived.
inline float entering(float delayMs = 0) {
    return 1 - ease(std::clamp((pageAgeMs() - delayMs) / kEnterMs, 0.0f, 1.0f));
}
struct EnterScope {  // slides and fades everything drawn while it exists
    EnterScope(NVGcontext* v, float distance, float delayMs = 0) : vg(v) {
        const float e = entering(delayMs);
        nvgSave(vg);
        if (e > 0) {
            nvgTranslate(vg, e * distance, 0);
            nvgGlobalAlpha(vg, 1 - e);
        }
    }
    ~EnterScope() { nvgRestore(vg); }
    EnterScope(const EnterScope&) = delete;
    EnterScope& operator=(const EnterScope&) = delete;
    NVGcontext* vg;
};

}  // namespace ltnx::ui
