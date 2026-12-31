// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// File transfer over Wi-Fi: the SD card in the browser of a phone or PC, for as long as its code is on the
// screen (core/phone_link serves the page). What starts the console or holds the games stays as it is.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "core/zip_stream.hpp"

namespace ltnx {

constexpr size_t kSharePart = 4 * 1024 * 1024;

std::string sharePage(const std::string& token);

class FileShare {
public:
    // Creates an empty file that may grow past 4 GB on FAT32; false: an ordinary one will do.
    explicit FileShare(std::function<bool(const std::string& realPath)> createBig = {}) : createBig_(std::move(createBig)) {}
    FileShare(const FileShare&) = delete;
    FileShare& operator=(const FileShare&) = delete;
    ~FileShare() { drop(); }

    // The page's thread. Paths come from the browser as they are; every answer is for the page.
    std::string list(const std::string& path) const;  // JSON: {"items":[[name, folder, size, may be changed]]} or {"error":why}
    struct Upload {
        std::string id;  // the page makes one for every file
        std::string path;
        uint64_t size = 0, at = 0;
        bool replace = false;
    };
    // "ok <where to go on>", "done", "exists", or "error <why>"
    std::string part(const Upload& u, std::string_view data);
    std::string stop(const std::string& id);  // of an Upload: what came in of it goes
    std::string makeFolder(const std::string& path);
    std::string rename(const std::string& path, const std::string& name);
    std::string remove(const std::string& path);
    // A file to save: its real path, or what is in it when HeliumNX has it open. False: there is none to give.
    static bool give(const std::string& path, std::string& real, std::string& data, std::string& name);
    // What is to be saved as one zip: paths, a line each. "ok <id> <bytes> <files>" or "error <why>"
    std::string pack(std::string_view paths);
    std::shared_ptr<ZipStream> zip(uint32_t id, const std::string& name);  // null: another one was asked for since
    void drop();  // forgets what is not complete

    // Main thread.
    bool poll(uint64_t now);     // true: the text changed
    std::string text() const;    // "Receiving x.nsp, 40%", "Got x.nsp"
    bool busy() const { return busy_ || sending_ > 0; }
    bool takeChanged();          // files came or went, and it is quiet again

    static constexpr const char* kPart = "/config/HeliumNX/usb/wifi.part";
    static constexpr const char* kAside = "/config/HeliumNX/usb/wifi-replaced.part";

private:
    using Clock = std::chrono::steady_clock;
    std::string begin(const Upload& u);
    std::string finish();
    void say(std::string text);

    std::function<bool(const std::string&)> createBig_;
    int fd_ = -1;
    Upload now_;
    std::string last_;  // how the last one ended, for a page that did not hear it
    Clock::time_point heard_ {};
    int noted_ = 0;  // lines in the log
    void note(const std::string& what);

    std::vector<ZipItem> packed_;
    uint32_t packId_ = 0;
    std::atomic<int> sending_ {0};

    mutable std::mutex mutex_;
    std::string text_;
    std::atomic<bool> busy_ {false};
    std::atomic<uint32_t> changes_ {0};
    std::string shown_;
    uint32_t seen_ = 0;
    uint64_t changedAt_ = 0;
    bool waiting_ = false, changed_ = false;
};

}  // namespace ltnx
