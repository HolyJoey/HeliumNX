// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "app.hpp"

#include <algorithm>
#include <cinttypes>
#include <cstdio>

#include "core/fs.hpp"
#include "core/log.hpp"
#include "core/steamgrid_key.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

namespace {

constexpr size_t kIconBudget = 48 * size_t(1024) * 1024;  // decoded icons and artwork kept on the GPU: a background is 3.5 MB, a cover 0.5

int minuteOf(std::time_t t) {
    std::tm tm {};
    localtime_r(&t, &tm);
    return tm.tm_hour * 60 + tm.tm_min;
}

bool sizeOf(uint64_t id, AppSpace& out) {
    char name[20];
    std::snprintf(name, sizeof name, "%016llX", static_cast<unsigned long long>(id));
    AppSize s;
    if (!console().appSize(name, s)) return false;
    out.console = s.console, out.sd = s.sd;
    return true;
}

}  // namespace

void Start::step(const char* name, uint64_t now) {
    steps += std::string(steps.empty() ? "" : ", ") + name + " " + std::to_string(now - stepAt);
    stepAt = now;
}

App::App(Platform& p, Start& start)
    : p_(p),
      start_(start),
      lock_(start.lock),
      settings_(start.settings),
      icons_(p.nvg(), kIconBudget, [&p](int worker) { p.setupWorkerThread(worker); }),
      library_(p),
      poller_(p),
      shape_(p.processShape()),
      isHome_(p.isHome()),
      homeProven_(!isHome_),
      art_(p.sdRoot(), [&p] { p.setupWorkerThread(1); }),
      home_(p, icons_, looks_),
      space_(p.sdRoot(), [&p] { p.setupWorkerThread(1); }, sizeOf),
      apps_(p, icons_, layout_, looks_),
      details_(p, icons_),
      arrange_(p, icons_),
      quick_(p),
      settingsScreen_(p, console()),
      lookScreen_(p, icons_),
      shots_(p, icons_),
      setup_(p),
      phone_(p),
      play_(p, icons_),
      install_(p),
      delete_(p),
      updater_(p.sdRoot(), LTNX_VERSION, [&p] { p.setupWorkerThread(1); }),
      greeny_([&p] { p.setupWorkerThread(1); }),
      playTimes_([&p] { p.setupWorkerThread(1); }, [&p](uint64_t id, const std::string& user, Played& out) { return p.playStats(id, user, out.minutes, out.last); }),
      userTimes_([&p] { p.setupWorkerThread(1); }, [&p](uint64_t id, const std::string& user, Played& out) { return p.playStats(id, user, out.minutes, out.last); }, false),
      link_(p, p.sdRoot()),
      share_([&p](const std::string& path) { return p.createBigFile(path); }) {
    step("fonts");
    library_.start();
    step("library");
    poller_.start();
    readHost();
    const std::string lastLaunch = cleanUp();
    haveLayout_ = loadStartLayout(layout_);
    step("cleanup");
    ensureLayout();
    options_ = loadOptions();
    looks_ = loadLooks();
    library_.setNames(looks_.names());
    art_.load();
    ui::setSources(&looks_, &art_);
    home_.setUser(p_.userName(), start_.system.appletMode);
    home_.setOptions(&options_);
    home_.setSpace(&space_);
    history_ = loadHistory();
    // Opens at the left of the tab picked in Settings. Only back from an app, or after a failed launch, where the user was.
    if (!start_.bootLock && (!history_.pendingKey.empty() || !lastLaunch.empty())) home_.restore(loadUiState());
    else home_.restore({"", settings_.startTab});
    home_.setLoading(true);
    home_.setHome(isHome_);
    apps_.setShowHidden(settings_.showHidden);
    apps_.setEntries(library_.catalog());
    updater_.load();
    if (!lastLaunch.empty()) home_.setStatus(lastLaunch, true);
    home_.setSettings(settings_);
    arrange_.setOrder(settings_.tileOrder);
    if (start_.bootLock) showLock(true);
    if (start_.first) {
        settings_.checkClock = true;
        setup_.openFirst(settings_.style, !loadSteamGridKey().empty());
        screen_ = Screen::Setup;
    }
    if (fs::exists(kWifiRests)) wifiRests_ = true, wifiBack();  // it never woke up from its sleep
    step("settings and screens");
    settleHistory();
    step("history");
    playTimes_.load();
    art_.setEnabled(settings_.art);
    // Ready for the first frame, so nothing moves later. Again after the scan.
    if (!library_.catalog().empty()) buildUsage();
    home_.setData(layout_, library_.catalog());
    step("home");
    battery_ = p_.batteryPercent();
    LOG("battery %d%%%s", battery_, p_.charging() ? ", charging" : "");  // after a night in which it ran empty
    batteryAt_ = p_.nowMs();
    minute_ = minuteOf(std::time(nullptr));
    page_ = screen_;
    pageSince_ = p_.nowMs();
    syncLink();
}

