// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/config.hpp"


#include <cctype>
#include <cstdio>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <ctime>
#include <set>

#include "core/fs.hpp"
#include "core/json.hpp"
#include "core/log.hpp"
#include "core/sounds.hpp"

namespace ltnx {
using json::str;

namespace {

constexpr const char* kStartPath = "/config/HeliumNX/start.json";
constexpr const char* kStatePath = "/config/HeliumNX/state.json";
constexpr const char* kOptionsPath = "/config/HeliumNX/options.json";
constexpr const char* kSettingsPath = "/config/HeliumNX/settings.json";

// Old or hand-written files may use {"nro": ...} or {"game": ...}.
std::string tileKey(yyjson_val* t) {
    if (yyjson_val* k = yyjson_obj_get(t, "key")) return str(k);
    if (yyjson_val* n = yyjson_obj_get(t, "nro")) return nroKey(str(n));
    if (yyjson_val* g = yyjson_obj_get(t, "game")) {
        uint64_t id = std::strtoull(str(g).c_str(), nullptr, 16);
        return id ? gameKey(id) : "";
    }
    return "";
}

}  // namespace

bool parseStartLayout(std::string_view json, StartLayout& out) {
    const json::Doc doc(json);
    if (!doc) return false;
    yyjson_val* root = doc.root();
    bool ok = yyjson_is_obj(root);
    StartLayout l;
    if (ok) {
        if (yyjson_val* v = yyjson_obj_get(root, "version")) l.version = int(yyjson_get_int(v));
        yyjson_val* groups = yyjson_obj_get(root, "groups");
        ok = yyjson_is_arr(groups);
        size_t gi, gmax;
        yyjson_val* g;
        if (ok) yyjson_arr_foreach(groups, gi, gmax, g) {
            if (!yyjson_is_obj(g)) continue;
            TileGroup group;
            group.name = str(yyjson_obj_get(g, "name"));
            size_t ti, tmax;
            yyjson_val* t;
            yyjson_val* tiles = yyjson_obj_get(g, "tiles");
            if (yyjson_is_arr(tiles)) yyjson_arr_foreach(tiles, ti, tmax, t) {
                if (!yyjson_is_obj(t)) continue;
                TileRef ref;
                ref.key = tileKey(t);
                if (ref.key.empty() || ref.key.starts_with("builtin:")) continue;  // very old layouts had tiles of their own
                group.tiles.push_back(std::move(ref));
            }
            if (!group.tiles.empty()) l.groups.push_back(std::move(group));
        }
        yyjson_val* removed = yyjson_obj_get(root, "removed");
        yyjson_val* key;
        if (yyjson_is_arr(removed)) yyjson_arr_foreach(removed, gi, gmax, key)
            if (yyjson_is_str(key)) l.removed.push_back(str(key));
    }
    if (ok) out = std::move(l);
    return ok;
}

std::string serializeStartLayout(const StartLayout& l) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "version", l.version);
    yyjson_mut_val* groups = yyjson_mut_obj_add_arr(doc, root, "groups");
    for (const auto& g : l.groups) {
        yyjson_mut_val* go = yyjson_mut_arr_add_obj(doc, groups);
        yyjson_mut_obj_add_strcpy(doc, go, "name", g.name.c_str());
        yyjson_mut_val* tiles = yyjson_mut_obj_add_arr(doc, go, "tiles");
        for (const auto& t : g.tiles) {
            yyjson_mut_val* to = yyjson_mut_arr_add_obj(doc, tiles);
            yyjson_mut_obj_add_strcpy(doc, to, "key", t.key.c_str());
        }
    }
    yyjson_mut_val* removed = yyjson_mut_obj_add_arr(doc, root, "removed");
    for (const auto& key : l.removed) yyjson_mut_arr_add_strcpy(doc, removed, key.c_str());
    return json::finish(doc, YYJSON_WRITE_PRETTY_TWO_SPACES);
}

StartLayout defaultStartLayout(const std::vector<AppEntry>& catalog) {
    StartLayout l;
    TileGroup games {"Games", {}}, homebrew {"Homebrew", {}};

    std::vector<const AppEntry*> ports, recent, other;
    for (const auto& e : catalog) {
        if (e.kind == AppEntry::Kind::Homebrew) (e.appId ? ports : other).push_back(&e);
        else recent.push_back(&e);
    }
    std::stable_sort(recent.begin(), recent.end(), [](auto* a, auto* b) { return a->rank < b->rank; });

    std::vector<const AppEntry*> g = ports;
    g.insert(g.end(), recent.begin(), recent.end());
    for (const auto* e : g) games.tiles.push_back({entryKey(*e)});
    for (const auto* e : other) homebrew.tiles.push_back({entryKey(*e)});

    if (!games.tiles.empty()) l.groups.push_back(std::move(games));
    if (!homebrew.tiles.empty()) l.groups.push_back(std::move(homebrew));
    return l;
}

const std::vector<std::string>& musicModes() {
    static const std::vector<std::string> all {"Off", "HeliumNX songs", "My songs", "All songs", "One song"};
    return all;
}

const std::vector<std::string>& launchStyles() {
    static const std::vector<std::string> all {"Black bars", "Full picture", "From the cover", "Zoom", "Off"};
    return all;
}

