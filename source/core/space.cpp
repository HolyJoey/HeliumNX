// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/space.hpp"

#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

#include <vector>

#include "core/fs.hpp"

namespace ltnx {
namespace {

constexpr uint64_t kSettleMs = 250;  // an app that only passes by is not looked up

bool isNro(const std::string& name) { return name.size() > 4 && strcasecmp(name.c_str() + name.size() - 4, ".nro") == 0; }

}  // namespace

bool homebrewSpace(const std::string& sdRoot, const std::string& nroPath, const std::atomic<bool>& stop, uint64_t& bytes) {
    struct stat st {};
    if (stat((sdRoot + nroPath).c_str(), &st) != 0) return false;
    const uint64_t own = uint64_t(st.st_size);
    bytes = own;
    const std::string top = nroPath.substr(0, nroPath.rfind('/'));
    if (top.empty() || strcasecmp(top.c_str(), "/switch") == 0) return true;

    uint64_t sum = 0;
    std::vector<std::string> folders {sdRoot + top};
    for (bool first = true; !folders.empty(); first = false) {
        const std::string folder = std::move(folders.back());
        folders.pop_back();
        DIR* d = opendir(folder.c_str());
        if (!d) continue;
        int apps = 0;
        while (const dirent* e = readdir(d)) {
            if (stop) break;
            const std::string name = e->d_name;
            if (name == "." || name == "..") continue;
            const std::string path = fs::join(folder, name);
            if (lstat(path.c_str(), &st) != 0) continue;
            if (S_ISDIR(st.st_mode)) folders.push_back(path);
            else if (S_ISREG(st.st_mode)) sum += uint64_t(st.st_size), apps += isNro(name);
        }
        closedir(d);
        if (stop) return false;
        if (first && apps > 1) return true;  // a shared folder says nothing about this app
    }
    bytes = sum;
    return true;
}

SpaceFinder::~SpaceFinder() { stopWorker(); }

void SpaceFinder::stopWorker() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
    stop_ = finished_ = false;
    counting_.clear();
}

void SpaceFinder::ask(const AppEntry* e, uint64_t now) {
    std::string key = e ? entryKey(*e) : std::string();
    if (key == wanted_) return;
    wanted_ = std::move(key);
    since_ = now;
    if (e) entry_ = *e;
    if (!counting_.empty()) stop_ = true;  // gives up at the next file; poll() tidies up
}

bool SpaceFinder::poll(uint64_t now) {
    if (!counting_.empty()) {
        if (!finished_) return false;
        const std::string key = counting_;
        const bool dropped = stop_ && !result_.known;
        const AppSpace got = result_;
        stopWorker();
        if (!dropped) done_[key] = got;
        return key == wanted_;
    }
    if (wanted_.empty() || done_.contains(wanted_) || now < since_ + kSettleMs) return false;
    if (entry_.kind == AppEntry::Kind::Game) {
        AppSpace s;
        s.known = game_(entry_.appId, s);
        done_[wanted_] = s;
        return true;
    }
    counting_ = wanted_;
    result_ = {};
    worker_ = std::thread([this, path = entry_.nroPath] {
        if (setup_) setup_();
        AppSpace s;
        s.known = homebrewSpace(sdRoot_, path, stop_, s.sd);
        result_ = s;
        finished_ = true;
    });
    return false;
}

int SpaceFinder::wakeMs() const { return !counting_.empty() || (!wanted_.empty() && !done_.contains(wanted_)) ? 100 : -1; }

const AppSpace* SpaceFinder::find(const AppEntry& e) const {
    const auto it = done_.find(entryKey(e));
    return it == done_.end() ? nullptr : &it->second;
}

void SpaceFinder::clear() {
    stopWorker();
    done_.clear();
}

}  // namespace ltnx