void App::readHost() {
    host_ = loadHostShape();
    const bool sameAsHost = host_.programId == shape_.programId && host_.cores == shape_.cores &&
                            host_.addressSpace == shape_.addressSpace;
    const bool inRelaunch = isBackFromLaunch(host_, shape_.programId, shape_.cores, shape_.addressSpace);
    if (!inRelaunch && (!sameAsHost || host_.relaunched)) {  // a normal start: remember this app's settings
        host_ = {};
        host_.programId = shape_.programId, host_.cores = shape_.cores, host_.addressSpace = shape_.addressSpace;
        saveHostShape(host_);
    }
    LOG("process: program %016" PRIX64 ", %d cores, %d-bit%s", shape_.programId, shape_.cores, shape_.addressSpace,
        inRelaunch ? " (back from a launch with other settings)" : "");
}

// Finishes what an earlier run could not. Returns what the last launch could not say itself.
std::string App::cleanUp() {
    std::string lastLaunch;
    if (fs::readFile(kLaunchNote, lastLaunch, 1024)) fs::removeFile(kLaunchNote);
    if (fs::cleanLaunchOverrides() > 0 && lastLaunch.empty())
        lastLaunch = "The last 4-core or 39-bit launch did not finish. It was cleaned up; nothing else changed.";
    for (const char* old : {"/config/HeliumNX/launch/program-a.nca", "/config/HeliumNX/launch/program-b.nca"})
        if (fs::exists(old)) fs::removeFile(old);  // the first version's launch files

    // As the HOME menu: tell the loader it runs (see home.h), and the user if it had to step in.
    if (!isHome_) fs::repairHomeMenu();
    fs::repairUsb3();
    fs::repairHomebrew();
    if (fs::exists("/config/HeliumNX/home/rescued")) {
        fs::removeFile("/config/HeliumNX/home/rescued");
        lastLaunch = "HeliumNX did not start as the HOME menu, so your old one was put back.";
        LOG("home: the loader put the old HOME menu back");
    }
    return lastLaunch;
}

App::End App::run() {
    for (;;) {
        const uint64_t now = p_.nowMs();
        doWork(now);
        whenIdle(now);
        p_.setFrameTap(settings_.frameTap);
        if (idle_.fading(now)) dirty_ = true;
        changePage(now);
        look(now);
        if (firstFrame_) step("checks");
        // Not behind a game: what was last drawn (its loading picture) stays until it is there.
        if (dirty_ && !p_.inBackground()) draw(now);
        sleepNow(now);

        // Sleep until input, unless something is moving or loading.
        const uint64_t t = p_.nowMs();
        const bool busy = unsettled_ || idle_.fading(t) || entering_ || sleepAsked_ || animating(t) || icons_.busy() || library_.busy() || (screen_ == Screen::Look && lookScreen_.busy());
        if (!wait(busy ? 16 : waitMs())) {
            LOG("closed by the system");
            break;
        }
        if (onSystem() == Next::Skip) continue;
        Wish wish;
        if (!waitedFor(wish)) onInput(wish);
        const Next next = check(wish);
        if (next == Next::Leave) break;
        if (next == Next::Go && wish.app && answers(wish) && launch(*wish.app, std::move(wish.options), wish.once)) break;
    }
    install_.close();
    link_.set(false);  // the next program may want the USB port
    quick_.flush();
    lookScreen_.close(p_.nvg());
    saveState();
    return end_;
}