bool parseAppSettings(std::string_view json, AppSettings& out) {
    const json::Doc doc(json);
    if (!doc) return false;
    yyjson_val* root = doc.root();
    bool ok = yyjson_is_obj(root);
    if (ok) {
        if (yyjson_val* v = yyjson_obj_get(root, "motion"); yyjson_is_bool(v)) out.motion = yyjson_get_bool(v);
        uint8_t r, g, b;
        if (yyjson_val* v = yyjson_obj_get(root, "background"); yyjson_is_str(v) && parseHexColour(yyjson_get_str(v), r, g, b))
            out.background = yyjson_get_str(v);
        auto pictureName = [&](const char* key, std::string& to) {
            yyjson_val* v = yyjson_obj_get(root, key);
            if (!yyjson_is_str(v)) return;
            const std::string name = yyjson_get_str(v);
            // A bare file name only: never a path out of the backgrounds folder.
            if (name.find('/') == std::string::npos && name.find('\\') == std::string::npos && name != "." && name != "..")
                to = name;
        };
        if (yyjson_val* v = yyjson_obj_get(root, "tileOrder"); yyjson_is_int(v)) {
            const int64_t i = yyjson_get_sint(v);
            if (i >= 0 && i < int64_t(tileOrders().size())) out.tileOrder = int(i);
        }
        auto flag = [&](const char* key, bool& to) {
            if (yyjson_val* v = yyjson_obj_get(root, key); yyjson_is_bool(v)) to = yyjson_get_bool(v);
        };
        if (yyjson_val* v = yyjson_obj_get(root, "startTab"); yyjson_get_len(v) > 0) out.startTab = yyjson_get_str(v);
        flag("clock12", out.clock12);
        flag("clockSeconds", out.clockSeconds);
        flag("monthFirst", out.monthFirst);
        flag("fahrenheit", out.fahrenheit);
        if (yyjson_obj_get(root, "recent") && out.startTab == "Recent") out.startTab = "Games";  // up to 0.9.24 there was a tab with what was played last
        flag("art", out.art);
        flag("pictureBlur", out.pictureBlur);
        auto choice = [&](const char* key, const std::vector<std::string>& names, int& to) {
            yyjson_val* v = yyjson_obj_get(root, key);
            if (yyjson_is_int(v) && yyjson_get_sint(v) >= 0 && yyjson_get_sint(v) < int64_t(names.size())) to = int(yyjson_get_sint(v));
        };
        choice("style", homeStyles(), out.style);
        choice("backdrop", backdrops(), out.backdrop);
        choice("dim", dims(), out.dim);
        choice("lockBack", lockBacks(), out.lockBack);
        flag("lockBlur", out.lockBlur);
        pictureName("lockPicture", out.lockPicture);
        flag("showHidden", out.showHidden);
        flag("addNew", out.addNew);
        flag("updates", out.updates);
        const auto minutes = [&](const char* key, int& to) {
            yyjson_val* v = yyjson_obj_get(root, key);
            const auto& all = idleMinutes();
            if (yyjson_is_int(v) && std::find(all.begin(), all.end(), yyjson_get_sint(v)) != all.end()) to = int(yyjson_get_sint(v));
        };
        minutes("dimAfter", out.dimAfter);
        minutes("lockAfter", out.lockAfter);
        minutes("sleepAfter", out.sleepAfter);
        flag("wifiRests", out.wifiRests);
        flag("usbPc", out.usbPc);
        if (yyjson_val* v = yyjson_obj_get(root, "usbBoot"); yyjson_is_int(v)) out.usbBoot = yyjson_get_sint(v);
        if (yyjson_val* v = yyjson_obj_get(root, "usbAfter"); yyjson_is_int(v)) out.usbAfter = yyjson_get_sint(v);
        flag("frameTap", out.frameTap);
        flag("checkClock", out.checkClock);
        flag("sounds", out.sounds);
        if (yyjson_val* v = yyjson_obj_get(root, "launchStyle"); yyjson_is_str(v)) {
            const auto& all = launchStyles();
            if (const auto it = std::find(all.begin(), all.end(), yyjson_get_str(v)); it != all.end()) out.launchStyle = int(it - all.begin());
        }
        if (yyjson_val* v = yyjson_obj_get(root, "soundStyle"); yyjson_is_str(v)) {  // by name: the list can grow
            const auto& all = soundStyles();
            if (const auto it = std::find(all.begin(), all.end(), yyjson_get_str(v)); it != all.end()) out.soundStyle = int(it - all.begin());
        }
        if (yyjson_val* v = yyjson_obj_get(root, "soundVolume"); yyjson_is_int(v)) {
            const auto& all = soundVolumes();
            if (std::find(all.begin(), all.end(), yyjson_get_sint(v)) != all.end()) out.soundVolume = int(yyjson_get_sint(v));
        }
        if (yyjson_val* v = yyjson_obj_get(root, "musicVolume"); yyjson_is_int(v)) {
            const auto& all = soundVolumes();
            if (std::find(all.begin(), all.end(), yyjson_get_sint(v)) != all.end()) out.musicVolume = int(yyjson_get_sint(v));
        }
        if (yyjson_val* v = yyjson_obj_get(root, "music"); yyjson_is_str(v)) {
            const auto& all = musicModes();
            if (const auto it = std::find(all.begin(), all.end(), yyjson_get_str(v)); it != all.end()) out.music = int(it - all.begin());
        }
        if (yyjson_val* v = yyjson_obj_get(root, "ownSongs"); yyjson_is_bool(v)) out.ownSongs = yyjson_get_bool(v) ? 1 : 0;
        if (yyjson_val* v = yyjson_obj_get(root, "musicSong"); yyjson_is_str(v)) out.musicSong = yyjson_get_str(v);
        flag("musicShuffle", out.musicShuffle);
        if (yyjson_val* v = yyjson_obj_get(root, "hostGame"); yyjson_is_str(v)) out.hostGame = std::strtoull(yyjson_get_str(v), nullptr, 16);
        pictureName("picture", out.picture);
        if (out.picture.starts_with("photo:")) {  // there were built-in wallpapers once
            out.picture.clear();
            if (out.backdrop == kBackPicture) out.backdrop = kBackAuto;
        }
        // Up to 0.9.3 this was "lockScreen", off unless someone turned it on: that "off" was nobody's choice.
        if (yyjson_val* v = yyjson_obj_get(root, "lockAtStart"); yyjson_is_bool(v)) out.lockScreen = yyjson_get_bool(v);
        if (yyjson_val* v = yyjson_obj_get(root, "unlockedBoot"); yyjson_is_int(v)) out.unlockedBoot = yyjson_get_sint(v);
        if (yyjson_val* v = yyjson_obj_get(root, "unlockedAfter"); yyjson_is_int(v)) out.unlockedAfter = yyjson_get_sint(v);
        if (yyjson_val* v = yyjson_obj_get(root, "savedHandheldSleep"); yyjson_is_int(v)) out.savedHandheldSleep = int(yyjson_get_sint(v));
        if (yyjson_val* v = yyjson_obj_get(root, "savedConsoleSleep"); yyjson_is_int(v)) out.savedConsoleSleep = int(yyjson_get_sint(v));
    }
    return ok;
}

