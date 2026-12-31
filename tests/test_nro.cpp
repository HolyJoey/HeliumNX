// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// NRO parser and catalog tests. Every truncation point and a set of corrupt
// headers must give an error, never a crash or a read outside the file.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <zlib.h>

#include "core/catalog.hpp"
#include "core/nacp.hpp"
#include "core/nro.hpp"

using namespace ltnx;

static int g_failed = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failed;                                                          \
        }                                                                        \
    } while (0)

static void put32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[off + i] = uint8_t(v >> (8 * i));
}
static void put64(std::vector<uint8_t>& b, size_t off, uint64_t v) {
    for (int i = 0; i < 8; ++i) b[off + i] = uint8_t(v >> (8 * i));
}

// A synthetic NRO: 0x100 bytes of "code", then ASET with icon and NACP.
struct Built {
    std::vector<uint8_t> data;
    size_t aset, icon, nacp;
};

static Built makeNro(const char* name, const char* author, const char* version, int langIndex = 0) {
    Built b;
    const size_t code = 0x100, iconSize = 64, nacpSize = 0x4000;
    b.aset = code;
    b.icon = 0x38;
    b.nacp = b.icon + iconSize;
    b.data.assign(code + b.nacp + nacpSize, 0);
    std::memcpy(&b.data[0x10], "NRO0", 4);
    put32(b.data, 0x18, uint32_t(code));
    std::memcpy(&b.data[code], "ASET", 4);
    put64(b.data, code + 0x08, b.icon);
    put64(b.data, code + 0x10, iconSize);
    put64(b.data, code + 0x18, b.nacp);
    put64(b.data, code + 0x20, nacpSize);
    std::memset(&b.data[code + b.icon], 0xFF, iconSize);
    size_t entry = code + b.nacp + size_t(langIndex) * 0x300;
    std::memcpy(&b.data[entry], name, std::strlen(name));
    std::memcpy(&b.data[entry + 0x200], author, std::strlen(author));
    std::memcpy(&b.data[code + b.nacp + 0x3060], version, std::strlen(version));
    return b;
}

// Parses from memory, failing the test if the parser reads outside the buffer.
static NroStatus parse(const std::vector<uint8_t>& d, NroMeta& m, uint64_t claimedSize = UINT64_MAX) {
    uint64_t size = claimedSize == UINT64_MAX ? d.size() : claimedSize;
    return parseNro(size, [&](uint64_t off, void* dst, size_t len) {
        if (off > d.size() || len > d.size() - off) {
            if (off <= size && len <= size - off) {  // inside the claimed size but past real data
                return false;
            }
            std::fprintf(stderr, "FAIL: read outside file: off %llu len %zu size %llu\n",
                         (unsigned long long)off, len, (unsigned long long)size);
            ++g_failed;
            return false;
        }
        std::memcpy(dst, d.data() + off, len);
        return true;
    }, m);
}

static void testValid() {
    Built b = makeNro("Buckshot Roulette", "Someone", "1.2.3");
    NroMeta m;
    CHECK(parse(b.data, m) == NroStatus::Ok);
    CHECK(m.name == "Buckshot Roulette");
    CHECK(m.author == "Someone");
    CHECK(m.version == "1.2.3");
    CHECK(m.iconOffset == b.aset + b.icon);
    CHECK(m.iconSize == 64);

    Built j = makeNro("Nur Japanisch", "x", "1", 2);  // name only in language 2
    CHECK(parse(j.data, m) == NroStatus::Ok && m.name == "Nur Japanisch");

    Built bad = makeNro("Bad\x01Name\xFF", "a", "1");  // control char and invalid UTF-8
    CHECK(parse(bad.data, m) == NroStatus::Ok && m.name == "Bad?Name?");

    Built u = makeNro("Caf\xC3\xA9", "a", "1");
    CHECK(parse(u.data, m) == NroStatus::Ok && m.name == "Caf\xC3\xA9");
}

