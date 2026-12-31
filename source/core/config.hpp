// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// /config/HeliumNX/start.json (the home screen: groups of apps, shown as tabs) and state.json (where you were).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/catalog.hpp"

namespace ltnx {

struct TileRef {
    std::string key;  // entryKey(): "nro:/switch/..." or "game:0100..."
};

struct TileGroup {
    std::string name;
    std::vector<TileRef> tiles;
};

struct StartLayout {
    int version = 2;
    std::vector<TileGroup> groups;
    std::vector<std::string> removed;  // keys the user took off: never put back by itself
};

bool parseStartLayout(std::string_view json, StartLayout& out);
std::string serializeStartLayout(const StartLayout& layout);

// A tile's place: group and position in it.
struct TilePos {
    int group = 0, index = 0;
};

// First-run layout from what is installed: game ports (homebrew with a forwarder)
// and games, most recent first, in "Games", other homebrew in "Homebrew". Everything there is.
StartLayout defaultStartLayout(const std::vector<AppEntry>& catalog);

// Loads start.json. Broken JSON is kept as start.json.bak. Returns false if
// there is no usable file (the caller then makes the default).
bool loadStartLayout(StartLayout& out);
bool saveStartLayout(const StartLayout& layout);

// Keys a tile for this entry can have: entryKey(), plus "game:<forwarder ID>"
// for homebrew with a merged forwarder.
std::vector<std::string> keysOf(const AppEntry& e);
// Tiles of a forwarder become tiles of the homebrew it is part of, once per group: they stay when it is deleted. True if there were any.
bool tidyTiles(StartLayout& layout, const std::vector<AppEntry>& catalog);
bool isPinned(const StartLayout& layout, const AppEntry& e);
// Adds it at the end of "Games" (games and game ports) or "Homebrew" (other homebrew); if
// that group was renamed, the group with most tiles of the same kind, else a new
// group. No-op if already there.
void pin(StartLayout& layout, const AppEntry& e);
// Removes every tile of this entry, and remembers that. Empty groups are removed too.
void unpin(StartLayout& layout, const AppEntry& e);
// One tile off, remembered as well. Its group goes if it was the last one.
void removeTile(StartLayout& layout, TilePos at);
// Pins everything that is not there yet, except what the user took off and what `skip` says. Returns how many.
int pinMissing(StartLayout& layout, const std::vector<AppEntry>& catalog, const std::function<bool(const AppEntry&)>& skip);
// The first group with this name, -1 if there is none.
int findGroup(const StartLayout& layout, const std::string& name);
bool inGroup(const StartLayout& layout, int group, const AppEntry& e);  // false if there is no such group
// Puts it at the end of this group and takes it out of the others; groups that end up empty
// go. No such group: a new one with `newName`, at the end. In the group already: stays in place.
void moveToGroup(StartLayout& layout, const AppEntry& e, int group, const std::string& newName = "");
// Takes a group off the home screen, and remembers its apps as taken off. They stay in All apps.
void removeGroup(StartLayout& layout, int group);

// Moves a tile to `to`: the place of another tile, the end of a group (index =
// its size) or a new group (group = number of groups). A group left empty goes
// away. Returns where the tile is now.
TilePos moveTile(StartLayout& layout, TilePos from, TilePos to);
// Moves a whole group to another place in the row of groups.
void moveGroup(StartLayout& layout, int from, int to);

// Home can be shown sorted within each group (AppSettings::tileOrder). The
// saved layout is never changed by it.
struct TileUsage {
    uint64_t minutes = 0;  // play time from the system: games and forwarders
    int opens = 0;         // times HeliumNX opened it
    uint64_t last = 0;     // Unix time of the last use
};
const std::vector<std::string>& tileOrders();  // "My own order", "Last played first", "Most played first", "A to Z"
// The positions of the group's tiles in the order to show them. names (by key) are only needed for "A to Z".
std::vector<int> orderTiles(const TileGroup& group, int tileOrder, const std::map<std::string, TileUsage>& usage, const std::map<std::string, std::string>& names = {});

// Per-app launch options: /config/HeliumNX/options.json, keyed by entryKey().
struct LaunchOptions {
    std::string args;           // extra argv for homebrew, the launch parameter of a game
    std::string nro;            // a forwarder that does not say what it opens: what the user picked
    bool viaForwarder = false;  // homebrew with a forwarder: start through it
    int cores = 0;         // 0 = as the app HeliumNX runs in, or 3, 4. A game: 0 = its own
    int addressSpace = 0;  // 0 = as the app HeliumNX runs in, or 39, 36, 32 (bits)
    bool changesStart() const { return !args.empty() || special(); }  // a forwarder would not pass these on
    // True when the launch needs a process with other settings (a relaunch).
    bool special() const { return cores != 0 || addressSpace != 0; }
    bool isDefault() const { return args.empty() && nro.empty() && !viaForwarder && cores == 0 && addressSpace == 0; }
};
// The choices on the launch options page. They are kept as LaunchOptions.
enum class StartMode : uint8_t { Normal, FullPower, Forwarder, Custom };
StartMode startModeOf(const LaunchOptions& o, const AppEntry& e);
// `o` changed to that choice; Custom leaves the values to the user.
LaunchOptions withStartMode(LaunchOptions o, StartMode mode, const AppEntry& e);
const char* startModeName(StartMode mode);

struct OptionsStore {
    std::vector<std::pair<std::string, LaunchOptions>> items;
    LaunchOptions get(const std::string& key) const;
    void set(const std::string& key, const LaunchOptions& o);  // default options remove the entry
};
bool parseOptions(std::string_view json, OptionsStore& out);
std::string serializeOptions(const OptionsStore& store);
OptionsStore loadOptions();
bool saveOptions(const OptionsStore& store);

// HeliumNX's own settings: /config/HeliumNX/settings.json.
// How a game starts: "Black bars" (they close slowly), "Full picture", "From the cover", "Zoom", "Off" (the loading picture at once).
enum LaunchStyle : int { kLaunchBars, kLaunchFull, kLaunchCover, kLaunchZoom, kLaunchOff };
const std::vector<std::string>& launchStyles();

// What plays in the background.
enum MusicMode : int { kMusicOff, kMusicOurs, kMusicMine, kMusicAll, kMusicOne };
const std::vector<std::string>& musicModes();  // "Off", "HeliumNX songs", "My songs", "All songs", "One song"

struct AppSettings {
    bool motion = true;     // page and picture transitions
    // Look: how the home screen is laid out and what is behind it.
    int style = 0;          // index into homeStyles()
    int backdrop = 0;       // index into backdrops(); 0 = what suits the style
    int dim = 1;            // index into dims(): how dark the background is
    std::string startTab = "Games";  // the tab it opens with; not there: the first one
    bool art = true;        // get backgrounds, logos and covers from SteamGridDB
    std::string background = "#0c0e13";  // the plain colour
    bool pictureBlur = false;  // that picture blurred
    std::string picture;    // "My picture": a file name in /config/HeliumNX/backgrounds
    int lockBack = 0;       // index into lockBacks(): what is behind the lock screen; 0 = as the home screen, blurred
    bool lockBlur = true;   // for the other two
    std::string lockPicture;  // a file name in the same folder
    int tileOrder = 0;    // index into tileOrders(); 0 = as the user arranged it
    bool lockScreen = true;   // show the lock screen when HeliumNX first starts after a boot
    int64_t unlockedBoot = 0;  // Unix time of the boot that was last unlocked
    int64_t unlockedAfter = 0;  // and how many seconds the console was on by then
    // Quick settings kept by HeliumNX: the sleep plan to restore when "Stay awake" goes off.
    int savedHandheldSleep = -1, savedConsoleSleep = -1;
    uint64_t hostGame = 0;     // the game 4-core and other special launches run in; 0 = automatic
    bool clock12 = false;      // 6:05 PM instead of 18:05
    bool clockSeconds = false;
    bool monthFirst = false;   // December 23 instead of 23 December
    bool fahrenheit = false;
    bool showHidden = false;   // All apps also lists hidden apps
    bool addNew = true;        // everything that is installed goes on the home screen by itself
    bool updates = true;       // look for updates once a day
    bool checkClock = false;   // from the very first start until a time server answered: see App::checkClock
    int dimAfter = 1;          // minutes without use until the screen is dimmed; 0 = never
    int lockAfter = 2;         // ... until the lock screen
    int sleepAfter = 5;        // and then on the lock screen until the console sleeps
    bool wifiRests = true;     // as the HOME menu: no Wi-Fi in sleep, unless it is charging
    bool usbPc = false;        // MTP: the SD card on a PC over USB. Off again after a boot of the console:
    int64_t usbBoot = 0, usbAfter = 0;  // when it was turned on, as with unlockedBoot and unlockedAfter
    bool frameTap = true;      // the HOME menu in Switch Frame Tap, where that is on
    bool sounds = true;        // sound effects
    int launchStyle = 0;       // index into launchStyles()
    int soundStyle = 0;        // index into soundStyles()
    int soundVolume = 50;      // one of soundVolumes(), in percent
    int music = 1;             // index into musicModes(): our own songs
    int ownSongs = -1;         // were there songs of the user the last time? 1, 0; -1: not known. The first one makes them play
    std::string musicSong = "Float";  // the name of the one song for kMusicOne
    bool musicShuffle = false;
    int musicVolume = 40;      // one of soundVolumes()
};
const std::vector<int>& idleMinutes();         // for dimAfter, lockAfter and sleepAfter
const std::vector<std::string>& homeStyles();  // "Cinema", "Skyline", "Arcade", "Stage"
constexpr int kCinema = 0, kSkyline = 1, kArcade = 2, kStage = 3;
const std::vector<std::string>& backdrops();   // "Suits the style", "Sharp", "Soft blur", "Strong blur", "My picture", "Plain"
constexpr int kBackAuto = 0, kBackSharp = 1, kBackSoft = 2, kBackStrong = 3, kBackPicture = 4, kBackPlain = 5;
bool homeBlurred(const AppSettings& s);       // whether the home screen blurs its background, with what suits the style counted in
const std::vector<std::string>& lockBacks();  // "Same as the home screen", "Artwork of the game", "My own picture"
constexpr int kLockSame = 0, kLockArtwork = 1, kLockPicture = 2;
const std::vector<std::string>& dims();        // "Light", "Normal", "Dark"
// The colours for a plain background.
const std::vector<std::string>& backgroundColours();
// "#rrggbb" to its parts; false if it is not one.
bool parseHexColour(const std::string& text, uint8_t& r, uint8_t& g, uint8_t& b);
bool parseAppSettings(std::string_view json, AppSettings& out);
std::string serializeAppSettings(const AppSettings& s);
AppSettings loadAppSettings();
bool saveAppSettings(const AppSettings& s);
// Was the console restarted since something was noted? The Unix time of that boot and how many seconds the console
// was on then; the same for now. Also with two restarts right after each other: it is on for a shorter time then.
bool isNewBoot(int64_t notedBoot, int64_t notedAfter, int64_t bootTime, int64_t onFor);

// How often and when HeliumNX opened each app (history.json),.
struct LaunchRecord {
    int count = 0;
    uint64_t last = 0;  // Unix time
    uint64_t seconds = 0;  // homebrew play time, measured by HeliumNX
    struct Share {
        uint64_t seconds = 0, last = 0;
    };
    std::map<std::string, Share> users;  // of that, by user; from 0.9.29 on
};
struct HistoryStore {
    std::map<std::string, LaunchRecord> items;  // by entry key
    // Seconds of homebrew that ran inside each title: the system counts them as that
    // game's play time, HeliumNX takes them off again.
    std::map<uint64_t, uint64_t> hosted;
    // The newest of those runs in each title: from when until when, and when the title itself was played last before
    // it. The system says the time of the homebrew.
    struct Run {
        uint64_t from = 0, until = 0, before = 0;
        bool operator==(const Run&) const = default;
    };
    std::map<uint64_t, Run> runs;
    // Every forwarder that was seen, and the homebrew it opens (entry key). The system keeps the play time
    // of one that was deleted: it still counts for its homebrew.
    std::map<uint64_t, std::string> forwarders;
    // The homebrew started last, whose play time is counted when HeliumNX opens next.
    std::string pendingKey;
    uint64_t pendingSince = 0;
    uint64_t pendingProgram = 0;  // the title it runs in
    std::string pendingUser;
    bool pendingOwn = false;  // a game or forwarder: the system counts it, HeliumNX only notes who played
    void record(const std::string& key, uint64_t now) {
        auto& r = items[key];
        ++r.count;
        r.last = now;
    }
};
// The system logs when an app (here: the one homebrew runs in) starts, stops,
// and gains or loses the screen.
struct FocusEvent {
    enum class Type { Launch, Exit, InFocus, OutOfFocus, Sleep, Wake };  // the last two: the console itself
    Type type;
    uint64_t time;  // Unix time
};
// How long the app was on screen from `start` until it closed, or until `now`, without the time the console slept.
// A restart within a minute counts as the same session (a 4-core launch does that).
struct Session {
    uint64_t seconds = 0, end = 0;  // end: when it closed, or `now`
};
Session sessionOf(const std::vector<FocusEvent>& events, uint64_t start, uint64_t now);

bool parseHistory(std::string_view json, HistoryStore& out);
std::string serializeHistory(const HistoryStore& h);
HistoryStore loadHistory();
bool saveHistory(const HistoryStore& h);
// Back to 0 for everyone, for a homebrew. systemMinutes: what the system has for a title, 0 when not known.
void resetPlayTime(HistoryStore& h, const std::string& key, const std::function<uint64_t(uint64_t id)>& systemMinutes);
// "just now", "5 min ago", "3 h ago", "yesterday", "4 days ago", "12 Dec".
std::string relativeTime(uint64_t then, uint64_t now);

// The settings of the app HeliumNX normally runs in, so a 4-core or other
// address-space launch can be undone (launch/host.json). relaunched is set just
// before such a launch: HeliumNX then knows, when it comes back in a process
// with other settings, that it is still inside that launch.
struct HostShape {
    uint64_t programId = 0;
    int cores = 3;
    int addressSpace = 39;
    bool relaunched = false;
    // The process such a launch made: HeliumNX comes back in it afterwards.
    uint64_t launchedIn = 0;
    int launchedCores = 3, launchedAddressSpace = 39;
};
// Is this process the one a launch with other settings made (HeliumNX came back in it)?
bool isBackFromLaunch(const HostShape& h, uint64_t programId, int cores, int addressSpace);
// The process a homebrew with these options needs: anything left at its default is
// what HeliumNX's own app has.
struct ProcessNeeds {
    int cores, addressSpace;
};
ProcessNeeds needsOf(const LaunchOptions& o, const HostShape& host);
// The system's play time (minutes) of a title, without the homebrew that ran in it.
uint64_t ownMinutes(const HistoryStore& h, uint64_t appId, uint64_t minutes);
// When the title itself was played last, from the time the system says. 0: not known, only homebrew ran in it.
uint64_t ownLast(const HistoryStore& h, uint64_t appId, uint64_t last);
// A homebrew starts in a title that was played last at `last`, says the system.
void noteRun(HistoryStore& h, uint64_t appId, uint64_t now, uint64_t last);
bool parseHostShape(std::string_view json, HostShape& out);
std::string serializeHostShape(const HostShape& h);
HostShape loadHostShape();
bool saveHostShape(const HostShape& h);

struct UiState {
    std::string selected;  // entry key
    std::string tab;       // the open tab, by name
};
UiState loadUiState();
void saveUiState(const UiState& s);

}  // namespace ltnx