std::string serializeAppSettings(const AppSettings& s) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "version", 1);
    yyjson_mut_obj_add_bool(doc, root, "motion", s.motion);
    yyjson_mut_obj_add_int(doc, root, "style", s.style);
    yyjson_mut_obj_add_int(doc, root, "backdrop", s.backdrop);
    yyjson_mut_obj_add_int(doc, root, "dim", s.dim);
    yyjson_mut_obj_add_bool(doc, root, "art", s.art);
    yyjson_mut_obj_add_bool(doc, root, "pictureBlur", s.pictureBlur);
    yyjson_mut_obj_add_str(doc, root, "background", s.background.c_str());  // s outlives the write
    yyjson_mut_obj_add_str(doc, root, "picture", s.picture.c_str());
    yyjson_mut_obj_add_int(doc, root, "lockBack", s.lockBack);
    yyjson_mut_obj_add_bool(doc, root, "lockBlur", s.lockBlur);
    yyjson_mut_obj_add_str(doc, root, "lockPicture", s.lockPicture.c_str());
    yyjson_mut_obj_add_str(doc, root, "startTab", s.startTab.c_str());
    yyjson_mut_obj_add_int(doc, root, "tileOrder", s.tileOrder);
    yyjson_mut_obj_add_bool(doc, root, "lockAtStart", s.lockScreen);
    yyjson_mut_obj_add_bool(doc, root, "clock12", s.clock12);
    yyjson_mut_obj_add_bool(doc, root, "clockSeconds", s.clockSeconds);
    yyjson_mut_obj_add_bool(doc, root, "monthFirst", s.monthFirst);
    yyjson_mut_obj_add_bool(doc, root, "fahrenheit", s.fahrenheit);
    yyjson_mut_obj_add_bool(doc, root, "addNew", s.addNew);
    yyjson_mut_obj_add_bool(doc, root, "updates", s.updates);
    yyjson_mut_obj_add_int(doc, root, "dimAfter", s.dimAfter);
    yyjson_mut_obj_add_int(doc, root, "lockAfter", s.lockAfter);
    yyjson_mut_obj_add_int(doc, root, "sleepAfter", s.sleepAfter);
    yyjson_mut_obj_add_bool(doc, root, "wifiRests", s.wifiRests);
    yyjson_mut_obj_add_bool(doc, root, "showHidden", s.showHidden);
    yyjson_mut_obj_add_bool(doc, root, "usbPc", s.usbPc);
    if (s.usbPc) yyjson_mut_obj_add_sint(doc, root, "usbBoot", s.usbBoot), yyjson_mut_obj_add_sint(doc, root, "usbAfter", s.usbAfter);
    yyjson_mut_obj_add_bool(doc, root, "frameTap", s.frameTap);
    if (s.checkClock) yyjson_mut_obj_add_true(doc, root, "checkClock");
    yyjson_mut_obj_add_bool(doc, root, "sounds", s.sounds);
    yyjson_mut_obj_add_str(doc, root, "launchStyle", launchStyles()[size_t(s.launchStyle)].c_str());
    yyjson_mut_obj_add_str(doc, root, "soundStyle", soundStyles()[size_t(s.soundStyle)].c_str());
    yyjson_mut_obj_add_int(doc, root, "soundVolume", s.soundVolume);
    yyjson_mut_obj_add_str(doc, root, "music", musicModes()[size_t(s.music)].c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "musicSong", s.musicSong.c_str());
    yyjson_mut_obj_add_bool(doc, root, "musicShuffle", s.musicShuffle);
    yyjson_mut_obj_add_int(doc, root, "musicVolume", s.musicVolume);
    if (s.ownSongs >= 0) yyjson_mut_obj_add_bool(doc, root, "ownSongs", s.ownSongs == 1);
    if (s.hostGame) {
        char id[17];
        std::snprintf(id, sizeof id, "%016llX", static_cast<unsigned long long>(s.hostGame));
        yyjson_mut_obj_add_strcpy(doc, root, "hostGame", id);
    }
    if (s.unlockedBoot) yyjson_mut_obj_add_sint(doc, root, "unlockedBoot", s.unlockedBoot);
    if (s.unlockedAfter) yyjson_mut_obj_add_sint(doc, root, "unlockedAfter", s.unlockedAfter);
    if (s.savedHandheldSleep >= 0) yyjson_mut_obj_add_int(doc, root, "savedHandheldSleep", s.savedHandheldSleep);
    if (s.savedConsoleSleep >= 0) yyjson_mut_obj_add_int(doc, root, "savedConsoleSleep", s.savedConsoleSleep);
    return json::finish(doc, YYJSON_WRITE_PRETTY_TWO_SPACES);
}

AppSettings loadAppSettings() {
    AppSettings s;
    std::string text;
    if (fs::readFile(kSettingsPath, text) || fs::readFile(std::string(kSettingsPath) + ".tmp", text))
        if (!parseAppSettings(text, s)) {
            LOG("config: settings.json is broken, kept as settings.json.bak");
            fs::renameFile(kSettingsPath, std::string(kSettingsPath) + ".bak");
        }
    return s;
}

bool isNewBoot(int64_t notedBoot, int64_t notedAfter, int64_t bootTime, int64_t onFor) {
    return std::llabs(bootTime - notedBoot) > 60 || onFor < notedAfter;  // the clock may be set a little in between
}

bool saveAppSettings(const AppSettings& s) {
    std::string text = serializeAppSettings(s);
    return !text.empty() && fs::makeDirs("/config/HeliumNX") && fs::writeFileAtomic(kSettingsPath, text);
}

const std::vector<std::string>& backgroundColours() {
    static const std::vector<std::string> k {
        "#0c0e13", "#171a22", "#1b2440", "#03343b", "#1d1d1d", "#180052", "#2d004e", "#4e0038", "#4e0000", "#2e1700", "#004a00",
        "#004d60", "#001e4e", "#1b58b8", "#00aaaa", "#15992a", "#83ba1f", "#d39d09", "#e56c19",
        "#b81b1b", "#b81b6c", "#691bb8", "#696969",
    };
    return k;
}

bool parseHexColour(const std::string& text, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (text.size() != 7 || text[0] != '#') return false;
    for (size_t i = 1; i < 7; ++i)
        if (!std::isxdigit(static_cast<unsigned char>(text[i]))) return false;
    const unsigned long v = std::strtoul(text.c_str() + 1, nullptr, 16);
    r = uint8_t(v >> 16), g = uint8_t(v >> 8), b = uint8_t(v);
    return true;
}

namespace {
constexpr const char* kHistoryPath = "/config/HeliumNX/history.json";
}

