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
// Same, drawn rightwards from `left`. Returns its right edge.
float drawHintLeft(NVGcontext* vg, float left, const char* glyph, const char* label);
// A whole screen with a title and one line, for "Starting…" and errors.
void drawMessageScreen(NVGcontext* vg, const char* title, const char* line);
// Small text at the footer's left.
void drawFooterNote(NVGcontext* vg, const char* text, NVGcolor color);

constexpr float kFooterCy = 720 - 36;

}  // namespace ltnx::ui
