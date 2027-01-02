// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "app.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <ctime>
#include <utility>

#include "core/fs.hpp"
#include "core/log.hpp"
#include "ui/background.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

// The app's artwork and logo over everything: t from 0 to 1.
void App::drawSplash(NVGcontext* vg, const AppEntry& e, float t, uint64_t now, const ui::Rect& cover) {
    if (settings_.motion && settings_.launchStyle != kLaunchBars && settings_.launchStyle != kLaunchOff) return drawFullSplash(vg, e, t, now, cover);
    const auto even = [](float x) { return x * x * (3 - 2 * x); };  // starts and ends softly
    const float bars = even(std::clamp((t - 0.2f) / 0.8f, 0.0f, 1.0f));
    ui::setBackdropApp(icons_, p_, &e);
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
    ui::drawLogo(vg, icons_, p_, e, 640, 430, 560, 200, true);
    nvgRestore(vg);
}

// The other ways to start: the picture stays bright and there are no bars of our own.
// cover: where it is on the home screen; w 0: not there, then the picture only fades in.
void App::drawFullSplash(NVGcontext* vg, const AppEntry& e, float t, uint64_t now, const ui::Rect& cover) {
    const auto even = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3 - 2 * x); };
    const bool grows = settings_.launchStyle == kLaunchCover && cover.w > 0 && t < 1;
    ui::setBackdropApp(icons_, p_, &e);
    nvgSave(vg);
    if (grows) {
        const float k = even(t / 0.53f);
        nvgScissor(vg, cover.x * (1 - k), cover.y * (1 - k), cover.w + (1280 - cover.w) * k, cover.h + (720 - cover.h) * k);
        nvgGlobalAlpha(vg, even(t / 0.22f));
    } else {
        nvgGlobalAlpha(vg, even(t / 0.6f));
    }
    if (settings_.launchStyle == kLaunchZoom) {
        const float left = 1 - t, scale = 1 + 0.18f * left * left * left;  // fast, then settles
        nvgTranslate(vg, 640, 360);
        nvgScale(vg, scale, scale);
        nvgTranslate(vg, -640, -360);
    }
    ui::drawBackdrop(vg, ui::Behind::Home, now);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, theme::shade(0.12f * even(t)));
    nvgFill(vg);
    nvgRestore(vg);
    nvgSave(vg);
    nvgGlobalAlpha(vg, even((t - (grows ? 0.29f : 0.13f)) / 0.45f));
    ui::drawLogo(vg, icons_, p_, e, 640, 430, 560, 200, true);
    nvgRestore(vg);
}

// The splash before a launch: from the home screen to the picture that stays while the game loads.
void App::playLaunch(const AppEntry& e, bool fromHome) {
    const uint64_t t0 = p_.nowMs(), splashMs = 900;
    for (;;) {
        const uint64_t now = p_.nowMs(), t = std::min(now - t0, splashMs);
        icons_.pump();
        icons_.beginFrame();
        NVGcontext* vg = p_.beginFrame();
        if (!vg) break;
        if (fromHome) home_.draw(vg, now, battery_);
        drawSplash(vg, e, float(t) / float(splashMs), now, fromHome ? home_.selectedArea() : ui::Rect {});
        p_.endFrame();
        if (t >= splashMs) break;
    }
}

// Stays on the screen while the game loads.
void App::showSplash(const AppEntry& e) {
    if (NVGcontext* vg = p_.beginFrame()) {
        drawSplash(vg, e, 1, p_.nowMs());
        p_.endFrame();
    }
}

// Can it close, or start something, right now?
App::Next App::check(const Wish& wish) {
    if (wish.again) {
        LOG("updates: starting the new HeliumNX");
        end_ = End::Launching;
        return Next::Leave;
    }
    if (wish.app && console().isMoving()) {
        setStatus(tr("A game is being moved. Wait until it is done."));
        dirty_ = true;
        return Next::Skip;
    }
    if (wish.app && link_.copying()) {
        const char* why = tr("A file is being copied over USB. Wait for it, or turn off MTP in File transfer.");
        setStatus(why);
        dirty_ = true;
        return Next::Skip;
    }
    return Next::Go;
}

