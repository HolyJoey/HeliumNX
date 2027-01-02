// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// HeliumNX while it runs: every page, what they work with, and the loop that draws them.
// app.cpp: start, loop and drawing. app_pages.cpp: opening pages and keeping what was changed.
// app_input.cpp: what the buttons do on each page. app_launch.cpp: starting games and homebrew.
#pragma once

#include <atomic>
#include <cstdint>
#include <ctime>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/art.hpp"
#include "core/catalog.hpp"
#include "core/config.hpp"
#include "core/file_share.hpp"
#include "core/library.hpp"
#include "core/looks.hpp"
#include "core/music_upload.hpp"
#include "core/pc_link.hpp"
#include "core/play_times.hpp"
#include "core/greeny.hpp"
#include "core/side_task.hpp"
#include "core/sounds.hpp"
#include "core/space.hpp"
#include "core/status_poller.hpp"
#include "core/updates.hpp"
#include "core/watch.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "screens/apps_screen.hpp"
#include "screens/arrange_screen.hpp"
#include "screens/details_screen.hpp"
#include "screens/home_screen.hpp"
#include "screens/install_screen.hpp"
#include "screens/delete_screen.hpp"
#include "screens/transfer_screen.hpp"
#include "screens/lock_screen.hpp"
#include "screens/look_screen.hpp"
#include "screens/phone_screen.hpp"
#include "screens/play_screen.hpp"
#include "screens/quick_panel.hpp"
#include "screens/screenshots_screen.hpp"
#include "screens/settings_screen.hpp"
#include "screens/setup_screen.hpp"
#include "screens/tour_screen.hpp"
#include "ui/banner.hpp"
#include "ui/idle.hpp"

#ifndef LTNX_VERSION
#define LTNX_VERSION "dev"
#endif

namespace ltnx {

// What went wrong at the very end of the last launch.
constexpr const char* kLaunchNote = "/config/HeliumNX/launch/note.txt";
constexpr const char* kWifiRests = "/config/HeliumNX/wifi-rests";  // Wi-Fi is off because of sleep

// What main() did before the App: the first picture is on the screen already.
struct Start {
    uint64_t at = 0;  // when it began
    SystemInfo system;
    bool first = false;  // the very first start: nothing is saved yet
    AppSettings settings;
    bool bootLock = false;  // the lock screen, once per boot of the console
    int64_t bootTime = 0;
    LockScreen lock;
    std::string steps;  // how long each step took, for the log
    uint64_t stepAt = 0;

    void step(const char* name, uint64_t now);
};

class App {
public:
    enum class End : uint8_t { Closed, Launching, Relaunching };  // Relaunching: the process must end, not go back to hbloader

    App(Platform& p, Start& start);
    App(const App&) = delete;
    App& operator=(const App&) = delete;
    End run();

private:
    enum class Screen : uint8_t { Home, Arrange, Apps, Details, Quick, Settings, Lock, Look, Shots, Setup, Phone, Play, Install, Transfer, Tour, Delete };
    enum class PhoneFor : uint8_t { Shots, Background, Lock, Art, Report, Music, Files };  // what a phone is asked for, and where the page goes back to
    // What a page asks for that ends the loop, or starts something.
    struct Wish {
        std::optional<AppEntry> app;
        LaunchOptions options;
        bool once = false;                 // with options that are not the saved ones
        bool again = false;                // start HeliumNX anew, after an update
        bool answered = false;             // the console was asked about the app, and answered
    };
    enum class Next : uint8_t { Go, Skip, Leave };  // on with this round, the next round, or out of the loop

    // app.cpp
    void step(const char* name) { start_.step(name, p_.nowMs()); }
    void readHost();
    std::string cleanUp();
    void doWork(uint64_t now);
    void readSongs();
    void newSongs();  // reads them again
    void changeMusic(const AppSettings& s);
    bool musicKey();  // Y at the first start and in the tour: music off, or on again
    void playMusic();
    void showNotice(uint64_t now);
    void checkSaves();
    void changePage(uint64_t now);
    bool animating(uint64_t now) const;
    void look(uint64_t now);
    void drawPage(NVGcontext* vg, Screen s, uint64_t now);
    void drawLock(NVGcontext* vg, uint64_t now);
    void draw(uint64_t now);
    void sleepNow(uint64_t now);
    bool wait(int ms);
    // Around sleep. The console can be up for a moment in the night: until it is awake for real, or somebody
    // presses something, HeliumNX only draws its lock screen.
    void rest();
    void wakeUp();
    void wifiBack();
    int waitMs() const;
    Next onSystem();
    const AppEntry* runningEntry() const;
    // Nobody uses it: dim, then the lock screen, then sleep.
    void whenIdle(uint64_t now);

