// Copyright (C) 2026 JhondyDario
// SPDX-License-Identifier: GPL-3.0-only
#include "core/greeny.hpp"

#include <cstdio>
#include <set>
#include <string>

#include "core/fs.hpp"
#include "core/text.hpp"

namespace ltnx {
namespace {

constexpr const char* kFolder = "/config/greeny";
constexpr size_t kMaxFile = 256 * 1024;  // a list is a few KB

template <class F>
void eachLine(std::string_view text, F&& f) {
    while (!text.empty()) {
        const size_t end = text.find('\n');
        if (const std::string_view line = trim(text.substr(0, end)); !line.empty()) f(line);
        if (end == std::string_view::npos) break;
        text.remove_prefix(end + 1);
    }
}

GreenyCounts::Count countFiles(const std::string& list, const std::string& unlocked) {
    std::string names, got;
    if (!fs::readFile(list, names, kMaxFile)) return {};
    fs::readFile(unlocked, got, kMaxFile);  // not there: nothing unlocked yet
    return countGreeny(names, got);
}

}  // namespace

GreenyCounts::Count countGreeny(std::string_view list, std::string_view unlocked) {
    std::set<std::string_view> ids, got;
    eachLine(list, [&](std::string_view line) {
        const size_t end = line.find(']');
        if (line[0] != '[' || end == std::string_view::npos) return;
        if (const std::string_view id = trim(line.substr(1, end - 1)); !id.empty()) ids.insert(id);
    });
    eachLine(unlocked, [&](std::string_view line) {
        if (const std::string_view id = trim(line.substr(0, line.find('|'))); ids.contains(id)) got.insert(id);
    });
    return {int(got.size()), int(ids.size())};
}

GreenyMap readGreeny(const std::vector<uint64_t>& ids) {
    GreenyMap all;
    if (!fs::exists(kFolder)) return all;
    for (const uint64_t id : ids) {
        char name[17];
        std::snprintf(name, sizeof name, "%016llX", static_cast<unsigned long long>(id));
        const std::string folder = std::string(kFolder) + "/", file = name;
        const GreenyCounts c {countFiles(folder + "info/" + file + ".txt", folder + "unlocked/" + file + ".txt"),
                              countFiles(folder + "stamps/" + file + ".inf", folder + "stamped/" + file + ".txt")};
        if (c.any()) all[id] = c;
    }
    return all;
}

void Greeny::ask(std::vector<uint64_t> ids) {
    ids_ = std::move(ids);
    start();
}

void Greeny::start() {
    wanted_ = asked_;
    if (asked_) return;
    asked_ = task_.start([this, ids = ids_] {
        setup_();
        GreenyMap all = readGreeny(ids);
        const std::lock_guard lock(mutex_);
        got_ = std::move(all);
    });
}

bool Greeny::poll(uint64_t now) {
    if (at_ && now >= at_) at_ = 0, start();
    if (!asked_ || !task_.done()) return false;
    asked_ = false;
    bool changed = false;
    {
        const std::lock_guard lock(mutex_);
        changed = got_ != all_;
        if (changed) all_ = std::move(got_);
        got_.clear();
    }
    if (wanted_) start();
    return changed;
}

}  // namespace ltnx