bool parseHistory(std::string_view json, HistoryStore& out) {
    const json::Doc doc(json);
    if (!doc) return false;
    yyjson_val* apps = yyjson_obj_get(doc.root(), "apps");
    const bool ok = yyjson_is_obj(apps);
    if (ok) {
        HistoryStore h;
        size_t idx, max;
        yyjson_val *k, *v;
        yyjson_obj_foreach(apps, idx, max, k, v) {
            LaunchRecord r;
            if (yyjson_val* c = yyjson_obj_get(v, "count"); yyjson_is_int(c)) r.count = std::max(0, int(yyjson_get_int(c)));
            if (yyjson_val* l = yyjson_obj_get(v, "last"); yyjson_is_int(l)) r.last = uint64_t(yyjson_get_sint(l));
            if (yyjson_val* s = yyjson_obj_get(v, "seconds"); yyjson_is_int(s)) r.seconds = uint64_t(std::max<int64_t>(0, yyjson_get_sint(s)));
            size_t n, users;
            yyjson_val *id, *share;
            yyjson_obj_foreach(yyjson_obj_get(v, "users"), n, users, id, share) {
                const auto part = [&](size_t i) { return uint64_t(std::max<int64_t>(0, yyjson_get_sint(yyjson_arr_get(share, i)))); };
                r.users[yyjson_get_str(id)] = {part(0), part(1)};
            }
            if (r.count > 0 || r.seconds > 0) h.items[yyjson_get_str(k)] = r;
        }
        yyjson_val* root = doc.root();
        if (yyjson_val* hosted = yyjson_obj_get(root, "hosted"); yyjson_is_obj(hosted)) {
            yyjson_obj_foreach(hosted, idx, max, k, v) {
                const uint64_t id = std::strtoull(yyjson_get_str(k), nullptr, 16);
                if (id && yyjson_is_int(v)) h.hosted[id] = uint64_t(std::max<int64_t>(0, yyjson_get_sint(v)));
            }
        }
        if (yyjson_val* runs = yyjson_obj_get(root, "runs"); yyjson_is_obj(runs)) {
            yyjson_obj_foreach(runs, idx, max, k, v) {
                const uint64_t id = std::strtoull(yyjson_get_str(k), nullptr, 16);
                const auto time = [&](size_t i) { return uint64_t(std::max<int64_t>(0, yyjson_get_sint(yyjson_arr_get(v, i)))); };
                if (id && yyjson_is_arr(v)) h.runs[id] = {time(0), time(1), time(2)};
            }
        }
        if (yyjson_val* forwarders = yyjson_obj_get(root, "forwarders"); yyjson_is_obj(forwarders)) {
            yyjson_obj_foreach(forwarders, idx, max, k, v) {
                const uint64_t id = std::strtoull(yyjson_get_str(k), nullptr, 16);
                if (id && yyjson_is_str(v)) h.forwarders[id] = yyjson_get_str(v);
            }
        }
        yyjson_val* key = yyjson_obj_get(root, "running");
        // By another name: a HeliumNX before 0.9.30 would count it as homebrew.
        if (!key) key = yyjson_obj_get(root, "playing"), h.pendingOwn = yyjson_is_str(key);
        yyjson_val* since = yyjson_obj_get(root, "runningSince");
        if (yyjson_is_str(key) && yyjson_is_int(since)) {
            h.pendingKey = yyjson_get_str(key);
            h.pendingSince = uint64_t(yyjson_get_sint(since));
            if (yyjson_val* user = yyjson_obj_get(root, "runningUser"); yyjson_is_str(user)) h.pendingUser = yyjson_get_str(user);
            if (yyjson_val* in = yyjson_obj_get(root, "runningIn"); yyjson_is_str(in))
                h.pendingProgram = std::strtoull(yyjson_get_str(in), nullptr, 16);
        }
        out = std::move(h);
    }
    return ok;
}

Session sessionOf(const std::vector<FocusEvent>& events, uint64_t start, uint64_t now) {
    using T = FocusEvent::Type;
    uint64_t total = 0, from = start, exited = 0;
    bool focused = true, asleep = false;
    for (const auto& e : events) {
        if (e.time < start || e.time > now) continue;
        if (exited && e.time - exited > 60) break;  // a later session
        const bool counted = focused && !asleep;
        if (e.type == T::Sleep || e.type == T::Wake) {
            asleep = e.type == T::Sleep;
        } else {
            focused = e.type == T::Launch || e.type == T::InFocus;
            exited = e.type == T::Exit ? e.time : focused ? 0 : exited;
        }
        const bool counts = focused && !asleep;
        if (counted && !counts) total += e.time - from;
        if (!counted && counts) from = e.time;
    }
    if (focused && !asleep && now > from) total += now - from;
    return {total, exited ? exited : now};
}

std::string serializeHistory(const HistoryStore& h) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "version", 1);
    yyjson_mut_val* apps = yyjson_mut_obj_add_obj(doc, root, "apps");
    for (const auto& [key, r] : h.items) {
        yyjson_mut_val* v = yyjson_mut_obj_add_obj(doc, apps, key.c_str());  // the key outlives the write
        yyjson_mut_obj_add_int(doc, v, "count", r.count);
        yyjson_mut_obj_add_int(doc, v, "last", int64_t(r.last));
        if (r.seconds) yyjson_mut_obj_add_int(doc, v, "seconds", int64_t(r.seconds));
        if (r.users.empty()) continue;
        yyjson_mut_val* users = yyjson_mut_obj_add_obj(doc, v, "users");
        for (const auto& [id, share] : r.users) {
            const std::array<int64_t, 2> both {int64_t(share.seconds), int64_t(share.last)};
            yyjson_mut_obj_add(users, yyjson_mut_str(doc, id.c_str()), yyjson_mut_arr_with_sint64(doc, both.data(), both.size()));
        }
    }
    if (!h.hosted.empty()) {
        yyjson_mut_val* hosted = yyjson_mut_obj_add_obj(doc, root, "hosted");
        for (const auto& [id, seconds] : h.hosted) {
            char hex[17];
            std::snprintf(hex, sizeof hex, "%016llX", static_cast<unsigned long long>(id));
            yyjson_mut_obj_add(hosted, yyjson_mut_strcpy(doc, hex), yyjson_mut_sint(doc, int64_t(seconds)));
        }
    }
    if (!h.runs.empty()) {
        yyjson_mut_val* runs = yyjson_mut_obj_add_obj(doc, root, "runs");
        for (const auto& [id, run] : h.runs) {
            char hex[17];
            std::snprintf(hex, sizeof hex, "%016llX", static_cast<unsigned long long>(id));
            const std::array<int64_t, 3> times {int64_t(run.from), int64_t(run.until), int64_t(run.before)};
            yyjson_mut_obj_add(runs, yyjson_mut_strcpy(doc, hex), yyjson_mut_arr_with_sint64(doc, times.data(), times.size()));
        }
    }
    if (!h.forwarders.empty()) {
        yyjson_mut_val* forwarders = yyjson_mut_obj_add_obj(doc, root, "forwarders");
        for (const auto& [id, key] : h.forwarders) {
            char hex[17];
            std::snprintf(hex, sizeof hex, "%016llX", static_cast<unsigned long long>(id));
            yyjson_mut_obj_add(forwarders, yyjson_mut_strcpy(doc, hex), yyjson_mut_str(doc, key.c_str()));
        }
    }
    if (!h.pendingKey.empty()) {
        yyjson_mut_obj_add_str(doc, root, h.pendingOwn ? "playing" : "running", h.pendingKey.c_str());
        yyjson_mut_obj_add_int(doc, root, "runningSince", int64_t(h.pendingSince));
        if (!h.pendingUser.empty()) yyjson_mut_obj_add_str(doc, root, "runningUser", h.pendingUser.c_str());
        char in[17];
        std::snprintf(in, sizeof in, "%016llX", static_cast<unsigned long long>(h.pendingProgram));
        yyjson_mut_obj_add_strcpy(doc, root, "runningIn", in);
    }
    return json::finish(doc, YYJSON_WRITE_PRETTY);
}

