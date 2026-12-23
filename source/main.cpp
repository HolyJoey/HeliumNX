// TilesNX: init, main loop, exit.
#include <algorithm>
#include <cinttypes>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <map>
#include <memory>
#include <optional>
#include <unordered_map>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "core/fs.hpp"
#include "core/library.hpp"
#include "core/looks.hpp"
#include "core/log.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "screens/apps_screen.hpp"
#include "screens/details_screen.hpp"
#include "screens/charms_screen.hpp"
#include "screens/lock_screen.hpp"
#include "screens/look_screen.hpp"
#include "screens/settings_screen.hpp"
#include "core/status_poller.hpp"
#include "ui/widgets.hpp"
#include "ui/background.hpp"
#include "screens/start_screen.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"

#ifndef LTNX_VERSION
#define LTNX_VERSION "dev"
#endif

using namespace ltnx;

namespace {

constexpr const char* kLaunchNote = "/config/TilesNX/launch/note.txt";  // what went wrong at the very end of the last launch
constexpr size_t kIconBudget = 24 * 1024 * 1024;  // decoded icons kept on the GPU

// Debug overlay (Minus): frame time, memory, icons.
struct Stats {
    bool show = false;
    float buildMs = 0;     // CPU time to build the last frame
    float intervalMs = 0;  // time between the last two frames
    uint64_t lastFrame = 0;
};

void drawStats(NVGcontext* vg, const Stats& st, Platform& p, const IconCache& icons, const Library& lib) {
    char line[160];
    std::snprintf(line, sizeof line, "frame %.1f ms  every %.1f ms  |  heap %llu MB  |  icons %zu (%zu KB)  |  %zu apps%s",
                  double(st.buildMs), double(st.intervalMs),
                  static_cast<unsigned long long>(p.heapUsed() >> 20), icons.count(), icons.bytes() >> 10,
                  lib.catalog().size(), lib.busy() ? "  |  scanning" : "");
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 14);
    float w = nvgTextBounds(vg, 0, 0, line, nullptr, nullptr);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, w + 16, 24);
    nvgFillColor(vg, nvgRGBAf(0, 0, 0, 0.75f));
    nvgFill(vg);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, 8, 12, line, nullptr);
}