    // app_pages.cpp
    void ensureLayout();
    void showLock(bool first = false);
    void askSleep();
    void lateLock(const char* when);
    // How long and when each app was used: the system's records for games, history.json for homebrew.
    void settleHistory();
    void settleOwn();
    bool canInstall() const;
    void askPlayTimes();
    TileUsage usageOf(const std::string& key, const AppEntry& e, const std::string& user) const;
    void showPlay(bool again);
    void resetPlay(const std::string& key);  // the times of the user picked there
    void fillPlay(bool again);
    void buildUsage();
    void saveState();
    void saveLayout();
    // Everything that is installed is on the home screen, unless the user took it off or hid it.
    bool addMissing();
    void layoutChanged();
    // Apps that were not there before get a "New" flag for a week.
    void noteApps();
    std::string nameOfGame(uint64_t id);
    void tell(std::vector<Notice> more);
    void checkRunning();
    void cameBack();
    void togglePin(const AppEntry& e);
    void toGroup(const AppEntry& e, int group, const std::string& newName);
    void openDetails(const AppEntry& e);
    void refreshDetails();
    std::map<uint64_t, uint64_t> sizesOf(const AppEntry& e);
    void deleteForwarder(uint64_t id);
    void showLink();
    void syncLink();
    void toggleLink();
    void noteLink();  // MTP is on in this boot of the console
    void openTransfer();
    void showMusic();
    void toggleMusic();
    void nextSong();
    void applySettings(const AppSettings& s);
    void showUpdates();
    void lookForUpdates();
    void openAlbum();  // Nintendo's: videos, deleting
    void openShots();  // ours: to a phone, or as the background
    void shotsToPhone();  // from File transfer, without that page
    void shotsRead();
    void openSettings(SettingsScreen::Tab tab);
    void saveLook();
    void gamePicked();
    void rename(const AppEntry& e, const std::string& name);
    void openArrange();
    void openApps(bool add);
    void openPlay(bool again);
    void openPhone(PhoneFor what);
    // One of the user's own pictures is the background from now on, or that of the lock screen. data: a JPEG or PNG.
    bool setBackground(const std::string& name, const std::string& data, bool lock = false);
    void pictureCame(const std::string& data);
    void openLook(const AppEntry& e);
    // A backup was put back: everything it holds is read again.
    void reloadAll();
    void setStatus(const std::string& text, Sound s = Sound::Error);
    void keySaved();
    void openTour(bool hello);
    void tourMoved();
    const AppEntry* tourApp() const;
    void drawTour(NVGcontext* vg, uint64_t now);
    void checkKeyAgain();
    PhoneJob phoneReport(PhoneScreen::Text& text) const;
    PhoneJob phoneMusic(PhoneScreen::Text& text);
    PhoneJob phoneFiles(PhoneScreen::Text& text);
    PhoneJob phonePictures(PhoneFor what, PhoneScreen::Text& text) const;

    // app_input.cpp
    void onInput(Wish& wish);
    void onPage(Wish& wish);
    void sound(Sound s);
    void onHome(Wish& wish);
    void onShots();
    void onArrange();
    void onApps(Wish& wish);
    void onQuick();
    void onLock();
    void onPhone();
    void onInstall();
    void onTransfer();
    void openDelete(const AppEntry& e);
    void pollDelete();
    void onPlay(Wish& wish);
    void checkClock();
    void onSetup();
    void onTour();
    void onSettings(Wish& wish);
    void onLook();
    void onDetails(Wish& wish);
    void moveToGroupOf(const AppEntry& e);
    void updateApp(Wish& wish);
    void closeRunning();

    // app_launch.cpp
    Next check(const Wish& wish);
    bool launch(const AppEntry& e, LaunchOptions options, bool once);
    bool answers(const Wish& wish);  // false: the console is busy, it starts once that is over
    bool waitedFor(Wish& wish);      // the app that waited for that, if it still may start
    void restWorkers();  // artwork and play times: not in sleep, nor while a game is open
    bool canStart(const AppEntry& e, const LaunchOptions& options, bool direct, const std::string& nroPath);
    bool makeRoom(const AppEntry& e);
    void remember(const AppEntry& e, bool direct);
    bool startNro(const AppEntry& e, const std::string& nroPath, const LaunchOptions& options, std::string& error);
    bool startGame(const AppEntry& e, std::string& error);
    uint64_t findHost(const AppEntry& e, int cores, int addressSpace);
    void startsIn(uint64_t id);
    bool startElsewhere();
    void drawSplash(NVGcontext* vg, const AppEntry& e, float t, uint64_t now, const ui::Rect& cover = {});
    void drawFullSplash(NVGcontext* vg, const AppEntry& e, float t, uint64_t now, const ui::Rect& cover);
    void showSplash(const AppEntry& e);
    void playLaunch(const AppEntry& e, bool fromHome);

