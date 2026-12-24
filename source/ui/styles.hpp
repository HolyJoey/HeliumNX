// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The small drawings of the four home screens, to pick a style from: in Settings > Look and at the first start.
#pragma once

#include <nanovg.h>

namespace ltnx::ui {

constexpr float kStyleW = 202, kStyleH = 114;
// With its name below. scale: of the whole card.
void drawStyleCard(NVGcontext* vg, int style, float x, float y, float scale, bool on, bool focused);

}  // namespace ltnx::ui
