// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Shared pieces of every screen: fonts, page titles and the button labels at the bottom.
#pragma once

#include <nanovg.h>

#include <initializer_list>

#include "platform/platform.hpp"
#include "ui/widgets.hpp"

namespace ltnx::ui {

// The logo among dark tiles, for while the launcher loads. Needs no fonts.
void drawStart(NVGcontext* vg, bool lock = false);  // lock: beside the clock, with the name (needs them)
bool loadFonts(NVGcontext* vg, const Platform& p);
void addSystemFonts(NVGcontext* vg, const Platform& p);  // for the characters ours lack; needs openServices()

constexpr float kFooterCy = 720 - 34;
constexpr float kTitleCy = 50;

// "All apps", top left. Returns its right edge.
float drawTitle(NVGcontext* vg, const char* title, float x);
// A button label ("A Start"), drawn leftwards from `right` or rightwards from `left`. Both return
// the edge where the next one goes.
float drawHint(NVGcontext* vg, float right, const char* glyph, const char* label);
float drawHintLeft(NVGcontext* vg, float left, const char* glyph, const char* label);
float drawHintAt(NVGcontext* vg, float right, float cy, const char* glyph, const char* label);  // drawHint() at another height
// Where the labels at the left are, as drawn in this frame. Empty if there are none.
Rect leftHints();
// The logo in the middle with a title, a line below it and its buttons.
struct HintLabel {
    const char *glyph, *label;
};
void drawHello(NVGcontext* vg, const char* title, const char* line, std::initializer_list<HintLabel> hints);
void drawWelcome(NVGcontext* vg, bool music);  // music: it is on
const char* musicHint(bool on);  // what Y does at the first start and in the tour  // the first start, and the tour from Settings
// The labels work as buttons too. Drawing one notes where it is; clearHints() starts a new frame
// (or covers what is below a panel).
void clearHints();
// Turns a tap on a label into its button. True while a finger is on one: skip this input.
bool tapHints(Input& in);
// A message in place of the labels at the left.
void drawFooterNote(NVGcontext* vg, float x, const std::string& text, bool error, float maxW);

}  // namespace ltnx::ui
