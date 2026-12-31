// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Everything HeliumNX can launch: homebrew NROs and installed games,
// with HOME Menu forwarders merged into the homebrew they open.
#pragma once

#include <cstdint>
#include <map>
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
    std::string nroArgs {};  // and the arguments it gives it
    bool whole = false;      // it has the ID of a forwarder, but it is a complete app of its own (made with Carafe)
};

// "sdmc:/switch/x.nro", with or without quotes and a line end, as "/switch/x.nro". Empty if it is not on the SD card.
std::string nroPathFromForwarder(std::string_view text);
// What a forwarder passes on after the program itself (its nextArgv: "sdmc:/x.nro" "sdmc:/rom.zip").
std::string nroArgsFromForwarder(std::string_view text);

inline bool isForwarderId(uint64_t appId) { return (appId >> 56) == 0x05; }

struct Forwarder {  // an icon on the HOME Menu that opens a homebrew
    uint64_t id = 0;
    std::string name;
};

struct AppEntry {
    enum class Kind { Homebrew, Game };
    Kind kind = Kind::Homebrew;
    std::string name;         // as shown
    std::string ownName;      // its own name, when the user gave it another one
    std::string author;
    std::string version;
    std::string nroPath;      // Homebrew; Game: what this forwarder opens, if known
    std::string nroArgs;      // Game: what this forwarder passes to it
    std::string folder;       // set when two homebrew share a name, to tell them apart
    uint64_t appId = 0;       // Game, or the first forwarder of this homebrew
    std::vector<Forwarder> forwarders;  // all that open this homebrew; a forwarder with an entry of its own: itself
    bool forwarder = false;   // Game entry that is a forwarder that is not merged into its homebrew
    int rank = -1;            // Game: position in the system's list (most recent first)
    NroMeta icon;             // Homebrew: where its icon is (iconOffset/iconSize)
    const std::string& realName() const { return ownName.empty() ? name : ownName; }
};

// The forwarders that open this homebrew, or the forwarder it is itself.
std::vector<uint64_t> forwardersOf(const AppEntry& e);

// Stable key used in start.json and state.json: "nro:/switch/x/x.nro" (lowercase)
// or "game:0100000000010000".
std::string entryKey(const AppEntry& e);
std::string gameKey(uint64_t appId);
std::string nroKey(const std::string& path);

// Display name for an NRO without a NACP name: the file name without ".nro".
std::string nameFromPath(const std::string& path);

// Which of these folder names is that of an app: "hollowknight" or "Hollow-Knight-nx" for Hollow Knight, "gtav" or "gta5"
// for Grand Theft Auto V. A guess by the name alone. Empty if there is none.
std::string folderNamedAfter(const std::string& name, const std::vector<std::string>& folders);

// Merges forwarders into the homebrew they open, by path when the forwarder says
// it, else by the same name (case and spaces ignored),
// and sorts by name. One more for the same homebrew that passes something on (a ROM) also keeps its own entry.
std::vector<AppEntry> buildCatalog(const std::vector<NroItem>& nros, const std::vector<GameInfo>& games);
// The names the user gave, by entry key; the others get their own name back. Sorts again.
void applyNames(std::vector<AppEntry>& catalog, const std::map<std::string, std::string>& names);

}  // namespace ltnx
