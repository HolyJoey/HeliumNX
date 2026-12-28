// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Colours, fonts and sizes of every screen (1280x720). Dark, with white as the only accent, so the
// artwork brings the colour.
#pragma once

#include <nanovg.h>

namespace ltnx::theme {

inline NVGcolor white(float a = 1) { return nvgRGBAf(1, 1, 1, a); }
inline NVGcolor ink() { return nvgRGB(0x14, 0x16, 0x1c); }                     // text on white
inline NVGcolor ground(float a = 1) { return nvgRGBAf(0.047f, 0.055f, 0.075f, a); }  // #0c0e13, behind everything
inline NVGcolor shade(float a) { return nvgRGBAf(0.039f, 0.043f, 0.063f, a); }  // #0a0b10, over artwork
inline NVGcolor panel() { return nvgRGBAf(0.09f, 0.102f, 0.133f, 0.96f); }     // #171a22, floating panels
inline NVGcolor card() { return nvgRGBAf(0.106f, 0.118f, 0.153f, 0.76f); }     // cards and buttons on artwork
inline NVGcolor soft() { return white(0.12f); }                                // buttons on a panel
inline NVGcolor muted() { return white(0.72f); }
inline NVGcolor danger() { return nvgRGB(0xc2, 0x35, 0x2b); }
inline NVGcolor warning() { return nvgRGB(0xff, 0xb4, 0xa8); }                 // error text

// From the logo (assets/logo.svg): what is open now.
inline NVGcolor helium(float a = 1) { return nvgRGBAf(1, 0.478f, 0.302f, a); }  // #ff7a4d
inline NVGcolor heliumLight() { return nvgRGB(0xff, 0xb4, 0x91); }

// NanoVG font names, loaded by loadFonts(). Figtree.
constexpr const char* kRegular = "regular";    // 400
constexpr const char* kMedium = "medium";      // 500
constexpr const char* kSemiBold = "semibold";  // 600
constexpr const char* kBold = "bold";          // 700

constexpr float kMargin = 56;  // left and right
constexpr float kRight = 1280 - kMargin;

}  // namespace ltnx::theme
