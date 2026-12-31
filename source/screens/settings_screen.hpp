// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Settings: the look of the launcher, the launcher itself, backups and sysmodules (view only until M8),
// then the console's own settings. The sections are on the left.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/config.hpp"
#include "core/fs.hpp"
#include "core/sysmodules.hpp"
#include "platform/platform.hpp"
#include "screens/console_pages.hpp"
#include "ui/background.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class SettingsScreen {
public:
    enum class Action {
        None, Redraw, Back, SettingsChanged, UsbPc,
        ArtKey,    // to the page for the SteamGridDB key
        PhoneLock,  // the same for the lock screen
        Phone,     // to the page to get a background from a phone
        Shots,     // to the screenshots
        PhoneMusic,  // to the page to get songs from one
        Report,    // to the page to report a problem
        Tour,      // the welcome tour
        ArtAgain,  // get every background, cover and logo again
        LookForUpdates, Update, Relaunch,  // look now; get the new HeliumNX; start it
        UpdateApp,  // updateIndex() of the apps on the Updates page
        Restored   // a backup was put back: read every file again
    };
    // HeliumNX's own pages, then the console's settings.
    enum class Tab {
        Look, Launcher, Updates, Backup, Sysmodules,
        Internet, Bluetooth, Controllers, Screen, Sound, Sleep, Storage, Users, Time, System
    };
    static constexpr int kTabCount = 15, kOwnTabs = 5;

    SettingsScreen(Platform& p, ConsoleSettings& c) : p_(p), pages_(c, [&p] { p.setupWorkerThread(1); }) {}

    // Reads the sysmodules and system facts (on open, not every frame).
    void open(Tab tab, const AppSettings& settings, const SystemInfo& si, const std::string& layoutInfo);
    void setSystemStatus(const SystemStatus& st) { sys_ = st; }
    const AppSettings& settings() const { return settings_; }
    void setSettings(const AppSettings& s) { settings_ = s; }  // changed elsewhere
    void readPictures();  // there may be new ones
    // MTP: as in QuickPanel.
    void setUsbPc(bool on, std::string text, bool saved) { usbOn_ = on, usbText_ = std::move(text), settings_.usbPc = saved; }
    // The Updates page. `launcher`: the version that can be had, empty if none.
    struct Updates {
        std::string status, launcher, busy;
        std::string notes, notesOf;  // what is new, and in which version
        bool relaunch = false;  // the new one is in place
        struct App { std::string name, from, to, busy; bool store = false; };  // store: only the HB App Store can update it
        std::vector<App> apps;
    };
    void setUpdates(Updates u);
    size_t updateIndex() const { return updateIndex_; }
    void setNote(std::string text) { note_ = std::move(text); }
    void setArtStatus(std::string text, bool needsKey) { artStatus_ = std::move(text), artNeedsKey_ = needsKey; }
    // The installed games a special launch can run in: ID and name.
    // Every song that can be chosen, and how many of them are the user's.
    void setSongs(std::vector<std::string> names, int mine) { songs_ = std::move(names), ownCount_ = mine; }
    void setTabs(std::vector<std::string> names) { tabs_ = std::move(names); }  // of the home screen
    void setHostGames(std::vector<std::pair<uint64_t, std::string>> games) { hostGames_ = std::move(games); }

    void setGameNames(std::map<std::string, std::string> names) { pages_.setNames(std::move(names)); }
    void setGameFolders(std::map<std::string, std::string> folders) { pages_.setFolders(std::move(folders)); }

    Action handle(const Input& in, uint64_t now);
    int takeFlip() { return std::exchange(flip_, -1); }  // a switch was changed: 1 on, 0 off, -1 none
    // Call every time round the main loop. True: draw again.
    // Storage, on the page of one game. After open().
    void openGame(uint64_t id);
    void openMusic();  // after open(Tab::Launcher): at the row for the music
    void setDownloads(const std::vector<GameDownload>& d) { pages_.setDownloads(d); }
    bool takeChanged() { return pages_.takeChanged(); }  // a game was moved or deleted
    bool tick(uint64_t now);
    void follow() { pages_.follow(); }  // instead of tick, on any other screen
    void draw(NVGcontext* vg, uint64_t now);
    static ui::Rect stylesArea();  // the four styles on the Look page
    // Thumbnails are still loading: keep drawing.
    bool onSound() const { return tab_ == Tab::Sound; }
    bool busy() const { return (gallery_ != Gallery::None && thumbsPending_) || pages_.working() || pages_.looking(); }
    // Frees the thumbnails and ends a Bluetooth search. Call when leaving the page.
    void closeGallery(NVGcontext* vg);
    void rest() { pages_.rest(); }  // before sleep

