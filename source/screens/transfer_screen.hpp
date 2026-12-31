// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// File transfer (Quick settings): the SD card on a PC over USB (MTP, which stays on until it is turned off or the console restarts), or
// in a browser over Wi-Fi, on a page of its own. Also the album to a phone, on the page that Settings has too.
#pragma once

#include <nanovg.h>

#include <cstdint>
#include <string>
#include <utility>

#include "platform/platform.hpp"

namespace ltnx {

class TransferScreen {
public:
    enum class Action { None, Redraw, Wifi, Usb, Shots, Done };

    void open() { touch_ = false, note_.clear(); }
    void setNote(std::string text) { note_ = std::move(text); }
    void setUsb(bool on, std::string text) { usbOn_ = on, usbText_ = std::move(text); }
    Action handle(const Input& in);
    void draw(NVGcontext* vg, uint64_t now) const;

private:
    Action choose(int item);
    int item_ = 0;  // Wi-Fi, USB, the album
    bool touch_ = false, usbOn_ = false;
    int above_ = 0;  // the card to go back up to
    std::string usbText_, note_;
};

}  // namespace ltnx
