// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/watch.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <cstring>

namespace ltnx {
namespace {

constexpr uint64_t kSettleMs = 20000;  // after sleep, controllers take a while
constexpr uint64_t kGoneMs = 6000;     // a Joy-Con that is taken off is away for a moment

std::map<std::string, int> countOf(const std::vector<std::string>& names) {
    std::map<std::string, int> n;
    for (const auto& name : names) ++n[name];
    return n;
}
int countIn(const std::map<std::string, int>& m, const std::string& name) {
    const auto it = m.find(name);
    return it == m.end() ? 0 : it->second;
}

}  // namespace

void Watcher::settle(uint64_t now) {
    settleUntil_ = now + kSettleMs;
    missingSince_ = 0;
    pads_ = seen_;
}

std::vector<Notice> Watcher::look(const SystemStatus& st, uint64_t now, const NameOf& nameOf) {
    using K = Notice::Kind;
    std::vector<Notice> out;
    auto named = [&](uint64_t id, const char* other) {
        std::string n = id ? nameOf(id) : std::string();
        return n.empty() ? std::string(other) : n;
    };

    if (st.hasSd) sdSeen_ = true, sdOut_ = false;
    else if (sdSeen_ && !sdOut_) {
        sdOut_ = true;
        out.push_back({K::SdOut, tr("The SD card is out"), tr("Put it back and restart the console. Nothing can be saved now.")});
    }

    if (st.battery >= 0) {
        if (st.charging || st.battery > 20) warned_ = 100;
        else if (const int level = st.battery <= 5 ? 5 : st.battery <= 15 ? 15 : 100; level < warned_) {
            warned_ = level;
            out.push_back({K::Battery, tr("Battery at ") + std::to_string(st.battery) + "%", level == 5 ? tr("The console turns off soon. Connect the charger.") : tr("Connect the charger.")});
        }
    }

    seen_ = countOf(st.pads);
    if (first_ || now < settleUntil_) {
        pads_ = seen_;
        missingSince_ = 0;
    } else {
        for (const auto& [name, n] : seen_) pads_[name] = std::max(pads_[name], n);
        const bool missing = std::any_of(pads_.begin(), pads_.end(), [&](const auto& p) { return countIn(seen_, p.first) < p.second; });
        if (!missing) missingSince_ = 0;
        else if (!missingSince_) missingSince_ = now;
    }

    if (st.card >= 0 && st.card != card_) {
        if (card_ >= 0) {
            cardChanged_ = true;
            const uint64_t id = st.cardApps.empty() ? 0 : st.cardApps.front();
            if (st.card) out.push_back({K::CardIn, named(id, tr("A game card")), tr("The game card is in the console.")});
            else out.push_back({K::CardOut, tr("The game card is out"), tr("Put it back to play its game.")});
        }
        card_ = st.card;
    }

    std::map<uint64_t, GameDownload::State> downloads;
    for (const auto& d : st.downloads) downloads[d.appId] = d.state;
    for (const auto& [id, state] : downloads) {
        const auto before = downloads_.find(id);
        if (before == downloads_.end() || before->second == state) continue;
        if (state == GameDownload::State::NoSpace) out.push_back({K::DownloadFailed, tr("No room for ") + named(id, tr("a download")), tr("Make room on the SD card or the console.")});
        if (state == GameDownload::State::Failed) out.push_back({K::DownloadFailed, named(id, tr("A download")) + tr(" did not download"), tr("The console stopped it.")});
    }
    for (const auto& [id, state] : downloads_)
        if (!downloads.contains(id) && state != GameDownload::State::Failed) out.push_back({K::Downloaded, named(id, tr("A game")), tr("The download is done.")});
    downloads_ = std::move(downloads);

    if (st.consoleUpdate >= 0) {
        if (st.consoleUpdate == 2 && consoleUpdate_ != 2)
            out.push_back({K::ConsoleUpdate, tr("A console update is waiting"), tr("Do not install it before Atmosph\xC3\xA8re supports it.")});
        consoleUpdate_ = st.consoleUpdate;
    }
    first_ = false;
    return out;
}

std::vector<Notice> Watcher::tick(uint64_t now) {
    std::vector<Notice> out;
    if (!missingSince_ || now < missingSince_ + kGoneMs) return out;
    missingSince_ = 0;
    for (const auto& [name, n] : pads_)
        if (countIn(seen_, name) < n) out.push_back({Notice::Kind::PadGone, name + tr(" is disconnected"), tr("Press a button on it to connect it again.")});
    pads_ = seen_;
    return out;
}

int Watcher::wakeMs(uint64_t now) const {
    if (!missingSince_) return -1;
    return now >= missingSince_ + kGoneMs ? 0 : int(missingSince_ + kGoneMs - now);
}

bool parseDownload(const uint8_t (&view)[0x50], GameDownload& out) {
    int64_t done = 0, total = 0;
    std::memcpy(&out.appId, view, 8);
    std::memcpy(&done, view + 0x10, 8);
    std::memcpy(&total, view + 0x18, 8);
    const uint8_t state = view[0x24];
    if (state > 3 || total <= 0 || done < 0 || done >= total) return false;  // 4: finished
    out.done = uint64_t(done), out.total = uint64_t(total);
    out.state = GameDownload::State(state);
    return true;
}

std::string downloadText(const GameDownload& d) {
    const std::string percent = std::to_string(d.total ? d.done * 100 / d.total : 0) + "%";
    switch (d.state) {
        case GameDownload::State::Running: return "Downloading, " + percent;
        case GameDownload::State::Paused: return tr("Download paused at ") + percent;
        case GameDownload::State::NoSpace: return tr("No room to download it");
        case GameDownload::State::Failed: return tr("The download stopped at ") + percent;
    }
    return {};
}

bool needsPin(int allowed, const signed char* ages, int count) {
    int oldest = -1;
    for (int i = 0; i < count; ++i) oldest = std::max(oldest, int(ages[i]));
    return oldest < 0 || oldest > allowed;
}

}  // namespace ltnx
