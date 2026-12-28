// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/pc_link.hpp"

#include <strings.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <utility>

#include "core/fs.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {

constexpr const char* kOwnFile = "/switch/HeliumNX/HeliumNX.nro";
constexpr uint64_t kQuietMs = 2000;

}  // namespace

bool PcLink::isOwnFile(const std::string& path) {
    const std::string own = kOwnFile;
    return !path.empty() && path.size() <= own.size() && strncasecmp(path.c_str(), own.c_str(), path.size()) == 0 &&
           (path.size() == own.size() || own[path.size()] == '/');
}

void PcLink::set(bool on) {
    reopenAt_ = 0;
    if (on == on_) return;
    if (on) {
        error_.clear();
        pipe_ = host_.openUsb(error_);
        if (!pipe_) {
            LOG("usb: not started: %s", error_.c_str());
            return;
        }
        mtp::Hooks hooks;
        hooks.beforeChange = [this](const std::string& path) { beforeChange(path); };
        hooks.readOwn = [](const std::string& path, std::string& data) {
            if (strcasecmp(path.c_str(), log::kFile) != 0) return false;
            log::close();
            const bool ok = fs::readFile(log::kFile, data, 1024 * 1024);
            log::open();
            return ok;
        };
        hooks.createBig = [this](const std::string& path) { return host_.createBigFile(path); };
        hooks.inbox = inbox_;
        hooks.threadSetup = [this] { host_.setupUsbThread(1); };
        server_ = std::make_unique<mtp::Server>(root_, *pipe_, std::move(hooks));
        seen_ = 0;
        stop_ = connected_ = wantBundleClosed_ = false;
        host_.keepRunning(true);
        thread_ = std::thread([this] { run(); });
        on_ = true;
        LOG("usb: on");
        return;
    }
    stop_ = true;
    pipe_->stop();
    if (thread_.joinable()) thread_.join();
    if (std::exchange(waiting_, false) || server_->changes() != seen_) changed_ = true;
    server_.reset();
    pipe_.reset();
    on_ = false;
    connected_ = false;
    host_.keepRunning(false);
    if (std::exchange(awake_, false)) host_.keepAwake(false);
    if (bundleClosed_.exchange(false)) {
        host_.openBundle(true);
        replaced_ = true;
    }
    log::open();
    LOG("usb: off");
}

void PcLink::run() {
    host_.setupUsbThread(0);
    while (!stop_) {
        if (!pipe_->ready(1000)) continue;
        connected_ = true;
        LOG("usb: connected");
        server_->serve();
        connected_ = false;
        LOG("usb: disconnected");
    }
}

// USB thread. The bundle belongs to the main thread: ask it, and wait for the answer.
// Files that are open stay on the card: the launcher itself, and the log next to it.
void PcLink::beforeChange(const std::string& path) {
    const bool logFile = strcasecmp(path.c_str(), log::kFile) == 0;
    if (!logFile && !isOwnFile(path)) return;
    if (logFile || path.size() < std::string_view(kOwnFile).size()) log::close();  // opened again with the bundle
    wantBundleClosed_ = true;
    for (int i = 0; i < 400 && !bundleClosed_ && !stop_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

bool PcLink::copying() const { return on_ && server_->activity().kind != mtp::Activity::Kind::None; }

std::string PcLink::text() const {
    if (!on_) return error_.empty() ? "Off" : error_;
    const mtp::Activity a = server_->activity();
    if (a.kind == mtp::Activity::Kind::None) return connected_ ? "Connected" : "Plug in the USB cable";
    std::string t = (a.kind == mtp::Activity::Kind::Receiving ? "Receiving " : "Sending ") + a.name;
    if (a.total) t += ", " + std::to_string(std::min<uint64_t>(100, a.done * 100 / a.total)) + "%";
    return t;
}

std::string PcLink::shortText() const {
    if (!on_) return error_.empty() ? "Off" : "USB is in use";
    const mtp::Activity a = server_->activity();
    if (a.kind == mtp::Activity::Kind::None) return connected_ ? "Connected" : "Plug in the cable";
    const std::string t = a.kind == mtp::Activity::Kind::Receiving ? "Receiving" : "Sending";
    return a.total ? t + ", " + std::to_string(std::min<uint64_t>(100, a.done * 100 / a.total)) + "%" : t;
}

bool PcLink::poll(uint64_t now) {
    if (reopenAt_ != 0 && now >= reopenAt_) {
        reopenAt_ = 0;
        if (on_ && !connected_) {
            LOG("usb: no PC after sleep, opening the port again");
            set(false);
            set(true);
        }
    }
    if (on_) {
        if (wantBundleClosed_.exchange(false) && !bundleClosed_) {
            host_.openBundle(false);
            bundleClosed_ = true;
            changedAt_ = now;  // not open again before the change was made
        }
        if (connected_ != awake_) host_.keepAwake(awake_ = connected_);
        const uint32_t n = server_->changes();
        const bool busy = copying();
        if (n != seen_ || busy) {
            if (n != seen_) waiting_ = true;
            seen_ = n;
            changedAt_ = now;
        } else if ((waiting_ || bundleClosed_) && now - changedAt_ > kQuietMs) {
            changed_ = std::exchange(waiting_, false) || changed_;
            if (bundleClosed_) {
                log::open();
                host_.openBundle(true);
                bundleClosed_ = false;
                replaced_ = true;
            }
        }
    }
    std::string t = text();
    if (t == shown_) return false;
    shown_ = std::move(t);
    return true;
}

}  // namespace ltnx
