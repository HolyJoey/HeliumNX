// Everything TilesNX can launch: homebrew NROs and installed games,
// with HOME Menu forwarders merged into the homebrew they open.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/nro.hpp"

namespace ltnx {

struct NroItem {
    std::string path;  // SD path, "/switch/app/app.nro"
    NroMeta meta;
    NroStatus status = NroStatus::Ok;
    uint64_t size = 0;   // file size and modified time: the cache key
    int64_t mtime = 0;
};

struct GameInfo {
    uint64_t appId = 0;
    uint64_t lastUpdated = 0;  // from the application record: the cache key
    std::string name;
    std::string author;
    std::string version;
    std::string nroPath;  // a forwarder: the homebrew it opens, if it says so
};

// "sdmc:/switch/x.nro", with or without quotes and a line end, as "/switch/x.nro". Empty if it is not on the SD card.
std::string nroPathFromForwarder(std::string_view text);

inline bool isForwarderId(uint64_t appId) { return (appId >> 56) == 0x05; }

struct AppEntry {
    enum class Kind { Homebrew, Game, Builtin };
    Kind kind = Kind::Homebrew;
    std::string name;
    std::string author;
    std::string version;
    std::string nroPath;      // Homebrew; for Builtin, its id ("settings", "sdcard", ...)
    std::string folder;       // set when two homebrew share a name, to tell them apart
    uint64_t appId = 0;       // Game, or the forwarder merged into this homebrew
    bool forwarder = false;   // Game entry that is a forwarder with no matching NRO
    int rank = -1;            // Game: position in the system's list (most recent first)
    NroMeta icon;             // Homebrew: where its icon is (iconOffset/iconSize)
};

// Stable key used in start.json and state.json: "nro:/switch/x/x.nro" (lowercase)
// or "game:0100000000010000".
std::string entryKey(const AppEntry& e);
std::string gameKey(uint64_t appId);
std::string nroKey(const std::string& path);

// Display name for an NRO without a NACP name: the file name without ".nro".
std::string nameFromPath(const std::string& path);

// TilesNX's own tiles: Settings, SD card, Temperature, Network.
std::vector<AppEntry> builtinEntries();
// The catalog plus the built-in entries, sorted by name.
std::vector<AppEntry> withBuiltins(const std::vector<AppEntry>& catalog);

// Merges forwarders into the homebrew they open, by path when the forwarder says
// it, else by the same name (case and spaces ignored),
// and sorts by name.
std::vector<AppEntry> buildCatalog(const std::vector<NroItem>& nros, const std::vector<GameInfo>& games);

}  // namespace ltnx
