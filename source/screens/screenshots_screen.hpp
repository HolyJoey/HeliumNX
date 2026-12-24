// Screenshots: those of the system that runs now (emuMMC or sysMMC), newest first. X shows the
// other system's. A shows one full screen. View only.
#pragma once

#include <string>
#include <vector>

#include "core/config.hpp"
#include "core/screenshots.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "ui/anim.hpp"

namespace ltnx {

class ScreenshotsScreen {
public:
    enum class Action { None, Redraw, Back, Exit };

    ScreenshotsScreen(Platform& p, IconCache& icons);

    void open(const AppSettings& settings);
    void close();  // stops reading the folder
    bool poll();   // true: draw again
    Action handle(const Input& in, uint64_t now);
    bool animating(uint64_t now) const { return scroll_.running(now) || (touch_ && dragging_); }
    void draw(NVGcontext* vg, uint64_t now);

private:
    void load(size_t album);
    void moveTo(int index, uint64_t now);
    float maxScroll() const;
    int at(float x, float y) const;  // -1: none
    std::string when(const Shot& s) const;
    void drawOne(NVGcontext* vg);

    Platform& p_;
    IconCache& icons_;
    ShotFinder finder_;
    AppSettings settings_;
    std::vector<Album> albums_;
    size_t album_ = 0;
    ShotList list_;
    int sel_ = 0;
    bool full_ = false;
    ui::Tween scroll_;
    bool touch_ = false, dragging_ = false;
    float touchX0_ = 0, touchY0_ = 0, scroll0_ = 0;
};

}  // namespace ltnx