HistoryStore loadHistory() {
    HistoryStore h;
    std::string text;
    if (fs::readFile(kHistoryPath, text) || fs::readFile(std::string(kHistoryPath) + ".tmp", text))
        if (!parseHistory(text, h)) {
            LOG("config: history.json is broken, kept as history.json.bak");
            fs::renameFile(kHistoryPath, std::string(kHistoryPath) + ".bak");
        }
    return h;
}

bool saveHistory(const HistoryStore& h) {
    std::string text = serializeHistory(h);
    return !text.empty() && fs::makeDirs("/config/HeliumNX") && fs::writeFileAtomic(kHistoryPath, text);
}

std::string relativeTime(uint64_t then, uint64_t now) {
    if (!then) return "";
    const uint64_t d = now > then ? now - then : 0;
    char buf[32];
    if (d < 120) return "just now";
    if (d < 3600) std::snprintf(buf, sizeof buf, "%d min ago", int(d / 60));
    else if (d < 86400) std::snprintf(buf, sizeof buf, "%d h ago", int(d / 3600));
    else if (d < 2 * uint64_t(86400)) return "yesterday";
    else if (d < 7 * uint64_t(86400)) std::snprintf(buf, sizeof buf, "%d days ago", int(d / 86400));
    else {
        std::time_t t = std::time_t(then);
        std::tm tm {};
        localtime_r(&t, &tm);
        std::strftime(buf, sizeof buf, "%e %b", &tm);
        return buf[0] == ' ' ? std::string(buf + 1) : std::string(buf);
    }
    return buf;
}

namespace {
constexpr const char* kHostPath = "/config/HeliumNX/launch/host.json";
}

bool isBackFromLaunch(const HostShape& h, uint64_t programId, int cores, int addressSpace) {
    return h.relaunched && h.launchedIn == programId && h.launchedCores == cores && h.launchedAddressSpace == addressSpace;
}

ProcessNeeds needsOf(const LaunchOptions& o, const HostShape& host) {
    return {o.cores ? o.cores : host.cores, o.addressSpace ? o.addressSpace : host.addressSpace};
}

StartMode startModeOf(const LaunchOptions& o, const AppEntry& e) {
    if (!o.changesStart()) return o.viaForwarder && e.kind == AppEntry::Kind::Homebrew && e.appId ? StartMode::Forwarder : StartMode::Normal;
    const LaunchOptions full = withStartMode(o, StartMode::FullPower, e);
    return o.args.empty() && o.cores == full.cores && o.addressSpace == full.addressSpace ? StartMode::FullPower : StartMode::Custom;
}

LaunchOptions withStartMode(LaunchOptions o, StartMode mode, const AppEntry& e) {
    o.viaForwarder = mode == StartMode::Forwarder;
    if (mode == StartMode::Custom) return o;
    o.args.clear();
    o.cores = o.addressSpace = 0;
    if (mode == StartMode::FullPower) {
        o.cores = 4;
        // An installed game keeps its own address space: another one mostly breaks it.
        if (e.kind == AppEntry::Kind::Homebrew || e.forwarder) o.addressSpace = 39;
    }
    return o;
}

const char* startModeName(StartMode mode) {
    static constexpr const char* kNames[] = {"Normal", "Full power", "Forwarder", "Custom"};
    return kNames[size_t(mode)];
}

uint64_t ownMinutes(const HistoryStore& h, uint64_t appId, uint64_t minutes) {
    const auto it = h.hosted.find(appId);
    return it == h.hosted.end() ? minutes : minutes - std::min(minutes, it->second / 60);
}

void resetPlayTime(HistoryStore& h, const std::string& key, const std::function<uint64_t(uint64_t id)>& systemMinutes) {
    if (const auto it = h.items.find(key); it != h.items.end()) it->second.seconds = 0, it->second.users.clear();
    // What homebrew had too much was also taken off from the game it ran in: never more than the system counted there.
    for (auto& [id, seconds] : h.hosted)
        if (const uint64_t all = systemMinutes(id)) seconds = std::min(seconds, all * 60);
    // The system keeps the time of a forwarder: from now on that part is taken off.
    for (const auto& [id, of] : h.forwarders)
        if (const uint64_t all = of == key ? systemMinutes(id) : 0) h.hosted[id] = all * 60;
}

// open: the homebrew of its newest run has not ended yet.
static uint64_t lastWithout(const HistoryStore& h, uint64_t appId, uint64_t last, bool open) {
    if (const auto it = h.runs.find(appId); it != h.runs.end()) {
        const auto& run = it->second;
        // The system writes the end down a moment later than HeliumNX sees it.
        return last >= run.from && (open || last <= run.until + 10) ? run.before : last;
    }
    if (!h.hosted.count(appId)) return last;
    // Homebrew ran in it before HeliumNX wrote down when: only a time long after the last of them is surely its own.
    uint64_t newest = 0;
    for (const auto& [key, r] : h.items)
        if (key.starts_with("nro:")) newest = std::max(newest, r.last);
    return last > newest + 86400 ? last : 0;
}

uint64_t ownLast(const HistoryStore& h, uint64_t appId, uint64_t last) {
    return lastWithout(h, appId, last, !h.pendingKey.empty() && !h.pendingOwn && h.pendingProgram == appId);
}

