// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Artwork and icon of an app: background, cover, logo and icon, and with Stage the picture on its card. Found by itself, or picked here from
// SteamGridDB or from the user's own pictures in /config/HeliumNX/pictures. Also here: which game on
// SteamGridDB it is, and which part of a background is shown.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/looks.hpp"
#include "core/steamgrid.hpp"
#include "gfx/icon_cache.hpp"
#include "gfx/pixels.hpp"
#include "platform/platform.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class LookScreen {
public:
    enum class Action { None, Redraw, Changed, Refresh /* find the artwork again */, Phone /* a picture from there */, Game /* another game on SteamGridDB: look().game */, Back };

    LookScreen(Platform& p, IconCache& icons);

    void open(const AppEntry& e, const AppLook& look, bool stage);
    // A picture that came from a phone, in our own pictures folder: it is the picture of this part now.
    void take(const std::string& name) { value() = name; }
    // Where the user's own pictures for this part go, in /config/HeliumNX/pictures: "covers/".
    std::string folder() const { return std::string(kPictureFolders[part_ == Part::Card ? 0 : int(part_)]); }
    void reopen() { mode_ = Mode::Pictures, openPart(part_); }  // after close(), with the same part
    const char* partName() const;       // "cover"
    bool wantsClear() const { return part_ == Part::Logo || part_ == Part::Icon; }
    // Frees the pictures and stops the search. Call when leaving the page.
    void close(NVGcontext* vg);
    const AppEntry& entry() const { return entry_; }
    const AppLook& look() const { return look_; }

    Action handle(const Input& in);
    // Takes in what arrived from the network. Changed: a download finished and is the picture now.
    Action poll(NVGcontext* vg);
    void rest(bool on) { grid_.rest(on); }  // around sleep
    bool busy() { return grid_.busy() || !waiting_.empty(); }
    void draw(NVGcontext* vg, uint64_t now);

private:
    enum class Part { Background, Cover, Logo, Icon, Card };
    enum class Mode { Pictures, Games, Adjust };
    struct Shape {
        int cols, rows;
        float w, h, pitchX, pitchY;
    };
    Shape shape() const;
    std::string& value();  // the file picked for this part; empty = automatic
    const std::string& value() const { return const_cast<LookScreen*>(this)->value(); }
    void openPart(Part part);
    std::vector<Part> parts() const;  // as the tabs have them
    int count() const { return 1 + int(own_.size() + found_.size()); }
    bool isCurrent(int cell) const;
    Action pick(int cell);
    void moveTo(int cell);
    void search(const std::string& name);
    std::string statusLine();
    void wantThumbs(NVGcontext* vg);
    void drawCell(NVGcontext* vg, int cell, const ui::Rect& r);
    void drawPreview(NVGcontext* vg);

    // The list of games: a row to type a name, the games, and one to go back to the best match.
    int gameRows() const { return 1 + int(games_.size()) + (look_.game ? 1 : 0); }
    void moveInGames(int row);
    Action pickGame(int row);
    Action handleGames(const Input& in);
    void drawGames(NVGcontext* vg);

    // The part of a background that is shown.
    void startAdjust();
    float room(bool across) const;  // how much sticks out of the screen, in its pixels
    void moveBy(float dx, float dy);
    void zoomTo(float zoom);
    Action saveAdjust();
    void leaveAdjust();
    void makeRoom();
    Action handleAdjust(const Input& in);
    void drawAdjust(NVGcontext* vg);

    Platform& p_;
    IconCache& icons_;
    SteamGrid grid_;
    AppEntry entry_;
    AppLook look_;
    Part part_ = Part::Background;
    std::string term_;                // what was searched for
    std::vector<std::string> own_;    // files in /config/HeliumNX/pictures: "a.jpg", "covers/a.jpg"
    std::vector<GridPicture> found_;
    std::map<int64_t, int> thumbs_;   // NanoVG images by picture id; 0 = unreadable
    std::vector<SteamGrid::Thumb> waiting_;  // arrived, not on the GPU yet
    std::set<int64_t> drawn_;  // in the last frame
    SteamGrid::State shownState_ = SteamGrid::State::Idle;
    std::string error_;
    bool downloading_ = false;
    Mode mode_ = Mode::Pictures;
    std::vector<GridGame> games_;
    GridGame game_;  // picked by the user; id 0 = the best match
    int gameFocus_ = 1, gameTop_ = 0;
    bool toFirstGame_ = false;  // once they are there
    std::vector<std::pair<int, ui::Rect>> gameHits_;
    bool opening_ = false;    // the whole picture is on its way
    Pixels source_;
    std::string base_;        // the file name it goes back to, for cutName()
    std::string baseFolder_;  // "backgrounds/", or empty
    bool foldersMade_ = false;
    void readOwn(const std::string& folder);
    PictureCut startCut_;
    bool ownStart_ = false;   // startCut_ counts; else the part that is shown without one
    bool fromGrid_ = false;   // startCut_ is of the picture on SteamGridDB, not of the file here
    int image_ = 0, imageW_ = 0, imageH_ = 0;
    int oldImage_ = 0;        // to free once no frame uses it
    bool oldUnused_ = false;
    float zoom_ = 1, atX_ = 0.5f, atY_ = 0.5f;
    float dragX_ = 0, dragY_ = 0;
    uint64_t moved_ = 0;      // when; faster while a button is held
    int steps_ = 0;
    uint32_t movedBy_ = 0;
    int focus_ = 0, top_ = 0;  // cell; first row shown
    bool stage_ = false;
    std::vector<ui::Rect> tabs_;  // as parts()
    bool touchActive_ = false, dragged_ = false;
    float touchX0_ = 0, touchY0_ = 0;
    int top0_ = 0;
};

}  // namespace ltnx
