// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Shared pieces of every screen: fonts, page titles and the button labels at the bottom.
#pragma once

#include <nanovg.h>

#include "platform/platform.hpp"

namespace ltnx::ui {

// The logo on a plain background, for while the launcher loads. Needs no fonts.
void drawStart(NVGcontext* vg);
// The logo by itself. kStartMark is its size in drawStart(), in the middle of the screen.
constexpr float kStartMark = 256;
void drawMark(NVGcontext* vg, float cx, float cy, float size);
bool loadFonts(NVGcontext* vg, const Platform& p);

constexpr float kFooterCy = 720 - 34;
constexpr float kTitleCy = 50;

// "All apps", top left. Returns its right edge.
float drawTitle(NVGcontext* vg, const char* title, float x);
// A button label ("A Start"), drawn leftwards from `right` or rightwards from `left`. Both return
// the edge where the next one goes.
float drawHint(NVGcontext* vg, float right, const char* glyph, const char* label);
float drawHintLeft(NVGcontext* vg, float left, const char* glyph, const char* label);
// The labels work as buttons too. Drawing one notes where it is; clearHints() starts a new frame
// (or covers what is below a panel).
void clearHints();
// Turns a tap on a label into its button. True while a finger is on one: skip this input.
bool tapHints(Input& in);
// A message in place of the labels at the left.
void drawFooterNote(NVGcontext* vg, float x, const std::string& text, bool error, float maxW);

}  // namespace ltnx::ui
