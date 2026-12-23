// Settings, as in the mockup: Sysmodules (view only until M8), System and
// Launcher, on a light page with the sections on the left.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/config.hpp"
#include "core/fs.hpp"
#include "core/sysmodules.hpp"
#include "platform/platform.hpp"
#include "ui/background.hpp"

namespace ltnx {

class SettingsScreen {
public:
    enum class Action {
        None, Redraw, Back, SettingsChanged, Exit,
        Restored  // a backup was put back: read every file again
    };
    enum class Tab { Personalize, Clock, Launcher, Backup, Sysmodules, System };
    static constexpr int kTabCount = 6;

    explicit SettingsScreen(Platform& p) : p_(p) {}

    // Reads the sysmodules and system facts (on open, not every frame).
    void open(Tab tab, const AppSettings& settings, const SystemInfo& si, const std::string& layoutInfo);
    void setSystemStatus(const SystemStatus& st) { sys_ = st; }
    const AppSettings& settings() const { return settings_; }
    // The installed games a special launch can run in: ID and name.
    void setHostGames(std::vector<std::pair<uint64_t, std::string>> games) { hostGames_ = std::move(games); }

    Action handle(const Input& in, uint64_t now);
    void draw(NVGcontext* vg);
    // Thumbnails are still loading: keep drawing.
    bool busy() const { return gallery_ != Gallery::None && thumbsPending_; }
    // Frees the thumbnails. Call when leaving the page.
    void closeGallery(NVGcontext* vg);

private:
    enum class RowId {
        Info, Motion, LiveTiles, LockScreen, ShowHidden, HostGame, Clock12, ClockSeconds, MonthFirst, Fahrenheit,
        BackupNow, Restore, HomeMenu
    };
    enum class RowKind { Info, Switch, Choice, Button };
    struct Row {
        std::string key, value;
        RowId id = RowId::Info;
        RowKind kind = RowKind::Info;
        bool on = false;
        int arg = 0;  // Restore: index into backups_
    };
    std::vector<Row> rows() const;  // every tab but Personalize and Sysmodules
    std::vector<Row> systemRows() const;
    static Row switchRow(std::string key, RowId id, bool on);
    void drawRows(NVGcontext* vg);
    void drawModules(NVGcontext* vg);
    int rowOfFocus() const;  // index into rows() of the focused one
    void showFocus();        // scrolls it into view
    Action change(const Row& row, int dir);
    void stepHostGame(int dir);
    std::vector<std::pair<uint64_t, std::string>> hostGames_;
    std::vector<std::string> backups_;
    bool homeMenuOn_ = false, armedHome_ = false;  // armed: asked, waiting for a second press
    int armedBackup_ = -1;  // asked, waiting for a second press
    int itemCount() const;          // focusable rows in the current tab
    void selectTab(Tab t);

    Platform& p_;
    AppSettings settings_;
    SystemInfo si_;
    SystemStatus sys_;
    SystemFacts facts_;
    std::string layoutInfo_;
    std::vector<Sysmodule> mods_;
    std::vector<int> running_;  // 1 running, 0 stopped, -1 unknown

    Tab tab_ = Tab::Sysmodules;
    bool inContent_ = false;
    int focus_ = 0, scroll_ = 0;
    std::string note_;
    bool touchActive_ = false;
    std::vector<std::string> pictures_;  // in /config/TilesNX/backgrounds
    // The gallery: thumbnails to pick a pattern or picture from, over Personalize.
    enum class Gallery { None, Pattern, Picture, Lock };
    Gallery gallery_ = Gallery::None;
    int galleryFocus_ = 0, galleryRow_ = 0, galleryRow0_ = 0;  // focus; first row shown, now and when a drag began
    float touchY0_ = 0;
    bool dragged_ = false, thumbsPending_ = false;
    std::map<std::string, int> thumbs_;  // NanoVG images by picture name (0 = unreadable)
    void openGallery(Gallery g);
    int galleryCount() const;
    std::string galleryName(int index) const;
    void pickFromGallery();
    Action handleGallery(const Input& in);
    void drawGallery(NVGcontext* vg);
    // Personalize: change the focused row (0 colour, 1 pattern, 2 picture, 3 lock screen, 4 tile order) by dir.
    void personalize(int row, int dir);
    void drawPersonalize(NVGcontext* vg);
};

}  // namespace ltnx
