// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// What the user has to hear about while HeliumNX is open: a low battery, a controller that
// is gone, the game card, downloads. Compares each reading of the system with the one before.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "platform/platform.hpp"

namespace ltnx {

struct Notice {
    enum class Kind { Battery, SdOut, PadGone, CardIn, CardOut, Downloaded, DownloadFailed, ConsoleUpdate, NotSaved, Emuiibo };
    Kind kind;
    std::string title, text;
};

class Watcher {
public:
    using NameOf = std::function<std::string(uint64_t appId)>;  // empty: unknown

    // A new reading.
    std::vector<Notice> look(const SystemStatus& st, uint64_t now, const NameOf& nameOf);
    // Between readings, for things that need a moment to be sure.
    std::vector<Notice> tick(uint64_t now);
    int wakeMs(uint64_t now) const;  // when tick() may have something; -1: nothing waits
    // Back from sleep or a game: controllers come back one by one, and what changed meanwhile is old news.
    void settle(uint64_t now);
    void forgetDownload(uint64_t appId) { downloads_.erase(appId); }  // stopped by the user
    bool cardChanged() { return std::exchange(cardChanged_, false); }

private:
    bool first_ = true, sdSeen_ = false, sdOut_ = false, cardChanged_ = false;
    int warned_ = 100;  // the battery level that was told
    int card_ = -1, consoleUpdate_ = -1;
    uint64_t settleUntil_ = 0, missingSince_ = 0;
    std::map<std::string, int> pads_, seen_;  // told, and in the last reading: how many of each name
    std::map<uint64_t, GameDownload::State> downloads_;
};

// One entry of the system's list of games (nn::ns::ApplicationView, 0x50 bytes): its download, if it has one that is not done.
bool parseDownload(const uint8_t (&view)[0x50], GameDownload& out);
std::string downloadText(const GameDownload& d);  // "Downloading, 43%"

// Does starting a game with these age ratings take the parental PIN? `allowed`: the age that is set.
// Rather once too often: a game without a rating asks too.
bool needsPin(int allowed, const signed char* ages, int count);

}  // namespace ltnx