static void testTruncated() {
    Built b = makeNro("Name", "Author", "1.0");
    for (size_t n = 0; n < b.data.size(); ++n) {
        std::vector<uint8_t> t(b.data.begin(), b.data.begin() + long(n));
        NroMeta m;
        NroStatus st = parse(t, m);
        // Short files are rejected; files cut inside the assets lose the NACP.
        if (n < 0x80) CHECK(st == NroStatus::TooSmall);
        if (n >= 0x80 && n < b.aset) CHECK(st == NroStatus::BadHeader);
        if (st == NroStatus::Ok) CHECK(m.name.empty());  // NACP incomplete
    }
    // A file whose real data is shorter than it claims (read error mid-file).
    NroMeta m;
    std::vector<uint8_t> t(b.data.begin(), b.data.begin() + 0x200);
    CHECK(parse(t, m, b.data.size()) == NroStatus::ReadError);
}

static void testCorrupt() {
    NroMeta m;
    {
        Built b = makeNro("N", "A", "1");
        b.data[0x10] = 'X';
        CHECK(parse(b.data, m) == NroStatus::BadMagic);
    }
    {
        Built b = makeNro("N", "A", "1");
        put32(b.data, 0x18, 0xFFFFFFF0u);  // code size past the end
        CHECK(parse(b.data, m) == NroStatus::BadHeader);
        put32(b.data, 0x18, 0x10);  // inside the header
        CHECK(parse(b.data, m) == NroStatus::BadHeader);
    }
    {
        Built b = makeNro("N", "A", "1");
        std::memcpy(&b.data[b.aset], "XXXX", 4);
        CHECK(parse(b.data, m) == NroStatus::NoAssets);
    }
    {
        Built b = makeNro("N", "A", "1");
        put64(b.data, b.aset + 0x08, UINT64_MAX - 8);  // icon offset overflows
        put64(b.data, b.aset + 0x18, UINT64_MAX);      // NACP offset overflows
        CHECK(parse(b.data, m) == NroStatus::Ok);
        CHECK(m.iconOffset == 0 && m.name.empty());
    }
    {
        Built b = makeNro("N", "A", "1");
        put64(b.data, b.aset + 0x10, UINT64_MAX);  // icon size huge
        put64(b.data, b.aset + 0x20, 0x100);       // NACP too small
        CHECK(parse(b.data, m) == NroStatus::Ok);
        CHECK(m.iconOffset == 0 && m.name.empty());
    }
    {
        Built b = makeNro("N", "A", "1");
        put64(b.data, b.aset + 0x18, b.data.size());  // NACP starts past the end
        CHECK(parse(b.data, m) == NroStatus::Ok && m.name.empty());
    }
    {  // Code only, no assets at all.
        Built b = makeNro("N", "A", "1");
        b.data.resize(b.aset);
        CHECK(parse(b.data, m) == NroStatus::NoAssets);
    }
}

