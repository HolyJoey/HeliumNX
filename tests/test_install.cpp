// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Tests for the NSP Installer: packages (core/nsp.cpp, core/ncz.cpp), one file after another
// (core/installer.cpp) and the page that sends them (core/nsp_page.cpp). USB is in test_mtp.cpp.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include "core/installer.hpp"
#include "core/nsp_page.hpp"
#include "core/phone_link.hpp"
#include "make_nsp.hpp"
#include "platform/pc/install_pc.hpp"

using namespace ltnx;
using fake::Bytes;
using fake::Game;

static int g_failed = 0;
#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failed;                                                           \
        }                                                                         \
    } while (0)

static std::string g_dir;
static size_t filesIn() {
    std::error_code e;
    size_t n = 0;
    for (const auto& f : std::filesystem::directory_iterator(g_dir, e)) n += f.exists();
    return n;
}
static void clean() {
    std::error_code e;
    std::filesystem::remove_all(g_dir, e);
}
static Bytes read(const std::string& name) {
    std::ifstream f(g_dir + "/" + name, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), {});
}

// Empty when it worked. step: how much comes at a time.
static std::string install(const Bytes& b, size_t step, std::string* note = nullptr, int* tickets = nullptr) {
    FolderSink sink(g_dir);
    nsp::Package p(sink);
    bool good = true;
    for (size_t at = 0; good && at < b.size(); at += step) good = p.add(b.data() + at, std::min(step, b.size() - at));
    good = good && p.finish();
    if (note) *note = p.note();
    if (tickets) *tickets = sink.tickets;
    CHECK(good == p.error().empty());
    return p.error();
}