void noteRun(HistoryStore& h, uint64_t appId, uint64_t now, uint64_t last) {
    if (!appId) return;
    const uint64_t before = lastWithout(h, appId, last, false);  // first: a new entry would change the answer
    h.runs[appId] = {now, now, before};
}

bool parseHostShape(std::string_view json, HostShape& out) {
    const json::Doc doc(json);
    if (!doc) return false;
    yyjson_val* root = doc.root();
    bool ok = yyjson_is_obj(root);
    if (ok) {
        HostShape h;
        if (yyjson_val* v = yyjson_obj_get(root, "programId"); yyjson_is_str(v))
            h.programId = std::strtoull(yyjson_get_str(v), nullptr, 16);
        if (yyjson_val* v = yyjson_obj_get(root, "cores"); yyjson_is_int(v)) h.cores = yyjson_get_int(v) == 4 ? 4 : 3;
        if (yyjson_val* v = yyjson_obj_get(root, "addressSpace"); yyjson_is_int(v)) {
            const int a = yyjson_get_int(v);
            h.addressSpace = a == 32 || a == 36 ? a : 39;
        }
        if (yyjson_val* v = yyjson_obj_get(root, "relaunched"); yyjson_is_bool(v)) h.relaunched = yyjson_get_bool(v);
        if (yyjson_val* v = yyjson_obj_get(root, "launchedIn"); yyjson_is_str(v))
            h.launchedIn = std::strtoull(yyjson_get_str(v), nullptr, 16);
        if (yyjson_val* v = yyjson_obj_get(root, "launchedCores"); yyjson_is_int(v)) h.launchedCores = yyjson_get_int(v) == 4 ? 4 : 3;
        if (yyjson_val* v = yyjson_obj_get(root, "launchedAddressSpace"); yyjson_is_int(v)) {
            const int a = yyjson_get_int(v);
            h.launchedAddressSpace = a == 32 || a == 36 ? a : 39;
        }
        out = h;
    }
    return ok;
}

std::string serializeHostShape(const HostShape& h) {
    char id[17];
    std::snprintf(id, sizeof id, "%016llX", static_cast<unsigned long long>(h.programId));
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "version", 1);
    yyjson_mut_obj_add_str(doc, root, "programId", id);
    yyjson_mut_obj_add_int(doc, root, "cores", h.cores);
    yyjson_mut_obj_add_int(doc, root, "addressSpace", h.addressSpace);
    yyjson_mut_obj_add_bool(doc, root, "relaunched", h.relaunched);
    char in[17];
    std::snprintf(in, sizeof in, "%016llX", static_cast<unsigned long long>(h.launchedIn));
    if (h.relaunched) {
        yyjson_mut_obj_add_str(doc, root, "launchedIn", in);
        yyjson_mut_obj_add_int(doc, root, "launchedCores", h.launchedCores);
        yyjson_mut_obj_add_int(doc, root, "launchedAddressSpace", h.launchedAddressSpace);
    }
    return json::finish(doc, YYJSON_WRITE_PRETTY);
}

HostShape loadHostShape() {
    HostShape h;
    std::string text;
    if (fs::readFile(kHostPath, text) || fs::readFile(std::string(kHostPath) + ".tmp", text)) parseHostShape(text, h);
    return h;
}

bool saveHostShape(const HostShape& h) {
    std::string text = serializeHostShape(h);
    return !text.empty() && fs::makeDirs("/config/HeliumNX/launch") && fs::writeFileAtomic(kHostPath, text);
}

bool loadStartLayout(StartLayout& out) {
    std::string text;
    if (!fs::readFile(kStartPath, text)) {
        // A crash between delete and rename leaves only the temp file (see fs.cpp).
        if (!fs::readFile(std::string(kStartPath) + ".tmp", text)) return false;
        LOG("config: using start.json.tmp");
    }
    if (parseStartLayout(text, out)) return true;
    LOG("config: start.json is broken, kept as start.json.bak");
    fs::renameFile(kStartPath, std::string(kStartPath) + ".bak");
    return false;
}

bool saveStartLayout(const StartLayout& layout) {
    std::string text = serializeStartLayout(layout);
    return !text.empty() && fs::makeDirs("/config/HeliumNX") && fs::writeFileAtomic(kStartPath, text);
}

std::vector<std::string> keysOf(const AppEntry& e) {
    std::vector<std::string> keys {entryKey(e)};
    if (e.kind != AppEntry::Kind::Homebrew) return keys;
    if (e.appId) keys.push_back(gameKey(e.appId));
    for (const Forwarder& f : e.forwarders)
        if (f.id != e.appId) keys.push_back(gameKey(f.id));
    return keys;
}

namespace {

bool isOneOf(const std::vector<std::string>& keys, const std::string& key) { return std::find(keys.begin(), keys.end(), key) != keys.end(); }

void noteRemoved(StartLayout& layout, const std::string& key) {
    if (!isOneOf(layout.removed, key)) layout.removed.push_back(key);
}

void forgetRemoved(StartLayout& layout, const AppEntry& e) {
    const auto keys = keysOf(e);
    std::erase_if(layout.removed, [&](const std::string& key) { return isOneOf(keys, key); });
}

}  // namespace

bool isPinned(const StartLayout& layout, const AppEntry& e) {
    auto keys = keysOf(e);
    for (const auto& g : layout.groups)
        for (const auto& t : g.tiles)
            if (std::find(keys.begin(), keys.end(), t.key) != keys.end()) return true;
    return false;
}

bool tidyTiles(StartLayout& layout, const std::vector<AppEntry>& catalog) {
    std::map<std::string, std::string> own;  // key of a forwarder: that of its homebrew
    for (const auto& e : catalog) {
        const auto keys = keysOf(e);
        for (size_t i = 1; i < keys.size(); ++i) own.emplace(keys[i], keys[0]);
    }
    bool any = false;
    for (auto& g : layout.groups) {
        std::set<std::string> seen;
        for (const auto& t : g.tiles) seen.insert(t.key);
        std::erase_if(g.tiles, [&](TileRef& t) {
            const auto it = own.find(t.key);
            if (it == own.end()) return false;
            any = true;
            t.key = it->second;
            return !seen.insert(t.key).second;  // there already
        });
    }
    std::set<std::string> shown;
    for (const auto& g : layout.groups)
        for (const auto& t : g.tiles) shown.insert(t.key);
    std::erase_if(layout.removed, [&](std::string& key) {
        const auto it = own.find(key);
        if (it == own.end()) return false;
        any = true;
        key = it->second;
        return shown.contains(key);
    });
    return any;
}