private:
    enum class RowId {
        Info, Backdrop, Blur, PictureBlur, PhonePicture, Shots, LockBack, LockPicture, LockPhone, LockBlur, Report, Tour, Dim, Picture, Colour, Order, AddNew, Art, ArtKey, ArtAgain,
        Motion, Sounds, LaunchStyle, SoundStyle, SoundVolume, Music, MusicSong, MusicOrder, MusicVolume, MusicPhone, LockScreen, StartTab, ShowHidden, HostGame, Clock12, ClockSeconds, MonthFirst, Fahrenheit,
        BackupNow, Restore, HomeMenu, FrameTap, Usb3, RestartNow, UsbPc, Console,
        DimAfter, LockAfter, SleepAfter, WifiRests, UpdateDaily, LookNow, Update, Relaunch, AppUpdate, WhatsNew
    };
    enum class RowKind { Info, Switch, Choice, Button, Bar };
    struct Row {
        std::string key, value;
        RowId id = RowId::Info;
        RowKind kind = RowKind::Info;
        bool on = false;
        int arg = 0;  // Restore: index into backups_; Console: into pages_.rows()
        float used = 0;  // Bar: 0-1
    };
    std::vector<Row> rows() const;  // every tab but Sysmodules
    void addLookRows(std::vector<Row>& r) const;
    std::vector<Row> systemRows() const;
    static Row switchRow(std::string key, RowId id, bool on);
    void drawRows(NVGcontext* vg);
    void drawModules(NVGcontext* vg);
    // A does something on it. The others can have the focus too, so the list is never moved without it.
    static bool canPress(const Row& r) { return r.kind != RowKind::Info && r.kind != RowKind::Bar; }
    int firstFocus() const;
    void addConsoleRows(std::vector<Row>& r) const;
    int maxScroll() const;
    size_t songAt() const;
    bool leaveList();        // B inside a list of a page
    std::vector<int> focusBefore_;  // the list that was opened: where the focus was
    std::map<int, float> arrows_;   // rows with < and >: left of this x a tap means <
    int scroll0_ = 0;
    int rowOfFocus() const;  // index into rows() of the focused one
    void showFocus();        // scrolls it into view
    Action change(const Row& row, int dir);
    Action press(const Row& row, int dir);
    int flip_ = -1;
    void stepHostGame(int dir);
    std::vector<std::pair<uint64_t, std::string>> hostGames_;
    std::vector<std::string> tabs_;
    std::vector<std::string> backups_;
    bool frameTapThere_ = false, homeMenuOn_ = false, armedHome_ = false;  // armed: asked, waiting for a second press
    bool usbOn_ = false;
    std::string usbText_;
    void readUsb3();
    bool hasUsb3_ = false, usb3On_ = false;  // Atmosphere's setting, for the next start
    bool usb3Waits_ = false, armedRestart_ = false;  // it needs a restart; restart asked, waiting for a second press
    bool armedUsb3_ = false;                 // USB 3 on was asked: warned, waiting for a second press
    int blurBefore_ = 0;  // for when the artwork comes back
    int armedBackup_ = -1;  // asked, waiting for a second press
    int itemCount() const;          // focusable rows in the current tab
    void selectTab(Tab t);

    Platform& p_;
    ConsolePages pages_;
    AppSettings settings_;
    SystemInfo si_;
    SystemStatus sys_;
    SystemFacts facts_;
    std::string layoutInfo_;
    std::vector<std::string> songs_;
    int ownCount_ = 0;
    std::vector<Sysmodule> mods_;
    std::vector<int> running_;  // 1 running, 0 stopped, -1 unknown

    Updates updates_;
    size_t updateIndex_ = 0;
    std::string artStatus_;
    bool artNeedsKey_ = false;
    Tab tab_ = Tab::Look;
    bool inContent_ = false;
    int focus_ = 0, scroll_ = 0;
    std::string note_, failed_;  // failed_: the last note that was an error
    bool touchActive_ = false;
    std::vector<std::string> pictures_;  // in /config/HeliumNX/backgrounds
    // Thumbnails to pick a picture or colour from, over the Look page.
    enum class Gallery { None, Picture, LockPicture, Colour };
    Gallery gallery_ = Gallery::None;
    int galleryFocus_ = 0, galleryRow_ = 0, galleryRow0_ = 0;  // focus; first row shown, now and when a drag began
    float touchY0_ = 0;
    bool dragged_ = false, thumbsPending_ = false;
    std::map<std::string, int> thumbs_;  // NanoVG images by picture name (0 = unreadable)
    void openGallery(Gallery g);
    std::string& picked(Gallery g) { return g == Gallery::Colour ? settings_.background : g == Gallery::LockPicture ? settings_.lockPicture : settings_.picture; }
    void ownPicture(std::string& name);  // it is chosen now: is there one?
    int galleryCount() const;
    std::string galleryName(int index) const;
    void pickFromGallery();
    Action handleGallery(const Input& in);
    void drawGallery(NVGcontext* vg);
    // What is new, over the Updates page.
    bool notesOpen_ = false;
    float notesY_ = 0, notesY0_ = 0, notesEnd_ = 0;  // how far down, now and when a drag began; the furthest
    Action handleNotes(const Input& in);
    void drawNotes(NVGcontext* vg);
    // The cards to pick a home style from, above the rows of the Look page.
    bool onStyles_ = false;
    float listTop() const;
    void drawStyles(NVGcontext* vg);
};

}  // namespace ltnx