// The pages and everything that runs next to them: what is new?
void App::doWork(uint64_t now) {
    restWorkers();
    if (resting_) {
        if (icons_.pump()) dirty_ = true;
        return;
    }
    if (linkAt_ && now >= linkAt_) {
        linkAt_ = 0;
        if (!install_.on()) link_.set(true), showLink();
    }
    pollDelete();
    // A finished scan: new catalog (and icons that failed may exist now).
    if (library_.poll()) {
        ensureLayout();
        noteApps();
        const bool tidied = tidyTiles(layout_, library_.catalog());
        if (addMissing() || tidied) saveLayout();
        if (screen_ == Screen::Details) refreshDetails();
        buildUsage();
        askPlayTimes();
        home_.setData(layout_, library_.catalog());
        if (screen_ == Screen::Arrange) arrange_.setData(layout_, library_.catalog());
        home_.setLoading(false);
        apps_.setEntries(library_.catalog());
        icons_.retryFailed();
        space_.clear();
        showUpdates();
        dirty_ = true;
        if (firstFrame_) step("scan");
    }
    if (greeny_.poll(now)) {
        home_.setGreeny(greeny_.all());
        dirty_ = true;
    }
    if (playTimes_.poll()) {
        buildUsage();
        dirty_ = true;
    }
    if (userTimes_.poll() && screen_ == Screen::Play) {
        fillPlay(true);
        dirty_ = true;
    }
    if (link_.poll(now)) {
        if (!link_.copying()) stopAsked_ = false;
        showLink();
        if (screen_ == Screen::Quick || screen_ == Screen::Settings || screen_ == Screen::Transfer) dirty_ = true;
    }
    if (link_.takeReplaced()) home_.setStatus("HeliumNX was replaced. Close and open it to use the new version.", false), dirty_ = true;
    if (scanAt_ && now >= scanAt_) {
        scanAt_ = 0;
        if (p_.inFront()) library_.rescan();
    }
    if (link_.takeChanged()) library_.rescan(), checkKeyAgain(), newSongs();  // apps the PC added or removed
    if (share_.poll(now) && screen_ == Screen::Phone && phoneFor_ == PhoneFor::Files) {
        if (!share_.busy()) shareStop_ = false;
        if (!shareStop_) phone_.setNote(share_.text());
        dirty_ = true;
    }
    if (share_.takeChanged()) library_.rescan(), checkKeyAgain(), newSongs();
    if (icons_.pump()) dirty_ = true;
    if (settings_.checkClock && sys_.connected) checkClock();
    if (settings_.updates && sys_.connected && !library_.busy() && !library_.catalog().empty() && updater_.due(int64_t(std::time(nullptr)), now)) lookForUpdates();
    if (bool found = false; updater_.poll(found)) {
        if (updater_.state() == Updater::State::Ready) {
            if (link_.on() || linkAt_) link_.set(linkWanted_ = false), linkAt_ = 0, showLink();  // it uses the file too
            p_.openBundle(false);
            updater_.install();
            p_.openBundle(true);
        }
        if (found) banner_.show("HeliumNX " + updater_.info().launcher.version + " is available", "You have " LTNX_VERSION ".", ui::Symbol::Restore, true, false, settings_.motion, now), bannerIsUpdate_ = true, sound(Sound::Notice);
        showUpdates();
        if (screen_ == Screen::Settings && !updater_.error().empty()) settingsScreen_.setNote(updater_.error());
        if (std::string note; updater_.takeUpdated(note)) {
            library_.rescan();  // its new version, name and icon
            if (screen_ == Screen::Settings) settingsScreen_.setNote(note);
        }
        dirty_ = true;
    }
    if (banner_.expired(now)) dirty_ = true;
    if (screen_ == Screen::Shots && shots_.poll()) dirty_ = true;
    if (toPhone_) shotsRead();
    space_.ask(screen_ == Screen::Home && settings_.style == kSkyline ? home_.selected() : nullptr, now);  // only Skyline shows it
    if (space_.poll(now)) dirty_ = true;
    if (const ArtIndex before = art_.index(); art_.poll()) {  // new artwork: drop what was shown of the old files
        for (const auto& [key, record] : art_.index()) {
            const auto it = before.find(key);
            if (it == before.end() || !it->second.tried || it->second.tried == record.tried) continue;
            for (const ArtKind kind : {ArtKind::Hero, ArtKind::Cover, ArtKind::Logo}) icons_.forget(art_.file(key, kind));
        }
        dirty_ = true;
    }
    if (screen_ == Screen::Settings) settingsScreen_.setArtStatus(art_.status(), art_.needsKey());
    if (poller_.poll(sys_)) {
        if (sys_.battery >= 0) battery_ = sys_.battery;
        home_.setSystemStatus(sys_);
        quick_.setSystemStatus(sys_);
        settingsScreen_.setSystemStatus(sys_);
        settingsScreen_.setDownloads(sys_.downloads);
        checkRunning();
        tell(watcher_.look(sys_, now, [this](uint64_t id) { return nameOfGame(id); }));
        if (watcher_.cardChanged()) library_.rescan(), newSongs();  // a game on a new card joins the list
        if (screen_ != Screen::Apps && screen_ != Screen::Details) dirty_ = true;
    }
    tell(watcher_.tick(now));
    playMusic();
    checkSaves();
    showNotice(now);
    if (quick_.catchUp()) dirty_ = true;
    if (screen_ != Screen::Quick) quick_.flush();
    else if (quick_.follow(now)) dirty_ = true;
    if (screen_ == Screen::Quick || (screen_ == Screen::Tour && tour_.step() == TourScreen::Step::Quick)) showMusic();
    if (screen_ != Screen::Settings) settingsScreen_.follow();
    else if (settingsScreen_.tick(now)) dirty_ = true;
    if (screen_ == Screen::Setup) {
        const auto got = setup_.poll(sys_.ip);
        if (got == SetupScreen::Action::KeySaved) keySaved();
        if (got != SetupScreen::Action::None) dirty_ = true;
    }
    if (screen_ == Screen::Phone) {
        const auto got = phone_.poll(sys_.ip);
        if (got == PhoneScreen::Action::Picture) pictureCame(phone_.takePicture());
        if (got != PhoneScreen::Action::None) dirty_ = true;
    }
    if (screen_ == Screen::Install && install_.poll(now, sys_.ip)) dirty_ = true;
    if (install_.takeInstalled()) library_.rescan(), poller_.refresh();
    if (settingsScreen_.takeChanged()) library_.rescan(), poller_.refresh();
    if (screen_ == Screen::Look) {
        const auto got = lookScreen_.poll(p_.nvg());
        if (got == LookScreen::Action::Changed) saveLook();
        if (got != LookScreen::Action::None) dirty_ = true;
    }
}

