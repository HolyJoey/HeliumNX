// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/screenshots.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>

#include "core/fs.hpp"

namespace ltnx {
namespace {

bool isDir(const std::string& path) {
    struct stat st {};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Album/2026/12/24/<14 digits of the time><2>-<game>.jpg, and the same below Album/Extra/<game>.
void walk(const std::string& root, const std::string& dir, int depth, const std::atomic<bool>& stop, ShotList& out) {
    DIR* d = opendir((root + dir).c_str());
    if (!d) return;
    std::vector<std::string> dirs;
    while (const dirent* e = stop ? nullptr : readdir(d)) {
        const std::string name = e->d_name;
        if (name[0] == '.') continue;
        const std::string end = name.size() > 4 ? lower(name.substr(name.size() - 4)) : "";
        if (end == ".jpg" || end == ".mp4") {
            if (name.size() < 18 || !std::all_of(name.begin(), name.begin() + 14, [](unsigned char c) { return std::isdigit(c); })) continue;
            (end == ".mp4" ? out.videos : out.shots).push_back({fs::join(dir, name), name.substr(0, 14)});
        } else if (depth > 0) {
            dirs.push_back(fs::join(dir, name));
        }
    }
    closedir(d);
    for (const auto& sub : dirs)
        if (!stop) walk(root, sub, depth - 1, stop, out);
}

}  // namespace

std::string emummcFolder(std::string_view ini) {
    size_t at = 0;
    while (at < ini.size()) {
        const size_t end = std::min(ini.find('\n', at), ini.size());
        std::string line(ini.substr(at, end - at));
        at = end + 1;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string s) {
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
            size_t i = 0;
            while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
            return s.substr(i);
        };
        if (lower(trim(line.substr(0, eq))) != "nintendo_path") continue;
        const std::string value = trim(line.substr(eq + 1));
        return value.empty() ? "" : fs::normalize("/" + value);
    }
    return {};
}

std::vector<Album> findAlbums(const std::string& sdRoot, bool emummc) {
    std::vector<Album> out;
    std::string ini;
    if (fs::readFile("/emuMMC/emummc.ini", ini, 64 * size_t(1024))) {
        const std::string folder = emummcFolder(ini);
        if (!folder.empty() && folder != "/" && lower(folder) != "/nintendo" && isDir(sdRoot + folder + "/Album")) out.push_back({"emuMMC", folder + "/Album"});
    }
    if (isDir(sdRoot + "/Nintendo/Album")) out.insert(emummc ? out.end() : out.begin(), Album {"sysMMC", "/Nintendo/Album"});
    return out;
}

ShotList listShots(const std::string& sdRoot, const std::string& album, const std::atomic<bool>& stop) {
    ShotList out;
    walk(sdRoot, album, 5, stop, out);
    for (auto* list : {&out.shots, &out.videos})
        std::sort(list->begin(), list->end(), [](const Shot& a, const Shot& b) { return a.stamp != b.stamp ? a.stamp > b.stamp : a.path > b.path; });
    return out;
}

void ShotFinder::start(const std::string& album) {
    stop();
    stop_ = done_ = false;
    working_ = true;
    worker_ = std::thread([this, album] {
        if (setup_) setup_();
        found_ = listShots(root_, album, stop_);
        done_ = true;
    });
}

void ShotFinder::stop() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
    working_ = false;
}

bool ShotFinder::poll(ShotList& out) {
    if (!working_ || !done_) return false;
    worker_.join();
    working_ = false;
    out = std::move(found_);
    found_ = {};
    return true;
}

}  // namespace ltnx
