// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Every file write in HeliumNX goes through this file.
//
// Paths are SD card paths: "/config/HeliumNX/start.json" or "sdmc:/config/...".
// Writes are allowed only inside /switch/HeliumNX/ and /config/HeliumNX/.
// The SD card is FAT/exFAT, so the check ignores case.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ltnx::fs {

// "/a/b/c" with "sdmc:" removed and "//" and "." collapsed.
// Empty if the path is not absolute, contains "..", a backslash, a colon,
// a control character, or a name ending in a dot or space.
std::string normalize(std::string_view path);

// May this file be created, written, renamed or deleted?
bool isWriteAllowed(std::string_view path);
// May this directory be created? Also allows the parents /config and /switch.
bool isMkdirAllowed(std::string_view path);

// Set once at startup from Platform::sdRoot(): "sdmc:" on Switch, a folder on PC.
void setRoot(std::string root);
const std::string& root();

// All of these refuse (return false / nullptr) and log when the guard says no.
bool makeDirs(std::string_view dir);
FILE* openAppend(std::string_view path);
bool writeFileAtomic(std::string_view path, std::string_view data);  // temp file, then rename
// Why a file could not be saved since the last call, for a message on the screen. Each one is also in the log.
enum class SaveTrouble : uint8_t { None, CardFull, Other };
SaveTrouble takeSaveTrouble();
bool renameFile(std::string_view from, std::string_view to);
bool removeFile(std::string_view path);

// The one exception under /atmosphere: an exefs.nsp over
// the program HeliumNX runs in or another game, for one start of a homebrew with other
// cores or address space. The path is made from the ID alone.
//
// Can it host such a start? Not with an exefs.nsp or loose exefs files: they win over
// ours, and the title's own program would start. A lone exefs/main.npdm is fine if it
// asks for the same cores and address space.
bool canHostLaunch(uint64_t programId, int cores, int addressSpace);
// Reads both from an NPDM. False if it is not a valid one.
bool readNpdm(std::string_view npdm, int& cores, int& addressSpace);
// In two steps: stage writes both files to /config/HeliumNX/launch, publish moves the
// nsp into place, as the last thing HeliumNX does: a crash before it changes no game.
// Both refuse if canHostLaunch says no.
// `cfg` tells the loader in the nsp what to start; while it is in
// /config/HeliumNX/launch, the exefs.nsp is HeliumNX's. The loader removes both.
bool stageLaunchOverride(uint64_t programId, int cores, int addressSpace, std::string_view nsp, std::string_view cfg,
                         std::string& error);
bool publishLaunchOverride(uint64_t programId, int cores, int addressSpace);
// Removes the override of a launch that did not happen. Touches nothing without the cfg.
bool removeLaunchOverride(uint64_t programId);
// The same exception for an installed game with other cores or address space: only its settings
// file, exefs/main.npdm, for one start. The game's own program and any other mod stay in use; a
// main.npdm or exefs.nsp that is there already is never replaced. A copy in
// /config/HeliumNX/launch says it is ours: only an identical file is removed again.
bool canPlaceGameSettings(uint64_t programId);
bool placeGameSettings(uint64_t programId, std::string_view npdm, std::string& error);
bool removeGameSettings(uint64_t programId);
// At startup: removes what interrupted launches left. Returns how many there were.
int cleanLaunchOverrides();

// The second exception under /atmosphere: HeliumNX as the HOME
// menu, only when the user turns it on in Settings. What is in the HOME menu's place
// (CardsNX, for example) moves to /config/HeliumNX/home and comes back exactly as it
// was. Nothing else in that folder is touched.
//
// On: the exefs.nsp there is the one HeliumNX wrote (size and checksum match).
bool isHomeMenuOn();
bool installHomeMenu(std::string_view nsp, std::string& error);
bool removeHomeMenu(std::string& error);
// At startup: finishes an undo or install that was interrupted halfway. True if it put something back.
bool repairHomeMenu();

// The third exception under /atmosphere: one line in
// /atmosphere/config/system_settings.ini, "usb30_force_enabled" under [usb]. Atmosphere
// reads it at startup. Every other line stays as it is, and the file from before the
// change is kept in /config/HeliumNX/atmosphere.
//
// `text` with that line set. No line yet: under the last [usb], or a new [usb] at the end.
std::string withUsb3(std::string_view text, bool on);
// What the file says. False if it has no such line, or there is no file.
bool readUsb3(bool& on);
bool setUsb3(bool on, std::string& error);
// At startup: finishes a change that was cut off between its last two steps.
bool repairUsb3();

// The fifth exception: a newer version of a homebrew, only when the user
// presses Update on that app. Replaces one .nro that is there, inside /switch; never those of
// CardsNX, SwitchU or HeliumNX itself. The old file goes when the new one is complete.
bool canReplaceHomebrew(std::string_view path);
// `fill` writes the new one with the function it gets, in pieces. When it returns false, or the card
// gives back something else than was written, the old one stays.
using Write = std::function<bool(const void* data, size_t size)>;
// good: looks at the new file (its real path) before it takes the place of the old one.
bool replaceHomebrew(std::string_view path, const std::function<bool(const Write&)>& fill, const std::function<bool(const std::string&)>& good = {});
// At startup: puts the old file back, or clears up, when that was cut off. True if there was something.
bool repairHomebrew();

// The ninth exception: a homebrew inside /switch that the user deletes, after a confirmation. Never those of CardsNX,
// SwitchU or HeliumNX itself.
bool canDeleteHomebrew(std::string_view path);
// The folder that can go with it: the one its .nro is in. Empty when there is none: directly in /switch.
std::string homebrewFolder(std::string_view path);
struct FolderFacts {
    bool known = false;  // all of it could be read
    bool own = false;    // HeliumNX is in it: it cannot go
    uint64_t bytes = 0;
    int files = 0;
    std::vector<std::string> apps;  // other homebrew in it, as paths from this folder
};
// stop: gives up soon, with known = false.
FolderFacts lookInFolder(std::string_view folder, std::string_view nroPath, const std::atomic<bool>& stop);
// withFolder: homebrewFolder() with everything in it. The .nro goes last, so what was cut off can be done again.
// gone counts the files. False: something is still there.
bool deleteHomebrew(std::string_view path, bool withFolder, std::atomic<int>& gone);

// Read-only helpers need no guard.
struct Entry {
    std::string name;
    bool folder = false;
    uint64_t size = 0;
};
// All of a folder at once (its real path): one that changes while it is read can skip some. ok turns false when not all could be read.
std::vector<Entry> entriesIn(const std::string& realFolder, bool& ok);
bool readFile(std::string_view path, std::string& out, size_t maxSize = 16 * 1024 * 1024);
FILE* openRead(std::string_view path);
bool exists(std::string_view path);

inline std::string join(std::string_view folder, std::string_view name) {
    std::string path(folder);
    return path.append("/").append(name);
}
long fileSize(std::string_view path);  // -1 if missing

}  // namespace ltnx::fs