// A file could not be saved: once, not for each file.
void App::checkSaves() {
    const fs::SaveTrouble trouble = fs::takeSaveTrouble();
    if (trouble == fs::SaveTrouble::None || saidNotSaved_) return;
    saidNotSaved_ = true;
    if (trouble == fs::SaveTrouble::CardFull) notices_.push_back({Notice::Kind::NotSaved, "The SD card is full", "HeliumNX cannot save anything now. Make some space on it."});
    else notices_.push_back({Notice::Kind::NotSaved, "Something could not be saved", "The SD card did not take a file. See Settings > Launcher > Report a problem."});
}

void App::showNotice(uint64_t now) {
    if (notices_.empty() || banner_.shown() || screen_ == Screen::Lock) return;
    using K = Notice::Kind;
    // Those with something to show wait for the home screen: A does other things elsewhere.
    const auto next = std::find_if(notices_.begin(), notices_.end(), [&](const Notice& n) {
        return screen_ == Screen::Home || (n.kind != K::DownloadFailed && n.kind != K::ConsoleUpdate);
    });
    if (next == notices_.end()) return;
    const K k = bannerKind_ = next->kind;
    const ui::Symbol symbol = k == K::Battery ? ui::Symbol::Power : k == K::PadGone ? ui::Symbol::Controller : k == K::SdOut || k == K::NotSaved || k == K::CardIn || k == K::CardOut ? ui::Symbol::Sd
                            : k == K::Downloaded ? ui::Symbol::Check : k == K::DownloadFailed ? ui::Symbol::Cross : ui::Symbol::Info;
    LOG("message: %s", next->title.c_str());
    sound(k == K::DownloadFailed || k == K::NotSaved || k == K::SdOut ? Sound::Error : Sound::Notice);
    banner_.show(std::move(next->title), std::move(next->text), symbol, k == K::DownloadFailed || k == K::ConsoleUpdate, k == K::SdOut, settings_.motion, now);
    bannerIsUpdate_ = false;
    notices_.erase(next);
    dirty_ = true;
}

void App::changePage(uint64_t now) {
    const Screen shown = screen_ == Screen::Quick ? Screen::Home : screen_ == Screen::Lock ? lockFrom_ : screen_;
    if (shown != page_) {
        if (page_ == Screen::Settings) settingsScreen_.closeGallery(p_.nvg());
        if (page_ == Screen::Look) lookScreen_.close(p_.nvg());
        if (page_ == Screen::Shots) shots_.close();
        if (page_ == Screen::Settings || page_ == Screen::Look || page_ == Screen::Shots) p_.freePictureMemory();
        if (page_ == Screen::Setup) setup_.close();
        if (page_ == Screen::Phone) {
            phone_.close();
            if (phoneFor_ == PhoneFor::Files) p_.keepRunning(link_.on()), p_.keepAwake(link_.connected());  // MTP may still need both
        }
        if (page_ == Screen::Install) {
            install_.close();
            if (settings_.usbPc) link_.set(true), showLink();  // it had the port
        }
        page_ = shown;
        pageSince_ = now;
        dirty_ = true;
    }
}