// The tile press (on Start) then the launch splash: ~0.45 s, before the launch.
void playLaunch(Platform& p, IconCache& icons, StartScreen& start, const AppEntry& e, bool fromStart, int battery) {
    const uint64_t t0 = p.nowMs();
    const uint64_t pressMs = fromStart ? 100 : 0, splashMs = 350;
    for (;;) {
        const uint64_t now = p.nowMs(), t = now - t0;
        icons.pump();
        icons.beginFrame();
        NVGcontext* vg = p.beginFrame();
        if (!vg) break;
        if (t < pressMs) {  // sink to 96% and come back
            float k = float(t) / float(pressMs);
            start.setPressScale(1 - 0.04f * (k < 0.5f ? k * 2 : (1 - k) * 2));
            start.draw(vg, now, battery);
        } else {
            start.setPressScale(1);
            if (fromStart) start.draw(vg, now, battery);
            ui::drawSplash(vg, icons, p, e, ui::ease(float(t - pressMs) / float(splashMs)));
        }
        p.endFrame();
        if (t >= pressMs + splashMs) break;
    }
    start.setPressScale(1);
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
    LOG("---- TilesNX " LTNX_VERSION " start: %s (%s), memory %llu MB total",
        si.appletType, si.appletMode ? "applet mode" : "full memory",
        static_cast<unsigned long long>(si.memTotal >> 20));

    if (!p.init()) {
        LOG("init failed");
        p.shutdown();
        log::close();
        return 1;
    }
    if (!ui::loadFonts(p.nvg(), p)) LOG("continuing without some fonts");

    bool launched = false;
    bool relaunched = false;      // a relaunch was requested: end the process instead of returning to hbl
    {
        IconCache icons(p.nvg(), kIconBudget, [&p] { p.setupWorkerThread(1); });
        Library library(p);
        library.start();
        StatusPoller poller(p);
        poller.start();
        SystemStatus sys;
        AppSettings settings = loadAppSettings();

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
        for (const char* old : {"/config/TilesNX/launch/program-a.nca", "/config/TilesNX/launch/program-b.nca"})
            if (fs::exists(old)) fs::removeFile(old);  // the first version's launch files

        // As the HOME menu: tell the loader it runs (see home.h), and the user if it had to step in.
        const bool isHome = p.isHome();
        bool homeProven = !isHome;
        if (!isHome) fs::repairHomeMenu();
        fs::repairUsb3();
        if (fs::exists("/config/TilesNX/home/rescued")) {
            fs::removeFile("/config/TilesNX/home/rescued");
            lastLaunch = "TilesNX did not start as the HOME menu, so your old one was put back.";
            LOG("home: the loader put the old HOME menu back");
        }

        // Everything the screens show: apps, games and TilesNX's own tiles.
        auto catalog = [&] { return withBuiltins(library.catalog()); };

        StartLayout layout;
        bool haveLayout = loadStartLayout(layout);
        if (haveLayout && upgradeStartLayout(layout)) {
            LOG("config: added the System group to start.json");
            saveStartLayout(layout);
        }
        auto ensureLayout = [&] {
            if (haveLayout || library.catalog().empty()) return;
            layout = defaultStartLayout(catalog());
            haveLayout = true;
            LOG("config: made a default Start layout (%zu groups)", layout.groups.size());
            if (!saveStartLayout(layout)) LOG("config: could not save start.json");
        };
        ensureLayout();
        OptionsStore options = loadOptions();
        LookStore looks = loadLooks();
        ui::setLooks(&looks);

        StartScreen start(p, icons, looks);
        start.setHeader(p.userName(), si);
        HistoryStore history = loadHistory();
        // Opens at the left. Only back from an app, or after a failed launch, where the user was.
        if (!history.pendingKey.empty() || !lastLaunch.empty()) start.restore(loadUiState());
        start.setData(layout, catalog());
        start.setLoading(true);
        start.setHome(isHome);

        AppsScreen apps(p, icons, layout, looks);
        apps.setShowHidden(settings.showHidden);
        apps.setEntries(catalog());
        DetailsScreen details(p, icons);
        CharmsScreen charms(p);
        SettingsScreen settingsScreen(p, console());
        LockScreen lock;
        LookScreen lookScreen(p, icons);
        enum class Screen { Start, Apps, Details, Charms, Settings, Lock, Look };
        Screen screen = Screen::Start, detailsFrom = Screen::Start, settingsFrom = Screen::Start, lookFrom = Screen::Start;
        if (!lastLaunch.empty()) start.setStatus(lastLaunch, true);
        start.setSettings(settings);
        ui::loadBundledPhotos(p.romfsPath("wallpapers"));
        ui::applyBackground(p.nvg(), settings);

        // The lock screen, once per boot of the console (not after every app).
        const int64_t bootTime = int64_t(std::time(nullptr)) - int64_t(p.nowMs() / 1000);
        auto showLock = [&] {
            ui::loadLockBackground(p.nvg(), settings.lockPicture);
            lock.open(settings.motion);
            screen = Screen::Lock;
        };
        if (settings.lockScreen && std::llabs(bootTime - settings.unlockedBoot) > 120) showLock();

        // Live faces of app tiles: play time for games (system records),
        // opens for homebrew (history.json). Built once the tiles are known.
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
        settleHistory();
        bool facesBuilt = false;
        auto buildFaces = [&] {
            facesBuilt = true;
            const uint64_t nowUnix = uint64_t(std::time(nullptr));
            std::unordered_map<std::string, std::pair<std::string, std::string>> faces;
            std::map<std::string, TileUsage> usage;
            const auto cat = catalog();
            for (const auto& g : layout.groups)
                for (const auto& t : g.tiles) {
                    const AppEntry* e = nullptr;
                    for (const auto& c : cat)
                        if (entryKey(c) == t.key) e = &c;
                    if (!e || e->kind == AppEntry::Kind::Builtin) continue;
                    char big[48];
                    auto it = history.items.find(t.key);
                    uint64_t minutes = 0, last = 0;
                    TileUsage& use = usage[t.key];
                    if (it != history.items.end()) use.opens = it->second.count, use.last = it->second.last;
                    // Games: the system's record. Homebrew: what TilesNX measured, plus its forwarder's record.
                    const bool played = e->appId && p.playStats(e->appId, minutes, last);
                    if (played) use.minutes = ownMinutes(history, e->appId, minutes), use.last = std::max(use.last, last);
                    if (it != history.items.end()) use.minutes += it->second.seconds / 60;
                    const std::string when = use.last ? "Played " + relativeTime(use.last, nowUnix) : std::string();
                    if (use.minutes >= 60) {
                        std::snprintf(big, sizeof big, "%llu h played", static_cast<unsigned long long>(use.minutes / 60));
                        faces[t.key] = {big, when};
                    } else if (use.minutes || (played && e->kind == AppEntry::Kind::Game)) {
                        std::snprintf(big, sizeof big, "%llu min played", static_cast<unsigned long long>(use.minutes));
                        faces[t.key] = {big, when};
                    } else if (e->kind == AppEntry::Kind::Game) {
                        faces[t.key] = {"Not played yet", ""};
                    } else if (it != history.items.end()) {
                        if (it->second.count == 1) std::snprintf(big, sizeof big, "Opened once");
                        else std::snprintf(big, sizeof big, "Opened %d times", it->second.count);
                        faces[t.key] = {big, "Last " + relativeTime(it->second.last, nowUnix)};
                    }
                }
            LOG("live tiles: %zu app tiles with a live face", faces.size());
            start.setAppFaces(std::move(faces));
            start.setUsage(std::move(usage));
        };
        // Sorted: have the order ready for the first frame, so tiles do not jump later.
        if (settings.tileOrder && haveLayout && !library.catalog().empty()) {
            buildFaces();
            facesBuilt = false;  // again after the scan
        }

        Stats stats;
        int battery = p.batteryPercent();
        uint64_t batteryAt = p.nowMs();
        int minute = minuteOf(std::time(nullptr));
        std::time_t second = 0;
        bool dirty = true;
        bool firstFrame = true;
        // Page entrance: restarts when another page opens (charms are a panel, not a page).
        Screen page = screen;
        uint64_t pageSince = p.nowMs();
        Input in;

        auto saveState = [&] { saveUiState(start.state()); };
        auto saveLayout = [&] {
            if (!saveStartLayout(layout)) LOG("config: could not save start.json");
            facesBuilt = false;  // play time for tiles that are new
        };
        auto layoutChanged = [&] {
            saveLayout();
            start.setData(layout, catalog());
        };
        // Apps that were not there before get a "New" flag for a week.
        auto noteApps = [&] {
            if (looks.note(library.catalog(), uint64_t(std::time(nullptr))) && !saveLooks(looks)) LOG("config: could not save apps.json");
        };
        // The game or app that is open behind TilesNX (as the HOME menu, or in applet mode).
        uint64_t running = 0;
        std::string runningKey, runningName;
        std::string openedKey, openedName;  // what the HOME menu started: a homebrew runs in a game's place
        std::string closeFirst;             // asked: close the open app to start this one?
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
            start.setRunning(runningKey);
            charms.setRunning(runningName);
        };
        auto cameBack = [&] {  // the game or homebrew over TilesNX has ended
            openedKey.clear(), openedName.clear();
            fs::cleanLaunchOverrides();
            settleHistory();
            facesBuilt = false;
            library.rescan();  // it may have installed something
            checkRunning();
        };
        auto togglePin = [&](const AppEntry& e) {
            if (isPinned(layout, e)) unpin(layout, e);
            else pin(layout, e);
            LOG("config: %s %s", isPinned(layout, e) ? "pinned" : "unpinned", entryKey(e).c_str());
            layoutChanged();
        };
        auto openDetails = [&](const AppEntry& e, bool once) {
            details.setLaunchInfo(host.cores, host.addressSpace, p.relaunchBlocker());
            details.setHidden(looks.get(entryKey(e)).hidden);
            details.open(e, options.get(entryKey(e)), isPinned(layout, e), once);
            detailsFrom = screen;
            screen = Screen::Details;
        };
        // Connect to PC: the SD card over USB.
        PcLink link(p, p.sdRoot());
        bool linkWanted = false, stopAsked = false;
        auto showLink = [&] {
            const std::string text = stopAsked ? "Press again to stop the copy" : link.text();
            charms.setUsbPc(link.on(), text, settings.usbPc);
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
            settings = s;
            syncLink();
            start.setSettings(settings);
            apps.setShowHidden(settings.showHidden);
            ui::applyBackground(p.nvg(), settings);
            if (!saveAppSettings(settings)) LOG("config: could not save settings.json");
            LOG("config: motion %s, live tiles %s", settings.motion ? "on" : "off", settings.liveTiles ? "on" : "off");
        };
        auto openSettings = [&](SettingsScreen::Tab tab) {
            size_t tiles = 0;
            for (const auto& g : layout.groups) tiles += g.tiles.size();
            settingsScreen.setSystemStatus(sys);
            std::vector<std::pair<uint64_t, std::string>> games;
            for (const AppEntry& g : library.catalog())
                if (g.kind == AppEntry::Kind::Game && !isForwarderId(g.appId) && fs::canHostLaunch(g.appId, 4, 39)) games.emplace_back(g.appId, g.name);
            settingsScreen.setHostGames(std::move(games));
            std::map<std::string, std::string> names;
            for (const AppEntry& g : library.catalog()) {
                if (!g.appId) continue;
                char id[17];
                std::snprintf(id, sizeof id, "%016llX", static_cast<unsigned long long>(g.appId));
                names.emplace(id, g.name);
            }
            settingsScreen.setGameNames(std::move(names));
            settingsScreen.open(tab, settings, si,
                                "/config/TilesNX/start.json, " + std::to_string(tiles) + " tiles");
            if (screen != Screen::Settings) settingsFrom = screen == Screen::Charms ? Screen::Start : screen;
            screen = Screen::Settings;
        };
        auto saveLook = [&] {
            AppLook& l = looks.items[entryKey(lookScreen.entry())];
            l.picture = lookScreen.look().picture;
            l.colour = lookScreen.look().colour;
            if (!saveLooks(looks)) LOG("config: could not save apps.json");
        };
        auto openLook = [&](const AppEntry& e) {
            lookScreen.open(e, looks.get(entryKey(e)));
            lookFrom = screen;
            screen = Screen::Look;
        };
        // A backup was put back: everything it holds is read again.
        auto reloadAll = [&] {
            if (StartLayout l; loadStartLayout(l)) {
                upgradeStartLayout(l);
                layout = std::move(l);
            }
            options = loadOptions();
            looks = loadLooks();
            applySettings(loadAppSettings());
            noteApps();
            layoutChanged();
            openSettings(SettingsScreen::Tab::Backup);
        };
        // A built-in tile opens TilesNX's own pages instead of launching.
        auto openBuiltin = [&](const AppEntry& e) {
            using T = SettingsScreen::Tab;
            openSettings(e.nroPath == "settings" ? T::Personalize : e.nroPath == "sdcard" ? T::Storage : e.nroPath == "network" ? T::Internet : T::System);
        };
        auto setStatus = [&](const std::string& text) {
            if (screen == Screen::Start) start.setStatus(text, true);
            else if (screen == Screen::Apps) apps.setStatus(text, true);
            else details.setStatus(text, true);
        };

        for (;;) {
            const uint64_t now = p.nowMs();

            // A finished scan: new catalog (and icons that failed may exist now).
            if (library.poll()) {
                ensureLayout();
                noteApps();
                start.setData(layout, catalog());
                start.setLoading(false);
                apps.setEntries(catalog());
                icons.retryFailed();
                dirty = true;
            }
            if (link.poll(now)) {
                if (!link.copying()) stopAsked = false;
                showLink();
                if (screen == Screen::Charms || screen == Screen::Settings) dirty = true;
            }
            if (link.takeReplaced()) start.setStatus("TilesNX was replaced. Close and open it to use the new version.", false), dirty = true;
            if (link.takeChanged()) library.rescan();  // apps the PC added or removed
            if (icons.pump()) dirty = true;
            if (poller.poll(sys)) {
                start.setSystemStatus(sys);
                charms.setSystemStatus(sys);
                settingsScreen.setSystemStatus(sys);
                checkRunning();
                if (screen != Screen::Apps && screen != Screen::Details) dirty = true;
            }
            if (screen != Screen::Charms) charms.flush();
            if (screen == Screen::Settings && settingsScreen.tick(now)) dirty = true;
            if (screen == Screen::Look) {
                const auto got = lookScreen.poll(p.nvg());
                if (got == LookScreen::Action::Changed) saveLook();
                if (got != LookScreen::Action::None) dirty = true;
            }
            if (!facesBuilt && haveLayout && !library.busy()) buildFaces();
            if (screen == Screen::Start && start.update(now)) dirty = true;
            {
                const Screen shown = screen == Screen::Charms ? Screen::Start : screen;
                if (shown != page) {
                    if (page == Screen::Settings) settingsScreen.closeGallery(p.nvg());
                    if (page == Screen::Look) lookScreen.close(p.nvg());
                    page = shown;
                    pageSince = now;
                    dirty = true;
                }
            }
            const bool entering = settings.motion && screen != Screen::Lock && now - pageSince < 700;
            ui::pageAgeMs() = entering ? float(now - pageSince) : 1e6f;
            const bool moving = entering || (screen == Screen::Lock && lock.animating(now)) ||
                                (screen == Screen::Settings && settingsScreen.busy()) || (screen == Screen::Start && start.animating(now)) ||
                                (screen == Screen::Apps && apps.animating(now)) ||
                                (screen == Screen::Charms && charms.animating(now));
            if (moving) dirty = true;
            const bool ticking = settings.clockSeconds && screen == Screen::Start;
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

            if (dirty) {
                const uint64_t b0 = p.nowMs();
                icons.beginFrame();
                if (NVGcontext* vg = p.beginFrame()) {
                    ui::clearHints();
                    if (screen == Screen::Start) start.draw(vg, now, battery);
                    else if (screen == Screen::Look) lookScreen.draw(vg);
                    else if (screen == Screen::Apps) apps.draw(vg, now);
                    else if (screen == Screen::Details) details.draw(vg);
                    else if (screen == Screen::Settings) settingsScreen.draw(vg);
                    else if (screen == Screen::Lock) {
                        if (lock.lift(now) > 0) start.draw(vg, now, battery);  // shows below as it slides up
                        ui::clearHints();  // Start's are covered
                        lock.draw(vg, now, battery, sys, settings);
                    }
                    else {  // charms: over the Start screen
                        start.draw(vg, now, battery);
                        ui::clearHints();
                        charms.draw(vg, now);
                    }
                    if (stats.show) drawStats(vg, stats, p, icons, library);
                    stats.buildMs = float(p.nowMs() - b0);
                    p.endFrame();
                }
                stats.intervalMs = float(b0 - stats.lastFrame);
                stats.lastFrame = b0;
                if (firstFrame) {
                    LOG("first frame after %llu ms (%zu tiles from %s)", static_cast<unsigned long long>(p.nowMs() - t0),
                        start.tileCount(), library.hadCache() ? "cache" : "nothing yet");
                    firstFrame = false;
                }
                dirty = false;
            }

            // Sleep until input, unless something is moving or loading.
            const uint64_t t = p.nowMs();
            bool busy = entering || (screen == Screen::Lock && lock.animating(t)) ||
                        (screen == Screen::Settings && settingsScreen.busy()) || (screen == Screen::Start && start.animating(t)) || (screen == Screen::Apps && apps.animating(t)) ||
                        (screen == Screen::Charms && charms.animating(t)) || icons.busy() || library.busy() ||
                        (screen == Screen::Look && lookScreen.busy());
            int timeout = 1000;
            if (screen == Screen::Start) timeout = std::clamp(start.nextWakeMs(t), 0, ticking ? 200 : 1000);
            if (link.on()) timeout = std::min(timeout, 250);  // it has news, and may need this thread
            if (!p.waitInput(in, busy ? 16 : timeout)) {
                LOG("closed by the system");
                break;
            }
            if (in.redraw) dirty = true;
            if (!homeProven && (p.nowMs() - t0 > 15000 || in.down)) {
                homeProven = true;
                if (fs::exists("/config/TilesNX/home/tries")) fs::removeFile("/config/TilesNX/home/tries");
            }
            if (in.appEnded) {
                const std::string name = runningName;  // NOLINT(performance-unnecessary-copy-initialization): cameBack() clears it
                cameBack();
                if (in.appCrashed) {
                    if (screen == Screen::Charms) screen = Screen::Start;
                    start.setStatus((name.empty() ? "The app" : name) + " closed because of an error.", true);
                }
            }
            if (in.woke) {
                library.rescan();
                if (settings.lockScreen && screen != Screen::Lock) showLock();
            } else if (in.home && screen != Screen::Lock) {  // HOME: to Start, and from there back into the game
                if (screen == Screen::Start && !start.leaveModes(p.nowMs()) && running) {
                    std::string error;
                    if (!p.resumeApp(error)) start.setStatus(error, true);
                }
                screen = Screen::Start;
                dirty = true;
                continue;
            }
            if (ui::tapHints(in)) continue;  // a finger is on a label at the bottom
            if ((in.down & BtnMinus) && screen != Screen::Start && screen != Screen::Lock) {  // on Start it is Edit
                stats.show = !stats.show;
                dirty = true;
            }

            // What to launch, and how.
            std::optional<AppEntry> target;
            LaunchOptions launchOpts;
            bool forceForwarder = false;
            bool exitNow = false;

            if (screen == Screen::Start) {
                using A = StartScreen::Action;
                const A action = start.handle(in, p.nowMs());
                switch (action) {
                    case A::Exit: exitNow = true; break;
                    case A::AddTiles:
                        apps.setAddMode(true);
                        screen = Screen::Apps;
                        dirty = true;
                        break;
                    case A::AllApps:
                        apps.setAddMode(false);
                        if (const AppEntry* e = start.selected()) apps.select(*e);
                        screen = Screen::Apps;
                        dirty = true;
                        break;
                    case A::Redraw: dirty = true; break;
                    case A::Launch:
                    case A::LaunchForwarder:
                        if (const AppEntry* e = start.selected()) {
                            target = *e;
                            launchOpts = options.get(entryKey(*e));
                        }
                        forceForwarder = action == A::LaunchForwarder;  // Tile options > Forwarder
                        break;
                    case A::LaunchOnce:
                        if (const AppEntry* e = start.selected()) openDetails(*e, true);
                        dirty = true;
                        break;
                    case A::Details:
                        if (const AppEntry* e = start.selected()) openDetails(*e, false);
                        dirty = true;
                        break;
                    case A::LayoutChanged:
                        layout = start.layout();
                        saveLayout();
                        dirty = true;
                        break;
                    case A::Look:
                        if (const AppEntry* e = start.selected()) openLook(*e);
                        dirty = true;
                        break;
                    case A::CloseApp: {
                        std::string error;
                        const bool closed = p.closeApp(running, error);
                        start.setStatus(closed ? "Closed." : error, !closed);
                        checkRunning();
                        dirty = true;
                        break;
                    }
                    case A::Lock:
                        showLock();
                        dirty = true;
                        break;
                    case A::Charms:
                        charms.setSystemStatus(sys);
                        checkRunning();
                        charms.open(settings, p.nowMs());
                        screen = Screen::Charms;
                        dirty = true;
                        break;
                    case A::ResetLayout:
                        layout = defaultStartLayout(catalog());
                        LOG("config: layout reset to the default");
                        layoutChanged();
                        dirty = true;
                        break;
                    case A::None: break;
                }
            } else if (screen == Screen::Apps) {
                using A = AppsScreen::Action;
                switch (apps.handle(in, p.nowMs())) {
                    case A::Exit: exitNow = true; break;
                    case A::Back:
                        if (const AppEntry* e = apps.selected()) start.select(*e);
                        screen = Screen::Start;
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
                        if (const AppEntry* e = apps.selected()) {
                            if (e->kind == AppEntry::Kind::Builtin) openBuiltin(*e);
                            else openDetails(*e, false);
                        }
                        dirty = true;
                        break;
                    case A::TogglePin:
                        if (const AppEntry* e = apps.selected()) togglePin(*e);
                        dirty = true;
                        break;
                    case A::None: break;
                }
            } else if (screen == Screen::Charms) {
                using A = CharmsScreen::Action;
                switch (charms.handle(in, p.nowMs())) {
                    case A::Exit: exitNow = true; break;
                    case A::Close:
                        screen = Screen::Start;
                        dirty = true;
                        break;
                    case A::Search:
                        apps.setAddMode(false);
                        if (const AppEntry* e = start.selected()) apps.select(*e);
                        screen = Screen::Apps;
                        apps.startSearch();
                        dirty = true;
                        break;
                    case A::OpenSettings:
                        openSettings(SettingsScreen::Tab::Personalize);
                        dirty = true;
                        break;
                    case A::SettingsChanged:
                        applySettings(charms.settings());
                        dirty = true;
                        break;
                    case A::NetworkChanged:
                        poller.refresh();
                        dirty = true;
                        break;
                    case A::CloseApp: {
                        std::string error;
                        const bool closed = p.closeApp(running, error);
                        start.setStatus(closed ? "Closed." : error, !closed);
                        checkRunning();
                        screen = Screen::Start;
                        dirty = true;
                        break;
                    }
                    case A::UsbPc:
                        toggleLink();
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
                        ui::loadLockBackground(p.nvg(), "");
                        settings.unlockedBoot = bootTime;
                        if (settings.lockScreen && !saveAppSettings(settings)) LOG("config: could not save settings.json");
                        screen = page = Screen::Start;  // Start was already visible below: no entrance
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
                    case A::Changed:
                        saveLook();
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
                    case A::ToggleHidden: {
                        AppLook& l = looks.items[entryKey(details.entry())];
                        l.hidden = !l.hidden;
                        details.setHidden(l.hidden);
                        if (!saveLooks(looks)) details.setStatus("Could not save it.", true);
                        apps.setEntries(catalog());  // the list without (or with) it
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
            if (exitNow && isHome) {  // nowhere to go: + is Start
                screen = Screen::Start;
                dirty = true;
                continue;
            }
            if ((exitNow || target) && link.copying() && !(target && target->kind == AppEntry::Kind::Builtin)) {
                const char* why = "A file is being copied over USB. Wait for it, or turn off Connect to PC in Quick settings.";
                if (exitNow) screen = Screen::Start;
                setStatus(why);
                dirty = true;
                continue;
            }
            if (exitNow) {
                LOG("+ pressed");
                break;
            }
            if (!target) continue;

            if (target->kind == AppEntry::Kind::Builtin) {
                openBuiltin(*target);
                dirty = true;
                continue;
            }
            const AppEntry e = *target;
            const Screen launchedFrom = screen;
            const bool hasForwarder = e.kind == AppEntry::Kind::Homebrew && e.appId;
            const bool viaForwarder = hasForwarder && (launchOpts.viaForwarder || forceForwarder);
            LOG("launch: %s%s%s%s", e.name.c_str(), viaForwarder ? " through its forwarder" : "",
                launchOpts.args.empty() ? "" : " with arguments", screen == Screen::Details && details.once() ? " (once)" : "");
            const bool direct = e.kind == AppEntry::Kind::Homebrew && !viaForwarder;
            if (direct && !fs::exists(e.nroPath)) {
                setStatus(e.nroPath + " is not on the SD card any more.");
                dirty = true;
                continue;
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
            if (settings.motion) playLaunch(p, icons, start, e, launchedFrom == Screen::Start, battery);
            std::string error;
            if (direct) {
                // The process the app needs. Default options mean the app's own
                // settings, so after a 4-core launch the next one goes back.
                const auto [wantCores, wantAs] = needsOf(launchOpts, host);
                if (!isHome && wantCores == shape.cores && wantAs == shape.addressSpace) {
                    if (p.launchNro(e.nroPath, launchOpts.args, error)) {
                        launched = true;
                        break;  // hbloader starts it once we exit
                    }
                } else if (std::string why = p.relaunchBlocker(); !why.empty()) {
                    error = why;
                } else {
                    // Where to start it: the game picked in Settings, else the app TilesNX runs in, else the most recent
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
                            if (g.kind == AppEntry::Kind::Game && !isForwarderId(g.appId) && usable(g.appId)) games.push_back(&g);
                        std::sort(games.begin(), games.end(), [](const AppEntry* a, const AppEntry* b) { return a->rank < b->rank; });
                        for (const AppEntry* g : games) {
                            const auto use = p.hostUse(g->appId);
                            if (use == Platform::HostUse::None) continue;
                            if (use == Platform::HostUse::Ready || !hostId) hostId = g->appId;
                            if (use == Platform::HostUse::Ready) break;
                        }
                    }
                    HostShape marked = host;  // for when TilesNX opens in that process
                    marked.relaunched = true;
                    marked.launchedIn = hostId, marked.launchedCores = wantCores, marked.launchedAddressSpace = wantAs;
                    if (!isHome) saveHostShape(marked);
                    if (!hostId) {
                        error = "No installed game without a code mod to start it in.";
                    } else if (p.relaunchNro(hostId, e.nroPath, launchOpts.args, wantCores, wantAs, error)) {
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
                    ui::drawSplash(vg, icons, p, e, 1);
                    p.endFrame();
                }
                const uint64_t until = p.nowMs() + 15000;
                while (p.waitInput(in, 250) && p.nowMs() < until) {}
                if (p.nowMs() < until) {
                    LOG("closed by the system to start the game");
                    launched = true;
                    break;
                }
                error = "The game did not start. Try again from the HOME menu.";
                LOG("launch: game did not start within 15 s");
            }
            if (!openedKey.empty()) {  // it runs over TilesNX, which waits here
                checkRunning();
                screen = Screen::Start;
                start.setStatus("", false);
                dirty = true;
                continue;
            }
            history = before;  // it did not start
            saveHistory(history);
            setStatus(error);
            dirty = true;
        }
        link.set(false);  // the next program may want the USB port
        charms.flush();
        lookScreen.close(p.nvg());
        saveState();
        // icons and library stop here: worker threads end before the GPU goes.
    }

    p.shutdown();
    LOG("%s", launched ? "clean exit, launching" : "clean exit");
    log::close();
    if (relaunched) {
        p.finishRelaunch();  // the system starts the app with the new settings
        // Still here: it refused. Say so on the next start.
        fs::writeFileAtomic(kLaunchNote, "The system refused the last 4-core or 39-bit launch. Nothing was changed.");
    }
    return 0;
}
