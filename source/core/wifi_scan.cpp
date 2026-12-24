// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/wifi_scan.hpp"

#include <algorithm>

namespace ltnx {
namespace {
// Where things are in an entry. The rest: the address, strength in dBm and channel.
constexpr size_t kName = 1, kMaxName = 32, kBars = 44, kAuthentication = 48, kEncryption = 49, kSupported = 51;
constexpr uint8_t kOpen = 1;
}  // namespace

std::vector<FoundNetwork> parseWifiScan(const uint8_t* data, size_t count) {
    std::vector<FoundNetwork> out;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* e = data + i * kScanEntrySize;
        const size_t length = e[0];
        if (!length || length > kMaxName) continue;
        FoundNetwork n;
        n.name.assign(reinterpret_cast<const char*>(e + kName), length);
        if (std::any_of(n.name.begin(), n.name.end(), [](char c) { return uint8_t(c) < 32 || c == 127; })) continue;  // hidden ones can be all zeros
        n.bars = std::min<int>(e[kBars], 3);
        n.authentication = e[kAuthentication], n.encryption = e[kEncryption];
        n.open = n.authentication == kOpen;
        n.usable = e[kSupported] != 0;
        const auto same = std::find_if(out.begin(), out.end(), [&](const FoundNetwork& o) { return o.name == n.name; });
        if (same == out.end()) out.push_back(std::move(n));
        else if (n.usable != same->usable ? n.usable : n.bars > same->bars) *same = std::move(n);
    }
    std::stable_sort(out.begin(), out.end(), [](const FoundNetwork& a, const FoundNetwork& b) { return a.usable != b.usable ? a.usable : a.bars > b.bars; });
    return out;
}

}  // namespace ltnx
