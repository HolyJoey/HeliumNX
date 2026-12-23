// /config/TilesNX/start.json (the Start layout) and state.json (where you were).
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/catalog.hpp"
#include "core/layout.hpp"

namespace ltnx {

struct TileRef {
    std::string key;  // entryKey(): "nro:/switch/..." or "game:0100...", or "builtin:<name>"
    TileSize size = TileSize::Medium;
};

struct TileGroup {
    std::string name;
    std::vector<TileRef> tiles;
};

struct StartLayout {
    int version = 2;
    std::string ground = "#03343b";
    std::vector<TileGroup> groups;
};

bool parseStartLayout(std::string_view json, StartLayout& out);
std::string serializeStartLayout(const StartLayout& layout);

// First-run layout from what is installed: game ports (homebrew with a forwarder)
// and recent games in "Games", other homebrew in "Homebrew".
StartLayout defaultStartLayout(const std::vector<AppEntry>& catalog);

// Layouts saved before the System group existed (version 1) get it once.
// Returns true if the layout changed.
bool upgradeStartLayout(StartLayout& layout);

// Loads start.json. Broken JSON is kept as start.json.bak. Returns false if
// there is no usable file (the caller then makes the default).
bool loadStartLayout(StartLayout& out);
bool saveStartLayout(const StartLayout& layout);

// Keys a tile for this entry can have: entryKey(), plus "game:<forwarder ID>"
// for homebrew with a merged forwarder.
std::vector<std::string> keysOf(const AppEntry& e);
bool isPinned(const StartLayout& layout, const AppEntry& e);
// Adds a medium tile at the end of "Games" (games) or "Homebrew" (homebrew); if
// that group was renamed, the group with most tiles of the same kind, else a new
// group. Never the System group by accident. No-op if already pinned.
void pin(StartLayout& layout, const AppEntry& e);
// Removes every tile of this entry. Empty groups are removed too.
void unpin(StartLayout& layout, const AppEntry& e);

// A tile's place: group and position in it.
struct TilePos {
    int group = 0, index = 0;
};
// Moves a tile to `to`: the place of another tile, the end of a group (index =
// its size) or a new group (group = number of groups). A group left empty goes
// away. Returns where the tile is now.
TilePos moveTile(StartLayout& layout, TilePos from, TilePos to);
// Moves a whole group to another place in the row of groups.
void moveGroup(StartLayout& layout, int from, int to);
TileSize nextTileSize(TileSize s);  // small, medium, wide, large, small ...

// Start can be shown sorted within each group (AppSettings::tileOrder). The
// saved layout is never changed by it.
struct TileUsage {
    uint64_t minutes = 0;  // play time from the system: games and forwarders
    int opens = 0;         // times TilesNX opened it
    uint64_t last = 0;     // Unix time of the last use
};
const std::vector<std::string>& tileOrders();  // "My layout", "Latest played", "Most played"
// The positions of the group's tiles in the order to show them.
std::vector<int> orderTiles(const TileGroup& group, int tileOrder, const std::map<std::string, TileUsage>& usage);

// Per-app launch options: /config/TilesNX/options.json, keyed by entryKey().
struct LaunchOptions {
    std::string args;           // extra argv for homebrew
    bool viaForwarder = false;  // homebrew with a forwarder: start through it
    int cores = 0;         // 0 = as the app TilesNX runs in, or 3, 4: homebrew only
    int addressSpace = 0;  // 0 = as the app TilesNX runs in, or 39, 36, 32 (bits): homebrew only
    // True when the launch needs a process with other settings (a relaunch).
    bool special() const { return cores != 0 || addressSpace != 0; }
    bool isDefault() const { return args.empty() && !viaForwarder && cores == 0 && addressSpace == 0; }
};
struct OptionsStore {
    std::vector<std::pair<std::string, LaunchOptions>> items;
    LaunchOptions get(const std::string& key) const;
    void set(const std::string& key, const LaunchOptions& o);  // default options remove the entry
};
bool parseOptions(std::string_view json, OptionsStore& out);
std::string serializeOptions(const OptionsStore& store);
OptionsStore loadOptions();
bool saveOptions(const OptionsStore& store);

// TilesNX's own settings: /config/TilesNX/settings.json.
struct AppSettings {
    bool motion = true;     // tile press, launch splash, live tile slide, panel slide
    bool liveTiles = true;  // system tiles show live values
    // Personalize: background colour, pattern and an optional picture.
    std::string background = "#03343b";
    int pattern = 1;      // index into backgroundPatterns(); 1 = the mockup's bands
    std::string picture;  // file name in /config/TilesNX/backgrounds, or "photo:<built-in>"; empty = none
    int tileOrder = 0;    // index into tileOrders(); 0 = as the user arranged it
    bool lockScreen = false;  // show the lock screen when TilesNX first starts after a boot
    std::string lockPicture = "photo:scene-lighthouse.png";  // as picture; empty = the Start background
    int64_t unlockedBoot = 0;  // Unix time of the boot that was last unlocked
    // Quick settings kept by TilesNX: the sleep plan to restore when "Stay awake" goes off.
    int savedHandheldSleep = -1, savedConsoleSleep = -1;
    uint64_t hostGame = 0;     // the game 4-core and other special launches run in; 0 = automatic
    bool clock12 = false;      // 6:05 PM instead of 18:05
    bool clockSeconds = false;
    bool monthFirst = false;   // December 23 instead of 23 December
    bool fahrenheit = false;
    bool darkMode = false;  // the Settings page; everything else is dark already
    bool showHidden = false;   // All apps also lists hidden apps
    bool usbPc = false;        // Connect to PC: the SD card over USB
};
// The colour choices (Windows 8's Start screen colours, the mockup's teal first)
// and the pattern names, in the order Personalize shows them.
const std::vector<std::string>& backgroundColours();
const std::vector<std::string>& backgroundPatterns();
// "#rrggbb" to its parts; false if it is not one.
bool parseHexColour(const std::string& text, uint8_t& r, uint8_t& g, uint8_t& b);
bool parseAppSettings(std::string_view json, AppSettings& out);
std::string serializeAppSettings(const AppSettings& s);
AppSettings loadAppSettings();
bool saveAppSettings(const AppSettings& s);

// How often and when TilesNX opened each app (history.json), for live tiles.
struct LaunchRecord {
    int count = 0;
    uint64_t last = 0;  // Unix time
    uint64_t seconds = 0;  // homebrew play time, measured by TilesNX
};
struct HistoryStore {
    std::map<std::string, LaunchRecord> items;  // by entry key
    // Seconds of homebrew that ran inside each title: the system counts them as that
    // game's play time, TilesNX takes them off again.
    std::map<uint64_t, uint64_t> hosted;
    // The homebrew started last, whose play time is counted when TilesNX opens next.
    std::string pendingKey;
    uint64_t pendingSince = 0;
    uint64_t pendingProgram = 0;  // the title it runs in
    void record(const std::string& key, uint64_t now) {
        auto& r = items[key];
        ++r.count;
        r.last = now;
    }
};
// The system logs when an app (here: the one homebrew runs in) starts, stops,
// and gains or loses the screen.
struct FocusEvent {
    enum class Type { Launch, Exit, InFocus, OutOfFocus };
    Type type;
    uint64_t time;  // Unix time
};
// Seconds the app was on screen from `start` until it closed, or until `now`.
// A restart within a minute counts as the same session (a 4-core launch does that).
uint64_t sessionSeconds(const std::vector<FocusEvent>& events, uint64_t start, uint64_t now);

bool parseHistory(std::string_view json, HistoryStore& out);
std::string serializeHistory(const HistoryStore& h);
HistoryStore loadHistory();
bool saveHistory(const HistoryStore& h);
// "just now", "5 min ago", "3 h ago", "yesterday", "4 days ago", "12 Dec".
std::string relativeTime(uint64_t then, uint64_t now);

// The settings of the app TilesNX normally runs in, so a 4-core or other
// address-space launch can be undone (launch/host.json). relaunched is set just
// before such a launch: TilesNX then knows, when it comes back in a process
// with other settings, that it is still inside that launch.
struct HostShape {
    uint64_t programId = 0;
    int cores = 3;
    int addressSpace = 39;
    bool relaunched = false;
    // The process such a launch made: TilesNX comes back in it afterwards.
    uint64_t launchedIn = 0;
    int launchedCores = 3, launchedAddressSpace = 39;
};
// Is this process the one a launch with other settings made (TilesNX came back in it)?
bool isBackFromLaunch(const HostShape& h, uint64_t programId, int cores, int addressSpace);
// The process a homebrew with these options needs: anything left at its default is
// what TilesNX's own app has.
struct ProcessNeeds {
    int cores, addressSpace;
};
ProcessNeeds needsOf(const LaunchOptions& o, const HostShape& host);
// The system's play time (minutes) of a title, without the homebrew that ran in it.
uint64_t ownMinutes(const HistoryStore& h, uint64_t appId, uint64_t minutes);
bool parseHostShape(std::string_view json, HostShape& out);
std::string serializeHostShape(const HostShape& h);
HostShape loadHostShape();
bool saveHostShape(const HostShape& h);

struct UiState {
    std::string selected;  // tile key
    float scroll = 0;
};
UiState loadUiState();
void saveUiState(const UiState& s);

}  // namespace ltnx
