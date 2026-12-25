// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "gfx/gl_gfx.hpp"

#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
#include <GLFW/glfw3.h>

#include <nanovg.h>
#define USE_OPENGL  // this copy of nanovg_gl.h is wrapped in #ifdef USE_OPENGL
#define NANOVG_GL3_IMPLEMENTATION
#include <nanovg_gl.h>

#include <algorithm>
#include <cstdlib>

#include "core/log.hpp"

namespace ltnx {

bool GlGfx::init() {
    glfwSetErrorCallback([](int code, const char* msg) { LOG("glfw: %d: %s", code, msg); });
    if (!glfwInit()) return false;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_STENCIL_BITS, 8);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    const bool tv = std::getenv("LTNX_TV");  // as on a TV: 1920x1080
    window_ = glfwCreateWindow(tv ? 1920 : kWidth, tv ? 1080 : kHeight, "HeliumNX (PC)", nullptr, nullptr);
    if (!window_) return false;
    glfwMakeContextCurrent(window_);
    glfwSwapInterval(1);
    vg_ = nvgCreateGL3(NVG_ANTIALIAS | NVG_STENCIL_STROKES);
    return vg_ != nullptr;
}

void GlGfx::shutdown() {
    if (vg_) nvgDeleteGL3(vg_);
    vg_ = nullptr;
    if (window_) glfwDestroyWindow(window_);
    window_ = nullptr;
    glfwTerminate();
}

NVGcontext* GlGfx::nvg() const { return vg_; }

NVGcontext* GlGfx::beginFrame() {
    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(window_, &fbw, &fbh);
    // Tiling window managers ignore the fixed size: letterbox to 16:9.
    float scale = std::min(float(fbw) / kWidth, float(fbh) / kHeight);
    int w = int(kWidth * scale), h = int(kHeight * scale);
    glViewport(0, 0, fbw, fbh);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glViewport((fbw - w) / 2, (fbh - h) / 2, w, h);
    scale_ = scale;
    nvgBeginFrame(vg_, float(kWidth), float(kHeight), scale);
    return vg_;
}

void GlGfx::endFrame() {
    nvgEndFrame(vg_);
    glfwSwapBuffers(window_);
}

}  // namespace ltnx
