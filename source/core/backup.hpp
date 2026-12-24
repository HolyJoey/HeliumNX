// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Backups of the layout and settings on the SD card itself:
// /config/HolyLauncher/backups/<date and time>/. Pictures and play time are not in them.
#pragma once

#include <ctime>
#include <string>
#include <vector>

namespace ltnx {

// Copies the current files into a new backup named after `now`. Returns its name, empty if it failed.
std::string makeBackup(std::time_t now);
// Names, newest first.
std::vector<std::string> listBackups(const std::string& sdRoot);
// Puts a backup's files back. The files it replaces are backed up first (`now`).
// A file the backup does not have is removed, so everything is as it was then.
bool restoreBackup(const std::string& name, std::time_t now);
// "2026-12-23 19-45-10" as "23 Dec 2026, 19:45".
std::string backupTitle(const std::string& name);
bool isBackupName(const std::string& name);

}  // namespace ltnx
