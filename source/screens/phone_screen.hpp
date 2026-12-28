// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Something with a phone: screenshots to it, a picture from it, or a problem report. Shows the code to
// scan and what to do. The page itself is core/phone_link.
#pragma once

#include <nanovg.h>

#include <cstdint>
#include <string>
#include <vector>

#include "core/phone_link.hpp"
#include "platform/platform.hpp"
#include "ui/phone_code.hpp"

namespace ltnx {

class PhoneScreen {
public:
    enum class Action { None, Redraw, Picture, Done };

    explicit PhoneScreen(Platform& p) : p_(p) {}
    struct Text {
        std::string title, about;
        std::vector<std::string> steps;
        std::string end;      // below the steps
        std::string offline;  // the same without a network, when there is a direct address
        std::vector<std::string> offlineSteps = {};
    };
    // direct: the address for the code when the console is offline; empty: no code then
    void open(PhoneJob job, Text text, std::string direct = {});
    void close() { link_.stop(); }
    void rest() { link_.rest(); }  // around sleep
    void wake() { link_.wake(); }
    void setNote(std::string text) { note_ = std::move(text); }
    Action handle(const Input& in) const;
    // Picture: one came in, takePicture() has it.
    Action poll(const std::string& ip);
    std::string takePicture() { return std::move(picture_); }
    void draw(NVGcontext* vg, uint64_t now);

private:
    Platform& p_;
    PhoneLink link_;
    ui::PhoneCode code_;
    Text text_;
    std::string direct_, note_, picture_;
    bool isDirect_ = false;
};

// The left half of a page with a code: title, what it is about and the steps. Returns where it ends.
float drawPhoneText(NVGcontext* vg, const std::string& title, const std::string& about, const std::vector<std::string>& steps);
constexpr float kPhoneCodeX = 864, kPhoneCodeY = 176;

}  // namespace ltnx