// Does the page that is shown move?
bool App::animating(uint64_t now) const {
    if (screen_ != Screen::Lock && banner_.animating(now)) return true;
    switch (screen_) {
        case Screen::Shots: return shots_.animating(now);
        case Screen::Lock: return lock_.animating(now);
        case Screen::Settings: return settingsScreen_.busy();
        case Screen::Home: return home_.animating(now);
        case Screen::Apps: return apps_.animating(now);
        case Screen::Quick: return quick_.animating(now);
        case Screen::Tour: return tour_.animating(now) || home_.animating(now) || quick_.animating(now);
        default: return false;
    }
}

// Is a new frame needed, for something that moves or for the clock?
void App::look(uint64_t now) {
    entering_ = settings_.motion && screen_ != Screen::Lock && now - pageSince_ < 700;
    ui::pageAgeMs() = entering_ ? float(now - pageSince_) : 1e6f;
    if (entering_ || unsettled_ || animating(now)) dirty_ = true;
    if (settings_.clockSeconds && screen_ == Screen::Home && std::time(nullptr) != second_) {
        second_ = std::time(nullptr);
        dirty_ = true;
    }
    if (const int m = minuteOf(std::time(nullptr)); m != minute_) {  // clock in the header
        minute_ = m;
        dirty_ = true;
    }
    if (now - batteryAt_ > 30000) {
        battery_ = p_.batteryPercent();
        batteryAt_ = now;
    }
}

void App::drawPage(NVGcontext* vg, Screen s, uint64_t now) {
    switch (s) {
        case Screen::Shots: shots_.draw(vg, now); break;
        case Screen::Setup: setup_.setMusic(settings_.music != kMusicOff), setup_.draw(vg, now); break;
        case Screen::Tour: drawTour(vg, now); break;
        case Screen::Phone: phone_.draw(vg, now); break;
        case Screen::Play: play_.draw(vg, now); break;
        case Screen::Install: install_.draw(vg, now); break;
        case Screen::Transfer: transfer_.draw(vg, now); break;
        case Screen::Delete: delete_.draw(vg, now); break;
        case Screen::Look: lookScreen_.draw(vg, now); break;
        case Screen::Apps: apps_.draw(vg, now); break;
        case Screen::Details: details_.draw(vg, now); break;
        case Screen::Settings: settingsScreen_.draw(vg, now); break;
        case Screen::Arrange: arrange_.draw(vg, now); break;
        default: home_.draw(vg, now, battery_); break;
    }
}

// The app that is open behind HeliumNX, null if there is none that is known.
const AppEntry* App::runningEntry() const {
    if (runningKey_.empty()) return nullptr;
    const auto& all = library_.catalog();
    const auto it = std::find_if(all.begin(), all.end(), [this](const AppEntry& e) { return entryKey(e) == runningKey_; });
    return it == all.end() ? nullptr : &*it;
}

void App::drawTour(NVGcontext* vg, uint64_t now) {
    using S = TourScreen::Step;
    ui::Rect lit;
    switch (tour_.step()) {
        case S::Launch:
            ui::setBackdropApp(icons_, p_, &details_.entry());
            details_.draw(vg, now);
            lit = DetailsScreen::modesArea();
            break;
        case S::Settings:
            ui::setBackdropApp(icons_, p_, home_.selected());
            settingsScreen_.draw(vg, now);
            lit = SettingsScreen::stylesArea();
            break;
        case S::Hello:
        case S::End:
            ui::setBackdropApp(icons_, p_, home_.selected());
            ui::drawBackdrop(vg, ui::Behind::Page, now);
            break;
        default:
            home_.draw(vg, now, battery_);
            lit = tour_.step() == S::Tabs ? home_.tabsArea() : tour_.step() == S::Find ? ui::leftHints() : home_.appsArea();
            if (tour_.step() == S::Quick) quick_.draw(vg, now), lit = QuickPanel::area();
            break;
    }
    ui::clearHints();  // only those of the tip work
    tour_.setMusic(settings_.music != kMusicOff);
    tour_.draw(vg, now, lit, settings_.motion);
}

void App::drawLock(NVGcontext* vg, uint64_t now) {
    if (lock_.lift(now) > 0) drawPage(vg, lockFrom_, now);  // shows below as it slides up
    ui::clearHints();  // those of the page are covered
    const AppEntry* open = runningEntry();
    ui::setBackdropApp(icons_, p_, open ? open : home_.selected());
    if (lock_.boot() && home_.selected()) ui::prepareBackdrops(icons_, p_, {home_.selected()}, 1);  // ready for the unlock
    lock_.draw(vg, now, battery_, sys_, settings_, open != nullptr);
}

