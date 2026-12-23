// All apps, as in the mockup's "Apps" screen: columns of rows scrolling
// sideways, sorted by name or by type, filtered with the system keyboard.
#pragma once

#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "core/looks.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "ui/anim.hpp"

namespace ltnx {

class AppsScreen {
public:
    enum class Action { None, Redraw, Launch, Details, TogglePin, Back, Exit };

    // `layout` is read for the pinned ticks; it must outlive the screen.
    // `looks` for hidden and new apps, likewise.
    AppsScreen(Platform& p, IconCache& icons, const StartLayout& layout, const LookStore& looks)
        : p_(p), icons_(icons), layout_(layout), looks_(looks) {}

    void setShowHidden(bool show);

    // New catalog from a rescan; keeps the selected entry where possible.
    void setEntries(const std::vector<AppEntry>& entries);
    void setStatus(std::string text, bool error);
    // Selects this entry if it is in the list (after a filter it may not be).
    void select(const AppEntry& e);

    // Adding tiles from Start's edit mode: A and a tap put an app on Start or take it off.
    void setAddMode(bool on) { addMode_ = on; }

    // Opens the keyboard to filter (the Search charm).
    void startSearch() { editFilter(); }

    Action handle(const Input& in, uint64_t now);
    bool animating(uint64_t now) const { return scrollAnim_.running(now) || touchActive_; }
    void draw(NVGcontext* vg, uint64_t now);

    const AppEntry* selected() const;

private:
    struct Cell {
        int entry = -1;      // index into entries_, or -1 for a header or a gap
        std::string header;  // section header text
    };

    void rebuild();
    void scrollTo(float target, uint64_t now, bool animate);
    void ensureVisible(uint64_t now);
    float maxScroll() const;
    int cellAt(float x, float y) const;
    bool editFilter();
    int focusCell() const;  // cell index of sel_, or -1

    Platform& p_;
    IconCache& icons_;
    const StartLayout& layout_;
    const LookStore& looks_;
    bool showHidden_ = false;
    std::vector<AppEntry> entries_;
    std::vector<Cell> cells_;
    int sel_ = -1;  // index into entries_
    bool byType_ = false;
    std::string filter_;
    bool addMode_ = false;
    const char* title() const { return addMode_ ? "Add tiles" : "Apps"; }
    int shown_ = 0;

    ui::Tween scrollAnim_;
    bool touchActive_ = false, dragging_ = false, longPressed_ = false;
    float touchX0_ = 0, touchY0_ = 0, scroll0_ = 0;
    uint64_t touchStart_ = 0;
    int pressed_ = -1;  // cell under the finger when it went down

    std::string status_;
    bool statusError_ = false;
};

}  // namespace ltnx
