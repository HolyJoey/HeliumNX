// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "app.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>

#include "core/clock.hpp"
#include "core/fs.hpp"
#include "core/log.hpp"
#include "core/report.hpp"
#include "ui/background.hpp"

namespace ltnx {
namespace {

std::string titleId(uint64_t id) {
    char b[17];
    std::snprintf(b, sizeof b, "%016llX", static_cast<unsigned long long>(id));
    return b;
}
bool hasTitle(const AppEntry& e, uint64_t id) {
    return e.appId == id || std::any_of(e.forwarders.begin(), e.forwarders.end(), [id](const Forwarder& f) { return f.id == id; });
}

}  // namespace


namespace {
constexpr const char* kSameNetwork = "Scan the code with your phone. It has to be on the same network.";
}  // namespace

void App::ensureLayout() {
    if (haveLayout_ || library_.catalog().empty()) return;
    layout_ = defaultStartLayout(library_.catalog());
    haveLayout_ = true;
    LOG("config: made a default Start layout (%zu groups)", layout_.groups.size());
    if (!saveStartLayout(layout_)) LOG("config: could not save start.json");
}

void App::showLock(bool first) {
    if (screen_ != Screen::Lock) lockFrom_ = screen_ == Screen::Quick ? Screen::Home : screen_;
    lock_.open(settings_.motion, screen_ == Screen::Lock ? lock_.boot() : first);
    screen_ = Screen::Lock;
}

void App::askSleep() {
    if (screen_ == Screen::Quick) screen_ = Screen::Home;
    lockLate_ = isHome_ && settings_.lockScreen && screen_ != Screen::Lock;
    if (isHome_ && settings_.lockScreen && !lockLate_) {
        showLock();
        lock_.setAsleep(true);
    }
    sleepAsked_ = true;
    sleepAt_ = p_.nowMs();
}

void App::lateLock(const char* when) {
    if (!std::exchange(lockLate_, false)) return;
    LOG("sleep: lock screen %d ms after it was asked, %s", int(p_.nowMs() - sleepAt_), when);
    showLock();
    lock_.setAsleep(true);
    dirty_ = true;
}

void App::settleHistory() {
    // back after a homebrew: how long was it open?
    if (history_.pendingKey.empty()) return;
    if (history_.pendingOwn) return settleOwn();
    std::vector<FocusEvent> events;
    const uint64_t nowUnix = uint64_t(std::time(nullptr)), in = history_.pendingProgram ? history_.pendingProgram : shape_.programId;
    uint64_t end = nowUnix;
    if (nowUnix > history_.pendingSince && p_.focusEvents(in, history_.pendingSince, events)) {
        const Session session = sessionOf(events, history_.pendingSince, nowUnix);
        // A day at most: a wrong clock must not ruin the total.
        const uint64_t seconds = std::min<uint64_t>(session.seconds, 86400);
        end = session.end;
        auto& item = history_.items[history_.pendingKey];
        item.seconds += seconds;
        if (!history_.pendingUser.empty()) {
            auto& share = item.users[history_.pendingUser];
            share.seconds += seconds, share.last = end;
        }
        history_.hosted[in] += seconds;
        LOG("history: %s was open for %llu s", history_.pendingKey.c_str(), static_cast<unsigned long long>(seconds));
    }
    if (const auto run = history_.runs.find(in); run != history_.runs.end()) run->second.until = std::max(run->second.from, end);
    history_.pendingKey.clear();
    history_.pendingUser.clear();
    saveHistory(history_);
}

// Back after a game or forwarder. The system counts it, but only for everyone when it never asks who plays:
// then HeliumNX notes for whom it was.
void App::settleOwn() {
    const uint64_t now = uint64_t(std::time(nullptr)), since = history_.pendingSince, id = history_.pendingProgram;
    std::vector<FocusEvent> events;
    if (now > since && !history_.pendingUser.empty() && !p_.asksUser(id) && p_.focusEvents(id, since, events) &&
        std::any_of(events.begin(), events.end(), [](const FocusEvent& e) { return e.type == FocusEvent::Type::Launch || e.type == FocusEvent::Type::InFocus; })) {
        const Session session = sessionOf(events, since, now);
        const uint64_t seconds = std::min<uint64_t>(session.seconds, 86400);
        auto& share = history_.items[history_.pendingKey].users[history_.pendingUser];
        share.seconds += seconds, share.last = session.end;
        LOG("history: %s does not ask who plays: %llu s for the user who started it", history_.pendingKey.c_str(), static_cast<unsigned long long>(seconds));
    }
    history_.pendingKey.clear(), history_.pendingUser.clear();
    history_.pendingOwn = false;
    saveHistory(history_);
}

void App::askPlayTimes() {
    const auto before = history_.forwarders;
    std::vector<uint64_t> ids;
    for (const AppEntry& e : library_.catalog())
        if (e.kind == AppEntry::Kind::Game) ids.push_back(e.appId), history_.forwarders.erase(e.appId);
        else for (const Forwarder& f : e.forwarders) history_.forwarders[f.id] = entryKey(e);
    for (const auto& [id, key] : history_.forwarders) ids.push_back(id);
    if (history_.forwarders != before) saveHistory(history_);
    playIds_ = ids;
    playTimes_.ask(std::move(ids));
}

void App::buildUsage() {
    const uint64_t nowUnix = uint64_t(std::time(nullptr));
    std::map<std::string, TileUsage> usage;
    std::map<std::string, std::string> texts;
    std::multimap<std::string, uint64_t> forwarders;
    for (const auto& [id, key] : history_.forwarders) forwarders.emplace(key, id);
    for (const AppEntry& e : library_.catalog()) {
        const std::string key = entryKey(e);
        const auto it = history_.items.find(key);
        TileUsage use;
        if (it != history_.items.end()) use.opens = it->second.count, use.last = it->second.last, use.minutes = it->second.seconds / 60;
        // Games: the system's record. Homebrew: what HeliumNX measured, plus the record of its forwarders.
        const Played* played = nullptr;
        const auto count = [&](uint64_t id) {
            const Played* p = playTimes_.find(id);
            if (!p) return;
            played = p;
            use.minutes += ownMinutes(history_, id, p->minutes), use.last = std::max(use.last, ownLast(history_, id, p->last));
        };
        if (e.kind == AppEntry::Kind::Game) count(e.appId);
        else for (auto [f, end] = forwarders.equal_range(key); f != end; ++f) count(f->second);
        if (it != history_.items.end()) {  // homebrew that was counted too long can take off too much: never less than its users have
            uint64_t users = 0;
            for (const auto& [id, share] : it->second.users) users += share.seconds, use.last = std::max(use.last, share.last);
            use.minutes = std::max(use.minutes, users / 60);
        }
        std::string text;
        if (use.minutes >= 60) text = std::to_string(use.minutes / 60) + tr(" h played");
        else if (use.minutes || (played && e.kind == AppEntry::Kind::Game)) text = std::to_string(use.minutes) + tr(" min played");
        else if (use.opens) text = use.opens == 1 ? tr("Opened once") : tr("Opened ") + std::to_string(use.opens) + " times";
        else if (e.kind == AppEntry::Kind::Game) text = tr("Not played yet");
        if (use.last) text += (text.empty() ? tr("Last ") : tr(", last ")) + relativeTime(use.last, nowUnix);
        if (!text.empty()) texts[key] = std::move(text);
        if (use.last || use.minutes || use.opens) usage[key] = use;
    }
    // Artwork for all of them, what was played last first.
    std::vector<const AppEntry*> order;
    for (const AppEntry& e : library_.catalog()) order.push_back(&e);
    std::stable_sort(order.begin(), order.end(), [&](const AppEntry* a, const AppEntry* b) {
        const auto ua = usage.find(entryKey(*a)), ub = usage.find(entryKey(*b));
        return (ua == usage.end() ? 0 : ua->second.last) > (ub == usage.end() ? 0 : ub->second.last);
    });
    std::vector<ArtStore::Ask> asks;
    asks.reserve(order.size());
    for (const AppEntry* e : order) {
        const std::string key = entryKey(*e);
        const AppLook& l = looks_.get(key);
        asks.push_back({key, e->name, e->kind == AppEntry::Kind::Game || e->appId != 0, l.game, l.gameName});
    }
    art_.want(std::move(asks));
    usageNow_ = usage;
    home_.setUsage(std::move(usage), std::move(texts));
}

void App::saveState() {
    saveUiState(home_.state());
}

void App::saveLayout() {
    if (!saveStartLayout(layout_)) LOG("config: could not save start.json");
}

bool App::addMissing() {
    if (!settings_.addNew) return false;
    const int n = pinMissing(layout_, library_.catalog(), [&](const AppEntry& e) { return looks_.get(entryKey(e)).hidden; });
    if (n) LOG("config: put %d apps on the home screen", n);
    return n > 0;
}

void App::layoutChanged() {
    addMissing();
    saveLayout();
    home_.setData(layout_, library_.catalog());
}

void App::noteApps() {
    if (looks_.note(library_.catalog(), uint64_t(std::time(nullptr))) && !saveLooks(looks_)) LOG("config: could not save apps.json");
}

std::string App::nameOfGame(uint64_t id) {
    for (const AppEntry& e : library_.catalog())
        if (hasTitle(e, id)) return e.name;
    return std::string();
}

void App::tell(std::vector<Notice> more) {
    notices_.insert(notices_.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
}

void App::checkRunning() {
    running_ = p_.runningApp();
    runningKey_.clear(), runningName_.clear();
    if (running_ && !openedKey_.empty()) {
        runningKey_ = openedKey_, runningName_ = openedName_;
    } else if (running_) {
        runningName_ = tr("the open app");
        for (const AppEntry& e : library_.catalog())
            if (hasTitle(e, running_)) runningKey_ = entryKey(e), runningName_ = e.name;
    }
    home_.setRunning(runningKey_);
    quick_.setRunning(runningName_);
    if (runningKey_.empty()) ui::setPausedPicture(p_.nvg(), "", {});
}

// The open app is homebrew, or a forwarder to one: it may have installed something, and stays open.
bool App::canInstall() const {
    if (runningKey_.starts_with("nro:")) return true;
    return std::any_of(library_.catalog().begin(), library_.catalog().end(), [&](const AppEntry& e) { return e.forwarder && entryKey(e) == runningKey_; });
}

void App::cameBack() {
    // the game or homebrew over HeliumNX has ended
    scanAt_ = 0;  // it looks right away
    if (running_) playTimes_.again(running_), userTimes_.again(running_);
    openedKey_.clear(), openedName_.clear();
    fs::cleanLaunchOverrides();
    settleHistory();
    library_.rescan();  // it may have installed something
    newSongs();
    checkRunning();
    home_.setUser(p_.userName(), start_.system.appletMode);  // someone else may have played
}

void App::togglePin(const AppEntry& e) {
    if (isPinned(layout_, e)) unpin(layout_, e);
    else pin(layout_, e);
    LOG("config: %s %s", isPinned(layout_, e) ? "pinned" : "unpinned", entryKey(e).c_str());
    layoutChanged();
}

void App::toGroup(const AppEntry& e, int group, const std::string& newName) {
    moveToGroup(layout_, e, group, newName);
    LOG("config: moved %s to a group", entryKey(e).c_str());
    layoutChanged();
}

void App::openDetails(const AppEntry& e) {
    details_.setLaunchInfo(host_.cores, host_.addressSpace, p_.relaunchBlocker());
    details_.setHidden(looks_.get(entryKey(e)).hidden);
    details_.setPlayText(home_.playText(e));
    std::vector<std::pair<std::string, std::string>> homebrew;
    if (e.kind == AppEntry::Kind::Game && e.forwarder)
        for (const AppEntry& h : library_.catalog())
            if (h.kind == AppEntry::Kind::Homebrew) homebrew.emplace_back(h.nroPath, h.name);
    details_.setHomebrew(std::move(homebrew));
    details_.open(e, options_.get(entryKey(e)), isPinned(layout_, e));
    details_.setSizes(sizesOf(e));
    detailsFrom_ = screen_;
    screen_ = Screen::Details;
}

// How much each forwarder takes, by its ID.
std::map<uint64_t, uint64_t> App::sizesOf(const AppEntry& e) {
    std::map<uint64_t, uint64_t> sizes;
    for (const Forwarder& f : e.forwarders) {
        AppSize s;
        if (console().appSize(titleId(f.id), s)) sizes[f.id] = s.console + s.sd;
    }
    return sizes;
}

// The list of apps was read again while the page is open.
void App::refreshDetails() {
    const std::string key = entryKey(details_.entry());
    for (const AppEntry& now : library_.catalog())
        if (entryKey(now) == key) {
            details_.setEntry(now);
            details_.setSizes(sizesOf(now));
        }
}

void App::deleteForwarder(uint64_t id) {
    std::string error;
    const AppEntry e = details_.entry();
    if (!console().deleteGame(titleId(id), error)) return details_.setStatus(error, true);
    LOG("details: deleted forwarder %s of %s", titleId(id).c_str(), entryKey(e).c_str());
    library_.rescan();
    if (e.kind == AppEntry::Kind::Game) {  // that was all of it
        screen_ = detailsFrom_;
        return setStatus(e.name + tr(" is deleted."), Sound::Notice);
    }
    AppEntry now = e;
    std::erase_if(now.forwarders, [id](const Forwarder& f) { return f.id == id; });
    now.appId = now.forwarders.empty() ? 0 : now.forwarders.front().id;
    details_.setEntry(now);
    LaunchOptions o = options_.get(entryKey(e));
    if (!now.appId && o.viaForwarder) {  // Start goes on without it
        o.viaForwarder = false;
        details_.setOptions(o);
        options_.set(entryKey(e), o);
        if (!saveOptions(options_)) LOG("config: could not save options.json");
    }
    details_.setStatus(tr("The forwarder is deleted. The homebrew is still here."), false);
}

void App::showLink() {
    const std::string text = stopAsked_ ? tr("Press again to stop the copy") : link_.text();
    quick_.setUsbPc(link_.on(), settings_.usbPc);
    home_.setUsbPc(link_.on());
    transfer_.setUsb(link_.on(), stopAsked_ ? tr("A file is being copied. Press again to stop it") : link_.text());
    settingsScreen_.setUsbPc(link_.on(), text, settings_.usbPc);
}

void App::syncLink() {
    // as the settings say
    if (settings_.usbPc != linkWanted_) link_.set(linkWanted_ = settings_.usbPc), linkAt_ = 0;
    showLink();
}

void App::noteLink() {
    if (settings_.usbPc) settings_.usbBoot = start_.bootTime, settings_.usbAfter = int64_t(p_.nowMs() / 1000);
}

void App::toggleLink() {
    if (link_.copying() && !stopAsked_) {  // ask once more
        stopAsked_ = true;
        showLink();
        return;
    }
    stopAsked_ = false;
    link_.set(!link_.on() && !linkAt_);  // or it was about to come back after sleep
    linkAt_ = 0;
    settings_.usbPc = linkWanted_ = link_.on();
    noteLink();
    if (!saveAppSettings(settings_)) LOG("config: could not save settings.json");
    showLink();
}

void App::openTransfer() {
    showLink();
    transfer_.open();
    screen_ = Screen::Transfer;
    dirty_ = true;
}

void App::applySettings(const AppSettings& s) {
    const bool addNow = s.addNew && !settings_.addNew;
    if (s.music != settings_.music) musicRests_ = false;
    settings_ = s;
    noteLink();
    if (addNow) layoutChanged();
    syncLink();
    home_.setSettings(settings_);
    apps_.setShowHidden(settings_.showHidden);
    ui::applyBackground(p_.nvg(), settings_);
    if (!saveAppSettings(settings_)) LOG("config: could not save settings.json");
    p_.setMusic(pickSongs(ours_, mine_, settings_.music, settings_.musicSong), settings_.musicShuffle);
    art_.setEnabled(settings_.art);
    arrange_.setOrder(settings_.tileOrder);
    LOG("config: style %d, background %d, motion %s", settings_.style, settings_.backdrop, settings_.motion ? "on" : "off");
}

// Which songs there are.
void App::readSongs() {
    ours_ = ownSongs(p_.romfsPath("music"));
    mine_ = songsIn(p_.sdRoot() + kMusicFolder);
    std::vector<std::string> names;
    for (const Song& s : pickSongs(ours_, mine_, kMusicAll, {})) names.push_back(s.name);
    settingsScreen_.setSongs(std::move(names), int(mine_.size()));
    p_.setMusic(pickSongs(ours_, mine_, settings_.music, settings_.musicSong), settings_.musicShuffle);
}

// Songs can come from a PC, over Wi-Fi or with the card. The first one of the user makes theirs play, as on the phone page.
void App::newSongs() {
    readSongs();
    const int has = mine_.empty() ? 0 : 1;
    if (has == settings_.ownSongs) return;
    AppSettings s = settings_;
    const bool first = s.ownSongs == 0 && s.music == kMusicOurs;
    s.ownSongs = has;
    if (first) s.music = kMusicMine;
    LOG("music: %zu songs of the user%s", mine_.size(), first ? ", they play now" : "");
    changeMusic(s);
}

void App::changeMusic(const AppSettings& s) {
    dirty_ = true;
    if (start_.first && screen_ == Screen::Setup) {  // nothing is saved before its end: else a start that was broken off has no welcome the next time
        settings_ = s;
        return p_.setMusic(pickSongs(ours_, mine_, s.music, s.musicSong), s.musicShuffle);
    }
    applySettings(s);
    settingsScreen_.setSettings(settings_);
}

// Only in HeliumNX itself, not on the lock screen, and not while a game is open: that has its own, and starts and comes back faster in silence.
void App::playMusic() {
    if (std::string name; songsIn_.takeNew(name)) {
        const bool first = settings_.music == kMusicOff || (settings_.music == kMusicOurs && mine_.empty());
        if (first) {
            AppSettings s = settings_;
            s.music = kMusicMine;
            applySettings(s);
            settingsScreen_.setSettings(settings_);
        }
        newSongs();
        phone_.setNote(tr("Got \xE2\x80\x9C") + name + tr("\xE2\x80\x9D.") + (first ? tr(" Your songs play now.") : ""));
        dirty_ = true;
    }
    const bool on = settings_.music != kMusicOff && !firstFrame_ && !running_ && openedKey_.empty() && p_.inFront() && screen_ != Screen::Lock && !sleepAsked_ && !lock_.asleep() && !musicRests_;
    p_.playMusic(on, float(settings_.musicVolume) / 100);
}

// The bar in Quick settings.
void App::showMusic() {
    const bool off = settings_.music == kMusicOff;
    const size_t songs = pickSongs(ours_, mine_, settings_.music == kMusicOne ? kMusicAll : settings_.music, {}).size();
    const std::string song = off || !songs ? std::string() : settings_.music == kMusicOne ? settings_.musicSong : p_.currentSong();
    const char* state = off ? tr("Off") : !songs ? tr("No songs yet") : musicRests_ ? tr("Paused") : running_ ? tr("Quiet during a game") : tr("Playing");
    if (quick_.setMusic({song.empty() ? tr("Music") : song, state, !off && songs, !musicRests_, songs > 1})) dirty_ = true;
}

void App::toggleMusic() {
    musicRests_ = !musicRests_;
    showMusic();
}

void App::nextSong() {
    musicRests_ = false;
    if (settings_.music != kMusicOne) return p_.nextSong();
    const std::vector<Song> all = pickSongs(ours_, mine_, kMusicAll, {});  // it stays at one song: the next one
    const auto at = std::find_if(all.begin(), all.end(), [&](const Song& s) { return s.name == settings_.musicSong; });
    if (all.empty()) return;
    AppSettings s = settings_;
    s.musicSong = at == all.end() || at + 1 == all.end() ? all.front().name : (at + 1)->name;
    applySettings(s);
}

void App::showUpdates() {
    SettingsScreen::Updates u;
    if (updater_.hasLauncher()) u.launcher = updater_.info().launcher.version;
    u.relaunch = updater_.installed();
    u.notes = updater_.notes();
    u.notesOf = updater_.info().launcher.version;
    if (updater_.state() == Updater::State::Downloading && updater_.updating().empty()) u.busy = tr("Downloading, ") + std::to_string(updater_.percent()) + "%";
    appUpdates_ = updater_.apps(library_.catalog());
    for (const auto& a : appUpdates_) {
        std::string have;
        for (const AppEntry& e : library_.catalog())
            if (e.kind == AppEntry::Kind::Homebrew && e.nroPath == a.path) have = e.version;
        std::string busy;
        if (updater_.updating() == a.path) busy = tr("Downloading, ") + std::to_string(updater_.percent()) + "%";
        u.apps.push_back({a.name, have, a.version, busy, updater_.needsStore(a.path)});
    }
    const std::time_t checked = updater_.info().checked;
    if (updater_.state() == Updater::State::Checking) u.status = tr("Looking\xE2\x80\xA6");
    else if (checked > 0) {
        std::tm tm {};
        localtime_r(&checked, &tm);
        const ClockText clock = clockText(tm, settings_, false);
        u.status = dateText(tm, settings_) + ", " + clock.time + (clock.suffix.empty() ? "" : " " + clock.suffix);
    } else u.status = tr("Never");
    settingsScreen_.setUpdates(std::move(u));
}

void App::lookForUpdates() {
    updater_.check(library_.catalog(), int64_t(std::time(nullptr)), p_.nowMs());
}

void App::openAlbum() {
    screen_ = Screen::Home;  // what shows when it closes
    p_.playMusic(false, 0);  // videos have their own sound; it goes on by itself afterwards
    std::string error;
    if (!p_.openAlbum(error, [this] { icons_.dropAll(); })) home_.setStatus(error, true);
}

void App::openShots() {
    shots_.open(settings_);
    shotsFrom_ = Screen::Settings;
    screen_ = Screen::Shots;
}

void App::shotsToPhone() {
    shots_.open(settings_);
    shotsFrom_ = Screen::Transfer;
    toPhone_ = true;
    transfer_.setNote(tr("Reading your album\xE2\x80\xA6"));
}

void App::shotsRead() {
    const bool here = screen_ == Screen::Transfer;
    if (here && shots_.reading() && !shots_.poll()) return;
    toPhone_ = false;
    if (here) {
        const bool any = !shots_.list().shots.empty() || !shots_.list().videos.empty();
        transfer_.setNote(any ? "" : tr("There are no screenshots or clips yet."));
        if (any) openPhone(PhoneFor::Shots);
    }
    shots_.close();
    dirty_ = true;
}

// The file with the key can be replaced from a PC while HeliumNX runs, and as the HOME menu it never closes.
void App::checkKeyAgain() {
    if (art_.needsKey()) art_.retry();
}

void App::openSettings(SettingsScreen::Tab tab) {
    newSongs();
    checkKeyAgain();
    showUpdates();
    size_t tiles = 0;
    for (const auto& g : layout_.groups) tiles += g.tiles.size();
    settingsScreen_.setSystemStatus(sys_);
    std::vector<std::pair<uint64_t, std::string>> games;
    for (const AppEntry& g : library_.catalog())
        if (g.kind == AppEntry::Kind::Game && !g.forwarder && !isForwarderId(g.appId) && fs::canHostLaunch(g.appId, 4, 39)) games.emplace_back(g.appId, g.name);
    settingsScreen_.setTabs(home_.tabNames());
    settingsScreen_.setHostGames(std::move(games));
    std::map<std::string, std::string> names, folders;
    for (const AppEntry& g : library_.catalog()) {
        const auto name = [&](uint64_t title) {
            char id[17];
            std::snprintf(id, sizeof id, "%016llX", static_cast<unsigned long long>(title));
            names.emplace(id, g.name);
            if (std::string folder = fs::homebrewFolder(g.nroPath); !folder.empty()) folders.emplace(id, std::move(folder));
        };
        if (g.appId) name(g.appId);
        for (const Forwarder& f : g.forwarders) name(f.id);
    }
    settingsScreen_.setGameNames(std::move(names));
    settingsScreen_.setGameFolders(std::move(folders));
    settingsScreen_.setDownloads(sys_.downloads);
    settingsScreen_.open(tab, settings_, start_.system,
                        std::to_string(tiles) + (tiles == 1 ? tr(" app in ") : tr(" apps in ")) + std::to_string(layout_.groups.size()) + (layout_.groups.size() == 1 ? tr(" group") : tr(" groups")));
    if (screen_ != Screen::Settings) settingsFrom_ = screen_ == Screen::Quick ? Screen::Home : screen_;
    screen_ = Screen::Settings;
}

void App::saveLook() {
    AppLook& l = looks_.items[entryKey(lookScreen_.entry())];
    const AppLook& now = lookScreen_.look();
    l.picture = now.picture, l.hero = now.hero, l.cover = now.cover, l.logo = now.logo, l.card = now.card;
    l.game = now.game, l.gameName = now.gameName;
    if (!saveLooks(looks_)) LOG("config: could not save apps.json");
}

void App::gamePicked() {
    // another game on SteamGridDB: the artwork found by itself is of that one now
    saveLook();
    buildUsage();
    art_.refresh(entryKey(lookScreen_.entry()));
}

void App::rename(const AppEntry& e, const std::string& name) {
    const std::string key = entryKey(e);
    looks_.items[key].name = name;
    if (!saveLooks(looks_)) details_.setStatus(tr("Could not save it."), true);
    library_.setNames(looks_.names());
    buildUsage();
    home_.setData(layout_, library_.catalog());
    apps_.setEntries(library_.catalog());
    checkRunning();
    for (const AppEntry& now : library_.catalog())
        if (entryKey(now) == key) details_.setEntry(now);
    const auto it = art_.index().find(key);  // the new name may find what the old one did not
    if (it == art_.index().end() || (!it->second.hero && !it->second.cover && !it->second.logo)) art_.refresh(key);
    LOG("config: %s has %s", key.c_str(), name.empty() ? "its own name" : "another name");
}

void App::openArrange() {
    arrange_.open(layout_, library_.catalog(), home_.selected());
    screen_ = Screen::Arrange;
}

void App::openApps(bool add) {
    apps_.setAddMode(add);
    if (const AppEntry* e = home_.selected()) apps_.select(*e);
    appsFrom_ = add ? Screen::Arrange : Screen::Home;
    screen_ = Screen::Apps;
}

void App::openPlay(bool again) {
    if (!again) play_.setPeople(console().users(), p_.userId());
    screen_ = Screen::Play;
    showPlay(again);
}

// What one user did with an app. What nobody can tell apart (homebrew before 0.9.29, and before 0.9.30 the games
// that never ask who plays) only counts for everyone.
TileUsage App::usageOf(const std::string& key, const AppEntry& e, const std::string& user) const {
    TileUsage use;
    if (const auto it = history_.items.find(key); it != history_.items.end())
        if (const auto share = it->second.users.find(user); share != it->second.users.end())
            use.minutes = share->second.seconds / 60, use.last = share->second.last;
    const auto count = [&](uint64_t id) {
        const Played *p = userTimes_.find(id), *all = playTimes_.find(id);
        if (!p) return;
        // Homebrew that ran in this game may be in the system's number: never more than the game itself has.
        const uint64_t minutes = all ? std::min(p->minutes, ownMinutes(history_, id, all->minutes)) : p->minutes;
        // A game can also say later who plays: the system then has the same time as HeliumNX.
        use.minutes = e.kind == AppEntry::Kind::Game && !e.forwarder ? std::max(use.minutes, minutes) : use.minutes + minutes;
        use.last = std::max(use.last, ownLast(history_, id, p->last));
    };
    if (e.kind == AppEntry::Kind::Game) count(e.appId);
    else
        for (const auto& [id, of] : history_.forwarders)
            if (of == key) count(id);
    return use;
}

void App::resetPlay(const std::string& key) {
    LOG("history: play time of %s reset, it was %llu s", key.c_str(), static_cast<unsigned long long>(history_.items[key].seconds));
    resetPlayTime(history_, key, [this](uint64_t id) {
        const Played* p = playTimes_.find(id);
        return p ? p->minutes : 0;
    });
    if (!saveHistory(history_)) LOG("config: could not save history.json");
    buildUsage();
    fillPlay(true);
}

void App::showPlay(bool again) {
    const std::string user = play_.user();
    if (!user.empty()) userTimes_.ask(playIds_, user);
    fillPlay(again);
}

void App::fillPlay(bool again) {
    const std::string user = play_.user();
    const bool loading = !user.empty() && userTimes_.busy() && userTimes_.user() != user;
    std::vector<PlayScreen::Entry> all;
    for (const AppEntry& e : library_.catalog()) {
        const std::string key = entryKey(e);
        if (looks_.get(key).hidden) continue;
        PlayItem item {key, {}, (e.kind == AppEntry::Kind::Game && !isForwarderId(e.appId)) || !art_.file(key, ArtKind::Hero).empty()};  // homebrew that is a game has artwork
        if (const auto it = usageNow_.find(key); it != usageNow_.end()) item.usage = it->second;
        if (!user.empty() && !loading) {
            item.byOthers = item.usage.last || item.usage.minutes;
            item.usage = usageOf(key, e, user);
        }
        all.push_back({e, std::move(item)});
    }
    play_.open(std::move(all), again, loading);
}

// A page with the log, and the form on GitHub.
PhoneJob App::phoneReport(PhoneScreen::Text& text) const {
    const SystemFacts facts = p_.systemFacts();
    const ReportFacts about {LTNX_VERSION, facts.firmware, facts.atmosphere, isHome_, start_.system.appletMode && !isHome_};
    PhoneJob job = reportJob(p_.sdRoot(), about, log::text(), int64_t(std::time(nullptr)));
    text = {tr("Report a problem"), tr("With a form on GitHub that already knows your versions."),
            {tr(kSameNetwork), tr("Save the log from that page."), tr("Open the form, say what went wrong and add the log.")},
            tr("The log names apps on your console. Nothing is sent before you do it."), std::string(tr("The console is offline. The log: ")) + log::kFile,
            {tr("Scan the code: it opens the form on GitHub."), tr("Say what went wrong and what you did before it."), tr("Add the log from the SD card when you can.")}};
    return job;
}

PhoneJob App::phoneMusic(PhoneScreen::Text& text) {
    PhoneJob job;
    job.kind = PhoneJob::Kind::Music;
    job.music = &songsIn_;
    text = {tr("Music from your phone"), tr("MP3 files, as many as you like."), {tr(kSameNetwork), tr("Choose the songs. They are sent one after the other."), tr("Keep both pages open until they are done.")},
            tr("They go straight to this console, into /config/HeliumNX/music."), ""};
    return job;
}

PhoneJob App::phoneFiles(PhoneScreen::Text& text) {
    PhoneJob job;
    job.kind = PhoneJob::Kind::Files;
    job.share = &share_;
    text = {tr("Files over Wi-Fi"), tr("The SD card in the browser of your phone or PC."), {tr(kSameNetwork), tr("Send and save files, make folders, rename and delete."), tr("Keep this page open until it is done.")},
            tr("Only for who has this address, on your own network, and only while this page is open."), ""};
    return job;
}

// A page that takes a picture, and for the album also gives them.
PhoneJob App::phonePictures(PhoneFor what, PhoneScreen::Text& text) const {
    PhoneJob job;
    job.kind = PhoneJob::Kind::Pictures;
    if (what == PhoneFor::Shots) {
        const Shot* shown = shots_.shown();
        std::vector<std::pair<const Shot*, bool>> all;
        for (const Shot& s : shots_.list().shots) all.emplace_back(&s, false);
        for (const Shot& s : shots_.list().videos) all.emplace_back(&s, true);
        std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first->stamp > b.first->stamp; });
        for (const auto& [s, video] : all) {
            const std::string& t = s->stamp;
            const std::string day = t.substr(0, 4) + "-" + t.substr(4, 2) + "-" + t.substr(6, 2);
            if (s == shown) job.chosen = int(job.files.size());
            job.files.push_back({p_.sdRoot() + s->path, {}, day + "_" + t.substr(8, 6) + (video ? ".mp4" : ".jpg"), day + " " + t.substr(8, 2) + ":" + t.substr(10, 2), video});
        }
    }
    job.sendAs = what == PhoneFor::Art ? trf("the {0} of {1}", tr(lookScreen_.partName()), lookScreen_.entry().name) :
                 what == PhoneFor::Lock ? tr("the background of the lock screen") : tr("the background of HeliumNX");
    job.clear = what == PhoneFor::Art && lookScreen_.wantsClear();
    if (what == PhoneFor::Shots)
        text = {tr("Pictures and your phone"), tr("Save screenshots and videos on your phone, or send a picture back."),
                {tr(kSameNetwork), tr("Save what you like from your album."), tr("Or send a picture: it becomes your background.")}, tr("Only a phone with this address sees them, and only while this page is open."), ""};
    else
        text = {tr("A picture from your phone"), tr("It becomes ") + job.sendAs + ".", {kSameNetwork, tr("Pick a picture or take a photo."), tr("It is on the Switch a moment later.")},
                tr("It goes straight to this console, not over the internet."), ""};
    return job;
}

