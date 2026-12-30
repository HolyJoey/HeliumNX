// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// deko3d device, swapchain and the NanoVG renderer. Switch only.
#pragma once

#include <cstdint>
#include <memory>

struct NVGcontext;

namespace ltnx {
class SharedScreen;

class DkGfx {
public:
    static constexpr unsigned kWidth = 1280;
    static constexpr unsigned kHeight = 720;

    DkGfx();
    ~DkGfx();  // waits for the GPU, then frees everything in reverse order

    NVGcontext* nvg() const;
    NVGcontext* beginFrame();
    void endFrame();

    // Gives back the memory for pictures that has none in it now; between two frames. Returns how many bytes.
    uint64_t trim();

    // On a TV: 1920x1080 from the next frame on. All coordinates stay 1280x720.
    void setTv(bool on) { wantTv_ = on; }
    bool changing() const { return wantTv_ != triedTv_; }
    float scale() const;  // pixels per unit

    // A copy of every picture for the system's shared screen, until nullptr.
    void copyTo(SharedScreen* to);
    void copyAgain();  // the last picture once more
    bool missed() const { return missed_; }  // the last picture is not on the shared screen yet

private:
    bool makeScreen(unsigned w, unsigned h);
    void dropScreen();
    void fitScreen();
    void forgetCopies();
    struct State;
    std::unique_ptr<State> s_;
    bool wantTv_ = false, triedTv_ = false, missed_ = false;
};

}  // namespace ltnx
