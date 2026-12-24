// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The code a phone scans to open an address, with the address below it to type instead.
#pragma once

#include <nanovg.h>

#include <cstdint>
#include <string>
#include <vector>

namespace ltnx::ui {

class PhoneCode {
public:
    static constexpr float kSide = 320;
    // True when it is another address than before. online: there is a network.
    bool set(const std::string& url, bool online);
    void clear() { url_.clear(), code_.clear(), online_ = false; }
    bool empty() const { return code_.empty(); }
    // offline: what to do instead, below "The console is offline."
    void draw(NVGcontext* vg, float x, float y, const char* offline, bool showUrl = true) const;

private:
    std::string url_;
    bool online_ = false;
    std::vector<uint8_t> code_;
};

}  // namespace ltnx::ui
