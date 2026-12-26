// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Saving on a card that is really full: a small file system in memory, made by tests/full_card.sh.
#include <sys/stat.h>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

#include "core/fs.hpp"

using namespace ltnx;

static int g_failed = 0;
#define CHECK(c) ((c) ? void() : (void)(++g_failed, std::printf("FAILED line %d: %s\n", __LINE__, #c)))

static std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static bool there(const std::string& path) {
    struct stat st {};
    return stat(path.c_str(), &st) == 0;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string root = argv[1], settings = root + "/config/HeliumNX/settings.json", app = root + "/switch/app/app.nro", filler = root + "/filler";
    fs::setRoot(root);
    mkdir((root + "/switch").c_str(), 0777), mkdir((root + "/switch/app").c_str(), 0777);
    std::ofstream(app) << "old app";
    CHECK(fs::makeDirs("/config/HeliumNX") && fs::writeFileAtomic("/config/HeliumNX/settings.json", "old"));
    CHECK(fs::takeSaveTrouble() == fs::SaveTrouble::None);

    // Fill it to the last byte.
    FILE* f = std::fopen(filler.c_str(), "wb");
    CHECK(f != nullptr);
    if (!f) return 1;
    std::setvbuf(f, nullptr, _IONBF, 0);
    const std::string piece(4096, 'x');
    size_t pieces = 0;
    while (pieces < 100000 && std::fwrite(piece.data(), 1, piece.size(), f) == piece.size()) ++pieces;
    std::fclose(f);
    CHECK(pieces > 0 && pieces < 100000);

    const std::string big(300000, 'n');
    for (const std::string& data : {std::string("new"), big}) {
        CHECK(!fs::writeFileAtomic("/config/HeliumNX/settings.json", data));
        CHECK(slurp(settings) == "old" && !there(settings + ".tmp"));
        CHECK(fs::takeSaveTrouble() == fs::SaveTrouble::CardFull && fs::takeSaveTrouble() == fs::SaveTrouble::None);
    }
    CHECK(!fs::replaceHomebrew("/switch/app/app.nro", [&](const fs::Write& write) { return write(big.data(), big.size()); }));
    CHECK(fs::takeSaveTrouble() == fs::SaveTrouble::CardFull);
    CHECK(slurp(app) == "old app" && !there(app + ".new") && !there(app + ".old"));

    // Space again: everything works.
    std::remove(filler.c_str());
    CHECK(fs::writeFileAtomic("/config/HeliumNX/settings.json", big) && slurp(settings) == big);
    CHECK(fs::replaceHomebrew("/switch/app/app.nro", [&](const fs::Write& write) { return write(big.data(), big.size()); }) && slurp(app) == big);
    CHECK(fs::takeSaveTrouble() == fs::SaveTrouble::None);
    // Another reason than a full card.
    mkdir((root + "/config/HeliumNX/odd.json.tmp").c_str(), 0777);
    CHECK(!fs::writeFileAtomic("/config/HeliumNX/odd.json", "x") && fs::takeSaveTrouble() == fs::SaveTrouble::Other);
    if (g_failed) return 1;
    std::printf("full card: all checks passed\n");
    return 0;
}