void pin(StartLayout& layout, const AppEntry& e) {
    forgetRemoved(layout, e);
    if (isPinned(layout, e)) return;
    const bool game = e.kind == AppEntry::Kind::Game || e.appId;  // a port with a forwarder is a game too
    const char* want = game ? "Games" : "Homebrew";
    TileGroup* target = nullptr;
    for (auto& g : layout.groups)
        if (g.name == want) target = &g;
    if (!target) {  // renamed: where most of its kind are
        const char* prefix = game ? "game:" : "nro:";
        long most = 0;
        for (auto& g : layout.groups) {
            const long n = std::count_if(g.tiles.begin(), g.tiles.end(), [&](const TileRef& t) { return t.key.rfind(prefix, 0) == 0; });
            if (n > most) most = n, target = &g;
        }
    }
    if (!target) target = &layout.groups.emplace_back(TileGroup {want, {}});
    target->tiles.push_back({entryKey(e)});
}

void unpin(StartLayout& layout, const AppEntry& e) {
    auto keys = keysOf(e);
    for (auto& g : layout.groups)
        g.tiles.erase(std::remove_if(g.tiles.begin(), g.tiles.end(),
                                     [&](const TileRef& t) {
                                         return std::find(keys.begin(), keys.end(), t.key) != keys.end();
                                     }),
                      g.tiles.end());
    layout.groups.erase(std::remove_if(layout.groups.begin(), layout.groups.end(),
                                       [](const TileGroup& g) { return g.tiles.empty(); }),
                        layout.groups.end());
    noteRemoved(layout, entryKey(e));
}

void removeTile(StartLayout& layout, TilePos at) {
    if (at.group < 0 || at.group >= int(layout.groups.size())) return;
    auto& tiles = layout.groups[size_t(at.group)].tiles;
    if (at.index < 0 || at.index >= int(tiles.size())) return;
    noteRemoved(layout, tiles[size_t(at.index)].key);
    tiles.erase(tiles.begin() + at.index);
    if (tiles.empty()) layout.groups.erase(layout.groups.begin() + at.group);
}

int pinMissing(StartLayout& layout, const std::vector<AppEntry>& catalog, const std::function<bool(const AppEntry&)>& skip) {
    std::set<std::string> known(layout.removed.begin(), layout.removed.end());
    for (const auto& g : layout.groups)
        for (const auto& t : g.tiles) known.insert(t.key);
    int added = 0;
    for (const auto& e : catalog) {
        const auto keys = keysOf(e);
        if (std::any_of(keys.begin(), keys.end(), [&](const std::string& key) { return known.contains(key); }) || skip(e)) continue;
        pin(layout, e);
        ++added;
    }
    return added;
}

int findGroup(const StartLayout& layout, const std::string& name) {
    for (size_t i = 0; i < layout.groups.size(); ++i)
        if (layout.groups[i].name == name) return int(i);
    return -1;
}

bool inGroup(const StartLayout& layout, int group, const AppEntry& e) {
    if (group < 0 || group >= int(layout.groups.size())) return false;
    const auto keys = keysOf(e);
    const auto& tiles = layout.groups[size_t(group)].tiles;
    return std::any_of(tiles.begin(), tiles.end(), [&](const TileRef& t) { return std::find(keys.begin(), keys.end(), t.key) != keys.end(); });
}

void moveToGroup(StartLayout& layout, const AppEntry& e, int group, const std::string& newName) {
    forgetRemoved(layout, e);
    if (group < 0 || group >= int(layout.groups.size())) {
        group = int(layout.groups.size());
        layout.groups.push_back({newName, {}});
    }
    const auto keys = keysOf(e);
    auto its = [&](const TileRef& t) { return std::find(keys.begin(), keys.end(), t.key) != keys.end(); };
    for (size_t g = 0; g < layout.groups.size(); ++g) {
        auto& tiles = layout.groups[g].tiles;
        if (int(g) != group) std::erase_if(tiles, its);
        else if (std::none_of(tiles.begin(), tiles.end(), its)) tiles.push_back({entryKey(e)});
    }
    std::erase_if(layout.groups, [](const TileGroup& g) { return g.tiles.empty(); });
}

void removeGroup(StartLayout& layout, int group) {
    if (group < 0 || group >= int(layout.groups.size())) return;
    for (const auto& t : layout.groups[size_t(group)].tiles) noteRemoved(layout, t.key);
    layout.groups.erase(layout.groups.begin() + group);
}

TilePos moveTile(StartLayout& layout, TilePos from, TilePos to) {
    auto& groups = layout.groups;
    if (from.group < 0 || from.group >= int(groups.size()) || from.index < 0 ||
        from.index >= int(groups[size_t(from.group)].tiles.size()) || to.group < 0 || to.group > int(groups.size()))
        return from;
    if (to.group == int(groups.size())) {
        if (groups[size_t(from.group)].tiles.size() == 1 && from.group == int(groups.size()) - 1)
            return from;  // already alone in the last group
        // The only tile of a group takes its name along; else the new group has none yet.
        const TileGroup& old = groups[size_t(from.group)];
        TileGroup fresh {old.tiles.size() == 1 ? old.name : std::string(), {}};
        groups.push_back(std::move(fresh));
    }
    auto& source = groups[size_t(from.group)].tiles;
    const TileRef tile = source[size_t(from.index)];
    source.erase(source.begin() + from.index);
    auto& target = groups[size_t(to.group)].tiles;
    to.index = std::clamp(to.index, 0, int(target.size()));
    target.insert(target.begin() + to.index, tile);
    if (groups[size_t(from.group)].tiles.empty()) {
        groups.erase(groups.begin() + from.group);
        if (from.group < to.group) --to.group;
    }
    return to;
}

void moveGroup(StartLayout& layout, int from, int to) {
    const int n = int(layout.groups.size());
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
    TileGroup g = std::move(layout.groups[size_t(from)]);
    layout.groups.erase(layout.groups.begin() + from);
    layout.groups.insert(layout.groups.begin() + to, std::move(g));
}

const std::vector<int>& idleMinutes() {
    static const std::vector<int> v {1, 2, 5, 10, 0};
    return v;
}

