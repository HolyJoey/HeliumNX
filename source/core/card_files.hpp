// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// What a PC or phone may do with the SD card: over USB (core/mtp) and Wi-Fi (core/file_share). Only what
// the user asks for there comes here; HeliumNX's own files go through core/fs.
#pragma once

#include <string>
#include <string_view>

namespace ltnx::card {

// A name that can be a file on the SD card: no slashes, no "..", nothing FAT refuses.
bool isGoodName(std::string_view name);
// The folders with everything that is installed: /Nintendo, /emuMMC, and in there each emuMMC and its own Nintendo
// folder. One wrong click would take all games, so they are never deleted as a whole.
bool holdsGames(const std::string& path);
// The launcher itself, or a folder it is in. It is open while it runs.
bool isOwnFile(const std::string& path);

// These take real paths, with the card's root in front.
// How a name is written on the card already: FAT sees "A.txt" and "a.txt" as the same file.
std::string nameOnCard(const std::string& realFolder, const std::string& name);
// The complete new file takes its place; the old one waits at `aside` until that worked.
bool putInPlace(const std::string& part, const std::string& to, const std::string& aside);
bool removeTree(const std::string& realPath, int depth = 0);

}  // namespace ltnx::card
