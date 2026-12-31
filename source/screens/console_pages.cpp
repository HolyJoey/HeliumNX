// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/console_pages.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <utility>
#include <set>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "core/fs.hpp"
#include "core/watch.hpp"

namespace ltnx {
namespace {

using Kind = ConsoleRow::Kind;
using Do = ConsoleRow::Do;
using V = ConsoleValue;

struct ValueInfo {
    V v;
    const char* name;
    std::vector<const char*> choices;  // empty: a switch, or steps
    int steps = 0;                     // > 0: 0..steps
    const char* note = "";             // told after a change
};

constexpr const char* kTvNote = "Saved. If the TV does not change, dock the console again or restart it.";
constexpr const char* kRestartNote = "Saved. Restart the console to see it everywhere.";

const ValueInfo& info(V v) {
    static const std::vector<ValueInfo> all = {
        {V::Wifi, "Wi-Fi", {}},
        {V::Bluetooth, "Bluetooth", {}},
        {V::Nfc, "NFC (amiibo)", {}},
        {V::Vibration, "Vibration", {}},
        {V::AutoBrightness, "Automatic brightness", {}},
        {V::Brightness, "Brightness", {}, 20},
        {V::TvResolution, "TV resolution", {"Automatic", "1080p", "720p", "480p"}, 0, kTvNote},
        {V::TvRange, "TV colour range (RGB)", {"Automatic", "Full", "Limited"}, 0, kTvNote},
        {V::TvPower, "Turn the TV on and off with the console", {}},
        {V::TvBurnIn, "Reduce screen burn-in", {}},
        {V::SystemTheme, "Colours of Nintendo's own screens", {"Light", "Dark"}, 0, kRestartNote},
        {V::VolumeSpeaker, "Speaker volume", {}, 15},
        {V::VolumeHeadphone, "Headphone volume", {}, 15},
        {V::VolumeTv, "TV volume", {}, 15},
        {V::VolumeBluetooth, "Bluetooth volume", {}, 15},
        {V::TvSound, "TV sound", {"Automatic", "Stereo", "Surround", "Mono"}},
        {V::MuteOnUnplug, "Mute when headphones are unplugged", {}},
        {V::SleepHandheld, "Sleep on the console's screen", {"1 minute", "3 minutes", "5 minutes", "10 minutes", "30 minutes", "Never"}},
        {V::SleepDocked, "Sleep on the TV", {"1 hour", "2 hours", "3 hours", "6 hours", "12 hours", "Never"}},
        {V::SleepMedia, "Sleep during videos and music too", {}},
        {V::WakeOnPower, "Wake when the charger is connected", {}},
        {V::SystemLock, "Nintendo's lock screen after sleep", {}},
        {V::WiredProController, "Pro Controller over USB", {}},
        {V::InternetClock, "Set the clock over the internet", {}},
        {V::BatteryPercent, "Battery percentage in Nintendo's menus", {}},
        {V::AutoUpdate, "Update games automatically", {}},
        {V::NotifyDownloads, "Tell when a download is done", {}},
        {V::NotifyNews, "News messages", {}},
        {V::AlbumOnSd, "Keep screenshots and videos on", {"Console", "SD card"}},
        {V::TouchStylus, "Touch screen", {"Finger", "Stylus"}},
        {V::HeadphoneLimit, "Limit the headphone volume", {}},
    };
    const auto it = std::find_if(all.begin(), all.end(), [v](const ValueInfo& i) { return i.v == v; });
    return it != all.end() ? *it : all.front();
}

std::string areaOf(const std::string& zone) {
    const size_t slash = zone.find('/');
    return slash == std::string::npos ? "Other" : zone.substr(0, slash);
}
std::string readable(std::string zone) {
    std::replace(zone.begin(), zone.end(), '_', ' ');
    return zone;
}
std::string nameOf(const std::vector<NamedId>& list, const std::string& id) {
    for (const auto& i : list)
        if (i.id == id) return i.name;
    return id;
}
std::string armKey(const ConsoleRow& r) { return std::to_string(int(r.act)) + ":" + r.id; }
std::string idText(uint64_t id) {
    char b[17];
    std::snprintf(b, sizeof b, "%016llX", static_cast<unsigned long long>(id));
    return b;
}
bool isForwarder(const std::string& id) { return id.starts_with("05"); }
constexpr const char* kPinNote = "The parental controls PIN is needed for this.";

}  // namespace

std::string sizeText(uint64_t bytes) {
    char b[32];
    if (bytes >= 1'000'000'000ULL) std::snprintf(b, sizeof b, "%.1f GB", double(bytes) / 1e9);
    else if (bytes >= 1'000'000ULL) std::snprintf(b, sizeof b, "%.0f MB", double(bytes) / 1e6);
    else std::snprintf(b, sizeof b, "%.0f KB", double(bytes) / 1e3);
    return b;
}

bool parseClock(const std::string& text, int out[5]) {
    int end = 0;
    if (std::sscanf(text.c_str(), "%4d-%2d-%2d %2d:%2d%n", &out[0], &out[1], &out[2], &out[3], &out[4], &end) != 5 || size_t(end) != text.size()) return false;
    if (out[0] < 2000 || out[0] > 2060 || out[1] < 1 || out[1] > 12 || out[3] < 0 || out[3] > 23 || out[4] < 0 || out[4] > 59) return false;
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (out[0] % 4 == 0 && out[0] % 100 != 0) || out[0] % 400 == 0;
    return out[2] >= 1 && out[2] <= days[out[1] - 1] + (out[1] == 2 && leap ? 1 : 0);
}

bool parseAddress(const std::string& text, uint8_t out[4]) {
    unsigned n[4];
    int end = 0;
    if (std::sscanf(text.c_str(), "%3u.%3u.%3u.%3u%n", &n[0], &n[1], &n[2], &n[3], &end) != 4 || size_t(end) != text.size()) return false;
    for (int i = 0; i < 4; ++i) {
        if (n[i] > 255) return false;
        out[i] = uint8_t(n[i]);
    }
    return n[0] != 0;
}

void ConsolePages::open(ConsolePage page) {
    close();
    page_ = page;
    rebuild();
}

void ConsolePages::rest() {
    if (std::exchange(searching_, false)) c_.searchAudio(false), rebuild();
    c_.rest();
}

void ConsolePages::close() {
    if (searching_) c_.searchAudio(false);
    stop_ = true, lookWaits_ = false;
    folder_ = {};
    c_.leave();
    searching_ = serial_ = scanning_ = scanned_ = false;
    lists_.clear();
    armed_.clear();
    games_.clear();
    nextGame_ = 0;
    refreshAt_ = 0;
}

void ConsolePages::disarm() {
    if (armed_.empty()) return;
    armed_.clear();
    rebuild();
}

std::string ConsolePages::listTitle() const {
    switch (list()) {
        case List::Games: return "Games and apps by size";
        case List::Areas: return "Time zone";
        case List::Cities: return "Time zone: " + readable(area_);
        case List::Languages: return "Language";
        case List::Regions: return "Region";
        case List::Keyboards: return "USB keyboard";
        case List::Person: return nameOfUser();
        case List::PlayTimes: return "Play activity: " + nameOfUser();
        case List::SavedNetworks: return "Saved networks";
        case List::Network: return nameOfNetwork();
        case List::Game: return nameOfGame(game_);
        case List::Sure: return sure_.act == Do::Archive ? "Archive this game?" : sure_.act == Do::DeleteSave ? "Delete this save data?" : "Delete this game?";
        case List::None: break;
    }
    return {};
}

bool ConsolePages::back() {
    if (lists_.empty()) return false;
    lists_.pop_back();
    armed_.clear();
    rebuild();
    return true;
}

void ConsolePages::openList(List l) {
    lists_.push_back(l);
    if (l == List::Games && games_.empty()) loadGames();
}

void ConsolePages::loadGames() {
    games_.clear();
    for (auto& g : c_.installedGames()) {
        const auto it = names_.find(g.id);
        games_.push_back({g.id, it != names_.end() ? it->second : g.name});
    }
    nextGame_ = 0;
}

void ConsolePages::openGame(const std::string& id) {
    game_ = id;
    openList(List::Game);
    lookForFolder();
    rebuild();
}

void ConsolePages::lookForFolder() {
    folder_ = {};
    stop_ = lookWaits_ = true;  // it starts as soon as the one before has given up
    pollFolder();
}

// True: it is known now.
bool ConsolePages::pollFolder() {
    if (!looking() || !folderTask_.done()) return false;
    if (std::exchange(looks_, false) && !lookWaits_) {
        const std::lock_guard lock(folderMutex_);
        folder_ = std::exchange(foundFolder_, {});
        return true;
    }
    lookWaits_ = stop_ = false;
    const auto known = folders_.find(game_);
    looks_ = folderTask_.start([this, game = game_, name = nameOfGame(game_), path = known != folders_.end() ? known->second : std::string()] {
        if (onStart_) onStart_();
        Folder f {game, path, path.empty(), {}, {}, {}};
        if (const std::string added = "/atmosphere/contents/" + game; fs::exists(added + "/romfs")) {
            f.added = added;
            f.addedFacts = fs::lookInFolder(added, {}, stop_);
        }
        if (path.empty()) {
            for (const std::string in : {"/switch", ""}) {
                std::vector<std::string> names;
                bool ok = true;
                for (const auto& e : fs::entriesIn(fs::root() + in + "/", ok))
                    if (e.folder) names.push_back(e.name);
                if (const std::string found = folderNamedAfter(name, names); !found.empty()) {
                    f.path = in + "/" + found;
                    break;
                }
            }
        }
        if (!f.path.empty()) f.facts = fs::lookInFolder(f.path, {}, stop_);
        const std::lock_guard lock(folderMutex_);
        foundFolder_ = std::move(f);
    });
    return false;
}

std::string ConsolePages::nameOfGame(const std::string& id) const {
    if (const auto it = names_.find(id); it != names_.end() && !it->second.empty()) return it->second;
    for (const auto& g : games_)
        if (g.id == id && !g.name.empty()) return g.name;
    return id;
}

const GameDownload* ConsolePages::downloadOf(const std::string& id) const {
    for (const auto& d : downloads_)
        if (idText(d.appId) == id) return &d;
    return nullptr;
}

void ConsolePages::setDownloads(std::vector<GameDownload> downloads) {
    if (downloads == downloads_) return;
    downloads_ = std::move(downloads);
    if (page_ == ConsolePage::Storage && (lists_.empty() || list() == List::Game)) rebuild();
}

bool ConsolePages::takeNote(std::string& note) {
    if (note_.empty()) return false;
    note = std::exchange(note_, {});
    return true;
}

void ConsolePages::valueRow(V v) {
    int now = 0;
    if (!c_.get(v, now)) return;
    const ValueInfo& i = info(v);
    ConsoleRow r;
    r.key = i.name;
    r.act = Do::Value;
    r.arg = int(v);
    if (i.steps) {
        r.kind = Kind::Choice;
        r.value = v == V::Brightness ? std::to_string(now * 100 / i.steps) + "%" : now ? std::to_string(now) + " of " + std::to_string(i.steps) : "Off";
    } else if (i.choices.empty()) {
        r.kind = Kind::Switch;
        r.on = now != 0;
        r.value = r.on ? "On" : "Off";
    } else {
        r.kind = Kind::Choice;
        r.value = now >= 0 && now < int(i.choices.size()) ? i.choices[size_t(now)] : "Something else";
    }
    add(std::move(r));
}

void ConsolePages::showRow(const char* key, SystemScreen s, const std::string& user, const char* value) {
    if (c_.has(s)) add({key, value, Kind::Button, false, 0, Do::Show, int(s), user});
}

void ConsolePages::internet() {
    valueRow(V::Wifi);
    int wifi = 0, bluetooth = 0, nfc = 0;
    if (c_.get(V::Wifi, wifi) && c_.get(V::Bluetooth, bluetooth)) {
        c_.get(V::Nfc, nfc);
        const bool plane = !wifi && !bluetooth && !nfc;
        add({"Airplane mode", plane ? "On" : "Off", Kind::Switch, plane, 0, Do::Airplane, 0, {}, !plane});
    }
    NetworkDetails n;
    if (c_.network(n)) {
        static const char* const kSignal[] = {"very weak", "weak", "good", "strong"};
        std::string how = "Not connected";
        if (n.connected) how = n.wired ? "Cable" : (n.name.empty() ? std::string("Wi-Fi") : n.name) + ", " + kSignal[std::clamp(n.bars, 0, 3)] + " signal";
        add({"Connection", how});
        // Nintendo's screen only comes up for a console that has no connection.
        if (!n.connected) showRow("Choose a network", SystemScreen::Network, {}, "Nintendo's screen");
        if (wifi) add({"Networks nearby", scanning_ ? "Searching\xE2\x80\xA6" : scanned_ ? "Search again" : "Search", Kind::Button, false, 0, Do::FindNetworks});
        if (wifi && scanned_) {
            const auto saved = c_.savedNetworks();
            for (const auto& f : c_.foundNetworks()) {
                const bool known = std::any_of(saved.begin(), saved.end(), [&](const SavedNetwork& s) { return s.name == f.name; });
                std::string what = std::string(kSignal[std::clamp(f.bars, 0, 3)]) + " signal";
                what[0] = char(std::toupper(static_cast<unsigned char>(what[0])));
                if (n.connected && !n.wired && n.name == f.name) what = "Connected";
                else if (!f.usable) what += ", not for the Switch";
                else if (f.name == joining_) what = "Connecting\xE2\x80\xA6";
                else what += known ? ", saved" : f.open ? ", no password" : ", password";
                add({"  " + f.name, what, Kind::Button, false, 0, Do::JoinNetwork, 0, f.name});
            }
        }
        add({"Add a network by name", "Type it", Kind::Button, false, 0, Do::AddNetwork});
        if (n.connected) {
            bool busy = false;
            const std::string said = c_.netTest(busy);
            add({"Connection test", said.empty() ? "Start" : said, Kind::Button, false, 0, Do::NetTest});
            add({"IP address", n.ip});
            if (!n.mask.empty()) add({"Subnet mask", n.mask});
            if (!n.gateway.empty()) add({"Gateway", n.gateway});
            const std::string dns = n.dns2.empty() ? n.dns1 : n.dns1 + ", " + n.dns2;
            if (n.canEdit) {
                add({"DNS", n.autoDns ? "Automatic: " + dns : dns, Kind::Button, false, 0, Do::Dns});
                if (!n.autoDns) add({"Back to automatic DNS", "Set", Kind::Button, false, 0, Do::DnsAuto});
                add({"MTU", std::to_string(n.mtu), Kind::Button, false, 0, Do::Mtu});
                proxyRows({});
            } else if (!dns.empty()) {
                add({"DNS", dns});
            }
        }
    }
    if (const size_t saved = c_.savedNetworks().size()) add({"Saved networks", std::to_string(saved), Kind::Button, false, 0, Do::SavedNetworks});
}

// An empty ID: the network in use.
void ConsolePages::proxyRows(const std::string& network) {
    ProxySettings p;
    if (!c_.proxy(network, p)) return;
    add({"Proxy", p.address.empty() ? "Off" : p.address, Kind::Button, false, 0, Do::Proxy, 0, network});
    add({"Proxy login", p.address.empty() ? "Set the proxy first" : p.user.empty() ? "None" : p.user, Kind::Button, false, 0, Do::ProxyLogin, 0, network});
}

std::string ConsolePages::nameOfNetwork() const {
    for (const auto& n : c_.savedNetworks())
        if (n.id == network_) return n.name;
    return "Saved network";
}

void ConsolePages::bluetooth() {
    valueRow(V::Bluetooth);
    int on = 1;
    if ((c_.get(V::Bluetooth, on) && !on) || !c_.hasBluetoothAudio()) return;
    const auto paired = c_.pairedAudio();
    for (const auto& d : paired) add({d.name, d.connected ? "Connected: disconnect" : "Connect", Kind::Button, false, 0, Do::ConnectAudio, d.connected, d.id});
    add({searching_ ? "Searching for headphones and speakers..." : "Find headphones or speakers", searching_ ? "Stop" : "Search", Kind::Button, false, 0,
         Do::SearchAudio});
    if (searching_)
        for (const auto& d : c_.foundAudio())
            if (std::none_of(paired.begin(), paired.end(), [&](const AudioDevice& p) { return p.id == d.id; }))
                add({d.name.empty() ? "Device without a name" : d.name, "Pair", Kind::Button, false, 0, Do::PairAudio, 0, d.id});
    for (const auto& d : paired) add({"Remove " + d.name, "Remove", Kind::Button, false, 0, Do::RemoveAudio, 0, d.id, true});
}

void ConsolePages::storage() {
    auto bar = [this](const char* name, const StorageSpace& s) {
        if (!s.total) return;
        const uint64_t used = s.total - std::min(s.free, s.total);
        add({name, sizeText(s.free) + " free of " + sizeText(s.total), Kind::Bar, false, float(double(used) / double(s.total))});
    };
    bar("Console", c_.consoleSpace());
    bar("SD card", c_.sdSpace());
    for (const auto& d : downloads_) add({nameOfGame(idText(d.appId)), downloadText(d), Kind::Button, false, 0, Do::Game, 0, idText(d.appId)});
    add({"Games and apps by size", "Show", Kind::Button, false, 0, Do::Games});
    valueRow(V::AlbumOnSd);
}

void ConsolePages::users() {
    for (const auto& u : c_.users()) add({u.name, "Open", Kind::Button, false, 0, Do::Person, 0, u.id});
    showRow("New user", SystemScreen::NewUser, {}, "Add");
}

void ConsolePages::personRows() {
    add({"Play activity", "Show", Kind::Button, false, 0, Do::PlayTimes, 0, user_});
    showRow("Profile and friends", SystemScreen::UserPage, user_);
    showRow("Name", SystemScreen::UserName, user_, "Change");
    showRow("Picture", SystemScreen::UserPicture, user_, "Change");
    showRow("Nintendo Account", SystemScreen::UserLink, user_, "Link");
}

std::string ConsolePages::nameOfUser() const {
    for (const auto& u : c_.users())
        if (u.id == user_) return u.name;
    return {};
}

std::string ConsolePages::listIntro() const {
    switch (list()) {
        case List::None: return {};
        case List::Games: return "Largest first. Pick one to move, archive or delete it.";
        case List::Game: return "Its space, updates and save data. A port can keep files outside the app itself.";
        case List::Sure: return "Nothing happens until you choose.";
        case List::Person: return "Everything but the play activity opens Nintendo's own screens.";
        case List::PlayTimes: return "Most played first.";
        case List::SavedNetworks: return "Pick one to set its proxy or to forget it.";
        case List::Network: return "Also works before the console is connected to it.";
        default: return "Pick one.";
    }
}

void ConsolePages::playRows() {
    struct Played {
        std::string name;
        uint64_t minutes, last;
    };
    std::vector<Played> all;
    for (const auto& g : games_) {
        uint64_t minutes = 0, last = 0;
        if (c_.userPlay(user_, g.id, minutes, last)) all.push_back({nameOfGame(g.id), minutes, last});
    }
    std::stable_sort(all.begin(), all.end(), [](const Played& a, const Played& b) { return a.minutes > b.minutes; });
    const uint64_t now = uint64_t(std::time(nullptr));
    for (const auto& p : all) {
        std::string t = p.minutes >= 60 ? std::to_string(p.minutes / 60) + " h" : std::to_string(p.minutes) + " min";
        if (p.last) t += ", last " + relativeTime(p.last, now);
        add({p.name, t});
    }
    if (all.empty()) add({"Nothing played yet", ""});
}

void ConsolePages::gameRows() {
    if (moving_) {  // the console is busy with it: no questions about it now
        add({"Moving it\xE2\x80\xA6", "Leave HeliumNX open"});
        return;
    }
    AppSize s;
    const bool known = c_.appSize(game_, s), here = s.console + s.sd > 0;
    if (s.console) add({"The app itself, on the console", sizeText(s.console)});
    if (s.sd) add({"The app itself, on the SD card", sizeText(s.sd)});
    const auto size = [](const fs::FolderFacts& f) { return (f.known ? "" : "more than ") + sizeText(f.bytes); };
    if (hasFolder() && !folder_.added.empty()) add({"Its files or mods in /atmosphere/contents", size(folder_.addedFacts)});
    if (hasFolder() && !folder_.path.empty()) add({(folder_.named ? "Folder with its name: " : "Its folder: ") + folder_.path, size(folder_.facts)});
    if (looking()) add({"Files outside the app", "Looking\xE2\x80\xA6"});
    if (known && !here) add({"On this console", "No: a game card, or archived"});
    if (const GameDownload* d = downloadOf(game_)) {
        const bool paused = d->state != GameDownload::State::Running;
        add({downloadText(*d), paused ? "Go on" : "Pause", Kind::Button, false, 0, Do::PauseDownload, !paused, game_});
    } else if (!isForwarder(game_)) {
        add({here && c_.needsUpdate(game_) ? "It needs an update to start" : "Look for an update", asking_ ? "Asking\xE2\x80\xA6" : "Ask Nintendo", Kind::Button, false, 0, Do::AskUpdate, 0, game_, true});
    }
    if (s.console && c_.canMove(game_, true)) add({"Move it to the SD card", "Move", Kind::Button, false, 0, Do::Move, 1, game_, true});
    if (s.sd && c_.canMove(game_, false)) add({"Move it to the console", "Move", Kind::Button, false, 0, Do::Move, 0, game_, true});
    for (const auto& save : c_.saves(game_))
        add({"Save data: " + save.whose, sizeText(save.bytes) + ", delete", Kind::Button, false, 0, Do::Sure, int(Do::DeleteSave), save.id});
    if (here && !isForwarder(game_)) add({"Archive it (keeps the icon and the save data)", "Archive", Kind::Button, false, 0, Do::Sure, int(Do::Archive), game_});
    add({"Delete it (keeps the save data)", "Delete", Kind::Button, false, 0, Do::Sure, int(Do::Delete), game_});
}

void ConsolePages::sureRows() {
    add({nameOfGame(game_), ""});
    if (sure_.act == Do::DeleteSave) add({"All progress in it is lost. There is no way back.", ""});
    else add({"To play it again it has to be downloaded or installed again.", ""});
    if (sure_.act == Do::Delete && hasFolder())
        for (const std::string* stays : {&folder_.added, &folder_.path})
            if (!stays->empty()) add({*stays + " stays on the SD card.", ""});
    add({"Keep it", "Back", Kind::Button, false, 0, Do::Keep});  // the first one that can be picked
    add({sure_.act == Do::Archive ? "Archive it" : "Delete it", sure_.act == Do::Archive ? "Archive" : "Delete", Kind::Button, false, 0, sure_.act, 0, sure_.id});
}

void ConsolePages::listRows() {
    const List list_ = list();
    if (list_ == List::Game) return gameRows();
    if (list_ == List::Sure) return sureRows();
    if (list_ == List::Person) return personRows();
    if (list_ == List::PlayTimes) return playRows();
    if (list_ == List::SavedNetworks) {
        for (const auto& n : c_.savedNetworks()) add({n.name, "Open", Kind::Button, false, 0, Do::Network, 0, n.id});
        if (rows_.empty()) add({"No saved networks", ""});
        return;
    }
    if (list_ == List::Network) {
        proxyRows(network_);
        add({"Forget this network", "Forget", Kind::Button, false, 0, Do::Forget, 0, network_, true});
        return;
    }
    if (list_ == List::Keyboards) {
        const std::string now = c_.facts().keyboard;
        for (const auto& k : c_.keyboards()) add({k.name, k.id == now ? "Now" : "Use", Kind::Button, false, 0, Do::Keyboard, 0, k.id});
        return;
    }
    if (list_ == List::Games) {
        std::vector<const Game*> order;
        order.reserve(games_.size());
        for (const auto& g : games_) order.push_back(&g);
        std::stable_sort(order.begin(), order.end(), [](const Game* a, const Game* b) { return a->console + a->sd > b->console + b->sd; });
        for (const Game* g : order) {
            std::string where = g->known ? g->console && g->sd ? "console and SD card, " : g->console ? "console, " : g->sd ? "SD card, " : "" : "";
            where += !g->known ? "..." : g->console + g->sd ? sizeText(g->console + g->sd) : "Not on this console";
            add({g->name.empty() ? g->id : g->name, where, Kind::Button, false, 0, Do::Game, 0, g->id});
        }
        if (games_.empty()) add({"No games found", ""});
    } else if (list_ == List::Areas || list_ == List::Cities) {
        const std::string now = c_.facts().timeZone;
        std::set<std::string> seen;
        for (const auto& z : c_.timeZones()) {
            const std::string area = areaOf(z);
            if (list_ == List::Areas) {
                if (seen.insert(area).second) add({readable(area), area == areaOf(now) ? "Now" : "", Kind::Button, false, 0, Do::TimeArea, 0, area});
            } else if (area == area_) {
                add({readable(area == "Other" ? z : z.substr(area.size() + 1)), z == now ? "Now" : "", Kind::Button, false, 0, Do::TimeCity, 0, z});
            }
        }
    } else {
        const bool lang = list_ == List::Languages;
        const ConsoleFacts f = c_.facts();
        for (const auto& l : lang ? c_.languages() : c_.regions()) {
            const bool now = l.id == (lang ? f.language : f.region);
            add({l.name, now ? "Now" : "Use", Kind::Button, false, 0, lang ? Do::Language : Do::Region, 0, l.id, !now});
        }
    }
}

void ConsolePages::rebuild() {
    rows_.clear();
    if (!lists_.empty()) {
        listRows();
    } else {
        switch (page_) {
            case ConsolePage::Internet: internet(); break;
            case ConsolePage::Bluetooth: bluetooth(); break;
            case ConsolePage::Controllers:
                showRow("Pair, change order or grip", SystemScreen::Controllers);
                showRow("Change the buttons", SystemScreen::ButtonMapping);
                showRow("Update controllers", SystemScreen::ControllerUpdate);
                valueRow(V::Vibration);
                valueRow(V::WiredProController);
                valueRow(V::Nfc);
                for (const auto& p : c_.pads()) add({p.name + ", " + p.how, "Blink its light", Kind::Button, false, 0, Do::Blink, 0, p.id});
                break;
            case ConsolePage::Screen:
                for (V v : {V::Brightness, V::AutoBrightness, V::TouchStylus, V::SystemTheme, V::TvResolution, V::TvRange, V::TvPower, V::TvBurnIn}) valueRow(v);
                break;
            case ConsolePage::Sound:
                for (V v : {V::VolumeSpeaker, V::VolumeHeadphone, V::VolumeBluetooth, V::VolumeTv, V::TvSound, V::MuteOnUnplug, V::HeadphoneLimit}) valueRow(v);
                break;
            case ConsolePage::Sleep:
                for (V v : {V::SleepHandheld, V::SleepDocked, V::SleepMedia, V::WakeOnPower, V::SystemLock}) valueRow(v);
                break;
            case ConsolePage::Storage: storage(); break;
            case ConsolePage::Users: users(); break;
            case ConsolePage::Time: {
                valueRow(V::InternetClock);
                int automatic = 0;
                const bool known = c_.get(V::InternetClock, automatic);
                if (known && !automatic) add({"Date and time", "Set", Kind::Button, false, 0, Do::SetClock});
                bool busy = false;
                const std::string said = c_.timeSync(busy);
                add({"Sync with a time server", said.empty() ? "Sync now" : said, Kind::Button, false, 0, Do::SyncClock});
                const std::string zone = c_.facts().timeZone;
                if (!zone.empty()) add({"Time zone", readable(zone), Kind::Button, false, 0, Do::TimeAreas});
                break;
            }
            case ConsolePage::System: {
                const ConsoleFacts f = c_.facts();
                if (!f.name.empty()) add({"Console name", f.name, Kind::Button, false, 0, Do::ConsoleName});
                if (!f.language.empty()) add({"Language", nameOf(c_.languages(), f.language), Kind::Button, false, 0, Do::Languages});
                if (!f.region.empty()) add({"Region", nameOf(c_.regions(), f.region), Kind::Button, false, 0, Do::Regions});
                if (!f.keyboard.empty()) add({"USB keyboard", nameOf(c_.keyboards(), f.keyboard), Kind::Button, false, 0, Do::Keyboards});
                for (V v : {V::AutoUpdate, V::NotifyDownloads, V::NotifyNews, V::BatteryPercent}) valueRow(v);
                if (!f.serial.empty()) add({"Serial number", serial_ ? f.serial : "Show", Kind::Button, false, 0, Do::Serial});
                showRow("Nintendo's user agreement", SystemScreen::Agreement);
                break;
            }
        }
    }
    for (auto& r : rows_)
        if (r.confirm && armKey(r) == armed_) r.value = "Confirm";
}

std::string ConsolePages::press(size_t index, int dir) {
    if (index >= rows_.size()) return {};
    const ConsoleRow r = rows_[index];  // rebuild() replaces them
    if (r.confirm && armed_ != armKey(r)) {
        armed_ = armKey(r);
        rebuild();
        switch (r.act) {
            case Do::Forget: return "The console forgets this network and its password.";
            case Do::Language: return "The whole console changes to this language after a restart.";
            case Do::Airplane: return "Wi-Fi, Bluetooth and NFC go off. Wireless controllers disconnect too.";
            case Do::AskUpdate: return "This asks Nintendo's servers. Do not do it on a console that has to stay away from them.";
            case Do::Move: return "It can take a while. HeliumNX has to stay open until it is done.";
            case Do::Region: return "Some games and the eShop look at the region. It changes after a restart.";
            default: return "It has to be paired again to use it.";
        }
    }
    armed_.clear();
    std::string note = change(r, dir);
    rebuild();
    return note;
}

std::string ConsolePages::change(const ConsoleRow& r, int dir) {
    constexpr const char* kRefused = "The console refused this change.";
    std::string text;
    switch (r.act) {
        case Do::None: return {};
        case Do::Value: {
            const V v = V(r.arg);
            const ValueInfo& i = info(v);
            int now = 0;
            if (!c_.get(v, now)) return kRefused;
            int to = now ? 0 : 1;
            if (i.steps) to = std::clamp(now + dir, 0, i.steps);
            else if (const int n = int(i.choices.size())) to = now < 0 || now >= n ? 0 : (now + dir + n) % n;
            if (to == now) return {};
            if (v == V::HeadphoneLimit && !to && !c_.checkPin()) return kPinNote;
            return c_.set(v, to) ? i.note : kRefused;
        }
        case Do::Forget:
            if (!c_.forgetNetwork(r.id)) return kRefused;
            lists_.pop_back();  // its page
            return "Forgotten.";
        case Do::Network:
            network_ = r.id;
            openList(List::Network);
            return {};
        case Do::AddNetwork: {
            std::string password;
            if (!c_.keyboard("Name of the Wi-Fi network", "", 32, text) || text.empty()) return {};
            if (!c_.keyboard("Password (leave empty if it has none)", "", 63, password)) return {};
            if (!password.empty() && password.size() < 8) return "A Wi-Fi password has at least 8 characters.";
            return c_.addNetwork(text, password, nullptr) ? "Saved. The console joins it by itself when it is near." : kRefused;
        }
        case Do::FindNetworks:
            if (scanning_) return {};
            if (!c_.startScan()) return "The console did not start a search.";
            scanning_ = true, scanned_ = false;
            return {};
        case Do::JoinNetwork: {
            const auto all = c_.foundNetworks();
            const auto f = std::find_if(all.begin(), all.end(), [&](const FoundNetwork& n) { return n.name == r.id; });
            if (f == all.end()) return {};
            NetworkDetails n;
            if (c_.network(n) && n.connected && !n.wired && n.name == f->name) return "The console uses this network now.";
            if (!f->usable) return "The console cannot use this kind of network.";
            if (!joining_.empty()) return "One moment, the console is still busy with " + joining_ + ".";
            for (const auto& s : c_.savedNetworks())
                if (s.name == f->name) return joinSaved(f->name);
            std::string password;
            if (!f->open) {
                if (!c_.keyboard("Password of " + f->name, "", 63, password) || password.empty()) return {};
                if (password.size() < 8) return "A Wi-Fi password has at least 8 characters.";
            }
            if (!c_.addNetwork(f->name, password, &*f)) return kRefused;
            return joinSaved(f->name);
        }
        case Do::Dns: {
            NetworkDetails n;
            c_.network(n);
            std::string second;
            uint8_t a[4];
            if (!c_.keyboard("First DNS address, like 1.1.1.1", n.dns1, 15, text)) return {};
            if (!parseAddress(text, a)) return "That is not an address like 1.1.1.1.";
            if (!c_.keyboard("Second DNS address (may be empty)", n.dns2, 15, second)) return {};
            if (!second.empty() && !parseAddress(second, a)) return "That is not an address like 1.1.1.1.";
            return c_.setDns(text, second) ? "Saved. Turn Wi-Fi off and on to use it." : kRefused;
        }
        case Do::DnsAuto: return c_.setDns("", "") ? "Saved. Turn Wi-Fi off and on to use it." : kRefused;
        case Do::Mtu: {
            if (!c_.keyboard("MTU, 576 to 1500", r.value, 4, text)) return {};
            const int mtu = std::atoi(text.c_str());
            if (mtu < 576 || mtu > 1500) return "The MTU has to be between 576 and 1500.";
            return c_.setMtu(mtu) ? "Saved. Turn Wi-Fi off and on to use it." : kRefused;
        }
        case Do::Airplane: return airplane(!r.on);
        case Do::NetTest:
            c_.startNetTest();
            testing_ = true;
            return {};
        case Do::Proxy: {
            ProxySettings p;
            c_.proxy(r.id, p);
            if (!c_.keyboard("Proxy as server:port (empty: off)", p.address, 90, text)) return {};
            if (text.empty()) return c_.setProxy(r.id, "", 0) ? "Saved. Turn Wi-Fi off and on to use it." : kRefused;
            const size_t colon = text.rfind(':');
            const int port = colon == std::string::npos ? 0 : std::atoi(text.c_str() + colon + 1);
            if (!colon || port < 1 || port > 65535 || text.find(' ') != std::string::npos) return "Write it like 192.168.1.5:8080.";
            return c_.setProxy(r.id, text.substr(0, colon), port) ? "Saved. Turn Wi-Fi off and on to use it." : kRefused;
        }
        case Do::ProxyLogin: {
            ProxySettings p;
            c_.proxy(r.id, p);
            if (p.address.empty()) return "Set the proxy above first, then its user name and password.";
            std::string password;
            constexpr size_t kMax = ConsoleSettings::kProxyText;
            if (!c_.keyboard("User name for the proxy (empty: no login)", p.user, kMax, text)) return {};
            if (!text.empty() && !c_.keyboard("Password for the proxy", "", kMax, password)) return {};
            if (text.size() > kMax || password.size() > kMax) return "The console takes at most 31 characters here, fewer with accents.";
            return c_.setProxyLogin(r.id, text, password) ? "Saved. Turn Wi-Fi off and on to use it." : kRefused;
        }
        case Do::Keyboards: openList(List::Keyboards); return {};
        case Do::Keyboard:
            lists_.clear();
            return c_.setKeyboard(r.id) ? "Saved." : kRefused;
        case Do::Person:
            user_ = r.id;
            openList(List::Person);
            return {};
        case Do::SavedNetworks: openList(List::SavedNetworks); return {};
        case Do::PlayTimes:
            if (games_.empty()) loadGames();
            openList(List::PlayTimes);
            return {};
        case Do::Game:
            game_ = r.id;
            openList(List::Game);
            lookForFolder();
            return {};
        case Do::AskUpdate:
            if (asking_) return {};
            if (!c_.askUpdate(r.id, text)) return text;
            asking_ = true;
            return {};
        case Do::PauseDownload: return c_.pauseDownload(r.id, r.arg != 0) ? "The console does it in a moment." : kRefused;
        case Do::Move:
            if (!c_.startMove(r.id, r.arg != 0, text)) return text;
            moving_ = true;
            return {};
        case Do::Sure:
            sure_ = r;
            sure_.act = Do(r.arg);
            openList(List::Sure);
            return {};
        case Do::Keep: lists_.pop_back(); return {};
        case Do::Archive:
        case Do::Delete:
        case Do::DeleteSave: return remove(r);
        case Do::SearchAudio:
            if (!c_.searchAudio(!searching_)) return kRefused;
            searching_ = !searching_;
            return searching_ ? "Put the headphones or speaker in pairing mode." : "";
        case Do::ConnectAudio: return c_.connectAudio(r.id, !r.arg) ? (r.arg ? "Disconnected." : "Connecting...") : kRefused;
        case Do::PairAudio:
            c_.searchAudio(false);
            searching_ = false;
            return c_.connectAudio(r.id, true) ? "Pairing..." : kRefused;
        case Do::RemoveAudio: return c_.removeAudio(r.id) ? "Removed." : kRefused;
        case Do::Blink: return c_.blinkPad(r.id) ? "Its HOME button light blinks. A left Joy-Con has none." : "This controller has no light to blink.";
        case Do::Show: return c_.show(SystemScreen(r.arg), r.id, text) ? "" : text;
        case Do::Games: openList(List::Games); return {};
        case Do::SetClock: {
            if (!c_.checkPin()) return kPinNote;
            const std::time_t t = std::time(nullptr);
            std::tm tm {};
            localtime_r(&t, &tm);
            char now[32];
            std::strftime(now, sizeof now, "%Y-%m-%d %H:%M", &tm);
            int n[5];
            if (!c_.keyboard("Date and time: year-month-day hour:minute", now, 16, text)) return {};
            if (!parseClock(text, n)) return "Write it like 2026-12-31 18:30.";
            return c_.setClock(n[0], n[1], n[2], n[3], n[4]) ? "The clock is set." : kRefused;
        }
        case Do::SyncClock:
            if (!c_.checkPin()) return kPinNote;
            c_.startTimeSync(false);
            syncing_ = true;
            return {};
        case Do::TimeAreas: openList(List::Areas); return {};
        case Do::TimeArea:
            area_ = r.id;
            openList(List::Cities);
            return {};
        case Do::TimeCity:
            if (!c_.setTimeZone(r.id)) return kRefused;
            lists_.clear();
            return "Saved.";
        case Do::ConsoleName:
            if (!c_.keyboard("Name of this console", r.value, 20, text) || text.empty()) return {};
            return c_.setConsoleName(text) ? "" : kRefused;
        case Do::Languages: openList(List::Languages); return {};
        case Do::Regions: openList(List::Regions); return {};
        case Do::Language:
        case Do::Region:
            lists_.clear();
            if (!r.confirm) return {};  // the one in use
            if (r.act == Do::Region && !c_.checkPin()) return kPinNote;
            return (r.act == Do::Language ? c_.setLanguage(r.id) : c_.setRegion(r.id)) ? "Saved. It changes after a restart." : kRefused;
        case Do::Serial: serial_ = !serial_; return {};
    }
    return {};
}

std::string ConsolePages::remove(const ConsoleRow& r) {
    std::string error;
    if (!c_.checkPin()) return kPinNote;
    lists_.pop_back();  // the question
    if (r.act == Do::DeleteSave) return c_.deleteSave(game_, r.id, error) ? "The save data is gone." : error;
    if (!(r.act == Do::Archive ? c_.archiveGame(r.id, error) : c_.deleteGame(r.id, error))) return error;
    changed_ = true;
    if (r.act == Do::Delete) lists_.pop_back();  // its page
    std::erase_if(games_, [&](const Game& g) { return r.act == Do::Delete && g.id == r.id; });
    nextGame_ = 0;  // the sizes again
    return r.act == Do::Archive ? "Archived. Its save data is still here." : "Deleted. Its save data is still here.";
}

// The console has no switch of its own for this that programs can reach: the three together.
std::string ConsolePages::airplane(bool on) {
    int now = 0;
    bool good = true;
    const auto turn = [&](V v, bool& was) {
        if (!c_.get(v, now)) return;
        if (on) was = now != 0;
        if (on ? now != 0 : was) good = c_.set(v, !on) && good;
    };
    if (!on && !planeWifi_ && !planeBluetooth_ && !planeNfc_) planeWifi_ = planeBluetooth_ = planeNfc_ = true;
    turn(V::Wifi, planeWifi_);
    turn(V::Nfc, planeNfc_);
    turn(V::Bluetooth, planeBluetooth_);
    return !good ? "The console refused a part of it." : on ? "Airplane mode is on." : "Wireless is on again.";
}

std::string ConsolePages::joinSaved(const std::string& name) {
    for (const auto& s : c_.savedNetworks())
        if (s.name == name && c_.joinNetwork(s.id)) {
            joining_ = name;
            return "Connecting to " + name + "\xE2\x80\xA6";
        }
    return "It is saved, but the console did not go to it now. It joins it by itself when it has no other connection.";
}

// What goes on after the page was left. Asked for its answer, so that the console lets go of it.
void ConsolePages::follow() {
    using W = ConsoleSettings::Work;
    if (!joining_.empty() && c_.joining() != W::Busy) joining_.clear();
    if (std::string text; asking_ && c_.updateAnswer(text) != W::Busy) asking_ = false;
}

bool ConsolePages::tick(uint64_t now) {
    std::string text;
    if (pollFolder() && list() == List::Game) {
        rebuild();
        return true;
    }
    using W = ConsoleSettings::Work;
    if (!joining_.empty()) {
        if (const W w = c_.joining(); w != W::Busy) {
            const std::string name = std::exchange(joining_, {});
            if (page_ == ConsolePage::Internet) {
                note_ = w == W::Done ? "Connected to " + name + "." : name + " did not work. If the password is wrong, forget it under Saved networks and pick it again.";
                if (list() == List::None) rebuild();
                return true;
            }
        }
    }
    if (moving_) {
        const W w = c_.moving(text);
        if (w == W::Busy) return false;
        moving_ = false, changed_ = true;
        note_ = w == W::Failed ? text : "Moved.";
        nextGame_ = 0;
        rebuild();
        return true;
    }
    if (asking_) {
        const W w = c_.updateAnswer(text);
        if (w == W::Busy) return false;
        asking_ = false;
        note_ = text;
        rebuild();
        return true;
    }
    if (scanning_ && page_ == ConsolePage::Internet && !c_.scanning()) {
        scanning_ = false, scanned_ = true;
        if (c_.foundNetworks().empty()) note_ = "No networks found.";
        if (list() == List::None) rebuild();
        return true;
    }
    if (testing_ && list() == List::None && page_ == ConsolePage::Internet) {
        c_.netTest(testing_);
        if (!testing_) {
            rebuild();
            return true;
        }
    }
    if (syncing_ && list() == List::None && page_ == ConsolePage::Time) {
        c_.timeSync(syncing_);
        if (!syncing_) {
            rebuild();
            return true;
        }
    }
    if (working()) {  // one game a frame: the page stays smooth
        Game& g = games_[nextGame_++];
        AppSize s;
        g.known = true;
        if (c_.appSize(g.id, s)) g.console = s.console, g.sd = s.sd;
        if (nextGame_ % 8 && nextGame_ < games_.size()) return false;
        rebuild();
        return true;
    }
    // Things that change by themselves: the connection, devices, controllers.
    if (!lists_.empty() || page_ == ConsolePage::Storage || page_ == ConsolePage::Time || now < refreshAt_) return false;
    const bool first = refreshAt_ == 0;
    refreshAt_ = now + (page_ == ConsolePage::Sound ? 100 : 1500);  // the volume buttons
    if (first) return false;
    const auto before = rows_;
    rebuild();
    return !std::equal(before.begin(), before.end(), rows_.begin(), rows_.end(),
                       [](const ConsoleRow& a, const ConsoleRow& b) { return a.key == b.key && a.value == b.value; });
}

}  // namespace ltnx
