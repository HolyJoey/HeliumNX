// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// "MTP" in Quick settings: the SD card on a PC over USB while HolyLauncher runs. Owns the USB port and
// the thread that answers the PC (core/mtp.hpp); the main loop only asks how it goes.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "core/mtp.hpp"

namespace ltnx {

// What it needs from the system it runs on.
class PcLinkHost {
public:
    virtual ~PcLinkHost() = default;
    // Takes the USB port. Null, with a reason for the user, if that is not possible.
    virtual std::unique_ptr<mtp::Pipe> openUsb(std::string& error) = 0;
    // Keep going when the HOME menu is open.
    virtual void keepRunning(bool on) = 0;
    // No automatic sleep.
    virtual void keepAwake(bool on) = 0;
    // HolyLauncher's own file is open for the pictures inside it; closed, the PC can replace it.
    virtual void openBundle(bool open) = 0;
    // An empty file that may pass 4 GB.
    virtual bool createBigFile(const std::string& realPath) = 0;
    virtual void setupUsbThread(int worker) = 0;
};

class PcLink {
public:
    // inbox: for the NSP Installer, instead of the SD card.
    PcLink(PcLinkHost& host, std::string root, Inbox* inbox = nullptr) : host_(host), root_(std::move(root)), inbox_(inbox) {}
    ~PcLink() { set(false); }
    PcLink(const PcLink&) = delete;
    PcLink& operator=(const PcLink&) = delete;

    // Does nothing when it is so already. A file on its way is dropped, the old one stays.
    // Another app has the port: it stays off, with the reason in text(). Never tried again by itself, that
    // could take the port from an app that lets go of it for a moment.
    void set(bool on);
    bool on() const { return on_; }
    // The console slept, which cuts the cable. If the PC is not back in a few seconds the port is opened again.
    void woke(uint64_t now) { reopenAt_ = on_ ? now + kReopenMs : 0; }
    static constexpr uint64_t kReopenMs = 4000;
    // One line for the user: "Plug in the USB cable", "Receiving mod.ff, 45%".
    std::string text() const;
    std::string shortText() const;  // the same in two or three words
    bool copying() const;
    bool connected() const { return connected_; }  // a PC is there: the console stays awake
    // Call every time round the main loop. True: text() is different now.
    bool poll(uint64_t now);
    // Files changed, and the PC has been quiet for two seconds. Once per time.
    bool takeChanged() { return std::exchange(changed_, false); }
    // HolyLauncher's own file is a new one. Once per time.
    bool takeReplaced() { return std::exchange(replaced_, false); }

    // Is this file, or a folder it is in, the running HolyLauncher?
    static bool isOwnFile(const std::string& path);

private:
    void run();
    void beforeChange(const std::string& path);

    PcLinkHost& host_;
    std::string root_;
    Inbox* inbox_;
    bool on_ = false;
    std::string error_, shown_;
    std::unique_ptr<mtp::Pipe> pipe_;
    std::unique_ptr<mtp::Server> server_;
    std::thread thread_;
    std::atomic<bool> stop_ {false}, connected_ {false};
    std::atomic<bool> wantBundleClosed_ {false}, bundleClosed_ {false};
    bool awake_ = false, waiting_ = false, changed_ = false, replaced_ = false;
    uint32_t seen_ = 0;
    uint64_t changedAt_ = 0, reopenAt_ = 0;
};

}  // namespace ltnx