// Once, for a new user: with a date that is far off no secure site opens. Tried again at the next start when
// there is no answer.
void App::checkClock() {
    if (!askedTime_) console().startTimeSync(true), askedTime_ = true;
    bool busy = false;
    console().timeSync(busy);
    if (busy || !console().timeKnown()) return;
    settings_.checkClock = false;
    if (!start_.first || screen_ != Screen::Setup) applySettings(settings_);  // the first start saves them at its end
    dirty_ = true;
}

void App::draw(uint64_t now) {
    const bool moving = entering_ || animating(now);
    icons_.beginFrame();
    if (NVGcontext* vg = p_.beginFrame()) {
        ui::clearHints();
        // The pages show the artwork of the app they are about, blurred.
        if (screen_ != Screen::Home && screen_ != Screen::Quick && screen_ != Screen::Lock && screen_ != Screen::Tour)
            ui::setBackdropApp(icons_, p_, screen_ == Screen::Details ? &details_.entry() : screen_ == Screen::Look ? &lookScreen_.entry() : screen_ == Screen::Play && play_.selected() ? play_.selected() : home_.selected());
        if (screen_ == Screen::Lock) {
            drawLock(vg, now);
        } else if (screen_ == Screen::Quick) {  // over the home screen
            home_.draw(vg, now, battery_);
            ui::clearHints();
            quick_.draw(vg, now);
        } else {
            drawPage(vg, screen_, now);
        }
        if (screen_ != Screen::Lock) banner_.draw(vg, now);
        if (idle_.dimmed()) {
            nvgBeginPath(vg);
            nvgRect(vg, 0, 0, 1280, 720);
            nvgFillColor(vg, nvgRGBAf(0, 0, 0, idle_.black(now)));
            nvgFill(vg);
        }
        p_.endFrame();
    }
    if (firstFrame_) {
        LOG("first frame after %llu ms (%zu apps in this tab, from %s)", static_cast<unsigned long long>(p_.nowMs() - start_.at),
            home_.appCount(), library_.hadCache() ? "cache" : "nothing yet");
        step("first frame");
        LOG("start in ms: %s", start_.steps.c_str());
        p_.openSounds();
        if (settings_.music != kMusicOff) newSongs();
        firstFrame_ = false;
    }
    dirty_ = false;
    unsettled_ = moving || ui::backdropMoving(now);  // also what this frame started
}

// With a game in front the pages have nothing to do: only what goes off in sleep is handled here.
bool App::wait(int ms) {
    while (p_.waitInput(in_, ms)) {
        if (!p_.inBackground() || (!in_.sleep && !in_.awake)) return true;
        if (in_.sleep) {
            rest();
            sleepAt_ = p_.nowMs();
            if (std::string error; !p_.sleep(error)) LOG("sleep: %s", error.c_str()), wakeUp();
        } else {
            wakeUp();
        }
    }
    return false;
}

// Not in sleep, and not while a game is open: that gets the memory and the internet for itself.
void App::restWorkers() {
    const bool rest = resting_ || running_ || !openedKey_.empty();
    art_.rest(rest);
    playTimes_.hold(rest || late_ || screen_ == Screen::Quick);
}

void App::rest() {
    slept_ = false;
    if (std::exchange(resting_, true)) return;
    p_.playMusic(false, 0);
    linkRests_ = link_.on() || linkAt_;
    linkAt_ = 0;
    const uint64_t from = p_.nowMs();
    link_.set(false);
    install_.rest(), phone_.rest(), setup_.rest();
    settingsScreen_.rest();  // a Bluetooth search, and what was asked of Nintendo
    late_.reset();
    lookScreen_.rest(true), restWorkers(), poller_.rest(true);
    // The console goes online by itself in sleep, which can empty the battery in a night. The file is for when it
    // does not wake up: Wi-Fi would stay off.
    if (bool on = false; isHome_ && settings_.wifiRests && !p_.charging() && p_.getWifi(on) && on && fs::writeFileAtomic(kWifiRests, "1")) {
        wifiRests_ = true;
        if (!p_.setWifi(false)) wifiBack();
    }
    LOG("sleep: ready after %d ms, Wi-Fi %s", int(p_.nowMs() - from), wifiRests_ ? "off" : "left as it is");
}

