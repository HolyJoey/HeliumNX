// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// NSP Installer (Quick settings): games, updates and DLC from a PC or phone, over Wi-Fi or a USB cable. It
// listens only while one of the two is open on the screen.
#pragma once

#include <nanovg.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/installer.hpp"
#include "core/nsp_page.hpp"
#include "core/pc_link.hpp"
#include "core/phone_link.hpp"
#include "platform/platform.hpp"
#include "ui/phone_code.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class InstallScreen {
public:
    enum class Action { None, Redraw, Done };

    explicit InstallScreen(Platform& p) : p_(p), usb_(p, p.sdRoot(), &installer_) {}
    ~InstallScreen() { close(); }
    InstallScreen(const InstallScreen&) = delete;
    InstallScreen& operator=(const InstallScreen&) = delete;

    void open();
    void close();  // stops everything; what is not complete is removed
    bool on() const { return way_ != Way::None; }
    bool busy() const { return installer_.busy(); }
    void askStop() { stopAsked_ = true; }
    void rest();  // around sleep: what is on its way is dropped, the page stays open
    void wake();
    bool takeInstalled();  // something new is on the console, once
    bool poll(uint64_t now, const std::string& ip);  // true: something to draw
    Action handle(const Input& in);
    void draw(NVGcontext* vg, uint64_t now);

private:
    enum class Way : uint8_t { None, Wifi, Usb };
    void begin(Way way);
    void end();
    void readSpace();
    void setTarget(bool toSd);
    Action choose(int item);
    void drawMenu(NVGcontext* vg);
    void drawList(NVGcontext* vg) const;
    void drawUsb(NVGcontext* vg) const;

    Platform& p_;
    Installer installer_;
    PcLink usb_;
    PhoneLink page_;
    NspUpload upload_ {installer_};
    ui::PhoneCode code_;
    Way way_ = Way::None;
    std::atomic<bool> toSd_ {true};
    std::atomic<uint64_t> openGame_ {0};  // for the installer's thread
    StorageSpace sd_, console_;
    int row_ = 0;  // Wi-Fi, USB, where to
    bool stopAsked_ = false, touch_ = false;
    uint32_t seen_ = 0, installed_ = 0;
    std::vector<InstallItem> items_;
};

// The two large cards, 0 and 1: over Wi-Fi and over USB. Also on the File transfer page. on: it is busy now.
ui::Rect wayCard(int i);
void drawWayCard(NVGcontext* vg, int i, ui::Symbol symbol, const char* name, const std::string& about, bool on);

}  // namespace ltnx