static void testCatalog() {
    std::vector<NroItem> nros(3);
    nros[0].path = "/switch/NX-Shell/NX-Shell.nro";
    nros[0].meta.name = "NX-Shell";
    nros[1].path = "/switch/zeta/Zeta Tool.nro";  // no NACP name
    nros[2].path = "/switch/alpha.NRO";
    nros[2].meta.name = "alpha";
    std::vector<GameInfo> games = {
        {0x0100000000010000, 0, "Beta Game", "", "1.0", {}},
        {0x0500000000000001, 0, "nx shell", "", "4.0", {}},  // forwarder: merges (case, spaces, dashes ignored)
        {0x0500000000000002, 0, "Lonely Forwarder", "", "1.0", {}},
        {0x0500000000000003, 0, "NX-Shell", "", "4.0", {}},  // second forwarder for the same NRO: part of it too
        {0x0500000000000004, 0, "NX-Shell", "", "4.0", {}, "\"sdmc:/rom.zip\""},  // passes something on: also an entry of its own
    };
    auto c = buildCatalog(nros, games);
    CHECK(c.size() == 6);
    CHECK(c[0].name == "alpha");
    CHECK(c[1].name == "Beta Game" && c[1].kind == AppEntry::Kind::Game && !c[1].forwarder);
    CHECK(c[2].name == "Lonely Forwarder" && c[2].forwarder);
    bool sawMerged = false, sawSecond = false;
    for (const auto& e : c) {
        if (e.kind == AppEntry::Kind::Homebrew && e.name == "NX-Shell") sawMerged = e.appId == 0x0500000000000001 && e.forwarders.size() == 3 && e.forwarders[1].id == 0x0500000000000003;
        if (e.kind == AppEntry::Kind::Game && e.appId == 0x0500000000000004) sawSecond = e.forwarder && e.forwarders.size() == 1;
        CHECK(e.kind != AppEntry::Kind::Game || e.appId != 0x0500000000000003);
    }
    CHECK(sawMerged);
    CHECK(sawSecond);
    CHECK(c.back().name == "Zeta Tool");
    CHECK(nameFromPath("/switch/a/b.nro") == "b");

    std::vector<NroItem> dup(2);
    dup[0].path = "/switch/naughty-bear/naughty-bear.nro";
    dup[0].meta.name = "Naughty Bear";
    dup[1].path = "/switch/naughty-bear-installer/naughty-bear.nro";
    dup[1].meta.name = "Naughty Bear";
    auto d = buildCatalog(dup, {});
    CHECK(d[0].folder == "naughty-bear" && d[1].folder == "naughty-bear-installer");
    CHECK(c[0].folder.empty());
    for (const auto& e : c)
        if (e.name == "NX-Shell" && e.kind == AppEntry::Kind::Homebrew) CHECK(forwardersOf(e).size() == 3 && forwardersOf(e)[0] == 0x0500000000000001);
        else if (e.forwarder) CHECK(forwardersOf(e) == std::vector<uint64_t> {e.appId});
        else CHECK(forwardersOf(e).empty());

    // A complete app with a forwarder's ID (Carafe) is a game, also when a homebrew has its name.
    games[1].whole = games[2].whole = true;
    c = buildCatalog(nros, games);
    const auto real = [&](uint64_t id) { return std::count_if(c.begin(), c.end(), [&](const AppEntry& e) { return e.kind == AppEntry::Kind::Game && e.appId == id && !e.forwarder && e.forwarders.empty(); }) == 1; };
    CHECK(real(0x0500000000000001) && real(0x0500000000000002));
}

// A NACP with its language table compressed the HOS 21 way.
static std::vector<uint8_t> compressedNacp(size_t slot, const char* name) {
    std::vector<uint8_t> table(32 * 0x300, 0);
    std::memcpy(&table[slot * 0x300], name, std::strlen(name));
    std::vector<uint8_t> packed(0x3000);
    z_stream z {};
    deflateInit2(&z, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
    z.next_in = table.data();
    z.avail_in = uInt(table.size());
    z.next_out = packed.data();
    z.avail_out = uInt(packed.size());
    deflate(&z, Z_FINISH);
    size_t n = z.total_out;
    deflateEnd(&z);
    std::vector<uint8_t> nacp(kNacpSize, 0);
    nacp[0] = uint8_t(n);
    nacp[1] = uint8_t(n >> 8);
    std::memcpy(&nacp[2], packed.data(), n);
    nacp[0x3215] = 1;
    return nacp;
}

static void testCompressedNacp() {
    auto a = compressedNacp(0, "A Short Hike");
    CHECK(normalizeNacpLanguages(a.data(), a.size()));
    CHECK(std::string(reinterpret_cast<char*>(a.data())) == "A Short Hike");
    CHECK(a[0x3215] == 0);

    auto b = compressedNacp(20, "Only In A New Slot");  // no legacy slot filled
    CHECK(normalizeNacpLanguages(b.data(), b.size()));
    CHECK(std::string(reinterpret_cast<char*>(b.data())) == "Only In A New Slot");

    auto c = compressedNacp(0, "Broken");
    c[5] ^= 0xFF;
    c[6] ^= 0xFF;
    c[0] = 0xFF;  // claimed size bigger than the table: rejected, names cleared
    c[1] = 0xFF;
    CHECK(!normalizeNacpLanguages(c.data(), c.size()));
    CHECK(c[2] == 0);

    std::vector<uint8_t> plain(kNacpSize, 0);
    std::memcpy(plain.data(), "Plain", 5);
    CHECK(normalizeNacpLanguages(plain.data(), plain.size()));
    CHECK(std::string(reinterpret_cast<char*>(plain.data())) == "Plain");
}

int main() {
    testCompressedNacp();
    testValid();
    testTruncated();
    testCorrupt();
    testCatalog();
    if (g_failed) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("nro + catalog: all checks passed\n");
    return 0;
}
