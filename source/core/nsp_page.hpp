// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The page of the NSP Installer: files dropped on it go to the console in parts, one after the other. A
// part that got lost is sent again, so a short gap in the Wi-Fi does no harm. Served by core/phone_link.
#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

#include "core/installer.hpp"

namespace ltnx {

constexpr size_t kNspPart = 4 * 1024 * 1024;

// What the page's script asks. Every answer is one line: "ok <where to go on> <id>", "done <text>" or
// "error <text>".
class NspUpload {
public:
    explicit NspUpload(Inbox& inbox) : inbox_(inbox) {}
    std::string start(const std::string& name, uint64_t size);
    std::string part(int id, uint64_t at, std::string_view data);
    std::string cancel(int id);
    void tick();  // often: gives up on a page that says nothing any more
    void drop();  // gives up now

    static constexpr int kSilentSeconds = 60;

private:
    using Clock = std::chrono::steady_clock;
    std::string finish(bool complete);

    Inbox& inbox_;
    int id_ = 0;
    bool open_ = false;
    uint64_t at_ = 0, size_ = 0;
    std::string last_;  // how the one with id_ ended
    Clock::time_point heard_;
};

std::string nspPage(const std::string& token);  // what is between the page's head and end

}  // namespace ltnx