// Whatever can be known before anything is closed or written. False: it told the user why not.
bool App::canStart(const AppEntry& e, const LaunchOptions& options, bool direct, const std::string& nroPath) {
    if (e.kind == AppEntry::Kind::Game && !direct && options.special()) {  // before anything is closed for it
        const std::string why = e.forwarder ? tr("Pick the homebrew it opens first: see Launch options.") : p_.gameBlocker(e.appId, options.cores, options.addressSpace);
        if (!why.empty()) {
            setStatus(why);
            return false;
        }
    }
    if (direct && !fs::exists(nroPath)) {
        setStatus(nroPath + tr(" is not on the SD card any more."));
        return false;
    }
    // A game that takes no space here is on a card or archived. The console would only show an error.
    if (e.kind == AppEntry::Kind::Game && !e.forwarder && startAnyway_ != entryKey(e) && std::find(sys_.cardApps.begin(), sys_.cardApps.end(), e.appId) == sys_.cardApps.end()) {
        if (asked_.key == entryKey(e) && asked_.known && !asked_.size.console && !asked_.size.sd) {
            startAnyway_ = entryKey(e);
            setStatus(e.name + tr(" is not on this console: put in its game card or download it again. Press A again to try anyway."));
            return false;
        }
    }
    return true;
}

// As the HOME menu: one game at a time. False: nothing is to be started now.
bool App::makeRoom(const AppEntry& e) {
    checkRunning();
    std::string error;
    if (running_ && entryKey(e) == runningKey_) {  // open already: back to it
        if (!p_.resumeApp(error)) setStatus(error);  // without a sound: the game would cut it off
        return false;
    }
    if (running_ && closeFirst_ != entryKey(e)) {
        closeFirst_ = entryKey(e);
        setStatus(runningName_ + tr(" is still open. Press A again to close it and start this."));
        return false;
    }
    closeFirst_.clear();
    if (running_) {
        if (!p_.closeApp(running_, error)) {
            setStatus(error);
            return false;
        }
        cameBack();
    }
    return true;
}

// Writes down what is started, for the order of the apps and the play time.
void App::remember(const AppEntry& e, bool direct) {
    history_.record(entryKey(e), uint64_t(std::time(nullptr)));
    history_.pendingKey = entryKey(e);
    history_.pendingProgram = direct ? shape_.programId : e.appId;
    history_.pendingUser = p_.userId();
    history_.pendingSince = uint64_t(std::time(nullptr));
    history_.pendingOwn = !direct;
    saveHistory(history_);
    if (looks_.isNew(entryKey(e), uint64_t(std::time(nullptr)))) {
        looks_.items[entryKey(e)].opened = true;
        saveLooks(looks_);
    }
    saveState();
}

// Where to start a homebrew that needs other cores or address space: the game picked in Settings, else
// its own forwarder (the console then counts, names and clocks it as itself), else the app HeliumNX runs in, else
// the most recent installed game that can be used, first those that do not ask for a user. Never the forwarder of another app.
// A title with its own program in exefs (GTA V) would start instead. 0: there is none.
uint64_t App::findHost(const AppEntry& e, int cores, int addressSpace) {
    const auto usable = [&](uint64_t id) { return !refused_.count(id) && fs::canHostLaunch(id, cores, addressSpace); };
    if (settings_.hostGame && usable(settings_.hostGame) && p_.hostUse(settings_.hostGame) != Platform::HostUse::None) return settings_.hostGame;
    for (const uint64_t id : forwardersOf(e))
        if (usable(id) && p_.hostUse(id) != Platform::HostUse::None) return id;
    if (usable(shape_.programId)) return shape_.programId;
    std::vector<const AppEntry*> games;
    for (const AppEntry& g : library_.catalog())
        if (g.kind == AppEntry::Kind::Game && !g.forwarder && !isForwarderId(g.appId) && usable(g.appId)) games.push_back(&g);
    std::sort(games.begin(), games.end(), [](const AppEntry* a, const AppEntry* b) { return a->rank < b->rank; });
    uint64_t asksForUser = 0;
    for (const AppEntry* g : games) {
        const auto use = p_.hostUse(g->appId);
        if (use == Platform::HostUse::Ready) return g->appId;
        if (use != Platform::HostUse::None && !asksForUser) asksForUser = g->appId;
    }
    return asksForUser;
}

