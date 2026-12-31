// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The first start: welcome (with or without the tour), pick a style, then a key for the artwork (or skip that). The key page is also what
// Settings > Look opens: a code to scan, so the key can be pasted on a phone, or the console's keyboard. When CardsNX or SwitchU has a key,
// it is offered first.
#pragma once

#include <nanovg.h>

#include <cstdint>
#include <string>

#include "core/phone_link.hpp"
#include "core/steamgrid_key.hpp"
#include "platform/platform.hpp"
#include "ui/phone_code.hpp"

namespace ltnx {

class SetupScreen {
public:
    enum class Action { None, Redraw, StyleChanged, KeySaved, Done };

    explicit SetupScreen(Platform& p) : p_(p) {}
    void openFirst(int style, bool hasKey);  // without the key page when there is a key already
    void openKey();                          // only the key
    void close() { phone_.stop(); }
    void rest() { phone_.rest(); }  // around sleep
    void wake() { phone_.wake(); }
    bool first() const { return first_; }
    bool wantsTour() const { return tour_; }
    int style() const { return style_; }
    void setMusic(bool on) { music_ = on; }  // for the label of Y, which the app does

    Action handle(const Input& in);
    // Takes in the key a phone sent. ip: of the console, empty when offline.
    Action poll(const std::string& ip);
    void draw(NVGcontext* vg, uint64_t now);

private:
    void toKey();
    void askPhone();
    Action save(const std::string& key);
    void drawStyles(NVGcontext* vg);
    void drawKey(NVGcontext* vg);
    void drawOffer(NVGcontext* vg);

    Platform& p_;
    PhoneLink phone_;
    ui::PhoneCode code_;
    bool welcome_ = false, tour_ = false, music_ = false;
    bool first_ = false, hasKey_ = false, onKey_ = false, touch_ = false;
    int style_ = 0;
    std::string note_;
    OtherKey offer_;  // of another launcher on this SD card: asked first
};

}  // namespace ltnx
