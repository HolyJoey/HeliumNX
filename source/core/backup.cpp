// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/backup.hpp"

#include <dirent.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "core/fs.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {

constexpr const char* kConfig = "/config/HolyLauncher/";
constexpr const char* kFiles[] = {"start.json", "settings.json", "options.json", "apps.json"};

std::string folderOf(const std::string& name) { return std::string(kConfig) + "backups/" + name; }

}  // namespace

bool isBackupName(const std::string& name) {
    static constexpr std::string_view kShape = "0000-00-00 00-00-00";
    if (name.size() < kShape.size() || name.size() > kShape.size() + 3) return false;
    for (size_t i = 0; i < kShape.size(); ++i) {
        const auto c = static_cast<unsigned char>(name[i]);
        if (kShape[i] == '0' ? !std::isdigit(c) : name[i] != kShape[i]) return false;
    }
    return std::all_of(name.begin() + long(kShape.size()), name.end(), [](char c) { return c == '-' || std::isdigit(static_cast<unsigned char>(c)); });
}

std::string makeBackup(std::time_t now) {
    std::tm tm {};
    localtime_r(&now, &tm);
    char stamp[24];
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H-%M-%S", &tm);
    std::string name = stamp;
    for (int i = 2; fs::exists(folderOf(name)) && i < 100; ++i) name = std::string(stamp) + "-" + std::to_string(i);

    int copied = 0;
    for (const char* file : kFiles) {
        std::string data;
        if (!fs::readFile(std::string(kConfig) + file, data)) continue;  // never saved: nothing to keep
        if (!fs::makeDirs(folderOf(name)) || !fs::writeFileAtomic(folderOf(name) + "/" + file, data)) return {};
        ++copied;
    }
    LOG("backup: %d files in %s", copied, name.c_str());
    return copied ? name : std::string();
}

std::vector<std::string> listBackups(const std::string& sdRoot) {
    std::vector<std::string> out;
    DIR* d = opendir((sdRoot + kConfig + "backups").c_str());
    if (!d) return out;
    while (const dirent* e = readdir(d))
        if (isBackupName(e->d_name)) out.emplace_back(e->d_name);
    closedir(d);
    std::sort(out.rbegin(), out.rend());
    return out;
}

bool restoreBackup(const std::string& name, std::time_t now) {
    if (!isBackupName(name)) return false;
    std::string layout;
    if (!fs::readFile(folderOf(name) + "/start.json", layout) || layout.empty()) return false;
    if (makeBackup(now).empty()) return false;  // no way back: do not touch anything
    bool ok = true;
    for (const char* file : kFiles) {
        const std::string to = std::string(kConfig) + file;
        std::string data;
        if (fs::readFile(folderOf(name) + "/" + file, data)) ok = fs::writeFileAtomic(to, data) && ok;
        else if (fs::exists(to)) ok = fs::removeFile(to) && ok;
    }
    LOG("backup: %s %s", name.c_str(), ok ? "restored" : "only partly restored");
    return ok;
}

std::string backupTitle(const std::string& name) {
    static const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (!isBackupName(name)) return name;
    const int month = std::clamp(std::atoi(name.substr(5, 2).c_str()), 1, 12);
    return std::to_string(std::atoi(name.substr(8, 2).c_str())) + " " + kMonths[month - 1] + " " + name.substr(0, 4) + ", " +
           name.substr(11, 2) + ":" + name.substr(14, 2);
}

}  // namespace ltnx