// The homebrew that starts now runs in this title: the system counts its play time there.
void App::startsIn(uint64_t id) {
    const Played* played = playTimes_.find(id);
    noteRun(history_, id, uint64_t(std::time(nullptr)), played ? played->last : 0);
    history_.pendingProgram = id;
    saveHistory(history_);
}

// Starts a homebrew itself, not through a forwarder. True: HeliumNX has to end for it.
bool App::startNro(const AppEntry& e, const std::string& nroPath, const LaunchOptions& options, std::string& error) {
    // The process the app needs. Default options mean the app's own
    // settings, so after a 4-core launch the next one goes back.
    const auto [cores, addressSpace] = needsOf(options, host_);
    if (!isHome_ && cores == shape_.cores && addressSpace == shape_.addressSpace) {
        if (!p_.launchNro(nroPath, options.args, error)) return false;
        startsIn(shape_.programId);
        end_ = End::Launching;
        return true;  // hbloader starts it once we exit
    }
    if (error = p_.relaunchBlocker(); !error.empty()) return false;
    const uint64_t hostId = findHost(e, cores, addressSpace);
    if (!isHome_) {
        HostShape marked = host_;  // for when HeliumNX opens in that process
        marked.relaunched = true;
        marked.launchedIn = hostId, marked.launchedCores = cores, marked.launchedAddressSpace = addressSpace;
        saveHostShape(marked);
    }
    if (!hostId) {
        error = tr("No installed game without a code mod to start it in.");
    } else if (p_.relaunchNro(hostId, nroPath, options.args, cores, addressSpace, error)) {
        startsIn(hostId);
        if (!isHome_) {
            end_ = End::Relaunching;
            return true;
        }
        if (p_.startHosted(error)) openedKey_ = entryKey(e), openedName_ = e.name, hosted_ = {e, nroPath, options, hostId};
    }
    if (!isHome_) saveHostShape(host_);
    if (!error.empty()) LOG("launch: relaunch failed: %s", error.c_str());
    return false;
}

// The system would not start the game a homebrew was to run in (not complete, or not allowed on this console):
// that game is left out, and the next one is tried. False: there was no homebrew, or nothing is left to try.
bool App::startElsewhere() {
    if (!hosted_.in) return false;
    const Hosted last = std::exchange(hosted_, {});
    refused_.insert(last.in);
    LOG("launch: %016llX cannot be used for homebrew now", static_cast<unsigned long long>(last.in));
    if (last.tries == 3) return false;  // nobody waits for all of them; the next start goes on from here
    history_.pendingKey = entryKey(last.entry);
    history_.pendingSince = uint64_t(std::time(nullptr));
    showSplash(last.entry);
    std::string error;
    startNro(last.entry, last.nroPath, last.options, error);
    if (openedKey_.empty()) {
        history_.pendingKey.clear();
        saveHistory(history_);
        return false;
    }
    hosted_.tries = last.tries + 1;
    checkRunning();
    return true;
}

// Starts a game, or the forwarder of a homebrew. True: HeliumNX has to end for it.
bool App::startGame(const AppEntry& e, std::string& error) {
    const bool detour = p_.needsDetour(e.appId);
    if (detour) {
        // In the game itself, so that no other one is needed for it.
        const uint64_t hostId = !refused_.count(e.appId) && fs::canHostLaunch(e.appId, 3, 39) ? e.appId : findHost(e, 3, 39);
        LOG("launch: by way of %016llX", static_cast<unsigned long long>(hostId));
        if (!hostId) error = tr("From the Album, this game needs another installed game to start, because it has a code mod. Or hold R on a game and open HeliumNX there.");
        if (!hostId || !p_.launchDetour(hostId, e.appId, error)) return false;
    } else if (!p_.launchGame(e.appId, error)) {
        return false;
    }
    if (isHome_) {
        openedKey_ = entryKey(e), openedName_ = e.name;
        return false;
    }
    showSplash(e);  // while the system switches
    const uint64_t until = p_.nowMs() + 15000;
    while (p_.waitInput(in_, 250) && p_.nowMs() < until) {}
    if (p_.nowMs() < until) {
        LOG("closed by the system to start the game");
        end_ = End::Launching;
        return true;
    }
    if (detour) fs::cleanLaunchOverrides();
    error = tr("The game did not start. Try again from the HOME menu.");
    LOG("launch: game did not start within 15 s");
    return false;
}

