// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The SD card for a PC over USB, while the console keeps running: an MTP device, the
// protocol phones use (PTP, ISO 15740, with Microsoft's MTP additions). The PC asks for
// files, HeliumNX reads and writes them, so the card never has two owners at once.
//
// This file knows the protocol and the files, not the USB port: that is a Pipe
// (platform/nx/usb_nx.cpp, tools/mtp_gadget.cpp for tests on a PC).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ltnx {
class Inbox;
}

namespace ltnx::mtp {

enum class Io {
    Ok,
    Gone,       // the cable is out, or the PC let go
    Stopped,    // stop() was called
    Timeout,
    Cancelled,  // the PC gave up on this transfer
    Command     // (inside mtp.cpp) the PC gave up and sent its next command
};

// Two bulk endpoints. Buffers are 4 KB aligned; read sizes are a multiple of packetSize().
class Pipe {
public:
    virtual ~Pipe() = default;
    // Is a PC connected and ready? Waits up to timeoutMs for one.
    virtual bool ready(int timeoutMs) = 0;
    // Returns on a full buffer or a short packet. timeoutMs < 0: no limit.
    virtual Io read(uint8_t* buf, size_t size, size_t& got, int timeoutMs) = 0;
    // size 0 sends an empty packet.
    virtual Io write(const uint8_t* buf, size_t size, int timeoutMs) = 0;
    virtual size_t packetSize() const = 0;  // 512, or 1024 over USB 3
    // From any thread: whatever waits now returns Stopped, and so does everything after it.
    virtual void stop() = 0;
};

// What the user sees. Written by the USB thread, read by the main one.
struct Activity {
    enum class Kind { None, Receiving, Sending };
    Kind kind = Kind::None;
    std::string name;
    uint64_t done = 0, total = 0;
};

struct Hooks {
    // Before a file or folder ("/switch/...") is replaced, renamed or deleted.
    std::function<void(const std::string& path)> beforeChange;
    // A file that HeliumNX itself holds open (its log): read whole. False: not such a file.
    std::function<bool(const std::string& path, std::string& data)> readOwn;
    // Creates an empty file that may grow past 4 GB on FAT32. Null: an ordinary one will do.
    std::function<bool(const std::string& realPath)> createBig;
    std::function<void()> threadSetup;  // first thing on a thread made here
    // NSP Installer: the PC sees an empty drive instead of the SD card, and what it drops there goes here.
    Inbox* inbox = nullptr;
};

class Server {
public:
    // root: what the PC sees as the top folder, without a slash at the end ("sdmc:").
    Server(std::string root, Pipe& pipe, Hooks hooks);
    ~Server();

    // Answers the PC until it goes away or stop() is called on the pipe. Can be called again
    // for the next one: the handles stay the same. Those of another Server are never used again.
    void serve();

    Activity activity() const;
    // Goes up with every file or folder the PC changed.
    uint32_t changes() const { return changes_.load(); }

    static constexpr const char* kPartDir = "/config/HeliumNX/usb";
    static constexpr const char* kPart = "/config/HeliumNX/usb/upload.part";
    static constexpr const char* kAside = "/config/HeliumNX/usb/replaced.part";  // the old one, until the new one is there

private:
    struct Object {
        uint32_t parent = 0;
        std::string name;
        bool dir = false;
    };
    struct Info {
        bool ok = false, dir = false;
        uint64_t size = 0;
        int64_t modified = 0;
    };
    struct Command {
        uint16_t code = 0;
        uint32_t id = 0;
        uint32_t p[5] = {};
        int count = 0;
    };
    struct Upload {  // announced with SendObjectInfo, waiting for its data
        uint32_t handle = 0;
        uint64_t size = 0;
        bool sizeKnown = false;
    };

    bool parse(const uint8_t* d, size_t n, Command& c) const;
    Io run(const Command& c);
    Io respond(const Command& c, uint16_t code, std::initializer_list<uint32_t> params = {});
    // Sends a data phase. more(dst, max) fills up to max bytes; what it leaves out becomes zeros.
    Io sendData(const Command& c, uint64_t size, const std::function<size_t(uint8_t*, size_t)>& more);
    Io sendData(const Command& c, const std::vector<uint8_t>& data);
    // Receives a data phase, piece by piece. `complete`: all of it came.
    Io receiveData(const std::function<void(const uint8_t*, size_t)>& piece, uint64_t& total);
    Io receiveData(std::vector<uint8_t>& data);

    // Objects: a handle for every file and folder the PC has seen.
    uint32_t handleOf(uint32_t parent, const std::string& name, bool dir);
    void forget(uint32_t handle);
    bool pathOf(uint32_t handle, std::string& path) const;  // "" for the top folder
    std::string real(const std::string& path) const { return path.empty() ? root_ + "/" : root_ + path; }
    Info infoOf(uint32_t handle) const;
    bool list(uint32_t parent, std::vector<uint32_t>& out);
    bool removeTree(const std::string& path, int depth);

    std::vector<uint8_t> deviceInfo() const;
    std::vector<uint8_t> storageInfo() const;
    std::vector<uint8_t> objectInfo(uint32_t handle, const Info& i) const;
    static std::vector<uint8_t> propDesc(uint16_t prop);
    bool propValue(uint32_t handle, const Info& i, uint16_t prop, std::vector<uint8_t>& out) const;

    Io getHandles(const Command& c, bool onlyCount);
    Io getPropList(const Command& c);
    Io getObject(const Command& c, uint64_t from, uint64_t max, bool partial);
    Io sendObjectInfo(const Command& c);
    Io sendObject(const Command& c);
    Io sendToInbox(const Command& c);
    Io deleteObject(const Command& c);
    Io moveObject(const Command& c);
    Io setProp(const Command& c);
    bool renameTo(uint32_t handle, uint32_t parent, const std::string& name);
    void note(const std::string& what);
    static bool holdsGames(const std::string& path);  // never deleted as a whole
    bool putInPlace(const std::string& part, const std::string& to) const;
    std::string nameOnCard(const std::string& folder, const std::string& name) const;

    void setActivity(Activity::Kind kind, const std::string& name = {}, uint64_t total = 0);
    void progress(uint64_t done);

    std::string root_;
    Pipe& pipe_;
    Hooks hooks_;
    uint8_t* buf_ = nullptr;  // every transfer goes through it
    std::unordered_map<uint32_t, uint64_t> taken_;  // the inbox: how large each file was
    std::unordered_map<uint32_t, Object> objects_;
    std::unordered_map<uint32_t, std::unordered_map<std::string, uint32_t>> children_;
    int noted_ = 0;  // lines in the log about what the PC deleted or moved
    Upload upload_;
    bool hasNext_ = false;  // a command that came where data was expected
    Command nextCommand_;
    mutable std::mutex mutex_;
    Activity activity_;
    std::atomic<uint32_t> changes_ {0};
};

// For the tests.
std::string readMtpString(const uint8_t* d, size_t n, size_t& at);
void addMtpString(std::vector<uint8_t>& out, std::string_view utf8);
// A name that can be a file on the SD card: no slashes, no "..", nothing FAT refuses.
bool isGoodName(std::string_view name);

}  // namespace ltnx::mtp