void App::wakeUp() {
    if (!std::exchange(resting_, false)) return;
    if (wifiRests_) wifiBack();
    lookScreen_.rest(false), restWorkers(), poller_.rest(false);
    install_.wake(), phone_.wake(), setup_.wake();
    const bool behind = p_.inBackground();
    if (std::exchange(linkRests_, false)) {  // not while the lock screen goes away: opening the port takes a moment
        if (behind) link_.set(true);
        else linkAt_ = p_.nowMs() + 2000;
    }
    if (!behind) library_.rescan(), newSongs();
    dirty_ = true;
}

void App::wifiBack() {
    poller_.soon([this] {
        if (!p_.setWifi(true)) return LOG("sleep: Wi-Fi did not come back");  // tried again at the next start
        fs::removeFile(kWifiRests);
        wifiRests_ = false;
    });
}

constexpr uint64_t kDarkMs = 400;  // after the console was told to sleep: the display is off

void App::sleepNow(uint64_t now) {
    if (lockLate_ && !sleepAsked_ && now > sleepAt_ + kDarkMs) lateLock("before sleep");
    // Asleep once the lock screen is really there, not halfway its fade. Not needed when it comes later.
    if (sleepAsked_ && (lockLate_ || now > sleepAt_ + 50) && (lockLate_ || !ui::backdropMoving(now) || now > sleepAt_ + 500)) {
        sleepAsked_ = false;
        rest();
        sleepAt_ = p_.nowMs();
        std::string error;
        if (!p_.sleep(error)) {
            sleepFailed_ = true;
            lateLock("it stayed awake");
            lock_.setAsleep(false);  // it stays locked
            LOG("sleep: %s", error.c_str());
            wakeUp();
            home_.setStatus(error, true);
            dirty_ = true;
        }
    }
    if (lock_.asleep() && !sleepAsked_ && now > sleepAt_ + 10000) lock_.setAsleep(false), dirty_ = true;  // it did not say that it woke up
    if (resting_ && !slept_ && !sleepAsked_ && now > sleepAt_ + 10000) wakeUp();  // the same
}

// How long it can wait for the next button when nothing moves.
int App::waitMs() const {
    const uint64_t t = p_.nowMs();
    int timeout = 1000;
    if (settings_.clockSeconds && screen_ == Screen::Home) timeout = 200;
    if (screen_ == Screen::Home) timeout = std::min(timeout, home_.wakeMs(t));
    if (screen_ == Screen::Arrange) timeout = std::min(timeout, arrange_.wakeMs(t));
    if (screen_ == Screen::Apps) timeout = std::min(timeout, apps_.wakeMs(t));
    if (const int ms = space_.wakeMs(); ms >= 0) timeout = std::min(timeout, ms);
    if (toPhone_ || lockLate_) timeout = std::min(timeout, 50);
    if (delete_.busy() || delete_.looking()) timeout = std::min(timeout, 100);
    if (updater_.working() || late_) timeout = std::min(timeout, 250);
    if (screen_ == Screen::Quick || (screen_ == Screen::Settings && settingsScreen_.onSound())) timeout = std::min(timeout, 100);  // the volume buttons
    if (const int ms = watcher_.wakeMs(t); ms >= 0) timeout = std::min(timeout, ms);
    if (screen_ == Screen::Setup || screen_ == Screen::Phone) timeout = std::min(timeout, 250);  // a phone may send the key
    if (greeny_.busy()) timeout = std::min(timeout, 100);
    if (playTimes_.busy() && !playTimes_.held()) timeout = std::min(timeout, 250);
    if (userTimes_.busy()) timeout = std::min(timeout, 50);
    if (link_.on() || install_.on()) timeout = std::min(timeout, 250);  // it has news, and may need this thread
    return timeout;
}