static void testAes() {
    // The key of the NIST examples, and AES-128 of sixteen zeros with it (RFC 4493).
    const uint8_t key[16] {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    const Bytes known {0x7d, 0xf7, 0x6b, 0x0c, 0x1a, 0xb8, 0x99, 0xb3, 0x3e, 0x42, 0xf0, 0x47, 0xb9, 0x1b, 0x54, 0x6f};
    uint8_t counter[16] {};
    Bytes b(16);
    nsp::aesCtr(key, counter, 0, b.data(), b.size());
    CHECK(b == known);
    // In pieces is the same as in one go, also where the number of the block gets longer.
    counter[3] = 7;
    Bytes one = fake::noise(1000, 4), two = one;
    nsp::aesCtr(key, counter, 0xFFFF0, one.data(), one.size());
    for (size_t p = 0; p < two.size(); p += 37) nsp::aesCtr(key, counter, 0xFFFF0 + p, two.data() + p, std::min<size_t>(37, two.size() - p));
    CHECK(one == two && one != fake::noise(1000, 4));
}

static void testSha() {
    CHECK(sha256Hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const Bytes b = fake::noise(5000, 3);
    for (const size_t step : {1, 63, 64, 65, 999}) {
        Sha256 h;
        for (size_t at = 0; at < b.size(); at += step) h.add(b.data() + at, std::min(step, b.size() - at));
        CHECK(h.finish() == fake::hash(b));
    }
}

static void testPackage() {
    const Game g;
    const Bytes nsp = fake::package(g.files());
    for (const size_t step : {size_t(1), size_t(7), size_t(4096), nsp.size()}) {
        clean();
        int tickets = 0;
        CHECK(install(nsp, step, nullptr, &tickets).empty() && tickets == 1);
        CHECK(filesIn() == 3 && read(nsp::toHex(fake::idOf(g.a))) == g.a && read(nsp::toHex(fake::idOf(g.b))) == g.b);
    }
    clean();
    CHECK(install(fake::package(g.files(), 100), 5000).empty() && filesIn() == 3);  // room between the parts
    clean();
    std::string note;
    CHECK(install(fake::package(Game(1000, 2, 0x0100000000010000, 0x80, 21u << 26 | 2u << 20).files()), 5000, &note).empty() && note == "Needs system version 21.2.0 to start");

    // Anything that is not right leaves nothing behind.
    clean();
    auto refused = [&](const Bytes& b, const char* why) {
        const std::string error = install(b, 3000);
        CHECK(error.find(why) != std::string::npos && filesIn() == 0);
        if (error.find(why) == std::string::npos) std::fprintf(stderr, "  said: %s\n", error.c_str());
    };
    Bytes bad = nsp;
    bad[nsp.size() / 3] ^= 1;
    refused(bad, "damaged");
    refused(Bytes(nsp.begin(), nsp.end() - 5000), "not complete");
    refused(Bytes(nsp.begin(), nsp.begin() + 10), "not complete");
    refused(fake::noise(5000, 1), "not an NSP");
    auto files = g.files();
    files.erase(files.begin() + 1);
    refused(fake::package(files), "a part of it is missing");
    files = g.files();
    files.erase(files.begin() + 2);
    refused(fake::package(files), "no game");
    files = g.files();
    files.erase(files.begin() + 4);
    refused(fake::package(files), "certificate");
    for (const uint8_t type : {0x01, 0x02, 0x03, 0x00, 0x83}) refused(fake::package(Game(500, 3, 0x0100000000000001, type).files()), "part of the system");
    files = g.files();
    files[2].second.resize(40), files[2].first = fake::nameOf(files[2].second, ".cnmt.nca");
    refused(fake::package(files), "damaged");
    for (size_t i = 4; i < 48; ++i) {  // a header that lies
        for (const uint8_t v : {0x00, 0x7F, 0xFF}) {
            Bytes b = nsp;
            b[i] = v;
            install(b, 100000);
            clean();
        }
    }
}

static void testMeta() {
    const Bytes a = fake::noise(10, 1);
    nsp::Meta m;
    const Bytes d = fake::meta(0x0100000000010800, 131072, nsp::kPatch, {{a, 1}, {a, 6}, {a, 2}});
    nsp::ContentId own {};
    own[0] = 9;
    CHECK(nsp::parseMeta(d, own, 0x123456789, m) && m.appId() == 0x0100000000010000 && m.version == 131072 && m.parts.size() == 2 && m.parts[0].size == 10);
    CHECK(m.record.size() == 8 + 16 + 3 * 24 && m.record[0] == 16 && m.record[2] == 3 && m.record[24] == 9 && m.record[24 + 16] == 0x89 && m.record[24 + 20] == 1 && m.record[24 + 22] == 0);
    for (size_t n = 0; n + 32 < d.size(); ++n) CHECK(!nsp::parseMeta(Bytes(d.begin(), d.begin() + long(n)), own, 1, m));
    m.type = nsp::kAddOn, m.id = 0x0100000000011003;
    CHECK(m.appId() == 0x0100000000010000);
    CHECK(nsp::systemVersion(20u << 26 | 1u << 20 | 5u << 16) == "20.1.5");
}

static void testCompressed() {
    const Game g(150'000, 7);
    for (const int power : {0, 14, 16}) {
        auto files = g.files();
        files[0] = {fake::nameOf(g.a, ".ncz"), fake::compress(g.a, power)};
        const Bytes nsz = fake::package(files);
        CHECK(nsz.size() < fake::package(g.files()).size());
        for (const size_t step : {size_t(1) << 20, size_t(777)}) {
            clean();
            const std::string error = install(nsz, step);
            CHECK(error.empty() && filesIn() == 3 && read(nsp::toHex(fake::idOf(g.a))) == g.a);
            if (!error.empty()) std::fprintf(stderr, "  %d: %s\n", power, error.c_str());
        }
        clean();
        for (size_t i = 0; i < 40; ++i) {  // damaged anywhere: an error, and nothing left
            Bytes bad = files[0].second;
            bad[i < 20 ? 0x4000 + i * 9 : i * bad.size() / 41] ^= 0xFF;
            files[0].second.swap(bad);
            install(fake::package(files), 1 << 20);
            files[0].second.swap(bad);
            const auto left = filesIn();
            CHECK(left == 0 || left == 3);  // (3: what was hit is not used)
            clean();
        }
        files[0].second.resize(files[0].second.size() - 100);
        CHECK(!install(fake::package(files), 5000).empty() && filesIn() == 0);
    }
}

static Installer::OpenSink folder() {
    return [](std::string&) { return std::make_unique<FolderSink>(g_dir); };
}

static void testInstaller() {
    clean();
    Installer in;
    std::string text;
    CHECK(!in.begin("a.nsp", 10, text));  // not started
    in.start(folder(), {});
    in.setSpace(50'000'000, 100'000'000);
    CHECK(!in.accepts("notes.txt", 10, text) && in.items().empty());
    CHECK(!in.accepts("game.xci", 10, text) && in.items().size() == 1 && in.items()[0].state == InstallItem::State::Failed);
    CHECK(!in.accepts("big.nsp", 60'000'000, text) && in.items().size() == 2 && in.accepts("BIG.NSZ", 0, text));
    const Bytes nsp = fake::package(Game(9'000'000, 3).files());
    for (const uint64_t size : {uint64_t(nsp.size()), uint64_t(0)}) {  // 0: the PC does not say
        CHECK(in.begin("game.nsp", size, text) && in.busy() && !in.begin("other.nsp", 1, text));
        for (size_t at = 0; at < nsp.size(); at += 50000) CHECK(in.write(nsp.data() + at, std::min<size_t>(50000, nsp.size() - at)));
        CHECK(in.end(true, text) && !in.busy() && in.items().back().state == InstallItem::State::Done && in.items().back().done == nsp.size() && in.items().back().total == nsp.size());
    }
    CHECK(in.installed() == 2 && filesIn() == 3);
    clean();
    CHECK(in.begin("cut.nsp", nsp.size(), text) && in.write(nsp.data(), 5'000'000) && !in.end(false, text) && filesIn() == 0);
    CHECK(in.items().back().text.find("connection") != std::string::npos);
    Bytes bad = nsp;
    bad[1'000'000] ^= 1;  // it notices while the rest is still coming
    CHECK(in.begin("bad.nsp", bad.size(), text));
    in.write(bad.data(), bad.size());
    CHECK(!in.end(true, text) && text.find("damaged") != std::string::npos && filesIn() == 0);
    CHECK(in.begin("x.nsp", nsp.size(), text));
    std::thread later([&] { usleep(20000), in.stop(); });
    while (in.write(nsp.data(), 100000)) usleep(1000);
    later.join();
    CHECK(!in.end(false, text) && filesIn() == 0 && !in.begin("y.nsp", 1, text));
    in.start(folder(), {});
    CHECK(in.items().empty());
}

static std::string ask(int port, const std::string& path, const std::string& body, const char* method = "POST") {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a {};
    a.sin_family = AF_INET, a.sin_port = htons(uint16_t(port)), a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::string got;
    const std::string r = std::string(method) + " " + path + " HTTP/1.1\r\nHost: x\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    if (connect(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0) {
        for (size_t at = 0; at < r.size();) {
            const ssize_t n = send(fd, r.data() + at, r.size() - at, MSG_NOSIGNAL);
            if (n <= 0) break;
            at += size_t(n);
        }
        char b[4096];
        for (ssize_t n; (n = recv(fd, b, sizeof b, 0)) > 0;) got.append(b, size_t(n));
    }
    close(fd);
    const size_t head = got.find("\r\n\r\n");
    return head == std::string::npos ? got : got.starts_with("HTTP/1.1 200") ? got.substr(head + 4) : got.substr(9, 3);
}

static void testPage() {
    clean();
    Installer in;
    in.start(folder(), {});
    NspUpload upload(in);
    PhoneLink link;
    PhoneJob job;
    job.kind = PhoneJob::Kind::Install;
    job.nsp = &upload;
    link.start(job, {});
    for (int i = 0; i < 300 && link.url("127.0.0.1").empty(); ++i) usleep(10000);
    const std::string url = link.url("127.0.0.1"), at = url.substr(url.rfind('/'));
    const int port = std::atoi(url.c_str() + 17);
    CHECK(ask(port, at, "", "GET").find("Drop NSP") != std::string::npos);
    CHECK(ask(port, "/wrong/start?size=5&name=a.nsp", "") == "404" && ask(port, at + "/other", "") == "404");
    CHECK(ask(port, at + "/start?size=5&name=a.txt", "").starts_with("error ") && ask(port, at + "/start?size=0&name=a.nsp", "").starts_with("error "));
    CHECK(ask(port, at + "/part?id=0&at=0", "x").starts_with("error "));

    const Bytes nsp = fake::package(Game(9'000'000, 5).files());
    const std::string all(nsp.begin(), nsp.end());
    const std::string size = std::to_string(all.size());
    CHECK(ask(port, at + "/start?size=" + size + "&name=My%20game%20%5Bv0%5D.nsp", "") == "ok 0 1");
    CHECK(in.items().size() == 1 && in.items()[0].name == "My game [v0].nsp");
    CHECK(ask(port, at + "/start?size=9&name=b.nsp", "").starts_with("error Another"));
    CHECK(ask(port, at + "/part?id=1&at=0", std::string(kNspPart + 1, 'x')).empty());  // too large
    const std::string first = all.substr(0, kNspPart), next = std::to_string(kNspPart);
    CHECK(ask(port, at + "/part?id=1&at=0", first) == "ok " + next + " 1");
    CHECK(ask(port, at + "/part?id=1&at=0", first) == "ok " + next + " 1");  // sent again: not taken twice
    CHECK(ask(port, at + "/part?id=1&at=99", first) == "ok " + next + " 1");
    CHECK(ask(port, at + "/part?id=7&at=" + next, first).starts_with("error "));
    std::string answer;
    for (size_t p = kNspPart; p < all.size(); p += kNspPart) answer = ask(port, at + "/part?id=1&at=" + std::to_string(p), all.substr(p, kNspPart));
    CHECK(answer == "done " && filesIn() == 3 && in.installed() == 1);
    CHECK(ask(port, at + "/part?id=1&at=5", "x") == "done ");  // it did not hear that
    clean();
    // The page is closed halfway, and then the installer.
    CHECK(ask(port, at + "/start?size=" + size + "&name=b.nsp", "") == "ok 0 2" && ask(port, at + "/part?id=2&at=0", first).starts_with("ok"));
    CHECK(ask(port, at + "/stop?id=2", "") == "ok" && !in.busy() && filesIn() == 0);
    CHECK(ask(port, at + "/start?size=" + size + "&name=c.nsp", "") == "ok 0 3" && ask(port, at + "/part?id=3&at=0", first).starts_with("ok"));
    in.stop();
    link.stop();
    CHECK(!in.busy() && filesIn() == 0 && ask(port, at, "", "GET").empty());
}

int main() {
    g_dir = "/tmp/holylauncher-test-install-" + std::to_string(getpid());
    testAes();
    testSha();
    testMeta();
    testPackage();
    testCompressed();
    testInstaller();
    testPage();
    clean();
    if (!g_failed) std::puts("install: all tests passed");
    return g_failed ? 1 : 0;
}
