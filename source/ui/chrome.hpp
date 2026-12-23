// Shared pieces of every screen: background, title, footer hints, fonts.
#pragma once

#include <nanovg.h>

#include "platform/platform.hpp"

namespace ltnx::ui {

bool loadFonts(NVGcontext* vg, const Platform& p);

void drawBackground(NVGcontext* vg, float parallax = 0);
void drawTitle(NVGcontext* vg, const char* title);
// Footer button hint ("(+) Exit"), drawn leftwards from `right`. Returns its left edge.
float drawHint(NVGcontext* vg, float right, const char* glyph, const char* label);
// The button itself: a circle, or for L, R, ZL and ZR a bumper. Returns half its width.
float drawButton(NVGcontext* vg, float cx, float cy, const char* glyph, NVGcolor fill, NVGcolor text);
float buttonHalfWidth(const char* glyph);
// Same, drawn rightwards from `left`. Returns its right edge.
float drawHintLeft(NVGcontext* vg, float left, const char* glyph, const char* label);
// The labels at the bottom ("A Launch") work as buttons too. Drawing one notes where
// it is; clearHints() starts a new frame (or covers what is below a panel).
void clearHints();
void addHint(NVGcontext* vg, float x0, float x1, float cy, const char* glyph);
// Turns a tap on a label into its button. True while a finger is on one: skip this input.
bool tapHints(Input& in);
// Small text at the footer's left.
void drawFooterNote(NVGcontext* vg, const char* text, NVGcolor color);

constexpr float kFooterCy = 720 - 36;

}  // namespace ltnx::ui
