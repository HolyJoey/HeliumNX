// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The home screen: one tab of apps at a time, in one of four styles (Settings > Look), and the
// options panel of the selected app (X).
#pragma once

#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "core/greeny.hpp"
#include "core/looks.hpp"
#include "core/space.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "ui/anim.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class HomeScreen {
public:
    enum class Action {
        None, Redraw,
        Launch,  // target()
        Details, Look, TogglePin, Manage, Delete, CloseApp,  // target()
        MoveToGroup,  // target() to group()
        AllApps, Search, Arrange, Quick, Users, SwitchUser, Settings, Storage, Internet, Transfer, Screenshots, PlayTime
    };

    // `looks` is read for the "New" flags; it must outlive the screen.
    HomeScreen(Platform& p, IconCache& icons, const LookStore& looks) : p_(p), icons_(icons), looks_(looks) {}

    // Keeps the tab and the selection if they are still there.
    void setData(const StartLayout& layout, const std::vector<AppEntry>& catalog);
    void setUser(std::string name, bool applet) { user_ = std::move(name), applet_ = applet; }
    // The list to pick a user from. SwitchUser: pickedUser() is the one.
    void openUsers(std::vector<ConsoleUser> users, const std::string& current, uint64_t now);
    const ConsoleUser& pickedUser() const { return people_[size_t(person_)]; }
    void setLoading(bool loading) { loading_ = loading; }
    void setStatus(std::string text, bool error) { status_ = std::move(text), statusError_ = error; }
    void setSystemStatus(const SystemStatus& st) { sys_ = st; }
    // By entry key: "28 h played, last yesterday", and the numbers for the sorted orders.
    void setUsage(std::map<std::string, TileUsage> usage, std::map<std::string, std::string> texts);
    void setGreeny(const GreenyMap& counts) { greeny_ = counts; }
    void setOptions(const OptionsStore* options) { options_ = options; }  // for "Starts with"
    void setSpace(const SpaceFinder* space) { space_ = space; }          // for "Size"
    void setSettings(const AppSettings& s);
    void setRunning(std::string key) { running_ = std::move(key); }  // entry key of the open app, empty if none
    void setUsbPc(bool on) { usbOn_ = on; }
    void setHome(bool home) { home_ = home; }  // HeliumNX is the HOME menu: Plus does nothing
    bool leaveModes();  // closes the options (the HOME button). False if they were not open

    void restore(const UiState& s) { pending_ = s; }
    UiState state() const;
    std::vector<std::string> tabNames() const;
    void select(const AppEntry& e);  // if it is on the home screen

    Action handle(const Input& in, uint64_t now);
    bool animating(uint64_t now) const;
    ui::Rect selectedArea() const;  // the cover of the selected app, as last drawn; w 0: none
    ui::Rect appsArea() const;  // as last drawn, for the tour: the apps with Start and Options
    ui::Rect tabsArea() const;
    int wakeMs(uint64_t now) const;  // for a finger that rests on an app
    void draw(NVGcontext* vg, uint64_t now, int battery);

    const AppEntry* selected() const;                    // null: nothing, or the "All apps" icon
    const AppEntry* target() const;                      // what the last action is about
    int group() const { return group_; }                 // MoveToGroup: which one; -1 = a new one
    std::string playText(const AppEntry& e) const;       // "28 h played, last yesterday"
    std::string lineOf(const AppEntry& e) const;         // that, or its download, and where its game card is
    GreenyCounts greenyOf(const AppEntry& e) const;      // its achievements; none: it has no list
    size_t appCount() const { return entries_.size(); }  // of this tab

