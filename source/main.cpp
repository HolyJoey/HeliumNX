// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// HeliumNX: init, main loop, exit.
#include <algorithm>
#include <cinttypes>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <map>
#include <memory>
#include <optional>

#include "core/catalog.hpp"
#include "core/clock.hpp"
#include "core/config.hpp"
#include "core/art.hpp"
#include "core/fs.hpp"
#include "core/library.hpp"
#include "core/looks.hpp"
#include "core/log.hpp"
#include "core/play_times.hpp"
#include "core/updates.hpp"
#include "core/watch.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "screens/apps_screen.hpp"
#include "screens/details_screen.hpp"
#include "screens/arrange_screen.hpp"
#include "screens/quick_panel.hpp"
#include "screens/lock_screen.hpp"
#include "screens/look_screen.hpp"
#include "screens/screenshots_screen.hpp"
#include "screens/settings_screen.hpp"
#include "screens/phone_screen.hpp"
#include "screens/play_screen.hpp"
#include "screens/setup_screen.hpp"
#include "core/status_poller.hpp"
#include "core/report.hpp"
#include "core/steamgrid.hpp"
#include "ui/widgets.hpp"
#include "ui/background.hpp"
#include "ui/banner.hpp"
#include "screens/home_screen.hpp"
#include "screens/install_screen.hpp"
#include "ui/chrome.hpp"
#include "ui/idle.hpp"
#include "ui/theme.hpp"

#ifndef LTNX_VERSION
#define LTNX_VERSION "dev"
#endif

using namespace ltnx;

namespace {

constexpr const char* kLaunchNote = "/config/HeliumNX/launch/note.txt";  // what went wrong at the very end of the last launch
constexpr size_t kIconBudget = 48 * size_t(1024) * 1024;  // decoded icons and artwork kept on the GPU: a background is 3.5 MB, a cover 0.5

// Debug overlay (the right stick pressed in): frame time, memory, icons.
// The app's artwork and logo over everything: t from 0 to 1.
void drawSplash(NVGcontext* vg, IconCache& icons, Platform& p, const AppEntry& e, float t, uint64_t now) {
    const auto even = [](float x) { return x * x * (3 - 2 * x); };  // starts and ends softly
    const float bars = even(std::clamp((t - 0.2f) / 0.8f, 0.0f, 1.0f));
    ui::setBackdropApp(icons, p, &e);
    nvgSave(vg);
    nvgGlobalAlpha(vg, even(std::min(1.0f, t / 0.6f)));
    ui::drawBackdrop(vg, ui::Behind::Home, now);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, theme::shade(0.4f + 0.25f * bars));  // darker towards the end: the game starts from black
    nvgFill(vg);
    // The system puts black bars with its two logos over this while the game starts, about 108 high:
    // black there already, so that they do not cut into the picture. They close slowly.
    const float bar = 108 * bars, fade = 120 * bars;
    const auto edge = [&](float y, float from, float to) {
        nvgBeginPath(vg);
        nvgRect(vg, 0, y, 1280, bar + fade);
        nvgFillPaint(vg, nvgLinearGradient(vg, 0, from, 0, to, nvgRGBA(0, 0, 0, 255), nvgRGBA(0, 0, 0, 0)));
        nvgFill(vg);
    };
    if (bars > 0) {
        edge(0, bar, bar + fade);
        edge(720 - bar - fade, 720 - bar, 720 - bar - fade);
    }
    ui::drawLogo(vg, icons, p, e, 640, 430, 560, 200, true);
    nvgRestore(vg);
}

// The splash before a launch: from the home screen to the picture that stays while the game loads.
void playLaunch(Platform& p, IconCache& icons, HomeScreen& home, const AppEntry& e, bool fromStart, int battery) {
    const uint64_t t0 = p.nowMs(), splashMs = 900;
    for (;;) {
        const uint64_t now = p.nowMs(), t = std::min(now - t0, splashMs);
        icons.pump();
        icons.beginFrame();
        NVGcontext* vg = p.beginFrame();
        if (!vg) break;
        if (fromStart) home.draw(vg, now, battery);
        drawSplash(vg, icons, p, e, float(t) / float(splashMs), now);
        p.endFrame();
        if (t >= splashMs) break;
    }
}

int minuteOf(std::time_t t) {
    std::tm tm {};
    localtime_r(&t, &tm);
    return tm.tm_hour * 60 + tm.tm_min;
}

}  // namespace

