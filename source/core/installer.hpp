// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// NSP Installer: takes files from a cable (core/mtp) or the page on the network (core/phone_link), one at
// a time, and installs each while it comes in. A thread of its own does the checking and writing.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/nsp.hpp"

namespace ltnx {

// Files that someone sends. Called by the thread that receives them.
class Inbox {
public:
    virtual ~Inbox() = default;
    // Is this one that can be taken? size 0: not known.
    virtual bool accepts(const std::string& name, uint64_t size, std::string& error) = 0;
    virtual bool begin(const std::string& name, uint64_t size, std::string& error) = 0;
    // Waits when they come faster than they can be written. False: no more of this one, it failed.
    virtual bool write(const uint8_t* data, size_t size) = 0;
    // After every begin() that was true. complete: all of it came. Waits until it is installed or removed.
    virtual bool end(bool complete, std::string& result) = 0;
    virtual void space(uint64_t& free, uint64_t& total) = 0;
};

struct InstallItem {
    enum class State : uint8_t { Receiving, Finishing, Done, Failed };
    std::string name, text;
    State state = State::Receiving;
    uint64_t done = 0, total = 0;
};

class Installer final : public Inbox {
public:
    using OpenSink = std::function<std::unique_ptr<nsp::Sink>(std::string& error)>;
    Installer() = default;
    ~Installer() override { stop(); }
    Installer(const Installer&) = delete;
    Installer& operator=(const Installer&) = delete;

    void start(OpenSink open, std::function<void()> threadSetup);
    // Takes nothing more, and gives up on what is not complete. Stop the thread that receives after this.
    void stop();
    void setSpace(uint64_t free, uint64_t total) { free_ = free, total_ = total; }

    std::vector<InstallItem> items() const;
    bool busy() const { return busy_; }
    uint32_t changes() const { return changes_; }      // goes up when there is something to show
    uint32_t installed() const { return installed_; }  // how many worked

    bool accepts(const std::string& name, uint64_t size, std::string& error) override;
    bool begin(const std::string& name, uint64_t size, std::string& error) override;
    bool write(const uint8_t* data, size_t size) override;
    bool end(bool complete, std::string& result) override;
    void space(uint64_t& free, uint64_t& total) override { free = free_, total = total_; }

private:
    using Block = std::vector<uint8_t>;
    void work(std::unique_ptr<nsp::Sink> sink);
    void refuse(const std::string& name, const std::string& why);
    void change(const std::function<void(InstallItem&)>& f);

    OpenSink open_;
    std::function<void()> setup_;
    std::thread worker_;
    mutable std::mutex mutex_;  // everything below
    std::condition_variable changed_;
    std::deque<Block> full_, empty_;
    std::vector<InstallItem> items_;
    bool ended_ = false, complete_ = false, failed_ = false;
    Block current_;  // the receiving thread's own
    std::atomic<bool> stopped_ {true}, busy_ {false};
    std::atomic<uint32_t> changes_ {0}, installed_ {0};
    std::atomic<uint64_t> free_ {0}, total_ {0};
};

}  // namespace ltnx