private:
    struct Tab {
        std::string name;
        std::vector<int> entries;  // into catalog_
    };
    enum class Zone { Apps, Cards, Strip, Rail, User };
    enum class Option { Start, Details, Look, Group, Pin, Manage, Delete, Close };
    struct Shortcut {
        ui::Symbol symbol;
        std::string label;
        Action action;
        int entry = -1;  // Launch: into catalog_
    };
    struct Hit {
        enum class Kind { App, Tab, Start, Options, Card, Shortcut, Rail, Option, User } kind;
        int index;
        ui::Rect rect;
    };

    void keepSelected();  // remembers the app with the focus; before anything it is found by changes
    void rebuild();
    void openTab(int tab, uint64_t now);
    int count() const { return int(entries_.size()) + (settings_.style == kSkyline ? 1 : 0); }  // with the "All apps" icon
    void moveTo(int index, uint64_t now, bool scroll = true);
    void showSelected(uint64_t now);
    float itemSize(int i, uint64_t now, float small, float big) const;
    float rowX(int index, uint64_t now, float small, float big, float gap) const;  // without scrolling
    void scrollTo(float target, uint64_t now, bool animate);
    float maxScroll() const;

    void buildShortcuts();
    std::vector<Shortcut> cards() const;
    std::vector<Shortcut> rail() const;
    std::vector<Option> optionList() const;
    Action runOption(Option o);
    int panelRows() const;  // of the options, or of the list of groups or users
    int firstRow() const;   // more than fit: the list follows the focus
    void slidePanel(uint64_t now);
    float tabCome(uint64_t now) const;
    Action pickRow(int i);
    void openOptions(uint64_t now);
    Action run(const Shortcut& s);
    Action start(int entry);
    Action handleTouch(const Input& in, uint64_t now, bool& used);
    Action handleOptions(const Input& in);
    const Hit* hitAt(float x, float y) const;
    ui::Rect areaOf(std::initializer_list<Hit::Kind> kinds, float left, float right) const;

    bool isRunning(const AppEntry& e) const { return !running_.empty() && entryKey(e) == running_; }
    void prepareNext(uint64_t now);
    enum class Who { None, Icon, Name };
    void drawTop(NVGcontext* vg, uint64_t now, int battery, Who who);
    float drawTabs(NVGcontext* vg, uint64_t now, float x, float right);
    void drawFooter(NVGcontext* vg, bool pills, float left);
    void drawPills(NVGcontext* vg, float x, float y);
    void drawCinema(NVGcontext* vg, uint64_t now, int battery);
    void drawSkyline(NVGcontext* vg, uint64_t now, int battery);
    void drawSoftBackdrop(NVGcontext* vg, uint64_t now, float bottom);
    void drawArcade(NVGcontext* vg, uint64_t now, int battery);
    void drawStage(NVGcontext* vg, uint64_t now, int battery);
    void drawCard(NVGcontext* vg, int index, float cx, float cy, float w, float h, float alpha, bool main);
    void drawOptions(NVGcontext* vg, uint64_t now);
    void drawUsers(NVGcontext* vg);
    void drawRow(NVGcontext* vg, int i, float y, ui::Symbol symbol, const std::string& label, bool faint);
    void drawEmpty(NVGcontext* vg, float x, float y);
    void drawOpen(NVGcontext* vg, const ui::Rect& cover, float r, bool selected) const;  // the app that is still open

    Platform& p_;
    IconCache& icons_;
    const LookStore& looks_;
    const OptionsStore* options_ = nullptr;
    const SpaceFinder* space_ = nullptr;
    AppSettings settings_;
    SystemStatus sys_;
    std::vector<AppEntry> catalog_;
    StartLayout layout_;
    std::vector<Tab> tabs_;
    std::vector<int> entries_;  // of the open tab
    std::map<std::string, std::string> chosen_;  // by tab name: the key selected there
    std::map<std::string, TileUsage> usage_;
    std::map<std::string, std::string> texts_;
    GreenyMap greeny_;
    std::vector<Shortcut> shortcuts_;  // the strip of the carousel
    UiState pending_;                  // to restore once the apps are there
    std::string waitTab_;              // to open once it is there, unless the user did something first
    int tab_ = 0, sel_ = 0, before_ = 0;
    Zone zone_ = Zone::Apps;
    int zoneIndex_ = 0;
    int target_ = -1;
    std::string preparedAt_;  // the selection prepareNext() last worked for
    uint64_t preparedMs_ = 0;

    ui::Tween grow_;    // 0-1: the selected one takes its size
    ui::Tween scroll_;  // pixels; Stage: the index in the middle
    ui::Tween panel_;   // the options slide in
    ui::Tween tabMove_;  // 0-1: what is on another tab comes in
    int tabSide_ = 0;    // from the right (1) or the left (-1)
    struct Line {
        float x = 0, w = 0;
    };
    Line tabLine_, tabLineFrom_;  // under the open tab: as last drawn, and where it glides from
    bool options_open_ = false, closeArmed_ = false;
    bool groups_ = false;  // the panel lists the groups to move to
    int optionFocus_ = 0, group_ = -1;
    bool usersOpen_ = false;  // the panel lists the users
    std::vector<ConsoleUser> people_;
    int person_ = 0;  // into people_: who plays

    std::vector<Hit> hits_;  // as last drawn
    bool touch_ = false, dragging_ = false, held_ = false;
    int pressed_ = -1;  // into hits_ when the finger went down
    Hit pressedHit_ {};
    float touchX0_ = 0, touchY0_ = 0, scroll0_ = 0;
    uint64_t touchStart_ = 0;

    std::string user_, running_, status_;
    bool applet_ = false, loading_ = false, statusError_ = false, home_ = false, usbOn_ = false;
};

}  // namespace ltnx