int main(int, char**) {
    Platform& p = platform();
    const uint64_t t0 = p.nowMs();

    fs::setRoot(p.sdRoot());
    log::open();

    SystemInfo si = p.systemInfo();
    LOG("---- HeliumNX " LTNX_VERSION " start: %s (%s), memory %llu MB total",
        si.appletType, si.appletMode ? "applet mode" : "not an applet",
        static_cast<unsigned long long>(si.memTotal >> 20));

    if (!p.init()) {
        LOG("init failed");
        p.shutdown();
        log::close();
        return 1;
    }
    const bool firstStart = !fs::exists("/config/HeliumNX/settings.json") && !fs::exists("/config/HeliumNX/start.json");
    AppSettings settings = loadAppSettings();
    // The lock screen, once per boot of the console (not after every app).
    const int64_t onFor = int64_t(p.nowMs() / 1000), bootTime = int64_t(std::time(nullptr)) - onFor;
    const bool bootLock = !firstStart && settings.lockScreen && isNewBoot(settings, bootTime, onFor);
    LockScreen lock;
    // Something at once: everything below takes a moment, and that should not be a black screen.
    // After a restart the lock screen, else the logo.
    if (!bootLock) {
        if (NVGcontext* vg = p.beginFrame()) {
            ui::drawStart(vg);
            p.endFrame();
        }
    }
    if (!ui::loadFonts(p.nvg(), p)) LOG("continuing without some fonts");
    ui::applyBackground(p.nvg(), settings);
    if (bootLock) {
        p.openServices();  // for the battery
        lock.open(settings.motion, true);
        if (NVGcontext* vg = p.beginFrame()) {
            lock.draw(vg, p.nowMs(), p.batteryPercent(), {}, settings, false, false);
            p.endFrame();
        }
    }
    // How long each step of the start takes, for the log.
    std::string steps;
    uint64_t stepAt = t0;
    auto step = [&](const char* name) {
        const uint64_t t = p.nowMs();
        steps += std::string(steps.empty() ? "" : ", ") + name + " " + std::to_string(t - stepAt);
        stepAt = t;
    };
    step(bootLock ? "lock screen" : "logo");
    if (!bootLock) p.openServices();
    step("services");
    ui::addSystemFonts(p.nvg(), p);

    bool launched = false;
    bool relaunched = false;      // a relaunch was requested: end the process instead of returning to hbl
    {
        IconCache icons(p.nvg(), kIconBudget, [&p](int worker) { p.setupWorkerThread(worker); });
        Library library(p);
        step("fonts");
        library.start();
        step("library");
        StatusPoller poller(p);
        poller.start();
        SystemStatus sys;

        // 4th core / address space: which process is this? (see HostShape)
        const Platform::ProcessShape shape = p.processShape();
        HostShape host = loadHostShape();
        const bool sameAsHost = host.programId == shape.programId && host.cores == shape.cores &&
                                host.addressSpace == shape.addressSpace;
        const bool inRelaunch = isBackFromLaunch(host, shape.programId, shape.cores, shape.addressSpace);
        if (!inRelaunch && (!sameAsHost || host.relaunched)) {  // a normal start: remember this app's settings
            host = {};
            host.programId = shape.programId, host.cores = shape.cores, host.addressSpace = shape.addressSpace;
            saveHostShape(host);
        }
        LOG("process: program %016" PRIX64 ", %d cores, %d-bit%s", shape.programId, shape.cores, shape.addressSpace,
            inRelaunch ? " (back from a launch with other settings)" : "");
        // What the last launch could not say itself.
        std::string lastLaunch;
        if (fs::readFile(kLaunchNote, lastLaunch, 1024)) fs::removeFile(kLaunchNote);
        if (fs::cleanLaunchOverrides() > 0 && lastLaunch.empty())
            lastLaunch = "The last 4-core or 39-bit launch did not finish. It was cleaned up; nothing else changed.";
        for (const char* old : {"/config/HeliumNX/launch/program-a.nca", "/config/HeliumNX/launch/program-b.nca"})
            if (fs::exists(old)) fs::removeFile(old);  // the first version's launch files

        // As the HOME menu: tell the loader it runs (see home.h), and the user if it had to step in.
        const bool isHome = p.isHome();
        bool homeProven = !isHome;
        if (!isHome) fs::repairHomeMenu();
        fs::repairUsb3();
        fs::repairHomebrew();
        if (fs::exists("/config/HeliumNX/home/rescued")) {
            fs::removeFile("/config/HeliumNX/home/rescued");
            lastLaunch = "HeliumNX did not start as the HOME menu, so your old one was put back.";
            LOG("home: the loader put the old HOME menu back");
        }

        StartLayout layout;
        bool haveLayout = loadStartLayout(layout);
        auto ensureLayout = [&] {
            if (haveLayout || library.catalog().empty()) return;
            layout = defaultStartLayout(library.catalog());
            haveLayout = true;
            LOG("config: made a default Start layout (%zu groups)", layout.groups.size());
            if (!saveStartLayout(layout)) LOG("config: could not save start.json");
        };
        step("cleanup");
        ensureLayout();
        OptionsStore options = loadOptions();
        LookStore looks = loadLooks();
        library.setNames(looks.names());
        ArtStore art(p.sdRoot(), [&p] { p.setupWorkerThread(1); });
        art.load();
        ui::setSources(&looks, &art);

        HomeScreen home(p, icons, looks);
        home.setUser(p.userName(), si.appletMode);
        home.setOptions(&options);
        SpaceFinder space(p.sdRoot(), [&p] { p.setupWorkerThread(1); }, [](uint64_t id, AppSpace& out) {
            char name[20];
            std::snprintf(name, sizeof name, "%016llX", static_cast<unsigned long long>(id));
            AppSize s;
            if (!console().appSize(name, s)) return false;
            out.console = s.console, out.sd = s.sd;
            return true;
        });
        home.setSpace(&space);
        HistoryStore history = loadHistory();
        // Opens at the left of the tab picked in Settings. Only back from an app, or after a failed launch, where the user was.
        if (!bootLock && (!history.pendingKey.empty() || !lastLaunch.empty())) home.restore(loadUiState());
        else home.restore({"", settings.startTab});
        home.setLoading(true);
        home.setHome(isHome);

        AppsScreen apps(p, icons, layout, looks);
        apps.setShowHidden(settings.showHidden);
        apps.setEntries(library.catalog());
        DetailsScreen details(p, icons);
        ArrangeScreen arrange(p, icons);
        QuickPanel quick(p);
        SettingsScreen settingsScreen(p, console());
        LookScreen lookScreen(p, icons);
        ScreenshotsScreen shots(p, icons);
        SetupScreen setup(p);
        PhoneScreen phone(p);
        PlayScreen play(p, icons);
        InstallScreen install(p);
        ui::Banner banner;
        Updater updater(p.sdRoot(), LTNX_VERSION, [&p] { p.setupWorkerThread(1); });
        updater.load();
        enum class Screen : uint8_t { Home, Arrange, Apps, Details, Quick, Settings, Lock, Look, Shots, Setup, Phone, Play, Install };
        Screen screen = Screen::Home, detailsFrom = Screen::Home, settingsFrom = Screen::Home, lookFrom = Screen::Home, appsFrom = Screen::Home, shotsFrom = Screen::Home;
        if (!lastLaunch.empty()) home.setStatus(lastLaunch, true);
        home.setSettings(settings);
        arrange.setOrder(settings.tileOrder);

        Screen lockFrom = Screen::Home;  // where unlocking goes back to
        auto showLock = [&](bool first = false) {
            if (screen != Screen::Lock) lockFrom = screen == Screen::Quick ? Screen::Home : screen;
            lock.open(settings.motion, screen == Screen::Lock ? lock.boot() : first);
            screen = Screen::Lock;
        };
        if (bootLock) showLock(true);
        // Before it sleeps, the console shows what it should wake up with: the lock screen.
        bool sleepAsked = false;
        uint64_t sleepAt = 0;
        auto askSleep = [&] {
            if (screen == Screen::Quick) screen = Screen::Home;
            if (isHome && settings.lockScreen) {
                showLock();
                lock.setAsleep(true);
            }
            sleepAsked = true;
            sleepAt = p.nowMs();
        };
        if (firstStart) {
            setup.openFirst(settings.style, !loadSteamGridKey(p.sdRoot()).empty());
            screen = Screen::Setup;
        }

        // How long and when each app was used: the system's records for games, history.json for homebrew.
        auto settleHistory = [&] {  // back after a homebrew: how long was it open?
            if (history.pendingKey.empty()) return;
            std::vector<FocusEvent> events;
            const uint64_t nowUnix = uint64_t(std::time(nullptr));
            if (nowUnix > history.pendingSince && p.focusEvents(history.pendingProgram ? history.pendingProgram : shape.programId, history.pendingSince, events)) {
                // A day at most: a wrong clock must not ruin the total.
                const uint64_t seconds = std::min<uint64_t>(sessionSeconds(events, history.pendingSince, nowUnix), 86400);
                history.items[history.pendingKey].seconds += seconds;
                history.hosted[history.pendingProgram ? history.pendingProgram : shape.programId] += seconds;
                LOG("history: %s was open for %llu s", history.pendingKey.c_str(), static_cast<unsigned long long>(seconds));
            }
            history.pendingKey.clear();
            saveHistory(history);
        };
        step("settings and screens");
        settleHistory();
        step("history");
        PlayTimes playTimes([&p] { p.setupWorkerThread(1); }, [&p](uint64_t id, Played& out) { return p.playStats(id, out.minutes, out.last); });
        playTimes.load();
        auto askPlayTimes = [&] {
            std::vector<uint64_t> ids;
            for (const AppEntry& e : library.catalog())
                if (e.appId) ids.push_back(e.appId);
            playTimes.ask(std::move(ids));
        };
        std::map<std::string, TileUsage> usageNow;  // for the Play time page
        auto buildUsage = [&] {
            const uint64_t nowUnix = uint64_t(std::time(nullptr));
            std::map<std::string, TileUsage> usage;
            std::map<std::string, std::string> texts;
            for (const AppEntry& e : library.catalog()) {
                const std::string key = entryKey(e);
                const auto it = history.items.find(key);
                TileUsage use;
                if (it != history.items.end()) use.opens = it->second.count, use.last = it->second.last, use.minutes = it->second.seconds / 60;
                // Games: the system's record. Homebrew: what HeliumNX measured, plus its forwarder's record.
                const Played* played = e.appId ? playTimes.find(e.appId) : nullptr;
                if (played) use.minutes += ownMinutes(history, e.appId, played->minutes), use.last = std::max(use.last, played->last);
                std::string text;
                if (use.minutes >= 60) text = std::to_string(use.minutes / 60) + " h played";
                else if (use.minutes || (played && e.kind == AppEntry::Kind::Game)) text = std::to_string(use.minutes) + " min played";
                else if (use.opens) text = use.opens == 1 ? "Opened once" : "Opened " + std::to_string(use.opens) + " times";
                else if (e.kind == AppEntry::Kind::Game) text = "Not played yet";
                if (use.last) text += (text.empty() ? "Last " : ", last ") + relativeTime(use.last, nowUnix);
                if (!text.empty()) texts[key] = std::move(text);
                if (use.last || use.minutes || use.opens) usage[key] = use;
            }
            // Artwork for all of them, what was played last first.
            std::vector<const AppEntry*> order;
            for (const AppEntry& e : library.catalog()) order.push_back(&e);
            std::stable_sort(order.begin(), order.end(), [&](const AppEntry* a, const AppEntry* b) {
                const auto ua = usage.find(entryKey(*a)), ub = usage.find(entryKey(*b));
                return (ua == usage.end() ? 0 : ua->second.last) > (ub == usage.end() ? 0 : ub->second.last);
            });
            std::vector<ArtStore::Ask> asks;
            asks.reserve(order.size());
            for (const AppEntry* e : order) {
                const std::string key = entryKey(*e);
                const AppLook& l = looks.get(key);
                asks.push_back({key, e->name, e->kind == AppEntry::Kind::Game || e->appId != 0, l.game, l.gameName});
            }
            art.want(std::move(asks));
            usageNow = usage;
            home.setUsage(std::move(usage), std::move(texts));
        };
        art.setEnabled(settings.art);
        // Ready for the first frame, so nothing moves later. Again after the scan.
        if (!library.catalog().empty()) buildUsage();
        home.setData(layout, library.catalog());
        step("home");

        int battery = p.batteryPercent();
        uint64_t batteryAt = p.nowMs();
        int minute = minuteOf(std::time(nullptr));
        std::time_t second = 0;
        bool unsettled = false;  // the last frame still showed something halfway: one more is needed
        bool dirty = true;
        bool firstFrame = true;
        // Page entrance: restarts when another page opens (quick are a panel, not a page).
        Screen page = screen;
        uint64_t pageSince = p.nowMs();
        Input in;

        auto saveState = [&] { saveUiState(home.state()); };
        auto saveLayout = [&] {
            if (!saveStartLayout(layout)) LOG("config: could not save start.json");
        };
        // Everything that is installed is on the home screen, unless the user took it off or hid it.
        auto addMissing = [&] {
            if (!settings.addNew) return false;
            const int n = pinMissing(layout, library.catalog(), [&](const AppEntry& e) { return looks.get(entryKey(e)).hidden; });
            if (n) LOG("config: put %d apps on the home screen", n);
            return n > 0;
        };
        auto layoutChanged = [&] {
            addMissing();
            saveLayout();
            home.setData(layout, library.catalog());
        };
        // Apps that were not there before get a "New" flag for a week.
        auto noteApps = [&] {
            if (looks.note(library.catalog(), uint64_t(std::time(nullptr))) && !saveLooks(looks)) LOG("config: could not save apps.json");
        };
        // The game or app that is open behind HeliumNX (as the HOME menu, or in applet mode).
        uint64_t running = 0;
        std::string runningKey, runningName;
        std::string openedKey, openedName;  // what the HOME menu started: a homebrew runs in a game's place
        std::string closeFirst;             // asked: close the open app to start this one?
        std::string startAnyway;            // told: this game is not on the console
        // What the user has to hear about, one after the other.
        Watcher watcher;
        std::vector<Notice> notices;
        Notice::Kind bannerKind {};
        bool bannerIsUpdate = false;  // about a new HeliumNX
        auto nameOfGame = [&](uint64_t id) {
            for (const AppEntry& e : library.catalog())
                if (e.appId == id) return e.name;
            return std::string();
        };
        auto tell = [&](std::vector<Notice> more) { notices.insert(notices.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end())); };
        auto checkRunning = [&] {
            running = p.runningApp();
            runningKey.clear(), runningName.clear();
            if (running && !openedKey.empty()) {
                runningKey = openedKey, runningName = openedName;
            } else if (running) {
                runningName = "the open app";
                for (const AppEntry& e : library.catalog())
                    if (e.appId == running) runningKey = entryKey(e), runningName = e.name;
            }
            home.setRunning(runningKey);
            quick.setRunning(runningName);
            if (runningKey.empty()) ui::setPausedPicture(p.nvg(), "", {});
        };
        auto cameBack = [&] {  // the game or homebrew over HeliumNX has ended
            openedKey.clear(), openedName.clear();
            fs::cleanLaunchOverrides();
            settleHistory();
            library.rescan();  // it may have installed something
            checkRunning();
            home.setUser(p.userName(), si.appletMode);  // someone else may have played
        };
        auto togglePin = [&](const AppEntry& e) {
            if (isPinned(layout, e)) unpin(layout, e);
            else pin(layout, e);
            LOG("config: %s %s", isPinned(layout, e) ? "pinned" : "unpinned", entryKey(e).c_str());
            layoutChanged();
        };
        std::string addTo;  // Add apps: the group for them, empty = by kind
        auto toGroup = [&](const AppEntry& e, int group, const std::string& newName) {
            moveToGroup(layout, e, group, newName);
            LOG("config: moved %s to a group", entryKey(e).c_str());
            layoutChanged();
        };
        auto openDetails = [&](const AppEntry& e, bool once) {
            details.setLaunchInfo(host.cores, host.addressSpace, p.relaunchBlocker());
            details.setHidden(looks.get(entryKey(e)).hidden);
            details.setPlayText(home.playText(e));
            std::vector<std::pair<std::string, std::string>> homebrew;
            if (e.kind == AppEntry::Kind::Game && e.forwarder)
                for (const AppEntry& h : library.catalog())
                    if (h.kind == AppEntry::Kind::Homebrew) homebrew.emplace_back(h.nroPath, h.name);
            details.setHomebrew(std::move(homebrew));
            details.open(e, options.get(entryKey(e)), isPinned(layout, e), once);
            detailsFrom = screen;
            screen = Screen::Details;
        };
        // MTP: the SD card on a PC over USB.
        PcLink link(p, p.sdRoot());
        bool linkWanted = false, stopAsked = false;
        auto showLink = [&] {
            const std::string text = stopAsked ? "Press again to stop the copy" : link.text();
            quick.setUsbPc(link.on(), stopAsked ? "Confirm stop" : link.shortText(), settings.usbPc);
            home.setUsbPc(link.on());
            settingsScreen.setUsbPc(link.on(), text, settings.usbPc);
        };
        auto syncLink = [&] {  // as the settings say
            if (settings.usbPc != linkWanted) link.set(linkWanted = settings.usbPc);
            showLink();
        };
        auto toggleLink = [&] {
            if (link.copying() && !stopAsked) {  // ask once more
                stopAsked = true;
                showLink();
                return;
            }
            stopAsked = false;
            link.set(!link.on());
            settings.usbPc = linkWanted = link.on();
            if (!saveAppSettings(settings)) LOG("config: could not save settings.json");
            showLink();
        };
        syncLink();
        auto applySettings = [&](const AppSettings& s) {
            const bool addNow = s.addNew && !settings.addNew;
            settings = s;
            if (addNow) layoutChanged();
            syncLink();
            home.setSettings(settings);
            apps.setShowHidden(settings.showHidden);
            ui::applyBackground(p.nvg(), settings);
            if (!saveAppSettings(settings)) LOG("config: could not save settings.json");
            art.setEnabled(settings.art);
            arrange.setOrder(settings.tileOrder);
            LOG("config: style %d, background %d, motion %s", settings.style, settings.backdrop, settings.motion ? "on" : "off");
        };
        std::vector<AppUpdate> appUpdates;  // as the Updates page shows them
        auto showUpdates = [&] {
            SettingsScreen::Updates u;
            if (updater.hasLauncher()) u.launcher = updater.info().launcher.version;
            u.relaunch = updater.installed();
            u.notes = updater.notes();
            u.notesOf = updater.info().launcher.version;
            if (updater.state() == Updater::State::Downloading && updater.updating().empty()) u.busy = "Downloading, " + std::to_string(updater.percent()) + "%";
            appUpdates = updater.apps(library.catalog());
            for (const auto& a : appUpdates) {
                std::string have;
                for (const AppEntry& e : library.catalog())
                    if (e.kind == AppEntry::Kind::Homebrew && e.nroPath == a.path) have = e.version;
                std::string busy;
                if (updater.updating() == a.path) busy = "Downloading, " + std::to_string(updater.percent()) + "%";
                u.apps.push_back({a.name, have, a.version, busy, updater.needsStore(a.path)});
            }
            const std::time_t checked = updater.info().checked;
            if (updater.state() == Updater::State::Checking) u.status = "Looking\xE2\x80\xA6";
            else if (checked > 0) {
                std::tm tm {};
                localtime_r(&checked, &tm);
                const ClockText clock = clockText(tm, settings, false);
                u.status = dateText(tm, settings) + ", " + clock.time + (clock.suffix.empty() ? "" : " " + clock.suffix);
            } else u.status = "Never";
            settingsScreen.setUpdates(std::move(u));
        };
        auto lookForUpdates = [&] { updater.check(library.catalog(), int64_t(std::time(nullptr)), p.nowMs()); };
        auto openShots = [&] {
            shots.open(settings);
            shotsFrom = Screen::Home;
            screen = Screen::Shots;
        };
        auto openSettings = [&](SettingsScreen::Tab tab) {
            showUpdates();
            size_t tiles = 0;
            for (const auto& g : layout.groups) tiles += g.tiles.size();
            settingsScreen.setSystemStatus(sys);
            std::vector<std::pair<uint64_t, std::string>> games;
            for (const AppEntry& g : library.catalog())
                if (g.kind == AppEntry::Kind::Game && !g.forwarder && fs::canHostLaunch(g.appId, 4, 39)) games.emplace_back(g.appId, g.name);
            settingsScreen.setTabs(home.tabNames());
            settingsScreen.setHostGames(std::move(games));
            std::map<std::string, std::string> names;
            for (const AppEntry& g : library.catalog()) {
                if (!g.appId) continue;
                char id[17];
                std::snprintf(id, sizeof id, "%016llX", static_cast<unsigned long long>(g.appId));
                names.emplace(id, g.name);
            }
            settingsScreen.setGameNames(std::move(names));
            settingsScreen.setDownloads(sys.downloads);
            settingsScreen.open(tab, settings, si,
                                std::to_string(tiles) + (tiles == 1 ? " app in " : " apps in ") + std::to_string(layout.groups.size()) + (layout.groups.size() == 1 ? " group" : " groups"));
            if (screen != Screen::Settings) settingsFrom = screen == Screen::Quick ? Screen::Home : screen;
            screen = Screen::Settings;
        };
        auto saveLook = [&] {
            AppLook& l = looks.items[entryKey(lookScreen.entry())];
            const AppLook& now = lookScreen.look();
            l.picture = now.picture, l.hero = now.hero, l.cover = now.cover, l.logo = now.logo;
            l.game = now.game, l.gameName = now.gameName;
            if (!saveLooks(looks)) LOG("config: could not save apps.json");
        };
        auto gamePicked = [&] {  // another game on SteamGridDB: the artwork found by itself is of that one now
            saveLook();
            buildUsage();
            art.refresh(entryKey(lookScreen.entry()));
        };
        auto rename = [&](const AppEntry& e, const std::string& name) {
            const std::string key = entryKey(e);
            looks.items[key].name = name;
            if (!saveLooks(looks)) details.setStatus("Could not save it.", true);
            library.setNames(looks.names());
            buildUsage();
            home.setData(layout, library.catalog());
            apps.setEntries(library.catalog());
            checkRunning();
            for (const AppEntry& now : library.catalog())
                if (entryKey(now) == key) details.setEntry(now);
            const auto it = art.index().find(key);  // the new name may find what the old one did not
            if (it == art.index().end() || (!it->second.hero && !it->second.cover && !it->second.logo)) art.refresh(key);
            LOG("config: %s has %s", key.c_str(), name.empty() ? "its own name" : "another name");
        };
        auto openArrange = [&] {
            arrange.open(layout, library.catalog(), home.selected());
            screen = Screen::Arrange;
        };
        auto openApps = [&](bool add) {
            apps.setAddMode(add);
            if (const AppEntry* e = home.selected()) apps.select(*e);
            appsFrom = add ? Screen::Arrange : Screen::Home;
            screen = Screen::Apps;
        };
        auto openPlay = [&](bool again) {
            std::vector<PlayScreen::Entry> all;
            for (const AppEntry& e : library.catalog()) {
                const std::string key = entryKey(e);
                if (looks.get(key).hidden) continue;
                PlayItem item {key, {}, (e.kind == AppEntry::Kind::Game && !isForwarderId(e.appId)) || !art.file(key, ArtKind::Hero).empty()};  // homebrew that is a game has artwork
                if (const auto it = usageNow.find(key); it != usageNow.end()) item.usage = it->second;
                all.push_back({e, std::move(item)});
            }
            play.open(std::move(all), again);
            screen = Screen::Play;
        };
        // Something with a phone: what the page is for, and where it goes back to.
        enum class PhoneFor : uint8_t { Shots, Background, Art, Report };
        PhoneFor phoneFor = PhoneFor::Shots;
        const std::string kSameNetwork = "Scan the code with your phone. It has to be on the same network.";
        auto openPhone = [&](PhoneFor what) {
            phoneFor = what;
            PhoneJob job;
            PhoneScreen::Text text;
            std::string direct;
            if (what == PhoneFor::Report) {
                const SystemFacts facts = p.systemFacts();
                const ReportFacts about {LTNX_VERSION, facts.firmware, facts.atmosphere, isHome, si.appletMode && !isHome};
                job = reportJob(p.sdRoot(), about, log::text(), int64_t(std::time(nullptr)));
                direct = job.form;
                text = {"Report a problem", "With a form on GitHub that already knows your versions.",
                        {kSameNetwork, "Save the log from that page.", "Open the form, say what went wrong and add the log."},
                        "The log names apps on your console. Nothing is sent before you do it.", "The console is offline. The log: /config/HeliumNX/log.txt",
                        {"Scan the code: it opens the form on GitHub.", "Say what went wrong and what you did before it.", "Add the log from the SD card when you can."}};
            } else {
                job.kind = PhoneJob::Kind::Pictures;
                if (what == PhoneFor::Shots) {
                    const Shot* shown = shots.shown();
                    std::vector<std::pair<const Shot*, bool>> all;
                    for (const Shot& s : shots.list().shots) all.emplace_back(&s, false);
                    for (const Shot& s : shots.list().videos) all.emplace_back(&s, true);
                    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first->stamp > b.first->stamp; });
                    for (const auto& [s, video] : all) {
                        const std::string& t = s->stamp;
                        const std::string day = t.substr(0, 4) + "-" + t.substr(4, 2) + "-" + t.substr(6, 2);
                        if (s == shown) job.chosen = int(job.files.size());
                        job.files.push_back({p.sdRoot() + s->path, {}, day + "_" + t.substr(8, 6) + (video ? ".mp4" : ".jpg"), day + " " + t.substr(8, 2) + ":" + t.substr(10, 2), video});
                    }
                }
                job.sendAs = what == PhoneFor::Art ? "the " + std::string(lookScreen.partName()) + " of " + lookScreen.entry().name : "the background of HeliumNX";
                job.clear = what == PhoneFor::Art && lookScreen.wantsClear();
                if (what == PhoneFor::Shots)
                    text = {"Pictures and your phone", "Save screenshots and videos on your phone, or send a picture back.",
                            {kSameNetwork, "Save what you like from your album.", "Or send a picture: it becomes your background."}, "Only a phone with this address sees them, and only while this page is open.", ""};
                else
                    text = {"A picture from your phone", "It becomes " + job.sendAs + ".", {kSameNetwork, "Pick a picture or take a photo.", "It is on the Switch a moment later."},
                            "It goes straight to this console, not over the internet.", ""};
            }
            phone.open(std::move(job), std::move(text), std::move(direct));
            screen = Screen::Phone;
        };
        // One of the user's own pictures is the background from now on. data: a JPEG or PNG.
        auto setBackground = [&](const std::string& name, const std::string& data) {
            if (!fs::makeDirs("/config/HeliumNX/backgrounds") || !fs::writeFileAtomic("/config/HeliumNX/backgrounds/" + name, data)) return false;
            AppSettings s = settings;
            s.backdrop = kBackPicture, s.picture = name;
            applySettings(s);
            settingsScreen.setSettings(settings);
            settingsScreen.readPictures();
            return true;
        };
        auto pictureCame = [&](const std::string& data) {
            char stamp[32];
            const std::time_t t = std::time(nullptr);
            std::tm tm {};
            localtime_r(&t, &tm);
            std::strftime(stamp, sizeof stamp, "phone-%Y%m%d-%H%M%S", &tm);
            const std::string name = std::string(stamp) + (data.starts_with("\x89PNG") ? ".png" : ".jpg");
            LOG("phone: a picture of %zu KB", data.size() / 1024);
            if (phoneFor == PhoneFor::Art) {
                const bool ok = fs::makeDirs("/config/HeliumNX/pictures") && fs::writeFileAtomic("/config/HeliumNX/pictures/" + name, data);
                if (ok) {
                    lookScreen.take(name);
                    saveLook();
                    lookScreen.reopen();
                    screen = Screen::Look;
                } else phone.setNote("Could not save the picture on the SD card.");
            } else phone.setNote(setBackground(name, data) ? "Got it. It is your background now." : "Could not save the picture on the SD card.");
        };
        auto openLook = [&](const AppEntry& e) {
            lookScreen.open(e, looks.get(entryKey(e)));
            lookFrom = screen;
            screen = Screen::Look;
        };
        // A backup was put back: everything it holds is read again.
        auto reloadAll = [&] {
            if (StartLayout l; loadStartLayout(l)) layout = std::move(l);
            options = loadOptions();
            looks = loadLooks();
            library.setNames(looks.names());
            buildUsage();
            apps.setEntries(library.catalog());
            applySettings(loadAppSettings());
            noteApps();
            layoutChanged();
            openSettings(SettingsScreen::Tab::Backup);
        };
        auto setStatus = [&](const std::string& text) {
            if (screen == Screen::Home) home.setStatus(text, true);
            else if (screen == Screen::Apps) apps.setStatus(text, true);
            else if (screen == Screen::Settings) settingsScreen.setNote(text);
            else details.setStatus(text, true);
        };

        auto keySaved = [&] {  // back to where the key was asked for
            AppSettings s = settings;
            s.art = true;
            applySettings(s);
            art.retry();
            LOG("artwork: a new key");
            if (setup.first()) {
                screen = Screen::Home;
                home.setStatus("Key saved. The artwork comes in by itself.", false);
            } else {
                screen = Screen::Settings;
                settingsScreen.setSettings(settings);
                settingsScreen.setNote("Key saved.");
            }
        };

        Idle idle;
        bool sleepFailed = false;  // then it stays at the lock screen, instead of asking again and again
        // Nobody uses it: dim, then the lock screen, then sleep.
        const auto whenIdle = [&](uint64_t now) {
            if (sleepAsked || lock.asleep()) return;  // dim until it wakes up
            // Not with a code for a phone on the screen: that is what the user looks at.
            if (idle.update(now, p.inFront() && screen != Screen::Setup && screen != Screen::Phone)) dirty = true;
            const auto over = [&](int minutes, uint64_t ms) { return minutes > 0 && ms >= uint64_t(minutes) * p.minuteMs(); };
            if (!idle.dimmed() && over(settings.dimAfter, idle.time(now))) {
                idle.dim(now);
                dirty = true;
            }
            if (link.connected() || install.on()) return;  // the console stays awake for the PC, or for what is installed
            if (screen != Screen::Lock) {
                if (!over(settings.lockAfter, idle.stageTime(now))) return;
                LOG("idle: lock screen");
                showLock();
                lock.comeDown(now);
            } else {
                bool awake = false;  // "Stay awake", or both of the console's own timers on Never
                if (sleepFailed || updater.working() || !over(settings.sleepAfter, idle.stageTime(now)) || !p.canSleep() || (p.getStayAwake(awake) && awake)) return;
                LOG("idle: sleep");
                askSleep();
            }
            idle.nextStage(now);
            dirty = true;
        };
        for (;;) {
            const uint64_t now = p.nowMs();

            // A finished scan: new catalog (and icons that failed may exist now).
            if (library.poll()) {
                ensureLayout();
                noteApps();
                if (addMissing()) saveLayout();
                buildUsage();
                askPlayTimes();
                home.setData(layout, library.catalog());
                if (screen == Screen::Arrange) arrange.setData(layout, library.catalog());
                home.setLoading(false);
                apps.setEntries(library.catalog());
                icons.retryFailed();
                space.clear();
                showUpdates();
                dirty = true;
                if (firstFrame) step("scan");
            }
            if (playTimes.poll()) {
                buildUsage();
                dirty = true;
            }
            if (link.poll(now)) {
                if (!link.copying()) stopAsked = false;
                showLink();
                if (screen == Screen::Quick || screen == Screen::Settings) dirty = true;
            }
            if (link.takeReplaced()) home.setStatus("HeliumNX was replaced. Close and open it to use the new version.", false), dirty = true;
            if (link.takeChanged()) library.rescan();  // apps the PC added or removed
            if (icons.pump()) dirty = true;
            if (settings.updates && sys.connected && !library.busy() && !library.catalog().empty() && updater.due(int64_t(std::time(nullptr)), now)) lookForUpdates();
            if (bool found = false; updater.poll(found)) {
                if (updater.state() == Updater::State::Ready) {
                    if (link.on()) link.set(linkWanted = false), showLink();  // it uses the file too
                    p.openBundle(false);
                    updater.install();
                    p.openBundle(true);
                }
                if (found) banner.show("HeliumNX " + updater.info().launcher.version + " is available", "You have " LTNX_VERSION ".", ui::Symbol::Restore, true, false, settings.motion, now), bannerIsUpdate = true;
                showUpdates();
                if (screen == Screen::Settings && !updater.error().empty()) settingsScreen.setNote(updater.error());
                if (std::string name; updater.takeUpdated(name)) {
                    library.rescan();  // its new version, name and icon
                    if (screen == Screen::Settings) settingsScreen.setNote(name + " is up to date.");
                }
                dirty = true;
            }
            if (banner.expired(now)) dirty = true;
            if (screen == Screen::Shots && shots.poll()) dirty = true;
            space.ask(screen == Screen::Home && settings.style == kSkyline ? home.selected() : nullptr, now);  // only Skyline shows it
            if (space.poll(now)) dirty = true;
            if (const ArtIndex before = art.index(); art.poll()) {  // new artwork: drop what was shown of the old files
                for (const auto& [key, record] : art.index()) {
                    const auto it = before.find(key);
                    if (it == before.end() || !it->second.tried || it->second.tried == record.tried) continue;
                    for (const ArtKind kind : {ArtKind::Hero, ArtKind::Cover, ArtKind::Logo}) icons.forget(art.file(key, kind));
                }
                dirty = true;
            }
            if (screen == Screen::Settings) settingsScreen.setArtStatus(art.status(), art.needsKey());
            if (poller.poll(sys)) {
                if (sys.battery >= 0) battery = sys.battery;
                home.setSystemStatus(sys);
                quick.setSystemStatus(sys);
                settingsScreen.setSystemStatus(sys);
                settingsScreen.setDownloads(sys.downloads);
                checkRunning();
                tell(watcher.look(sys, now, nameOfGame));
                if (watcher.cardChanged()) library.rescan();  // a game on a new card joins the list
                if (screen != Screen::Apps && screen != Screen::Details) dirty = true;
            }
            tell(watcher.tick(now));
            if (!notices.empty() && !banner.shown() && screen != Screen::Lock) {
                using K = Notice::Kind;
                // Those with something to show wait for the home screen: A does other things elsewhere.
                const auto next = std::find_if(notices.begin(), notices.end(), [&](const Notice& n) {
                    return screen == Screen::Home || (n.kind != K::DownloadFailed && n.kind != K::ConsoleUpdate);
                });
                if (next != notices.end()) {
                    const K k = bannerKind = next->kind;
                    const ui::Symbol symbol = k == K::Battery ? ui::Symbol::Power : k == K::PadGone ? ui::Symbol::Controller : k == K::SdOut || k == K::CardIn || k == K::CardOut ? ui::Symbol::Sd
                                            : k == K::Downloaded ? ui::Symbol::Check : k == K::DownloadFailed ? ui::Symbol::Cross : ui::Symbol::Info;
                    LOG("message: %s", next->title.c_str());
                    banner.show(std::move(next->title), std::move(next->text), symbol, k == K::DownloadFailed || k == K::ConsoleUpdate, k == K::SdOut, settings.motion, now);
                    bannerIsUpdate = false;
                    notices.erase(next);
                    dirty = true;
                }
            }
            if (screen != Screen::Quick) quick.flush();
            if (screen == Screen::Settings && settingsScreen.tick(now)) dirty = true;
            if (screen == Screen::Setup) {
                const auto got = setup.poll(sys.ip);
                if (got == SetupScreen::Action::KeySaved) keySaved();
                if (got != SetupScreen::Action::None) dirty = true;
            }
            if (screen == Screen::Phone) {
                const auto got = phone.poll(sys.ip);
                if (got == PhoneScreen::Action::Picture) pictureCame(phone.takePicture());
                if (got != PhoneScreen::Action::None) dirty = true;
            }
            if (screen == Screen::Install && install.poll(now, sys.ip)) dirty = true;
            if (install.takeInstalled()) library.rescan(), poller.refresh();
            if (settingsScreen.takeChanged()) library.rescan(), poller.refresh();
            if (screen == Screen::Look) {
                const auto got = lookScreen.poll(p.nvg());
                if (got == LookScreen::Action::Changed) saveLook();
                if (got != LookScreen::Action::None) dirty = true;
            }
            whenIdle(now);
            p.setFrameTap(settings.frameTap);
            if (idle.fading(now)) dirty = true;
            {
                const Screen shown = screen == Screen::Quick ? Screen::Home : screen == Screen::Lock ? lockFrom : screen;
                if (shown != page) {
                    if (page == Screen::Settings) settingsScreen.closeGallery(p.nvg());
                    if (page == Screen::Look) lookScreen.close(p.nvg());
                    if (page == Screen::Shots) shots.close();
                    if (page == Screen::Setup) setup.close();
                    if (page == Screen::Phone) phone.close();
                    if (page == Screen::Install) {
                        install.close();
                        if (settings.usbPc) link.set(true), showLink();  // it had the port
                    }
                    page = shown;
                    pageSince = now;
                    dirty = true;
                }
            }
            const bool entering = settings.motion && screen != Screen::Lock && now - pageSince < 700;
            ui::pageAgeMs() = entering ? float(now - pageSince) : 1e6f;
            const bool moving = entering || (screen != Screen::Lock && banner.animating(now)) || (screen == Screen::Shots && shots.animating(now)) || (screen == Screen::Lock && lock.animating(now)) ||
                                (screen == Screen::Settings && settingsScreen.busy()) || (screen == Screen::Home && home.animating(now)) ||
                                (screen == Screen::Apps && apps.animating(now)) ||
                                (screen == Screen::Quick && quick.animating(now));
            if (moving || unsettled) dirty = true;
            const bool ticking = settings.clockSeconds && screen == Screen::Home;
            if (ticking && std::time(nullptr) != second) {
                second = std::time(nullptr);
                dirty = true;
            }
            if (int m = minuteOf(std::time(nullptr)); m != minute) {  // clock in the header
                minute = m;
                dirty = true;
            }
            if (now - batteryAt > 30000) {
                battery = p.batteryPercent();
                batteryAt = now;
            }

            if (firstFrame) step("checks");
            // Not behind a game: what was last drawn (its loading picture) stays until it is there.
            if (dirty && !p.inBackground()) {
                icons.beginFrame();
                if (NVGcontext* vg = p.beginFrame()) {
                    ui::clearHints();
                    // The pages show the artwork of the app they are about, blurred.
                    if (screen != Screen::Home && screen != Screen::Quick && screen != Screen::Lock)
                        ui::setBackdropApp(icons, p, screen == Screen::Details ? &details.entry() : screen == Screen::Look ? &lookScreen.entry() : screen == Screen::Play && play.selected() ? play.selected() : home.selected());
                    const auto drawPage = [&](Screen s) {
                        if (s == Screen::Shots) shots.draw(vg, now);
                        else if (s == Screen::Setup) setup.draw(vg, now);
                        else if (s == Screen::Phone) phone.draw(vg, now);
                        else if (s == Screen::Play) play.draw(vg, now);
                        else if (s == Screen::Install) install.draw(vg, now);
                        else if (s == Screen::Look) lookScreen.draw(vg, now);
                        else if (s == Screen::Apps) apps.draw(vg, now);
                        else if (s == Screen::Details) details.draw(vg, now);
                        else if (s == Screen::Settings) settingsScreen.draw(vg, now);
                        else if (s == Screen::Arrange) arrange.draw(vg, now);
                        else home.draw(vg, now, battery);
                    };
                    if (screen == Screen::Lock) {
                        if (lock.lift(now) > 0) drawPage(lockFrom);  // shows below as it slides up
                        ui::clearHints();  // those of the page are covered
                        const AppEntry* open = nullptr;  // the game behind HeliumNX
                        for (const AppEntry& e : library.catalog())
                            if (!runningKey.empty() && entryKey(e) == runningKey) open = &e;
                        ui::setBackdropApp(icons, p, open ? open : home.selected());
                        if (lock.boot() && home.selected()) ui::prepareBackdrops(icons, p, {home.selected()}, 1);  // ready for the unlock
                        lock.draw(vg, now, battery, sys, settings, open != nullptr);
                    }
                    else if (screen != Screen::Quick) drawPage(screen);
                    else {  // quick settings: over the home screen
                        home.draw(vg, now, battery);
                        ui::clearHints();
                        quick.draw(vg, now);
                    }
                    if (screen != Screen::Lock) banner.draw(vg, now);
                    if (idle.dimmed()) {
                        nvgBeginPath(vg);
                        nvgRect(vg, 0, 0, 1280, 720);
                        nvgFillColor(vg, nvgRGBAf(0, 0, 0, idle.black(now)));
                        nvgFill(vg);
                    }
                    p.endFrame();
                }
                if (firstFrame) {
                    LOG("first frame after %llu ms (%zu apps in this tab, from %s)", static_cast<unsigned long long>(p.nowMs() - t0),
                        home.appCount(), library.hadCache() ? "cache" : "nothing yet");
                    step("first frame");
                    LOG("start in ms: %s", steps.c_str());
                    firstFrame = false;
                }
                dirty = false;
                unsettled = moving || ui::backdropMoving(now);  // also what this frame started
            }
            // Asleep once the lock screen is really there, not halfway its fade.
            if (sleepAsked && now > sleepAt + 50 && (!ui::backdropMoving(now) || now > sleepAt + 500)) {
                sleepAsked = false;
                sleepAt = p.nowMs();
                std::string error;
                if (!p.sleep(error)) {
                    sleepFailed = true;
                    lock.setAsleep(false);  // it stays locked
                    LOG("sleep: %s", error.c_str());
                    home.setStatus(error, true);
                    dirty = true;
                }
            }
            if (lock.asleep() && !sleepAsked && now > sleepAt + 10000) lock.setAsleep(false), dirty = true;  // it did not say that it woke up

            // Sleep until input, unless something is moving or loading.
            const uint64_t t = p.nowMs();
            bool busy = unsettled || idle.fading(t) || entering || sleepAsked || (screen != Screen::Lock && banner.animating(t)) || (screen == Screen::Shots && shots.animating(t)) || (screen == Screen::Lock && lock.animating(t)) ||
                        (screen == Screen::Settings && settingsScreen.busy()) || (screen == Screen::Home && home.animating(t)) || (screen == Screen::Apps && apps.animating(t)) ||
                        (screen == Screen::Quick && quick.animating(t)) || icons.busy() || library.busy() ||
                        (screen == Screen::Look && lookScreen.busy());
            int timeout = 1000;
            if (ticking) timeout = 200;
            if (screen == Screen::Home) timeout = std::min(timeout, home.wakeMs(t));
            if (screen == Screen::Arrange) timeout = std::min(timeout, arrange.wakeMs(t));
            if (screen == Screen::Apps) timeout = std::min(timeout, apps.wakeMs(t));
            if (const int ms = space.wakeMs(); ms >= 0) timeout = std::min(timeout, ms);
            if (updater.working() || (screen == Screen::Shots && icons.busy())) timeout = std::min(timeout, 250);
            if (const int ms = watcher.wakeMs(t); ms >= 0) timeout = std::min(timeout, ms);
            if (screen == Screen::Setup || screen == Screen::Phone) timeout = std::min(timeout, 250);  // a phone may send the key
            if (playTimes.busy()) timeout = std::min(timeout, 250);
            if (link.on() || install.on()) timeout = std::min(timeout, 250);  // it has news, and may need this thread
            if (!p.waitInput(in, busy ? 16 : timeout)) {
                LOG("closed by the system");
                break;
            }
            if (in.redraw || in.resized) dirty = true;
            if (!homeProven && (p.nowMs() - t0 > 15000 || in.down)) {
                homeProven = true;
                if (fs::exists("/config/HeliumNX/home/tries")) fs::removeFile("/config/HeliumNX/home/tries");
            }
            if (in.redraw || in.woke) watcher.settle(p.nowMs());  // back from a game, sleep or one of Nintendo's screens
            if (in.redraw && isHome && !in.appEnded && running) {
                std::vector<uint8_t> picture;
                if (!runningKey.empty() && p.pausedPicture(picture)) ui::setPausedPicture(p.nvg(), runningKey, picture);
            }
            if (in.appEnded) {
                const std::string name = runningName;  // NOLINT(performance-unnecessary-copy-initialization): cameBack() clears it
                cameBack();
                if (in.appCrashed) {
                    if (screen == Screen::Quick) screen = Screen::Home;
                    home.setStatus((name.empty() ? "The app" : name) + " closed because of an error.", true);
                }
            }
            if (in.sleep) {
                if (!sleepAsked) askSleep();
                dirty = true;
                continue;
            }
            if (idle.use(in, p.nowMs()) && !in.woke && screen != Screen::Lock) {  // the lock screen: one press opens it, also a dim one
                dirty = true;
                continue;
            }
            if (in.woke) {
                lock.setAsleep(false);
                link.woke(p.nowMs());
                install.woke(p.nowMs());
                library.rescan();
                if (settings.lockScreen && screen != Screen::Lock) showLock();
            } else if (in.home && screen == Screen::Install && install.busy()) {
                install.askStop();
                dirty = true;
                continue;
            } else if (in.home && screen != Screen::Lock) {  // HOME: to the home screen, and from there back into the game
                if (screen == Screen::Home && !home.leaveModes() && running) {
                    std::string error;
                    if (!p.resumeApp(error)) home.setStatus(error, true);
                }
                screen = Screen::Home;
                dirty = true;
                continue;
            }
            if (ui::tapHints(in)) continue;  // a finger is on a label at the bottom

            if (screen != Screen::Lock && banner.shown() && (screen == Screen::Home || !banner.opens())) {
                const auto bannerSays = banner.handle(in, p.nowMs());
                if (bannerSays != ui::Banner::Result::Pass) {
                    using T = SettingsScreen::Tab;
                    if (bannerSays == ui::Banner::Result::Open)
                        openSettings(bannerIsUpdate ? T::Updates : bannerKind == Notice::Kind::ConsoleUpdate ? T::System : T::Storage);
                    dirty = true;
                    continue;
                }
            }

            // What to launch, and how.
            std::optional<AppEntry> target;
            LaunchOptions launchOpts;
            bool forceForwarder = false;
            bool exitNow = false, startAgain = false;

            if (screen == Screen::Home) {
                using A = HomeScreen::Action;
                const A action = home.handle(in, p.nowMs());
                switch (action) {
                    case A::Exit: exitNow = true; break;
                    case A::Arrange:
                        openArrange();
                        dirty = true;
                        break;
                    case A::Search:
                        openApps(false);
                        apps.startSearch();
                        dirty = true;
                        break;
                    case A::Settings:
                    case A::Storage:
                    case A::Internet:
                        openSettings(action == A::Settings ? SettingsScreen::Tab::Look : action == A::Storage ? SettingsScreen::Tab::Storage : SettingsScreen::Tab::Internet);
                        dirty = true;
                        break;
                    case A::UsbPc:
                        toggleLink();
                        home.setStatus(link.on() ? "MTP is on: connect the USB cable to your PC. Press it again to stop." : "MTP is off.", false);
                        dirty = true;
                        break;
                    case A::Screenshots:
                        openShots();
                        dirty = true;
                        break;
                    case A::MoveToGroup:
                        if (const AppEntry* found = home.target()) {
                            const AppEntry e = *found;
                            int group = home.group();
                            std::string name;
                            if (group < 0) {
                                if (!p.keyboard("Name of the new group", "", 24, name)) break;
                                if (name.empty()) name = "New group";
                                group = findGroup(layout, name);  // a name that is there already: that one
                            } else {
                                name = layout.groups[size_t(group)].name;
                            }
                            toGroup(e, group, name);
                            home.setStatus(e.name + (name.empty() ? " is in the other group now." : " is in " + name + " now."), false);
                        }
                        dirty = true;
                        break;
                    case A::TogglePin:
                        if (const AppEntry* e = home.target()) togglePin(AppEntry(*e));
                        dirty = true;
                        break;
                    case A::AllApps:
                        openApps(false);
                        dirty = true;
                        break;
                    case A::Redraw: dirty = true; break;
                    case A::Launch:
                    case A::LaunchForwarder:
                        if (const AppEntry* e = home.target()) {
                            target = *e;
                            launchOpts = options.get(entryKey(*e));
                        }
                        forceForwarder = action == A::LaunchForwarder;  // the options panel
                        break;
                    case A::LaunchOnce:
                        if (const AppEntry* e = home.target()) openDetails(*e, true);
                        dirty = true;
                        break;
                    case A::Details:
                        if (const AppEntry* e = home.target()) openDetails(*e, false);
                        dirty = true;
                        break;
                    case A::Look:
                        if (const AppEntry* e = home.target()) openLook(*e);
                        dirty = true;
                        break;
                    case A::Manage:
                        if (const AppEntry* e = home.target()) {
                            const uint64_t id = e->appId;
                            openSettings(SettingsScreen::Tab::Storage);
                            settingsScreen.openGame(id);
                        }
                        dirty = true;
                        break;
                    case A::CloseApp: {
                        std::string error;
                        const bool closed = p.closeApp(running, error);
                        home.setStatus(closed ? "Closed." : error, !closed);
                        checkRunning();
                        dirty = true;
                        break;
                    }
                    case A::Users:
                        home.openUsers(console().users(), p.userId(), p.nowMs());
                        dirty = true;
                        break;
                    case A::SwitchUser:
                        if (p.setUser(home.pickedUser().id)) home.setUser(p.userName(), si.appletMode);
                        else home.setStatus("The user could not be changed.", true);
                        dirty = true;
                        break;
                    case A::Quick:
                        quick.setSystemStatus(sys);
                        checkRunning();
                        quick.open(settings, p.nowMs());
                        screen = Screen::Quick;
                        dirty = true;
                        break;
                    case A::None: break;
                }
            } else if (screen == Screen::Shots) {
                using A = ScreenshotsScreen::Action;
                const A action = shots.handle(in, p.nowMs());
                if (action == A::Exit) exitNow = true;
                if (action == A::Back) screen = shotsFrom;
                if (action == A::Phone) openPhone(PhoneFor::Shots);
                if (action == A::Background) {
                    std::string data;
                    const Shot* s = shots.shown();
                    const bool ok = s && fs::readFile(s->path, data) && setBackground("screenshot-" + s->stamp + ".jpg", data);
                    shots.setNote(ok ? "It is your background now." : "Could not save it.");
                }
                if (action != A::None) dirty = true;
            } else if (screen == Screen::Arrange) {
                using A = ArrangeScreen::Action;
                const A action = arrange.handle(in, p.nowMs());
                if (action != A::None) dirty = true;
                if (arrange.order() != settings.tileOrder) {
                    settings.tileOrder = arrange.order();
                    if (!saveAppSettings(settings)) LOG("config: could not save settings.json");
                    home.setSettings(settings);
                }
                if (action == A::Changed || action == A::Exit) {
                    layout = arrange.layout();
                    layoutChanged();
                }
                if (action == A::Back) {
                    if (const AppEntry* e = arrange.selected()) home.select(*e);
                    screen = Screen::Home;
                }
                if (action == A::AddApps) {
                    addTo = arrange.addTo();
                    apps.setAddTo(addTo);
                    openApps(true);
                }
                if (action == A::Exit) exitNow = true;
            } else if (screen == Screen::Apps) {
                using A = AppsScreen::Action;
                switch (apps.handle(in, p.nowMs())) {
                    case A::Exit: exitNow = true; break;
                    case A::Back:
                        if (const AppEntry* e = apps.selected()) home.select(*e);
                        screen = appsFrom;
                        if (screen == Screen::Arrange) arrange.open(layout, library.catalog(), apps.selected());
                        dirty = true;
                        break;
                    case A::Redraw: dirty = true; break;
                    case A::Launch:
                        if (const AppEntry* e = apps.selected()) {
                            target = *e;
                            launchOpts = options.get(entryKey(*e));
                        }
                        break;
                    case A::Details:
                        if (const AppEntry* e = apps.selected()) openDetails(*e, false);
                        dirty = true;
                        break;
                    case A::TogglePin:
                        if (const AppEntry* e = apps.selected()) {
                            if (appsFrom == Screen::Arrange && !addTo.empty() && !apps.added(*e)) toGroup(AppEntry(*e), findGroup(layout, addTo), addTo);
                            else togglePin(AppEntry(*e));
                        }
                        dirty = true;
                        break;
                    case A::None: break;
                }
            } else if (screen == Screen::Quick) {
                using A = QuickPanel::Action;
                switch (quick.handle(in, p.nowMs())) {
                    case A::Exit: exitNow = true; break;
                    case A::Close:
                        screen = Screen::Home;
                        dirty = true;
                        break;
                    case A::OpenSettings:
                        openSettings(SettingsScreen::Tab::Look);
                        dirty = true;
                        break;
                    case A::SettingsChanged:
                        applySettings(quick.settings());
                        dirty = true;
                        break;
                    case A::NetworkChanged:
                        poller.refresh();
                        dirty = true;
                        break;
                    case A::CloseApp: {
                        std::string error;
                        const bool closed = p.closeApp(running, error);
                        home.setStatus(closed ? "Closed." : error, !closed);
                        checkRunning();
                        screen = Screen::Home;
                        dirty = true;
                        break;
                    }
                    case A::Sleep:
                        askSleep();
                        dirty = true;
                        break;
                    case A::Screenshots:
                        openShots();
                        dirty = true;
                        break;
                    case A::PlayTime:
                        openPlay(false);
                        dirty = true;
                        break;
                    case A::UsbPc:
                        toggleLink();
                        dirty = true;
                        break;
                    case A::Install:
                        if (link.copying()) {
                            home.setStatus("A file is being copied over USB. Wait for it first.", true);
                            screen = Screen::Home;
                        } else {
                            link.set(false);  // the installer may want the port; it comes back afterwards
                            showLink();
                            install.open();
                            screen = Screen::Install;
                        }
                        dirty = true;
                        break;
                    case A::Controllers:
                        p.showControllers();
                        dirty = true;
                        break;
                    case A::Redraw: dirty = true; break;
                    case A::None: break;
                }
            } else if (screen == Screen::Lock) {
                using A = LockScreen::Action;
                switch (lock.handle(in, p.nowMs())) {
                    case A::Unlocked:
                        settings.unlockedBoot = bootTime;
                        settings.unlockedAfter = int64_t(p.nowMs() / 1000);
                        if (settings.lockScreen && !saveAppSettings(settings)) LOG("config: could not save settings.json");
                        screen = page = lockFrom;  // it was already visible below: no entrance
                        dirty = true;
                        break;
                    case A::Redraw: dirty = true; break;
                    case A::None: break;
                }
            } else if (screen == Screen::Phone) {
                const auto action = phone.handle(in);
                if (action != PhoneScreen::Action::None) dirty = true;
                if (action == PhoneScreen::Action::Done) {
                    if (phoneFor == PhoneFor::Shots) shots.reopen(), screen = Screen::Shots;
                    else if (phoneFor == PhoneFor::Art) lookScreen.reopen(), screen = Screen::Look;
                    else screen = Screen::Settings;
                }
            } else if (screen == Screen::Install) {
                const auto action = install.handle(in);
                if (action != InstallScreen::Action::None) dirty = true;
                if (action == InstallScreen::Action::Done) screen = Screen::Home;
            } else if (screen == Screen::Play) {
                using A = PlayScreen::Action;
                const A action = play.handle(in);
                if (action != A::None) dirty = true;
                if (action == A::Exit) exitNow = true;
                if (action == A::Back) screen = Screen::Home;
                if (const AppEntry* e = play.selected()) {
                    if (action == A::Start) target = *e, launchOpts = options.get(entryKey(*e));
                    if (action == A::Details) openDetails(AppEntry(*e), false);
                }
            } else if (screen == Screen::Setup) {
                using A = SetupScreen::Action;
                switch (setup.handle(in)) {
                    case A::StyleChanged: {
                        AppSettings s = settings;
                        s.style = setup.style();
                        applySettings(s);
                        dirty = true;
                        break;
                    }
                    case A::KeySaved:
                        keySaved();
                        dirty = true;
                        break;
                    case A::Done:
                        if (setup.first()) applySettings(settings);  // saved, also when nothing was changed
                        screen = setup.first() ? Screen::Home : Screen::Settings;
                        dirty = true;
                        break;
                    case A::Redraw: dirty = true; break;
                    case A::None: break;
                }
            } else if (screen == Screen::Settings) {
                using A = SettingsScreen::Action;
                switch (settingsScreen.handle(in, p.nowMs())) {
                    case A::Exit: exitNow = true; break;
                    case A::Back:
                        screen = settingsFrom;
                        dirty = true;
                        break;
                    case A::SettingsChanged:
                        applySettings(settingsScreen.settings());
                        dirty = true;
                        break;
                    case A::UsbPc:
                        toggleLink();
                        dirty = true;
                        break;
                    case A::LookForUpdates:
                        lookForUpdates();
                        showUpdates();
                        dirty = true;
                        break;
                    case A::Update:
                        if (link.copying()) settingsScreen.setNote("A file is being copied over USB. Wait for it first.");
                        else updater.download();
                        if (!updater.error().empty()) settingsScreen.setNote(updater.error());
                        showUpdates();
                        dirty = true;
                        break;
                    case A::Relaunch: {
                        std::string error;
                        checkRunning();
                        if (isHome && running) settingsScreen.setNote("Close " + runningName + " first.");
                        else if (link.copying()) settingsScreen.setNote("A file is being copied over USB. Wait for it first.");
                        else if (isHome || p.launchNro(Updater::kOwnFile, "", error)) startAgain = true;  // the loader opens the HOME menu again by itself
                        else settingsScreen.setNote(error + " Close and open HeliumNX instead.");
                        dirty = true;
                        break;
                    }
                    case A::UpdateApp: {
                        dirty = true;
                        if (settingsScreen.updateIndex() >= appUpdates.size()) break;
                        const AppUpdate u = appUpdates[settingsScreen.updateIndex()];  // NOLINT: a copy, the list can be made again below
                        checkRunning();
                        if (updater.working()) {
                            settingsScreen.setNote("One at a time: wait until this is done.");
                            break;
                        }
                        if (running && runningKey == nroKey(u.path)) {
                            settingsScreen.setNote("Close " + runningName + " first.");
                            break;
                        }
                        if (!updater.needsStore(u.path)) {
                            updater.updateApp(u);
                            if (!updater.error().empty()) settingsScreen.setNote(updater.error());
                            showUpdates();
                            break;
                        }
                        const auto& all = library.catalog();
                        const auto store = std::find_if(all.begin(), all.end(), [](const AppEntry& e) { return e.kind == AppEntry::Kind::Homebrew && entryKey(e).ends_with("/appstore.nro"); });
                        if (store != all.end()) target = *store, launchOpts = options.get(entryKey(*store));
                        else settingsScreen.setNote("The HB App Store is not on the SD card.");
                        break;
                    }
                    case A::Phone:
                        openPhone(PhoneFor::Background);
                        dirty = true;
                        break;
                    case A::Report:
                        openPhone(PhoneFor::Report);
                        dirty = true;
                        break;
                    case A::ArtKey:
                        setup.openKey();
                        screen = Screen::Setup;
                        dirty = true;
                        break;
                    case A::ArtAgain:
                        art.refresh("");
                        dirty = true;
                        break;
                    case A::Restored:
                        reloadAll();
                        dirty = true;
                        break;
                    case A::Redraw: dirty = true; break;
                    case A::None: break;
                }
            } else if (screen == Screen::Look) {
                using A = LookScreen::Action;
                switch (lookScreen.handle(in)) {
                    case A::Exit: exitNow = true; break;
                    case A::Back:
                        screen = lookFrom;
                        dirty = true;
                        break;
                    case A::Phone:
                        openPhone(PhoneFor::Art);
                        dirty = true;
                        break;
                    case A::Refresh:
                        art.refresh(entryKey(lookScreen.entry()));
                        dirty = true;
                        break;
                    case A::Changed:
                        saveLook();
                        dirty = true;
                        break;
                    case A::Game:
                        gamePicked();
                        dirty = true;
                        break;
                    case A::Redraw: dirty = true; break;
                    case A::None: break;
                }
            } else {
                using A = DetailsScreen::Action;
                switch (details.handle(in, p.nowMs())) {
                    case A::Exit: exitNow = true; break;
                    case A::Back:
                        if (detailsFrom == Screen::Play) openPlay(true);
                        screen = detailsFrom;
                        dirty = true;
                        break;
                    case A::Redraw: dirty = true; break;
                    case A::Launch:
                        target = details.entry();
                        launchOpts = details.options();
                        break;
                    case A::TogglePin:
                        togglePin(details.entry());
                        details.setPinned(isPinned(layout, details.entry()));
                        dirty = true;
                        break;
                    case A::Look:
                        openLook(details.entry());
                        dirty = true;
                        break;
                    case A::Rename:
                        rename(details.entry(), details.newName());
                        dirty = true;
                        break;
                    case A::ToggleHidden: {
                        AppLook& l = looks.items[entryKey(details.entry())];
                        l.hidden = !l.hidden;
                        details.setHidden(l.hidden);
                        if (!saveLooks(looks)) details.setStatus("Could not save it.", true);
                        apps.setEntries(library.catalog());  // the list without (or with) it
                        dirty = true;
                        break;
                    }
                    case A::OptionsChanged:
                        options.set(entryKey(details.entry()), details.options());
                        if (!saveOptions(options)) details.setStatus("Could not save the options.", true);
                        else LOG("config: options saved for %s", entryKey(details.entry()).c_str());
                        dirty = true;
                        break;
                    case A::None: break;
                }
            }
            if (startAgain) {
                LOG("updates: starting the new HeliumNX");
                launched = true;
                break;
            }
            if (exitNow && isHome) {  // nowhere to go
                screen = Screen::Home;
                dirty = true;
                continue;
            }
            if ((exitNow || target) && console().isMoving()) {
                if (exitNow) screen = Screen::Home;
                setStatus("A game is being moved. Wait until it is done.");
                dirty = true;
                continue;
            }
            if ((exitNow || target) && link.copying()) {
                const char* why = "A file is being copied over USB. Wait for it, or turn off MTP in Quick settings.";
                if (exitNow) screen = Screen::Home;
                setStatus(why);
                dirty = true;
                continue;
            }
            if (exitNow) {
                LOG("+ pressed");
                break;
            }
            if (!target) continue;

            const AppEntry e = *target;
            const Screen launchedFrom = screen;
            const bool hasForwarder = e.kind == AppEntry::Kind::Homebrew && e.appId;
            // Arguments, cores and address space do not go through a forwarder: with those, its homebrew starts directly.
            const bool viaForwarder = hasForwarder && (forceForwarder || (launchOpts.viaForwarder && !launchOpts.changesStart()));
            const std::string nroPath = e.kind == AppEntry::Kind::Game && !launchOpts.nro.empty() ? launchOpts.nro : e.nroPath;
            LOG("launch: %s%s%s%s", e.name.c_str(), viaForwarder ? " through its forwarder" : "",
                launchOpts.args.empty() ? "" : " with arguments", screen == Screen::Details && details.once() ? " (once)" : "");
            const bool direct = e.kind == AppEntry::Kind::Homebrew ? !viaForwarder : e.forwarder && !nroPath.empty() && launchOpts.changesStart();
            if (direct && e.kind == AppEntry::Kind::Game && launchOpts.nro.empty() && !e.nroArgs.empty())
                launchOpts.args = e.nroArgs + (launchOpts.args.empty() ? "" : " " + launchOpts.args);  // what the forwarder itself passes on
            if (e.kind == AppEntry::Kind::Game && !direct && launchOpts.special()) {  // before anything is closed for it
                const std::string why = e.forwarder ? "Pick the homebrew it opens first: see Launch options." : p.gameBlocker(e.appId, launchOpts.cores, launchOpts.addressSpace);
                if (!why.empty()) {
                    setStatus(why);
                    dirty = true;
                    continue;
                }
            }
            if (direct && !fs::exists(nroPath)) {
                setStatus(nroPath + " is not on the SD card any more.");
                dirty = true;
                continue;
            }
            // A game that takes no space here is on a card or archived. The console would only show an error.
            if (e.kind == AppEntry::Kind::Game && !e.forwarder && startAnyway != entryKey(e) && std::find(sys.cardApps.begin(), sys.cardApps.end(), e.appId) == sys.cardApps.end()) {
                AppSize size;
                char id[17];
                std::snprintf(id, sizeof id, "%016" PRIX64, e.appId);
                if (console().appSize(id, size) && !size.console && !size.sd) {
                    startAnyway = entryKey(e);
                    setStatus(e.name + " is not on this console: put in its game card or download it again. Press A again to try anyway.");
                    dirty = true;
                    continue;
                }
            }
            if (isHome) {
                checkRunning();
                std::string error;
                if (running && entryKey(e) == runningKey) {  // open already: back to it
                    if (!p.resumeApp(error)) setStatus(error);
                    dirty = true;
                    continue;
                }
                if (running && closeFirst != entryKey(e)) {
                    closeFirst = entryKey(e);
                    setStatus(runningName + " is still open. Press A again to close it and start this.");
                    dirty = true;
                    continue;
                }
                closeFirst.clear();
                if (running) {
                    if (!p.closeApp(running, error)) {
                        setStatus(error);
                        dirty = true;
                        continue;
                    }
                    cameBack();
                }
            }
            const HistoryStore before = history;  // to take it back if the launch fails
            history.record(entryKey(e), uint64_t(std::time(nullptr)));
            if (direct) {
                history.pendingKey = entryKey(e);
                history.pendingProgram = shape.programId;
                history.pendingSince = uint64_t(std::time(nullptr));
            }
            saveHistory(history);
            if (looks.isNew(entryKey(e), uint64_t(std::time(nullptr)))) {
                looks.items[entryKey(e)].opened = true;
                saveLooks(looks);
            }
            saveState();
            if (settings.motion) {
                playLaunch(p, icons, home, e, launchedFrom == Screen::Home, battery);
            } else if (NVGcontext* vg = isHome ? p.beginFrame() : nullptr) {  // stays on screen while the game loads
                drawSplash(vg, icons, p, e, 1, p.nowMs());
                p.endFrame();
            }
            std::string error;
            const bool ready = direct || e.kind != AppEntry::Kind::Game || p.prepareGame(e.appId, launchOpts.args, launchOpts.cores, launchOpts.addressSpace, error);
            if (!ready) {
                LOG("launch: %s", error.c_str());
            } else if (direct) {
                // The process the app needs. Default options mean the app's own
                // settings, so after a 4-core launch the next one goes back.
                const auto [wantCores, wantAs] = needsOf(launchOpts, host);
                if (!isHome && wantCores == shape.cores && wantAs == shape.addressSpace) {
                    if (p.launchNro(nroPath, launchOpts.args, error)) {
                        launched = true;
                        break;  // hbloader starts it once we exit
                    }
                } else if (std::string why = p.relaunchBlocker(); !why.empty()) {
                    error = why;
                } else {
                    // Where to start it: the game picked in Settings, else the app HeliumNX runs in, else the most recent
                    // installed game that can be used, first those that do not ask for a
                    // user. Never a forwarder: those only start with their own switch on.
                    // A title with its own program in exefs (GTA V) would start instead.
                    auto usable = [&, cores = wantCores, as = wantAs](uint64_t id) { return fs::canHostLaunch(id, cores, as); };
                    uint64_t hostId = 0;
                    if (settings.hostGame && usable(settings.hostGame) && p.hostUse(settings.hostGame) != Platform::HostUse::None) hostId = settings.hostGame;
                    if (!hostId && usable(shape.programId)) hostId = shape.programId;
                    if (!hostId) {
                        std::vector<const AppEntry*> games;
                        for (const AppEntry& g : library.catalog())
                            if (g.kind == AppEntry::Kind::Game && !g.forwarder && usable(g.appId)) games.push_back(&g);
                        std::sort(games.begin(), games.end(), [](const AppEntry* a, const AppEntry* b) { return a->rank < b->rank; });
                        for (const AppEntry* g : games) {
                            const auto use = p.hostUse(g->appId);
                            if (use == Platform::HostUse::None) continue;
                            if (use == Platform::HostUse::Ready || !hostId) hostId = g->appId;
                            if (use == Platform::HostUse::Ready) break;
                        }
                    }
                    HostShape marked = host;  // for when HeliumNX opens in that process
                    marked.relaunched = true;
                    marked.launchedIn = hostId, marked.launchedCores = wantCores, marked.launchedAddressSpace = wantAs;
                    if (!isHome) saveHostShape(marked);
                    if (!hostId) {
                        error = "No installed game without a code mod to start it in.";
                    } else if (p.relaunchNro(hostId, nroPath, launchOpts.args, wantCores, wantAs, error)) {
                        history.pendingProgram = hostId;  // its play time is counted there
                        saveHistory(history);
                        if (!isHome) {
                            launched = relaunched = true;
                            break;
                        }
                        if (p.startHosted(error)) openedKey = entryKey(e), openedName = e.name;
                    }
                    if (!isHome) saveHostShape(host);
                    if (!error.empty()) LOG("launch: relaunch failed: %s", error.c_str());
                }
            } else if (isHome) {
                if (p.launchGame(e.appId, error)) openedKey = entryKey(e), openedName = e.name;
            } else if (p.launchGame(e.appId, error)) {  // a game, or the forwarder of a homebrew
                if (NVGcontext* vg = p.beginFrame()) {  // the splash stays while the system switches
                    drawSplash(vg, icons, p, e, 1, p.nowMs());
                    p.endFrame();
                }
                const uint64_t until = p.nowMs() + 15000;
                while (p.waitInput(in, 250) && p.nowMs() < until) {}
                if (p.nowMs() < until) {
                    LOG("closed by the system to start the game");
                    launched = true;
                    break;
                }
                error = "The game did not home. Try again from the HOME menu.";
                LOG("launch: game did not start within 15 s");
            }
            if (!openedKey.empty()) {  // it runs over HeliumNX, which waits here
                checkRunning();
                screen = Screen::Home;
                home.setStatus("", false);
                dirty = true;
                continue;
            }
            if (ready && !direct && e.kind == AppEntry::Kind::Game && !e.forwarder) error += " It may need an update: see Options, Updates.";
            history = before;  // it did not start
            saveHistory(history);
            setStatus(error);
            dirty = true;
        }
        install.close();
        link.set(false);  // the next program may want the USB port
        quick.flush();
        lookScreen.close(p.nvg());
        saveState();
        // icons and library stop here: worker threads end before the GPU goes.
    }

    p.shutdown();
    LOG("%s", launched ? "clean exit, launching" : "clean exit");
    log::close();
    if (relaunched) {
        p.finishRelaunch();  // the system starts the app with the new settings
        // Still here: it refused. Say so on the next home.
        fs::writeFileAtomic(kLaunchNote, "The system refused the last 4-core or 39-bit launch. Nothing was changed.");
    }
    return 0;
}
