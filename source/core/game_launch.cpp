// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/game_launch.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "core/fs.hpp"

namespace ltnx {
namespace {

constexpr const char* kShapes = "/config/HeliumNX/launch/games.txt";

// One game per line: ID, cores, address space, no alias, system resource.
bool parseLine(const std::string& line, GameShape& s) {
    const char* at = line.c_str();
    unsigned long long v[5] {};
    for (int i = 0; i < 5; ++i) {
        char* end = nullptr;
        v[i] = std::strtoull(at, &end, i == 0 || i == 4 ? 16 : 10);
        if (end == at) return false;
        at = end;
    }
    if (!v[0] || (v[1] != 3 && v[1] != 4) || (v[2] != 32 && v[2] != 36 && v[2] != 39)) return false;
    s = {v[0], int(v[1]), int(v[2]), v[3] != 0, v[4]};
    return true;
}

std::vector<GameShape> loadAll() {
    std::vector<GameShape> out;
    std::string text;
    if (!fs::readFile(kShapes, text)) return out;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        GameShape s;
        if (parseLine(text.substr(at, end - at), s)) out.push_back(s);
        at = end + 1;
    }
    return out;
}

// Little-endian values in the file, never outside it.
bool get32(const std::string& d, size_t at, uint32_t& v) {
    if (at > d.size() || d.size() - at < 4) return false;
    v = 0;
    for (int i = 3; i >= 0; --i) v = v << 8 | uint8_t(d[at + size_t(i)]);
    return true;
}

bool put(std::string& d, size_t at, uint64_t v, size_t bytes) {
    if (at > d.size() || d.size() - at < bytes) return false;
    for (size_t i = 0; i < bytes; ++i) d[at + i] = char(v >> (8 * i) & 0xFF);
    return true;
}

// The kernel capabilities, in the file twice: as asked for and as allowed.
bool patchCapabilities(std::string& d, size_t part, size_t field, int cores) {
    uint32_t at = 0, size = 0;
    if (!get32(d, part + field, at) || !get32(d, part + field + 4, size)) return false;
    bool found = false;
    for (uint32_t i = 0; i + 4 <= size; i += 4) {
        const size_t here = part + at + i;
        uint32_t cap = 0;
        if (!get32(d, here, cap)) return false;
        if ((cap & 0xF) == 0x7) {  // thread info: the priorities stay, cores 0 to the last one
            cap = (cap & 0xFFFF) | uint32_t(cores - 1) << 24;
            found = true;
        } else if ((cap & 0xFFFF) == 0x7FFF) {
            cap = 0x7FFF | 1023U << 16;  // open handles: as many as there can be
        } else if ((cap & 0x1FFFF) == 0xFFFF || (cap & 0x7FF) == 0x3FF) {
            cap = 0xFFFFFFFF;  // debugging and the loader's memory region: nothing for a game
        }
        put(d, here, cap, 4);
    }
    return found;
}

}  // namespace

bool loadGameShape(uint64_t id, GameShape& out) {
    for (const GameShape& s : loadAll())
        if (s.id == id) {
            out = s;
            return true;
        }
    return false;
}

bool saveGameShape(const GameShape& shape) {
    auto all = loadAll();
    auto line = [](const GameShape& s) {
        char b[96];
        std::snprintf(b, sizeof b, "%016" PRIX64 " %d %d %d %" PRIx64 "\n", s.id, s.cores, s.addressSpace, s.noAlias ? 1 : 0, s.systemResource);
        return std::string(b);
    };
    bool known = false;
    for (GameShape& s : all) {
        if (s.id != shape.id) continue;
        if (line(s) == line(shape)) return true;
        s = shape;
        known = true;
    }
    if (!known) all.push_back(shape);
    std::string text;
    for (const GameShape& s : all) text += line(s);
    return fs::makeDirs("/config/HeliumNX/launch") && fs::writeFileAtomic(kShapes, text);
}

std::string gameShapeProblem(const GameShape& shape, int, int addressSpace) {
    if (!addressSpace || addressSpace == shape.addressSpace) return {};
    if (shape.addressSpace == 32) return tr("This game is 32-bit: it has no other address space.");
    if (addressSpace == 32) return tr("This game is 64-bit: it cannot run in 32-bit.");
    if (addressSpace != 39 && shape.systemResource) return tr("This game only runs in 39-bit.");
    return {};
}

bool buildGameNpdm(std::string_view base, const GameShape& shape, int cores, int addressSpace, std::string& out) {
    out.assign(base);
    uint32_t aci = 0, acid = 0;
    if (base.substr(0, 4) != "META" || !get32(out, 0x70, aci) || !get32(out, 0x78, acid)) return false;
    if (out.compare(std::min<size_t>(aci, out.size()), 4, "ACI0") != 0 || out.compare(std::min<size_t>(size_t(acid) + 0x200, out.size()), 4, "ACID") != 0) return false;
    if (!cores) cores = shape.cores;
    if (!addressSpace) addressSpace = shape.addressSpace;
    const uint32_t space = addressSpace == 39 ? 3 : addressSpace == 36 ? 1 : shape.noAlias ? 2 : 0;
    return put(out, 0x0C, (addressSpace == 32 ? 0U : 1U) | space << 1, 1) && put(out, 0x14, shape.systemResource, 4) &&
           put(out, 0x1C, 0x200000, 4) &&  // the first thread's stack: games ask for 1 MB or a bit more
           put(out, size_t(aci) + 0x10, shape.id, 8) && put(out, size_t(acid) + 0x210, shape.id, 8) && put(out, size_t(acid) + 0x218, shape.id, 8) &&
           patchCapabilities(out, aci, 0x30, cores) && patchCapabilities(out, acid, 0x230, cores);
}

}  // namespace ltnx