// What the console says: back from a game, sleep, the HOME button. Skip: the pages do not get this input.
App::Next App::onSystem() {
    if (in_.awake || in_.home || in_.down || in_.pinch || in_.touching || in_.touchBegan) wakeUp();
    if (in_.redraw || in_.resized) dirty_ = true;
    if (!homeProven_ && (p_.nowMs() - start_.at > 15000 || in_.down)) {
        homeProven_ = true;
        if (fs::exists("/config/HeliumNX/home/tries")) fs::removeFile("/config/HeliumNX/home/tries");
    }
    if (in_.redraw || in_.woke) watcher_.settle(p_.nowMs());  // back from a game, sleep or one of Nintendo's screens
    if (in_.redraw && isHome_ && !in_.appEnded && running_) {
        if (canInstall()) scanAt_ = p_.nowMs() + 1500;  // not while HeliumNX comes to the front
        std::vector<uint8_t> picture;
        if (!runningKey_.empty() && p_.pausedPicture(picture)) ui::setPausedPicture(p_.nvg(), runningKey_, picture);
    }
    if (in_.appEnded) {
        const std::string name = runningName_;  // NOLINT(performance-unnecessary-copy-initialization): cameBack() clears it
        cameBack();
        const bool homebrew = hosted_.in != 0;
        if (!in_.appRefused) hosted_ = {};
        else if (startElsewhere()) return Next::Skip;
        if (in_.appRefused) {
            if (screen_ == Screen::Quick) screen_ = Screen::Home;
            home_.setStatus("The Switch did not start " + (name.empty() ? "it" : name) +
                                (homebrew ? ". Try another game: Settings, Launcher, Start 4-core and 39-bit apps in."
                                          : ". It may be incomplete or need an update."), true);
            sound(Sound::Error);
        } else if (in_.appCrashed) {
            if (screen_ == Screen::Quick) screen_ = Screen::Home;
            home_.setStatus((name.empty() ? "The app" : name) + " closed because of an error.", true);
            sound(Sound::Error);
        }
    }
    if (in_.sleep) {
        if (!sleepAsked_) askSleep();
        dirty_ = true;
        return Next::Skip;
    }
    if (idle_.use(in_, p_.nowMs()) && !in_.woke && screen_ != Screen::Lock) {  // the lock screen: one press opens it, also a dim one
        dirty_ = true;
        return Next::Skip;
    }
    if (lockLate_ && !in_.woke) return Next::Skip;  // on its way to sleep
    if (in_.woke) {
        lateLock("after sleep");
        lock_.setAsleep(false);
        slept_ = true;
        if (settings_.lockScreen && screen_ != Screen::Lock) showLock();
    } else if (in_.home && screen_ == Screen::Install && install_.busy()) {
        install_.askStop();
        dirty_ = true;
        return Next::Skip;
    } else if (in_.home && screen_ == Screen::Phone && phoneFor_ == PhoneFor::Files && share_.busy() && !shareStop_) {
        shareStop_ = true;
        phone_.setNote("A file is on its way. Press HOME again to stop it.");
        dirty_ = true;
        return Next::Skip;
    } else if (in_.home && screen_ != Screen::Lock) {  // HOME: to the home screen, and from there back into the game
        if (screen_ == Screen::Home && !home_.leaveModes() && running_) {
            std::string error;
            if (!p_.resumeApp(error)) home_.setStatus(error, true);
        }
        screen_ = Screen::Home;
        dirty_ = true;
        return Next::Skip;
    }
    if (ui::tapHints(in_)) return Next::Skip;  // a finger is on a label at the bottom

    if (screen_ != Screen::Lock && banner_.shown() && (screen_ == Screen::Home || !banner_.opens())) {
        const auto bannerSays = banner_.handle(in_, p_.nowMs());
        if (bannerSays != ui::Banner::Result::Pass) {
            using T = SettingsScreen::Tab;
            if (bannerSays == ui::Banner::Result::Open)
                openSettings(bannerIsUpdate_ ? T::Updates : bannerKind_ == Notice::Kind::ConsoleUpdate ? T::System : T::Storage);
            dirty_ = true;
            return Next::Skip;
        }
    }
    return Next::Go;
}

void App::whenIdle(uint64_t now) {
    if (sleepAsked_ || lock_.asleep()) return;  // dim until it wakes up
    // Not with a code for a phone on the screen: that is what the user looks at.
    if (idle_.update(now, p_.inFront() && screen_ != Screen::Setup && screen_ != Screen::Phone)) dirty_ = true;
    const auto over = [&](int minutes, uint64_t ms) { return minutes > 0 && ms >= uint64_t(minutes) * p_.minuteMs(); };
    if (!idle_.dimmed() && over(settings_.dimAfter, idle_.time(now))) {
        idle_.dim(now);
        dirty_ = true;
    }
    if (link_.connected() || install_.on()) return;  // the console stays awake for the PC, or for what is installed
    if (screen_ != Screen::Lock) {
        if (!over(settings_.lockAfter, idle_.stageTime(now))) return;
        LOG("idle: lock screen");
        showLock();
        lock_.comeDown(now);
    } else {
        bool awake = false;  // "Stay awake", or both of the console's own timers on Never
        if (sleepFailed_ || updater_.working() || !over(settings_.sleepAfter, idle_.stageTime(now)) || !p_.canSleep() || (p_.getStayAwake(awake) && awake)) return;
        LOG("idle: sleep, battery %d%%", p_.batteryPercent());
        askSleep();
    }
    idle_.nextStage(now);
    dirty_ = true;
}

}  // namespace ltnx
