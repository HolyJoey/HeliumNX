// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "ui/anim.hpp"

#include <cmath>

namespace ltnx::ui {

float cubicBezier(float x1, float y1, float x2, float y2, float x) {
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    auto bez = [](float a, float b, float t) {  // 1D bezier with P0 = 0, P3 = 1
        float u = 1 - t;
        return 3 * u * u * t * a + 3 * u * t * t * b + t * t * t;
    };
    auto dbez = [](float a, float b, float t) {
        float u = 1 - t;
        return 3 * u * u * a + 6 * u * t * (b - a) + 3 * t * t * (1 - b);
    };
    float t = x;
    for (int i = 0; i < 8; ++i) {  // Newton, then bisection if the slope is flat
        float d = dbez(x1, x2, t);
        if (std::fabs(d) < 1e-5f) break;
        t -= (bez(x1, x2, t) - x) / d;
    }
    if (t < 0 || t > 1 || std::fabs(bez(x1, x2, t) - x) > 1e-3f) {
        float lo = 0, hi = 1;
        for (int i = 0; i < 30; ++i) {
            t = (lo + hi) / 2;
            (bez(x1, x2, t) < x ? lo : hi) = t;
        }
    }
    return bez(y1, y2, t);
}

}  // namespace ltnx::ui
