// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// A page for a phone on the home network, served by the console for as long as the code to it is on the
// screen. Its address has a random part, new every time. What it can do depends on why it was opened:
// take the SteamGridDB key, show screenshots and take a picture, take music, install NSPs, show the SD card, or help to report a problem.
// Nothing here goes to the internet, and the key is never sent back, shown or logged.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace ltnx {

class FileShare;
class ZipStream;
class MusicUpload;
class NspUpload;

struct PhoneFile {
    std::string path;   // the real path, or
    std::string data;   // what is in it
    std::string name;   // for the phone to save it as
    std::string title;  // shown with it
    bool video = false;
    bool any = false;    // any kind of file, only to save, and it can change
};
struct PhoneJob {
    enum class Kind { Key, Pictures, Report, Install, Music, Files } kind = Kind::Key;
    // Pictures: what can be saved on the phone. Report: the logs.
    std::vector<PhoneFile> files;
    int chosen = -1;     // the one that was on the screen, shown first
    std::string sendAs;  // "your background": what a picture from the phone becomes. Empty: none is taken
    bool clear = false;  // keep see-through parts (logos and icons)
    std::string form;    // Report: the address of the form
    NspUpload* nsp = nullptr;  // Install: takes the files. Used by the page's thread only
    MusicUpload* music = nullptr;  // Music: the same
    FileShare* share = nullptr;  // Files: the SD card. The same
};

struct PhoneReply {
    std::string text;       // headers, and the page
    std::string file;       // then this file, a part of it
    uint64_t from = 0, size = 0;
    std::shared_ptr<ZipStream> zip;  // or this, as large as size
    std::string key;        // it was sent the key
    std::string picture;    // or a picture, a JPEG or PNG that can be read
};

// The largest picture a phone may send. The page makes it smaller first.
constexpr size_t kMaxPhonePicture = 4 * 1024 * 1024;
// How much of a request there has to be: 0 = more is coming, -1 = not one we take, else its full size.
int phoneRequestSize(std::string_view request, const std::string& token, const PhoneJob& job);
// The answer to a whole request.
PhoneReply phoneAnswer(std::string_view request, const std::string& token, const PhoneJob& job);

class PhoneLink {
public:
    ~PhoneLink() { stop(); }
    void start(PhoneJob job, std::function<void()> threadSetup);
    void stop();
    // Around sleep: not there for a while, and then again at the same address.
    void rest();
    void wake();
    bool running() const { return worker_.joinable(); }
    // "http://192.168.1.42:8090/k3v9x2". Empty until it is ready, or when the console is offline (no ip).
    std::string url(const std::string& ip) const;
    // What came in, once.
    bool takeKey(std::string& key);
    bool takePicture(std::string& picture);

private:
    void begin();
    void work();
    std::function<void()> setup_;
    bool resting_ = false;
    std::atomic<bool> closed_ {false};  // somebody was guessing
    std::thread worker_;
    std::atomic<bool> stop_ {false};
    std::atomic<int> port_ {0};  // 0 = not listening
    std::string token_;
    PhoneJob job_;  // does not change while the worker runs
    std::mutex mutex_;
    std::string key_, picture_;
};

}  // namespace ltnx
