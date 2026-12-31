// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Tests for MTP: the device (core/mtp.cpp) against a small PC made here,
// and the switch around it (core/pc_link.cpp). tools/mtp_test.sh tests with a real client.
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "core/fs.hpp"
#include "core/card_files.hpp"
#include "core/mtp.hpp"
#include "core/installer.hpp"
#include "core/log.hpp"
#include "core/pc_link.hpp"
#include "make_nsp.hpp"
#include "platform/pc/install_pc.hpp"

using namespace ltnx;
using Bytes = std::vector<uint8_t>;

static int g_failed = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failed;                                                \
        }                                                              \
    } while (0)

// A cable: whole transfers go in and out. An empty one is an empty packet.
struct Cable {
    std::mutex m;
    std::condition_variable cv;
    std::deque<Bytes> toDevice, toPc;
    bool stopped = false, plugged = false, cancel = false;
};

class FakePipe final : public mtp::Pipe {
public:
    explicit FakePipe(Cable& c) : c_(c) {}
    bool ready(int ms) override {
        std::unique_lock lock(c_.m);
        return c_.cv.wait_for(lock, std::chrono::milliseconds(ms), [&] { return c_.plugged || c_.stopped; }) && !c_.stopped;
    }
    mtp::Io read(uint8_t* buf, size_t size, size_t& got, int) override {
        std::unique_lock lock(c_.m);
        got = 0;
        c_.cv.wait(lock, [&] { return !c_.toDevice.empty() || c_.stopped || !c_.plugged || c_.cancel; });
        if (c_.stopped) return mtp::Io::Stopped;
        if (std::exchange(c_.cancel, false)) return mtp::Io::Cancelled;
        if (!c_.plugged) return mtp::Io::Gone;
        Bytes& b = c_.toDevice.front();
        got = std::min(size, b.size());
        std::memcpy(buf, b.data(), got);
        b.erase(b.begin(), b.begin() + long(got));
        if (b.empty()) c_.toDevice.pop_front();
        return mtp::Io::Ok;
    }
    mtp::Io write(const uint8_t* buf, size_t size, int) override {
        std::lock_guard lock(c_.m);
        if (c_.stopped) return mtp::Io::Stopped;
        if (!c_.plugged) return mtp::Io::Gone;
        c_.toPc.emplace_back(buf, buf + size);
        c_.cv.notify_all();
        return mtp::Io::Ok;
    }
    size_t packetSize() const override { return 512; }
    void stop() override {
        std::lock_guard lock(c_.m);
        c_.stopped = true;
        c_.cv.notify_all();
    }

private:
    Cable& c_;
};

