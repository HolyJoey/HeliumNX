// The picture and colour of an app's tile: its own icon, a picture from
// /config/TilesNX/pictures, or one from SteamGridDB.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/looks.hpp"
#include "core/steamgrid.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"

namespace ltnx {

class LookScreen {
public:
    enum class Action { None, Redraw, Changed, Back, Exit };

    LookScreen(Platform& p, IconCache& icons);

    void open(const AppEntry& e, const AppLook& look);
    // Frees the pictures and stops the search. Call when leaving the page.
    void close(NVGcontext* vg);
    const AppEntry& entry() const { return entry_; }
    const AppLook& look() const { return look_; }

    Action handle(const Input& in);
    // Takes in what arrived from the network. Changed: a download finished and is the picture now.
    Action poll(NVGcontext* vg);
    bool busy() { return grid_.busy(); }
    void draw(NVGcontext* vg);

private:
    int count() const { return 1 + int(own_.size() + found_.size()); }
    bool isCurrent(int cell) const;
    Action pick(int cell);
    Action pickColour(int index);
    void moveTo(int cell);
    void search(const std::string& name);
    std::string statusLine();
    void wantThumbs(NVGcontext* vg);
    void drawCell(NVGcontext* vg, int cell, float x, float y);
    void drawColours(NVGcontext* vg);

    Platform& p_;
    IconCache& icons_;
    SteamGrid grid_;
    AppEntry entry_;
    AppLook look_;
    std::string term_;                // what was searched for
    std::vector<std::string> own_;    // files in /config/TilesNX/pictures
    std::vector<GridPicture> found_;
    std::map<int64_t, int> thumbs_;   // NanoVG images by picture id; 0 = unreadable
    std::vector<SteamGrid::Thumb> waiting_;  // arrived, not on the GPU yet
    std::set<int64_t> drawn_;  // in the last frame
    SteamGrid::State shownState_ = SteamGrid::State::Idle;
    std::string error_;
    bool downloading_ = false;
    int row_ = 1;     // 0 colours, 1 pictures
    int colour_ = 0;  // 0 automatic, then backgroundColours()
    int focus_ = 0, top_ = 0;  // cell; first row shown
    bool touchActive_ = false, dragged_ = false;
    float touchX0_ = 0, touchY0_ = 0;
    int top0_ = 0;
};

}  // namespace ltnx
