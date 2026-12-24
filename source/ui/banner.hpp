// A message that drops in at the top of the home screen: A opens what it is about, B or
// anything else puts it away, and so does waiting.
#pragma once

#include <nanovg.h>

#include <cstdint>
#include <string>

#include "platform/platform.hpp"
#include "ui/anim.hpp"
#include "ui/widgets.hpp"

namespace ltnx::ui {

class Banner {
public:
    enum class Result { Pass, Taken, Open };

    void show(std::string title, std::string text, bool motion, uint64_t now);
    void hide() { shown_ = false; }
    bool shown() const { return shown_; }
    bool animating(uint64_t now) const { return shown_ && drop_.running(now); }
    // Its time is over: true once.
    bool expired(uint64_t now);
    // Pass: the input is for the screen below.
    Result handle(const Input& in, uint64_t now);
    void draw(NVGcontext* vg, uint64_t now);

private:
    bool shown_ = false, touch_ = false;
    std::string title_, text_;
    uint64_t since_ = 0;
    Tween drop_;
    Rect box_;
};

}  // namespace ltnx::ui