// True: HeliumNX has to end for it.
// The console can take minutes to say something about a game, when the internet does not answer it (issue 30).
// So it is asked on the side first: normally that is a few ms, else the screen goes on until it is there.
bool App::answers(const Wish& wish) {
    const AppEntry& e = *wish.app;
    if (wish.answered || (!isHome_ && e.kind != AppEntry::Kind::Game && !e.appId)) return true;  // the console is not asked
    playTimes_.hold(true);
    if (gameAsk_.start([this, key = entryKey(e), id = e.appId] {
            asked_ = {key, {}, false};
            asked_.known = p_.askGame(id, asked_.size);
        }) && gameAsk_.wait(300))
        return true;
    LOG("launch: %s waits for the console", e.name.c_str());
    late_ = wish, lateFrom_ = screen_;
    setStatus(tr("The console is slow to answer. ") + e.name + tr(" starts by itself, or press any button to cancel."), Sound::Notice);
    dirty_ = true;
    return false;
}

bool App::waitedFor(Wish& wish) {
    if (!late_) return false;
    if (in_.down || in_.touchBegan || screen_ != lateFrom_) {
        LOG("launch: no longer waits for the console");
        late_.reset();
        home_.setStatus("", false);
        dirty_ = true;
        return false;
    }
    if (!gameAsk_.done()) return false;
    wish = std::move(*late_);
    late_.reset();
    wish.answered = asked_.key == entryKey(*wish.app);  // else it was about another app
    return true;
}

bool App::launch(const AppEntry& e, LaunchOptions options, bool once) {
    const Screen launchedFrom = screen_;
    const bool isGame = e.kind == AppEntry::Kind::Game, hasForwarder = !isGame && e.appId;
    // Arguments, cores and address space do not go through a forwarder: with those, its homebrew starts directly.
    const bool viaForwarder = hasForwarder && options.viaForwarder && !options.changesStart();
    const std::string nroPath = isGame && !options.nro.empty() ? options.nro : e.nroPath;
    LOG("launch: %s%s%s%s", e.name.c_str(), viaForwarder ? " through its forwarder" : "",
        options.args.empty() ? "" : " with arguments", once ? " (once)" : "");
    const bool direct = isGame ? e.forwarder && !nroPath.empty() && options.changesStart() : !viaForwarder;
    if (direct && isGame && options.nro.empty() && !e.nroArgs.empty())
        options.args = e.nroArgs + (options.args.empty() ? "" : " " + options.args);  // what the forwarder itself passes on
    dirty_ = true;
    if (!canStart(e, options, direct, nroPath) || (isHome_ && !makeRoom(e))) return false;

    const HistoryStore before = history_;  // to take it back if the launch fails
    remember(e, direct);
    sound(Sound::Start);
    p_.playMusic(false, 0);
    if (settings_.motion && settings_.launchStyle != kLaunchOff) playLaunch(e, launchedFrom == Screen::Home);
    else if (isHome_) showSplash(e);
    std::string error;
    const bool ready = direct || !isGame || p_.prepareGame(e.appId, options.args, options.cores, options.addressSpace, error);
    if (!ready) LOG("launch: %s", error.c_str());
    else if (direct ? startNro(e, nroPath, options, error) : startGame(e, error)) return true;
    if (!openedKey_.empty()) {  // it runs over HeliumNX, which waits here
        checkRunning();
        screen_ = Screen::Home;
        home_.setStatus("", false);
        return false;
    }
    if (ready && !direct && isGame && !e.forwarder) error += tr(" It may need an update: see Options, Updates.");
    history_ = before;  // it did not start
    saveHistory(history_);
    setStatus(error);
    return false;
}

}  // namespace ltnx
