// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The Wi-Fi networks nearby, from the console's own search.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ltnx {

struct FoundNetwork {
    std::string name;
    int bars = 0;        // 0-3
    bool open = false;   // no password
    bool usable = true;  // false: a kind the console cannot use, such as one with a user name
    uint8_t authentication = 0, encryption = 0;  // as the console numbers them, to save it with
};

constexpr size_t kScanEntrySize = 52;  // nn::nifm::detail::sf::AccessPointData
// Strongest first, every name once, without hidden ones.
std::vector<FoundNetwork> parseWifiScan(const uint8_t* data, size_t count);

}  // namespace ltnx