void App::openPhone(PhoneFor what) {
    phoneFor_ = what;
    PhoneScreen::Text text;
    PhoneJob job = what == PhoneFor::Report ? phoneReport(text) : what == PhoneFor::Music ? phoneMusic(text) : what == PhoneFor::Files ? phoneFiles(text) : phonePictures(what, text);
    std::string direct = what == PhoneFor::Report ? job.form : std::string();
    shareStop_ = false;
    if (what == PhoneFor::Files) p_.keepRunning(true), p_.keepAwake(true);
    phone_.open(std::move(job), std::move(text), std::move(direct));
    screen_ = Screen::Phone;
}

bool App::setBackground(const std::string& name, const std::string& data, bool lock) {
    if (!fs::makeDirs("/config/HeliumNX/backgrounds") || !fs::writeFileAtomic("/config/HeliumNX/backgrounds/" + name, data)) return false;
    AppSettings s = settings_;
    if (lock) s.lockBack = kLockPicture, s.lockPicture = name;
    else s.backdrop = kBackPicture, s.picture = name;
    applySettings(s);
    settingsScreen_.setSettings(settings_);
    settingsScreen_.readPictures();
    return true;
}

void App::pictureCame(const std::string& data) {
    char stamp[32];
    const std::time_t t = std::time(nullptr);
    std::tm tm {};
    localtime_r(&t, &tm);
    std::strftime(stamp, sizeof stamp, "phone-%Y%m%d-%H%M%S", &tm);
    const std::string name = std::string(stamp) + (data.starts_with("\x89PNG") ? ".png" : ".jpg");
    LOG("phone: a picture of %zu KB", data.size() / 1024);
    if (phoneFor_ == PhoneFor::Art) {
        const std::string folder = lookScreen_.folder(), pictures = "/config/HeliumNX/pictures/";
        const bool ok = fs::makeDirs(pictures + folder.substr(0, folder.size() - 1)) && fs::writeFileAtomic(pictures + folder + name, data);
        if (ok) {
            lookScreen_.take(folder + name);
            saveLook();
            lookScreen_.reopen();
            screen_ = Screen::Look;
        } else phone_.setNote(tr("Could not save the picture on the SD card."));
    } else {
        const bool lock = phoneFor_ == PhoneFor::Lock;
        phone_.setNote(!setBackground(name, data, lock) ? tr("Could not save the picture on the SD card.") : lock ? tr("Got it. It is on your lock screen now.") : tr("Got it. It is your background now."));
    }
}