    // They end in the opposite order: worker threads stop before what they work with goes.
    Platform& p_;
    Start& start_;
    LockScreen& lock_;
    AppSettings settings_;
    End end_ = End::Closed;
    IconCache icons_;
    Library library_;
    StatusPoller poller_;
    SystemStatus sys_;
    // 4th core / address space: which process is this? (see HostShape)
    const Platform::ProcessShape shape_;
    HostShape host_;
    const bool isHome_;
    bool homeProven_;
    StartLayout layout_;
    bool haveLayout_ = false;
    bool askedTime_ = false;
    OptionsStore options_;
    LookStore looks_;
    ArtStore art_;
    HomeScreen home_;
    SpaceFinder space_;
    HistoryStore history_;
    AppsScreen apps_;
    DetailsScreen details_;
    ArrangeScreen arrange_;
    QuickPanel quick_;
    SettingsScreen settingsScreen_;
    LookScreen lookScreen_;
    ScreenshotsScreen shots_;
    SetupScreen setup_;
    TourScreen tour_;
    PhoneScreen phone_;
    PlayScreen play_;
    InstallScreen install_;
    TransferScreen transfer_;
    DeleteScreen delete_;
    ui::Banner banner_;
    Updater updater_;
    Greeny greeny_;
    PlayTimes playTimes_, userTimes_;  // of everyone; of the user on the Play time page
    std::vector<uint64_t> playIds_;
    Watcher watcher_;
    PcLink link_;  // MTP: the SD card on a PC over USB
    Idle idle_;

    Screen screen_ = Screen::Home, detailsFrom_ = Screen::Home, settingsFrom_ = Screen::Home, lookFrom_ = Screen::Home, appsFrom_ = Screen::Home, shotsFrom_ = Screen::Home;
    bool toPhone_ = false;  // once the album is read
    Screen lockFrom_ = Screen::Home;  // where unlocking goes back to
    // Page entrance: restarts when another page opens (quick are a panel, not a page).
    Screen page_ = Screen::Home;
    uint64_t pageSince_ = 0;
    bool entering_ = false;
    Input in_;
    SoundGate soundGate_;
    float tapX_ = 0, tapY_ = 0;  // where the finger came down
    bool tap_ = false;           // and it is still about there
    bool dirty_ = true, firstFrame_ = true;
    bool unsettled_ = false;  // the last frame still showed something halfway: one more is needed
    int battery_ = 0;
    uint64_t batteryAt_ = 0;
    int minute_ = 0;
    std::time_t second_ = 0;
    // Before it sleeps, the console shows what it should wake up with: the lock screen.
    bool sleepAsked_ = false;
    bool lockLate_ = false;  // the lock screen comes once the display is dark, or at the latest when the console wakes up
    bool sleepFailed_ = false;  // then it stays at the lock screen, instead of asking again and again
    uint64_t sleepAt_ = 0;
    bool resting_ = false, slept_ = false;  // see rest(); and it is known that it slept
    bool linkRests_ = false;                // MTP was on
    std::atomic<bool> wifiRests_ {false};   // HeliumNX turned Wi-Fi off, the status worker turns it on again
    uint64_t linkAt_ = 0;                   // when it is turned on again
    std::map<std::string, TileUsage> usageNow_;  // for the Play time page
    // The game or app that is open behind HeliumNX (as the HOME menu, or in applet mode).
    uint64_t running_ = 0;
    uint64_t scanAt_ = 0;  // look for new apps then, while a homebrew stays open; 0: no
    std::string runningKey_, runningName_;
    std::string openedKey_, openedName_;  // what the HOME menu started: a homebrew runs in a game's place
    // The homebrew that runs in a game's place, and the games the system would not start for it (until a restart).
    struct Hosted {
        AppEntry entry;
        std::string nroPath;
        LaunchOptions options;
        uint64_t in = 0;
        int tries = 0;  // games that were refused for it, one after another
    } hosted_;
    std::set<uint64_t> refused_;
    std::string closeFirst_;              // asked: close the open app to start this one?
    std::optional<Wish> late_;            // waits until the console answers
    Screen lateFrom_ = Screen::Home;
    struct Asked {                        // written by gameAsk_, read once that is done
        std::string key;
        AppSize size;
        bool known = false;
    } asked_;
    SideTask gameAsk_;
    std::string startAnyway_;             // told: this game is not on the console
    // What the user has to hear about, one after the other.
    std::vector<Notice> notices_;
    bool saidNotSaved_ = false;  // once each time HeliumNX runs
    Notice::Kind bannerKind_ {};
    bool bannerIsUpdate_ = false;  // about a new HeliumNX
    std::string addTo_;            // Add apps: the group for them, empty = by kind
    bool linkWanted_ = false, stopAsked_ = false;
    std::vector<AppUpdate> appUpdates_;  // as the Updates page shows them
    PhoneFor phoneFor_ = PhoneFor::Shots;
    MusicUpload songsIn_;
    int musicBefore_ = kMusicOurs;  // what Y turned off
    bool musicRests_ = false;  // paused in Quick settings
    FileShare share_;  // the SD card over Wi-Fi
    static constexpr const char* kStopShare = "A file is on its way. Press B again to stop it.";
    bool shareStop_ = false;  // asked
    std::vector<Song> ours_, mine_;
};

}  // namespace ltnx