const std::vector<std::string>& homeStyles() {
    static const std::vector<std::string> k {"Cinema", "Skyline", "Arcade", "Stage"};
    return k;
}
const std::vector<std::string>& backdrops() {
    static const std::vector<std::string> k {"Suits the style", "Sharp", "Soft blur", "Strong blur", "My picture", "Plain"};
    return k;
}
bool homeBlurred(const AppSettings& s) {
    if (s.backdrop == kBackPicture) return s.pictureBlur;
    return s.backdrop == kBackSoft || s.backdrop == kBackStrong || (s.backdrop == kBackAuto && (s.style == kArcade || s.style == kStage));
}
const std::vector<std::string>& lockBacks() {
    static const std::vector<std::string> k {"Same as the home screen", "Artwork of the game", "My own picture"};
    return k;
}
const std::vector<std::string>& dims() {
    static const std::vector<std::string> k {"Light", "Normal", "Dark"};
    return k;
}

const std::vector<std::string>& tileOrders() {
    static const std::vector<std::string> k {"My own order", "Last played first", "Most played first", "A to Z"};
    return k;
}

std::vector<int> orderTiles(const TileGroup& group, int tileOrder, const std::map<std::string, TileUsage>& usage, const std::map<std::string, std::string>& names) {
    std::vector<int> order(group.tiles.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    if (tileOrder == 3) {
        std::vector<std::string> by;
        for (const TileRef& t : group.tiles) {
            const auto it = names.find(t.key);
            std::string name = it == names.end() ? std::string() : it->second;
            for (char& c : name) c = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
            by.push_back(std::move(name));
        }
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return by[size_t(a)] < by[size_t(b)]; });
        return order;
    }
    if (tileOrder != 1 && tileOrder != 2) return order;
    auto of = [&](int i) {
        auto it = usage.find(group.tiles[size_t(i)].key);
        return it == usage.end() ? TileUsage {} : it->second;
    };
    // Stable: tiles with equal (or no) records keep the user's order.
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        const TileUsage x = of(a), y = of(b);
        if (tileOrder == 1) return x.last > y.last;
        return x.minutes != y.minutes ? x.minutes > y.minutes : x.opens > y.opens;
    });
    return order;
}

LaunchOptions OptionsStore::get(const std::string& key) const {
    for (const auto& [k, o] : items)
        if (k == key) return o;
    return {};
}

void OptionsStore::set(const std::string& key, const LaunchOptions& o) {
    auto it = std::find_if(items.begin(), items.end(), [&](const auto& kv) { return kv.first == key; });
    if (o.isDefault()) {
        if (it != items.end()) items.erase(it);
    } else if (it != items.end()) {
        it->second = o;
    } else {
        items.emplace_back(key, o);
    }
}

bool parseOptions(std::string_view json, OptionsStore& out) {
    const json::Doc doc(json);
    if (!doc) return false;
    yyjson_val* apps = yyjson_obj_get(doc.root(), "apps");
    bool ok = yyjson_is_obj(apps);
    OptionsStore store;
    size_t i, max;
    yyjson_val *k, *v;
    if (ok) yyjson_obj_foreach(apps, i, max, k, v) {
        if (!yyjson_is_obj(v)) continue;
        LaunchOptions o;
        o.args = str(yyjson_obj_get(v, "args"));
        o.nro = str(yyjson_obj_get(v, "nro"));
        o.viaForwarder = yyjson_get_bool(yyjson_obj_get(v, "forwarder"));
        if (yyjson_val* c = yyjson_obj_get(v, "cores"); yyjson_is_int(c)) o.cores = yyjson_get_int(c) == 4 ? 4 : yyjson_get_int(c) == 3 ? 3 : 0;
        const std::string as = str(yyjson_obj_get(v, "addressSpace"));
        o.addressSpace = as == "39-bit" ? 39 : as == "36-bit" ? 36 : as == "32-bit" ? 32 : 0;
        store.set(str(k), o);
    }
    if (ok) out = std::move(store);
    return ok;
}

std::string serializeOptions(const OptionsStore& store) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "version", 1);
    yyjson_mut_val* apps = yyjson_mut_obj_add_obj(doc, root, "apps");
    for (const auto& [key, o] : store.items) {
        // yyjson keeps the key pointer, not a copy: `store` outlives the write below.
        yyjson_mut_val* v = yyjson_mut_obj_add_obj(doc, apps, key.c_str());
        if (!o.args.empty()) yyjson_mut_obj_add_strcpy(doc, v, "args", o.args.c_str());
        if (!o.nro.empty()) yyjson_mut_obj_add_strcpy(doc, v, "nro", o.nro.c_str());
        if (o.viaForwarder) yyjson_mut_obj_add_bool(doc, v, "forwarder", true);
        if (o.cores) yyjson_mut_obj_add_int(doc, v, "cores", o.cores);
        if (o.addressSpace == 39) yyjson_mut_obj_add_str(doc, v, "addressSpace", "39-bit");
        if (o.addressSpace == 36) yyjson_mut_obj_add_str(doc, v, "addressSpace", "36-bit");
        if (o.addressSpace == 32) yyjson_mut_obj_add_str(doc, v, "addressSpace", "32-bit");
    }
    return json::finish(doc, YYJSON_WRITE_PRETTY_TWO_SPACES);
}

OptionsStore loadOptions() {
    OptionsStore store;
    std::string text;
    if (!fs::readFile(kOptionsPath, text) && !fs::readFile(std::string(kOptionsPath) + ".tmp", text)) return store;
    if (!parseOptions(text, store)) {
        LOG("config: options.json is broken, kept as options.json.bak");
        fs::renameFile(kOptionsPath, std::string(kOptionsPath) + ".bak");
    }
    return store;
}

bool saveOptions(const OptionsStore& store) {
    std::string text = serializeOptions(store);
    return !text.empty() && fs::makeDirs("/config/HeliumNX") && fs::writeFileAtomic(kOptionsPath, text);
}

UiState loadUiState() {
    UiState s;
    std::string text;
    if (!fs::readFile(kStatePath, text)) return s;
    if (const json::Doc doc(text); doc) {
        yyjson_val* root = doc.root();
        s.selected = str(yyjson_obj_get(root, "selected"));
        s.tab = str(yyjson_obj_get(root, "tab"));
    }
    return s;
}

void saveUiState(const UiState& s) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_strcpy(doc, root, "selected", s.selected.c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "tab", s.tab.c_str());
    const std::string text = json::finish(doc, YYJSON_WRITE_PRETTY_TWO_SPACES);
    if (!text.empty() && fs::makeDirs("/config/HeliumNX")) fs::writeFileAtomic(kStatePath, text);
}

}  // namespace ltnx
