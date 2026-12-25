// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// GLFW window and NanoVG's OpenGL 3 backend. PC only.
#pragma once

struct GLFWwindow;
struct NVGcontext;

namespace ltnx {

class GlGfx {
public:
    static constexpr int kWidth = 1280;
    static constexpr int kHeight = 720;

    bool init();      // opens a 1280x720 window
    void shutdown();

    GLFWwindow* window() const { return window_; }
    NVGcontext* nvg() const;
    NVGcontext* beginFrame();
    void endFrame();
    float scale() const { return scale_; }  // pixels per unit

private:
    GLFWwindow* window_ = nullptr;
    NVGcontext* vg_ = nullptr;
    float scale_ = 1;
};

}  // namespace ltnx