void App::openLook(const AppEntry& e) {
    lookScreen_.open(e, looks_.get(entryKey(e)), settings_.style == kStage);
    lookFrom_ = screen_;
    screen_ = Screen::Look;
}

void App::reloadAll() {
    if (StartLayout l; loadStartLayout(l)) layout_ = std::move(l);
    options_ = loadOptions();
    looks_ = loadLooks();
    library_.setNames(looks_.names());
    buildUsage();
    apps_.setEntries(library_.catalog());
    applySettings(loadAppSettings());
    noteApps();
    layoutChanged();
    openSettings(SettingsScreen::Tab::Backup);
}

void App::setStatus(const std::string& text, Sound s) {
    sound(s);
    if (screen_ == Screen::Home) home_.setStatus(text, true);
    else if (screen_ == Screen::Apps) apps_.setStatus(text, true);
    else if (screen_ == Screen::Settings) settingsScreen_.setNote(text);
    else details_.setStatus(text, true);
}

// Whose launch options the tour shows: a homebrew, else what is selected.
const AppEntry* App::tourApp() const {
    const auto& all = library_.catalog();
    const auto it = std::find_if(all.begin(), all.end(), [](const AppEntry& e) { return e.kind == AppEntry::Kind::Homebrew && e.nroPath != Updater::kOwnFile; });
    return it != all.end() ? &*it : home_.selected();
}