static void put(Bytes& b, uint64_t v, int n) {
    for (int i = 0; i < n; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
static uint32_t get32(const Bytes& b, size_t at) {
    return at + 4 <= b.size() ? uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24 : 0;
}

struct Pc {
    Cable& c;
    uint32_t id = 0;
    void send(Bytes b) {
        std::lock_guard lock(c.m);
        c.toDevice.push_back(std::move(b));
        c.cv.notify_all();
    }
    Bytes receive() {
        std::unique_lock lock(c.m);
        if (!c.cv.wait_for(lock, std::chrono::seconds(10), [&] { return !c.toPc.empty(); })) return {};
        Bytes b = std::move(c.toPc.front());
        c.toPc.pop_front();
        return b;
    }
    void command(uint16_t code, std::initializer_list<uint32_t> p) {
        Bytes b;
        put(b, 12 + 4 * p.size(), 4), put(b, 1, 2), put(b, code, 2), put(b, ++id, 4);
        for (uint32_t v : p) put(b, v, 4);
        send(b);
    }
    // The answer: its code, its parameters, and the data that came before it.
    uint16_t answer(Bytes* data = nullptr, std::vector<uint32_t>* params = nullptr) {
        for (;;) {
            const Bytes b = receive();
            if (b.size() < 12) return 0;
            const uint16_t type = uint16_t(b[4] | b[5] << 8);
            if (type == 3) {
                for (size_t at = 12; params && at + 4 <= b.size(); at += 4) params->push_back(get32(b, at));
                return uint16_t(b[6] | b[7] << 8);
            }
            Bytes all = b;
            while (all.size() < get32(b, 0)) {
                const Bytes more = receive();
                if (more.empty()) return 0;
                all.insert(all.end(), more.begin(), more.end());
            }
            if (all.size() % 512 == 0) receive();  // the empty packet that ends it
            if (data) data->assign(all.begin() + 12, all.end());
        }
    }
    uint16_t ask(uint16_t code, std::initializer_list<uint32_t> p, Bytes* data = nullptr, std::vector<uint32_t>* params = nullptr) {
        command(code, p);
        return answer(data, params);
    }
    void data(uint16_t code, const Bytes& d) {
        Bytes b;
        put(b, 12 + d.size(), 4), put(b, 2, 2), put(b, code, 2), put(b, id, 4);
        b.insert(b.end(), d.begin(), d.end());
        send(b);
    }
    uint32_t announce(uint32_t parent, const std::string& name, uint32_t size, uint16_t format = 0x3000, uint16_t* code = nullptr) {
        Bytes d;
        put(d, 0, 4), put(d, format, 2), put(d, 0, 2), put(d, size, 4);
        put(d, 0, 2), put(d, 0, 4 * 6), put(d, 0, 0);
        d.resize(52);
        mtp::addMtpString(d, name);
        for (int i = 0; i < 3; ++i) mtp::addMtpString(d, "");
        command(0x100C, {0x00010001, parent});
        data(0x100C, d);
        std::vector<uint32_t> p;
        const uint16_t got = answer(nullptr, &p);
        if (code) *code = got;
        return got == 0x2001 && p.size() == 3 ? p[2] : 0;
    }
    uint16_t upload(uint32_t parent, const std::string& name, const Bytes& content) {
        uint16_t code = 0;
        if (!announce(parent, name, uint32_t(content.size()), 0x3000, &code)) return code;
        command(0x100D, {});
        data(0x100D, content);
        return answer();
    }
    uint32_t find(uint32_t parent, const std::string& name) {
        Bytes list;
        ask(0x1007, {0x00010001, 0, parent}, &list);
        for (uint32_t i = 0; i < get32(list, 0); ++i) {
            const uint32_t h = get32(list, 4 + 4 * i);
            Bytes prop;
            size_t at = 0;
            if (ask(0x9803, {h, 0xDC07}, &prop) == 0x2001 && mtp::readMtpString(prop.data(), prop.size(), at) == name) return h;
        }
        return 0;
    }
};

static std::string read(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
static void write(const std::string& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }
static bool there(const std::string& path) { return access(path.c_str(), F_OK) == 0; }
static Bytes bytes(size_t n) {
    Bytes b(n);
    for (size_t i = 0; i < n; ++i) b[i] = uint8_t(i * 7 + i / 512);
    return b;
}

static void testNames() {
    CHECK(card::isGoodName("mod.ff"));
    CHECK(card::isGoodName("\xE6\x97\xA5\xE6\x9C\xAC.nro"));
    for (const char* bad : {"", ".", "..", "a/b", "a\\b", "a:b", "a*", "a?", "a\"b", "a<b", "a|b"}) CHECK(!card::isGoodName(bad));
    Bytes b;
    mtp::addMtpString(b, "\xC3\xA9 \xF0\x9F\x8E\xAE");
    size_t at = 0;
    CHECK(mtp::readMtpString(b.data(), b.size(), at) == "\xC3\xA9 \xF0\x9F\x8E\xAE" && at == b.size());
    at = 0;
    CHECK(mtp::readMtpString(b.data(), 3, at).empty());  // cut off
}

static void testServer(const std::string& root) {
    write(root + "/a.txt", "hello");
    write(root + "/keep.txt", "old");
    Cable cable;
    cable.plugged = true;
    FakePipe pipe(cable);
    std::vector<std::string> changed;
    mtp::Hooks hooks;
    hooks.beforeChange = [&](const std::string& p) { changed.push_back(p); };
    hooks.readOwn = [](const std::string& p, std::string& d) { return p == "/switch/HeliumNX/log.txt" && (d = "own", true); };
    mtp::Server server(root, pipe, hooks);
    std::thread thread([&] { server.serve(); });
    Pc pc {cable};

    Bytes d;
    CHECK(pc.ask(0x1001, {}, &d) == 0x2001 && d.size() > 20);
    CHECK(pc.ask(0x1002, {1}) == 0x2001);
    CHECK(pc.ask(0x1002, {1}) == 0x2001);  // a PC that came back
    CHECK(pc.ask(0x1005, {0x00010001}, &d) == 0x2001);
    CHECK(pc.ask(0x4444, {}) == 0x2005);
    const uint32_t a = pc.find(0xFFFFFFFF, "a.txt");
    CHECK(a != 0);
    CHECK(pc.ask(0x1009, {a}, &d) == 0x2001 && std::string(d.begin(), d.end()) == "hello");
    CHECK(pc.ask(0x101B, {a, 1, 3}, &d) == 0x2001 && std::string(d.begin(), d.end()) == "ell");
    CHECK(pc.ask(0x1009, {999999}) == 0x2009);

    // Sizes around packets and blocks: up, and back down.
    int n = 0;
    for (size_t size : {size_t(0), size_t(1), size_t(500), size_t(512), size_t(1012), size_t(1024 * 1024 - 12), size_t(1024 * 1024), size_t(3 * 1024 * 1024 + 77)}) {
        const std::string name = "f" + std::to_string(n++);
        const Bytes content = bytes(size);
        CHECK(pc.upload(0xFFFFFFFF, name, content) == 0x2001);
        const std::string got = read(root + "/" + name);
        CHECK(got.size() == size && std::equal(content.begin(), content.end(), got.begin(), [](uint8_t x, char y) { return x == uint8_t(y); }));
        d.clear();
        CHECK(pc.ask(0x1009, {pc.find(0xFFFFFFFF, name)}, &d) == 0x2001 && d == content);
    }
    // Replaced only when the new one is complete.
    changed.clear();
    CHECK(pc.upload(0xFFFFFFFF, "keep.txt", bytes(100)) == 0x2001 && read(root + "/keep.txt").size() == 100);
    CHECK(changed == std::vector<std::string> {"/keep.txt"});
    CHECK(pc.announce(0xFFFFFFFF, "keep.txt", 5000) != 0);
    pc.command(0x100D, {});
    {
        Bytes part;
        put(part, 5012, 4), put(part, 2, 2), put(part, 0x100D, 2), put(part, pc.id, 4);
        part.resize(1024);
        pc.send(part);
    }
    while (server.activity().kind != mtp::Activity::Kind::Receiving) std::this_thread::yield();
    CHECK(server.activity().name == "keep.txt" && server.activity().total == 5000);
    {
        std::unique_lock lock(cable.m);
        while (!cable.toDevice.empty()) lock.unlock(), std::this_thread::yield(), lock.lock();
        cable.cancel = true;
        cable.cv.notify_all();
    }
    CHECK(pc.ask(0x1002, {1}) == 0x2001);  // goes on after it
    CHECK(read(root + "/keep.txt").size() == 100 && !there(root + mtp::Server::kPart));

    // Folders, rename, move, delete.
    const uint32_t dir = pc.announce(0xFFFFFFFF, "dir", 0, 0x3001);
    CHECK(dir != 0 && there(root + "/dir"));
    CHECK(pc.upload(dir, "in.txt", bytes(10)) == 0x2001 && there(root + "/dir/in.txt"));
    uint16_t code = 0;
    for (const char* bad : {"..", "../x", "a/b", "/abs"}) CHECK(pc.announce(dir, bad, 1, 0x3000, &code) == 0 && code != 0x2001);
    Bytes name;
    mtp::addMtpString(name, "../../out.txt");
    pc.command(0x9804, {a, 0xDC07}), pc.data(0x9804, name);
    CHECK(pc.answer() != 0x2001 && there(root + "/a.txt"));
    name.clear(), mtp::addMtpString(name, "b.txt");
    pc.command(0x9804, {a, 0xDC07}), pc.data(0x9804, name);
    CHECK(pc.answer() == 0x2001 && there(root + "/b.txt") && !there(root + "/a.txt"));
    CHECK(pc.ask(0x1019, {a, 0x00010001, dir}) == 0x2001 && there(root + "/dir/b.txt"));
    CHECK(pc.ask(0x1019, {dir, 0x00010001, dir}) != 0x2001);  // into itself
    CHECK(pc.ask(0x100B, {0xFFFFFFFF}) == 0x200F && pc.ask(0x100B, {0}) == 0x200F);  // never the whole card
    CHECK(there(root + "/keep.txt"));
    CHECK(pc.ask(0x100B, {dir}) == 0x2001 && !there(root + "/dir"));

    // Commands and data that are not what they say.
    pc.send({1, 2, 3});
    pc.send(Bytes(40, 0xFF));
    CHECK(pc.ask(0x1001, {}) == 0x2001);

    write(root + "/switch/HeliumNX/log.txt", "on disk");
    const uint32_t folder = pc.find(0xFFFFFFFF, "switch"), ours = pc.find(folder, "HeliumNX");
    const uint32_t ourLog = pc.find(ours, "log.txt");
    CHECK(pc.ask(0x1009, {ourLog}, &d) == 0x2001 && std::string(d.begin(), d.end()) == "own");
    CHECK(pc.ask(0x1008, {ourLog}, &d) == 0x2001 && d.size() > 12);
    std::remove((root + "/switch/HeliumNX/log.txt").c_str());  // no answer about the file: as on the Switch, while it is written
    CHECK(pc.ask(0x1008, {ourLog}, &d) == 0x2001 && get32(d, 8) == 3 && pc.ask(0x1009, {ourLog}, &d) == 0x2001 && d.size() == 3);
    CHECK(server.changes() > 10);
    pipe.stop();
    thread.join();
}

struct FakeHost final : PcLinkHost {
    Cable cable;
    std::atomic<bool> bundle {true};
    bool running = false, awake = false, fail = false;
    int opened = 0;
    std::unique_ptr<mtp::Pipe> openUsb(std::string& error) override {
        if (fail) return error = "in use", nullptr;
        ++opened;
        cable.stopped = false;
        return std::make_unique<FakePipe>(cable);
    }
    void keepRunning(bool on) override { running = on; }
    void keepAwake(bool on) override { awake = on; }
    void openBundle(bool open) override { bundle = open; }
    bool createBigFile(const std::string&) override { return false; }
    void setupUsbThread(int) override {}
};

// MTP was off and on again, or HeliumNX started again. A number the PC still knows from before must not be another
// file now: with it, the PC could delete a folder it never meant (issue 22).
static void testAgain(const std::string& root) {
    const std::string card = root + "/again";
    mkdir(card.c_str(), 0755);
    write(card + "/old.txt", "old");
    struct Seen {
        std::string name;
        uint32_t handle = 0;
        Bytes unique;
    };
    const auto connect = [&](const std::function<void(Pc&)>& work) {
        Cable cable;
        cable.plugged = true;
        FakePipe pipe(cable);
        mtp::Server server(card, pipe, {});
        std::thread thread([&] { server.serve(); });
        Pc pc {cable};
        CHECK(pc.ask(0x1002, {1}) == 0x2001);
        work(pc);
        pipe.stop();
        thread.join();
    };
    const auto look = [](Pc& pc) {
        std::vector<Seen> all;
        Bytes list;
        pc.ask(0x1007, {0x00010001, 0, 0xFFFFFFFF}, &list);
        for (uint32_t i = 0; i < get32(list, 0); ++i) {
            Seen s;
            s.handle = get32(list, 4 + 4 * i);
            Bytes name;
            size_t at = 0;
            CHECK(pc.ask(0x9803, {s.handle, 0xDC07}, &name) == 0x2001 && pc.ask(0x9803, {s.handle, 0xDC41}, &s.unique) == 0x2001 && s.unique.size() == 16);
            s.name = mtp::readMtpString(name.data(), name.size(), at);
            all.push_back(s);
        }
        return all;
    };
    std::vector<Seen> before;
    connect([&](Pc& pc) { before = look(pc); });
    CHECK(before.size() == 1);
    if (before.size() != 1) return;
    std::remove((card + "/old.txt").c_str());
    mkdir((card + "/Nintendo").c_str(), 0755);
    write(card + "/Nintendo/save", "years of play");
    connect([&](Pc& pc) {
        const auto now = look(pc);
        CHECK(now.size() == 1 && now[0].name == "Nintendo" && now[0].handle != before[0].handle && now[0].unique != before[0].unique);
        CHECK(pc.ask(0x100B, {before[0].handle}) == 0x2009);  // delete the old file: there is no such thing any more
        CHECK(read(card + "/Nintendo/save") == "years of play");
        CHECK(pc.ask(0x1019, {before[0].handle, 0x00010001, 0xFFFFFFFF}) == 0x2009);  // nor can it be moved
        uint16_t code = 0;
        CHECK(pc.announce(before[0].handle, "new.txt", 3, 0x3000, &code) == 0 && code != 0x2001 && !there(card + "/Nintendo/new.txt"));
        before = now;
    });
    // The same file keeps its own ID, whatever its number is, and two never share one.
    write(card + "/a.txt", "a");
    write(card + "/Nintendo/a.txt", "a");
    connect([&](Pc& pc) {
        const auto now = look(pc);
        CHECK(now.size() == 2);
        for (const auto& s : now) CHECK(s.name == "Nintendo" ? s.unique == before[0].unique && s.handle != before[0].handle : s.unique != before[0].unique);
        const uint32_t folder = pc.find(0xFFFFFFFF, "Nintendo"), inside = pc.find(folder, "a.txt"), top = pc.find(0xFFFFFFFF, "a.txt");
        Bytes one, two;
        CHECK(folder && inside && top && pc.ask(0x9803, {inside, 0xDC41}, &one) == 0x2001 && pc.ask(0x9803, {top, 0xDC41}, &two) == 0x2001 && one != two);
        // All games at once: never. What is in there: yes, and folders that only sound like it.
        CHECK(pc.ask(0x100B, {folder}) == 0x200F && read(card + "/Nintendo/save") == "years of play");
        CHECK(pc.ask(0x100B, {inside}) == 0x2001 && !there(card + "/Nintendo/a.txt") && there(card + "/a.txt"));
    });
    for (const char* dir : {"/emummc", "/emummc/SD00", "/emummc/SD00/nintendo", "/emummc/SD00/nintendo/Album", "/Nintendo/Album", "/Nintendo2", "/games", "/games/Nintendo"}) mkdir((card + dir).c_str(), 0755);
    connect([&](Pc& pc) {
        const uint32_t top = 0xFFFFFFFF, emu = pc.find(top, "emummc"), sd = pc.find(emu, "SD00"), own = pc.find(sd, "nintendo");
        CHECK(emu && sd && own);
        for (const uint32_t h : {emu, sd, own}) CHECK(pc.ask(0x100B, {h}) == 0x200F);
        CHECK(there(card + "/emummc/SD00/nintendo/Album"));
        CHECK(pc.ask(0x100B, {pc.find(own, "Album")}) == 0x2001 && !there(card + "/emummc/SD00/nintendo/Album"));
        CHECK(pc.ask(0x100B, {pc.find(pc.find(top, "Nintendo"), "Album")}) == 0x2001 && !there(card + "/Nintendo/Album") && there(card + "/Nintendo/save"));
        CHECK(pc.ask(0x100B, {pc.find(top, "Nintendo2")}) == 0x2001 && pc.ask(0x100B, {pc.find(top, "games")}) == 0x2001 && !there(card + "/games"));
    });
}

// What may go wrong on the way must not cost a file.
static void testKeeps(const std::string& root) {
    const std::string card = root + "/keeps";
    mkdir(card.c_str(), 0755);
    write(card + "/old.txt", "the old one"), write(card + "/x.txt", "x"), write(card + "/y.txt", "y");
    Cable cable;
    cable.plugged = true;
    FakePipe pipe(cable);
    bool spoil = false;
    mtp::Hooks hooks;
    hooks.beforeChange = [&](const std::string&) {
        if (spoil) std::remove((card + mtp::Server::kPart).c_str());  // the new file cannot be put in its place
    };
    mtp::Server server(card, pipe, hooks);
    std::thread thread([&] { server.serve(); });
    Pc pc {cable};
    CHECK(pc.ask(0x1002, {1}) == 0x2001);
    spoil = true;
    CHECK(pc.upload(0xFFFFFFFF, "old.txt", bytes(100)) != 0x2001);
    CHECK(read(card + "/old.txt") == "the old one");
    spoil = false;
    CHECK(pc.upload(0xFFFFFFFF, "old.txt", bytes(100)) == 0x2001 && read(card + "/old.txt").size() == 100);

    // y goes away without the PC knowing, and x gets its name: the number of y must not reach x.
    const uint32_t x = pc.find(0xFFFFFFFF, "x.txt"), y = pc.find(0xFFFFFFFF, "y.txt");
    std::remove((card + "/y.txt").c_str());
    Bytes name;
    mtp::addMtpString(name, "y.txt");
    pc.command(0x9804, {x, 0xDC07}), pc.data(0x9804, name);
    CHECK(pc.answer() == 0x2001 && read(card + "/y.txt") == "x");
    CHECK(pc.ask(0x100B, {y}) == 0x2009 && read(card + "/y.txt") == "x");
    CHECK(pc.find(0xFFFFFFFF, "y.txt") == x);

    // On the card "Saves" and "saves" are one folder: one number too. (Only where the disk works like that.)
    mkdir((card + "/Saves").c_str(), 0755), write(card + "/Saves/s", "s");
    if (there(card + "/saves")) {
        std::printf("test_mtp: capitals do not matter on this disk\n");
        const uint32_t folder = pc.find(0xFFFFFFFF, "Saves");
        CHECK(folder && pc.announce(0xFFFFFFFF, "saves", 0, 0x3001) == folder && pc.find(0xFFFFFFFF, "Saves") == folder);
        const uint32_t file = pc.find(folder, "s");
        CHECK(pc.upload(folder, "S", bytes(3)) == 0x2001 && pc.find(folder, "s") == file && read(card + "/Saves/s").size() == 3);
    }
    pipe.stop();
    thread.join();
}

static void testLink(const std::string& root) {
    CHECK(card::isOwnFile("/switch/HeliumNX/HeliumNX.nro") && card::isOwnFile("/SWITCH/heliumnx/heliumnx.nro"));
    CHECK(card::isOwnFile("/switch/HeliumNX") && card::isOwnFile("/switch"));
    CHECK(!card::isOwnFile("") && !card::isOwnFile("/switch/HeliumNX/HeliumNX.nro2") && !card::isOwnFile("/switch/Tiles"));

    FakeHost host;
    PcLink link(host, root);
    CHECK(!link.on() && link.text() == "Off");
    host.fail = true;
    link.set(true);
    CHECK(!link.on() && link.text() == "in use" && !host.running);
    host.fail = false;
    link.set(true);
    CHECK(link.on() && host.running && link.text() == "Plug in the USB cable");
    uint64_t now = 1000;
    CHECK(link.poll(now) && !link.poll(now) && !host.awake);
    {
        std::lock_guard lock(host.cable.m);
        host.cable.plugged = true;
        host.cable.cv.notify_all();
    }
    Pc pc {host.cable};
    CHECK(pc.ask(0x1002, {1}) == 0x2001);
    CHECK(link.poll(now) && host.awake && link.text() == "Connected");

    // The running HeliumNX.nro is let go first, and taken again once it is quiet.
    uint16_t code = 0;
    std::atomic<bool> done {false};
    std::thread copy([&] {
        const uint32_t apps = pc.find(0xFFFFFFFF, "switch");
        code = pc.upload(pc.find(apps, "HeliumNX"), "HeliumNX.nro", bytes(2000));
        done = true;
    });
    bool closed = false;
    while (!done) link.poll(now), closed = closed || !host.bundle, std::this_thread::sleep_for(std::chrono::milliseconds(1));
    copy.join();
    link.poll(now);
    CHECK(code == 0x2001 && closed && !host.bundle && read(root + "/switch/HeliumNX/HeliumNX.nro").size() == 2000);
    CHECK(!link.takeChanged() && !link.takeReplaced());
    link.poll(now += 1000);
    CHECK(!link.takeChanged());
    link.poll(now + 1500);
    CHECK(host.bundle && link.takeChanged() && !link.takeChanged() && link.takeReplaced() && !link.takeReplaced());

    // The folder that also has the log: both are let go, also long after the last change, and taken again after it.
    log::open();
    CHECK(there(root + "/switch/HeliumNX/log.txt"));
    done = false, closed = false;
    now += 60000;
    std::thread away([&] {
        code = pc.ask(0x100B, {pc.find(pc.find(0xFFFFFFFF, "switch"), "HeliumNX")});
        done = true;
    });
    while (!done) link.poll(now), closed = closed || !host.bundle, std::this_thread::sleep_for(std::chrono::milliseconds(1));
    away.join();
    CHECK(code == 0x2001 && closed && !host.bundle && !there(root + "/switch/HeliumNX"));
    LOG("nobody keeps this");
    CHECK(!there(root + "/switch/HeliumNX"));
    link.poll(now += 1), link.poll(now + 3000);
    CHECK(host.bundle && there(root + "/switch/HeliumNX/log.txt") && link.takeChanged() && link.takeReplaced());
    now += 3000;

    // Off in the middle of a copy: at once, and nothing half is left.
    write(root + "/half.bin", "old");
    CHECK(pc.announce(0xFFFFFFFF, "half.bin", 5000) != 0);
    pc.command(0x100D, {});
    Bytes part;
    put(part, 5012, 4), put(part, 2, 2), put(part, 0x100D, 2), put(part, pc.id, 4);
    part.resize(1536);
    pc.send(part);
    while (!link.copying()) std::this_thread::yield();
    CHECK(link.text().rfind("Receiving half.bin, ", 0) == 0);
    link.set(false);
    CHECK(!link.on() && !host.running && !host.awake && read(root + "/half.bin") == "old" && !there(root + mtp::Server::kPart));
    host.cable.toDevice.clear(), host.cable.toPc.clear();
    link.set(true);  // and on again
    CHECK(pc.ask(0x1002, {1}) == 0x2001);

    // Around sleep: closed in the middle of a copy, and open again afterwards, for the same PC.
    int opened = host.opened;
    CHECK(pc.announce(0xFFFFFFFF, "half.bin", 5000) != 0);
    pc.command(0x100D, {});
    part.clear();
    put(part, 5012, 4), put(part, 2, 2), put(part, 0x100D, 2), put(part, pc.id, 4);
    part.resize(1536);
    pc.send(part);
    while (!link.copying()) std::this_thread::yield();
    link.set(false);
    CHECK(!link.on() && read(root + "/half.bin") == "old" && !there(root + mtp::Server::kPart));
    link.poll(now += 60000);
    CHECK(!link.on() && host.opened == opened);  // not by itself
    host.cable.toDevice.clear(), host.cable.toPc.clear();
    link.set(true);
    CHECK(host.opened == opened + 1 && pc.ask(0x1002, {1}) == 0x2001);

    // The port in use: said once, and left to the other app.
    link.set(false);
    host.fail = true;
    link.set(true);
    host.fail = false;
    opened = host.opened;
    link.poll(now), link.poll(now + 60000);
    CHECK(!link.on() && link.text() == "in use" && host.opened == opened);
}

// NSP Installer: an empty drive, and what is dropped on it is installed.
static void testInbox(const std::string& root) {
    write(root + "/secret.txt", "on the SD card");
    const std::string dir = root + "/installed";
    Installer inbox;
    inbox.start([&](std::string&) { return std::make_unique<FolderSink>(dir); }, {});
    inbox.setSpace(50'000'000, 100'000'000);
    Cable cable;
    cable.plugged = true;
    FakePipe pipe(cable);
    mtp::Hooks hooks;
    hooks.inbox = &inbox;
    mtp::Server server(root, pipe, hooks);
    std::thread thread([&] { server.serve(); });
    Pc pc {cable};
    Bytes d;
    CHECK(pc.ask(0x1002, {1}) == 0x2001 && pc.ask(0x1005, {0x00010001}, &d) == 0x2001);
    size_t at = 26;
    CHECK(mtp::readMtpString(d.data(), d.size(), at) == "Install NSP here");
    CHECK(pc.ask(0x1007, {0x00010001, 0, 0xFFFFFFFF}, &d) == 0x2001 && get32(d, 0) == 0);  // nothing of the card
    const fake::Game game(5'000'000, 8);
    const Bytes nsp = fake::package(game.files());
    const uint32_t folder = pc.announce(0xFFFFFFFF, "games", 0, 0x3001);
    CHECK(folder != 0 && pc.upload(folder, "game.nsp", nsp) == 0x2001 && inbox.installed() == 1);
    CHECK(there(dir + "/" + nsp::toHex(fake::idOf(game.a))) && !there(root + "/games"));
    const uint32_t file = pc.find(folder, "game.nsp");
    CHECK(file != 0 && pc.ask(0x1008, {file}, &d) == 0x2001 && get32(d, 8) == nsp.size());
    CHECK(pc.ask(0x1009, {file}) == 0x200F && pc.ask(0x100B, {0xFFFFFFFF}) == 0x200F && pc.ask(0x100B, {file}) == 0x2001 && pc.find(folder, "game.nsp") == 0);
    Bytes bad = nsp;
    bad[2'000'000] ^= 1;
    CHECK(pc.upload(0xFFFFFFFF, "bad.nsp", bad) != 0x2001 && pc.find(0xFFFFFFFF, "bad.nsp") == 0);
    uint16_t code = 0;
    CHECK(pc.announce(0xFFFFFFFF, "desktop.ini", 5, 0x3000, &code) == 0 && code == 0x200F && pc.announce(0xFFFFFFFF, "big.nsp", 60'000'000, 0x3000, &code) == 0);
    CHECK(pc.upload(0xFFFFFFFF, "again.nsp", nsp) == 0x2001 && inbox.installed() == 2);  // goes on after all that
    CHECK(read(root + "/secret.txt") == "on the SD card" && server.changes() == 0);
    // The cable comes out.
    CHECK(pc.announce(0xFFFFFFFF, "cut.nsp", uint32_t(nsp.size())) != 0);
    pc.command(0x100D, {});
    Bytes part;
    put(part, 12 + nsp.size(), 4), put(part, 2, 2), put(part, 0x100D, 2), put(part, pc.id, 4);
    part.insert(part.end(), nsp.begin(), nsp.begin() + 2 * 1024 * 1024 - 12);
    pc.send(part);
    while (!inbox.busy()) std::this_thread::yield();
    inbox.stop();
    pipe.stop();
    thread.join();
    CHECK(!inbox.busy() && inbox.installed() == 2);
}

int main() {
    const char* in = std::getenv("LTNX_TEST_DIR");  // a FAT disk, say: as the SD card
    std::string root = std::string(in ? in : "/tmp") + "/ltnx-mtp-XXXXXX";
    CHECK(mkdtemp(root.data()) != nullptr);
    for (const char* dir : {"/config", "/config/HeliumNX", "/switch", "/switch/HeliumNX"}) mkdir((root + dir).c_str(), 0755);
    write(root + "/switch/HeliumNX/HeliumNX.nro", "old version");
    fs::setRoot(root);
    testNames();
    testServer(root);
    testAgain(root);
    testKeeps(root);
    testLink(root);
    testInbox(root);
    (void)!std::system(("rm -rf '" + root + "'").c_str());
    if (g_failed == 0) std::puts("mtp: all tests passed");
    return g_failed ? 1 : 0;
}
