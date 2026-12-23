// The lock screen: the last played game (or a picture), a large clock, the date, battery and
// network. Any button, a tap or a swipe up opens the home screen. It protects nothing.
#pragma once

#include <nanovg.h>

#include "core/config.hpp"
#include "platform/platform.hpp"
#include "ui/anim.hpp"

namespace ltnx {

class LockScreen {
public:
    enum class Action { None, Redraw, Unlocked };

    void open(bool motion) {
        motion_ = motion;
        unlocking_ = touch_ = false;
        lift_.set(0);
    }
    Action handle(const Input& in, uint64_t now);
    bool animating(uint64_t now) const { return unlocking_ || lift_.running(now); }
    // How far the lock screen is pushed up, in pixels; the home screen shows below it.
    float lift(uint64_t now) const { return lift_.value(now); }
    void draw(NVGcontext* vg, uint64_t now, int battery, const SystemStatus& sys, const AppSettings& settings);

private:
    Action unlock(uint64_t now);
    ui::Tween lift_;
    bool motion_ = true, unlocking_ = false, touch_ = false;
    float touchY0_ = 0;
};

}  // namespace ltnx
