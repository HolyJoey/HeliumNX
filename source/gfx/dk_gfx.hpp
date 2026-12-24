// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// deko3d device, swapchain and the NanoVG renderer. Switch only.
#pragma once

#include <memory>

struct NVGcontext;

namespace ltnx {

class DkGfx {
public:
    static constexpr unsigned kWidth = 1280;
    static constexpr unsigned kHeight = 720;

    DkGfx();
    ~DkGfx();  // waits for the GPU, then frees everything in reverse order

    NVGcontext* nvg() const;
    NVGcontext* beginFrame();
    void endFrame();

private:
    struct State;
    std::unique_ptr<State> s_;
};

}  // namespace ltnx