void App::openTour(bool hello) {
    home_.leaveModes();
    home_.setStatus("", false);
    tour_.open(tourApp() != nullptr, hello);
    screen_ = Screen::Tour;
}

bool App::musicKey() {
    if (!(in_.down & BtnY)) return false;
    AppSettings s = settings_;
    if (s.music != kMusicOff) musicBefore_ = std::exchange(s.music, kMusicOff);
    else s.music = musicBefore_;
    LOG("music: %s", s.music == kMusicOff ? "off, with Y" : "on, with Y");
    changeMusic(s);
    if (s.music != kMusicOff) newSongs();
    return true;
}

// The page of this step, as it opens otherwise.
void App::tourMoved() {
    using S = TourScreen::Step;
    if (tour_.step() == S::Launch && tourApp()) openDetails(AppEntry(*tourApp()));
    if (tour_.step() == S::Quick) quick_.setSystemStatus(sys_), quick_.open(settings_, p_.nowMs());
    if (tour_.step() == S::Settings) openSettings(SettingsScreen::Tab::Look);
    screen_ = Screen::Tour;
}

void App::keySaved() {
    // back to where the key was asked for
    AppSettings s = settings_;
    s.art = true;
    applySettings(s);
    art_.retry();
    LOG("artwork: a new key");
    if (setup_.first()) {
        screen_ = Screen::Home;
        if (setup_.wantsTour()) return openTour(false);
        home_.setStatus(tr("Key saved. The artwork comes in by itself."), false);
    } else {
        screen_ = Screen::Settings;
        settingsScreen_.setSettings(settings_);
        settingsScreen_.setNote(tr("Key saved."));
    }
}

}  // namespace ltnx
