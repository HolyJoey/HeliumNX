// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The order in which pictures are loaded, and which ones stay. Without a GPU.
#include <nanovg.h>

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "gfx/icon_cache.hpp"

using namespace ltnx;

static int g_failed = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAILED line %d: %s\n", __LINE__, #c); ++g_failed; } } while (0)

static int g_textures = 0, g_live = 0;

static NVGcontext* context() {
    NVGparams p {};
    p.renderCreate = [](void*) { return 1; };
    p.renderCreateTexture = [](void*, int, int, int, int, const unsigned char*) { ++g_live; return ++g_textures; };
    p.renderDeleteTexture = [](void*, int) { --g_live; return 1; };
    p.renderUpdateTexture = [](void*, int, int, int, int, int, const unsigned char*) { return 1; };
    p.renderGetTextureSize = [](void*, int, int* w, int* h) { *w = *h = 1; return 1; };
    p.renderDelete = [](void*) {};
    return nvgCreateInternal(&p);
}

static IconSource picture(int w, int h) {
    Pixels p {w, h, std::vector<uint8_t>(size_t(w) * size_t(h) * 4, 200)};
    const std::string png = toPng(p);
    IconSource s;
    s.bytes = std::make_shared<const std::vector<uint8_t>>(png.begin(), png.end());
    return s;
}

static void settle(IconCache& c) {
    for (int i = 0; i < 2000 && c.busy(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    c.pump();
}

int main() {
    NVGcontext* vg = context();
    CHECK(vg != nullptr);
    const IconSource small = picture(64, 64), big = picture(1280, 720);
    const int start = g_live;  // the font atlas
    {
        IconCache c(vg, 64 * size_t(1024) * 1024);
        c.beginFrame();
        // Prepared ones load without being asked for, and are there at once then.
        c.prepare({{"a", big, 1280, 720, Fit::Crop}, {"a", big, 0, 0, Fit::Strong}, {"b", small, 64, 64, Fit::Square}});
        settle(c);
        CHECK(c.count() == 3 && g_live == start + 3);
        CHECK(c.get("a", big, 1280, 720, Fit::Crop).image && c.get("b", small, 64).image && c.get("a", big, 1280, 720, Fit::Strong).image);
        // Asked for while it is only being prepared: loaded once, not twice.
        const int before = g_textures;
        c.prepare({{"c", big, 1280, 720, Fit::Crop}, {"d", big, 1280, 720, Fit::Crop}, {"e", big, 1280, 720, Fit::Crop}});
        c.get("e", big, 1280, 720, Fit::Crop);
        c.get("e", big, 1280, 720, Fit::Crop);
        settle(c);
        CHECK(g_textures == before + 3 && c.get("e", big, 1280, 720, Fit::Crop).image);
        // A new list replaces the old one; what was dropped from it can still be asked for.
        c.prepare({{"f", big, 1280, 720, Fit::Crop}, {"g", big, 1280, 720, Fit::Crop}, {"h", big, 1280, 720, Fit::Crop}});
        c.prepare({});
        settle(c);
        c.get("h", big, 1280, 720, Fit::Crop);
        settle(c);
        CHECK(c.get("h", big, 1280, 720, Fit::Crop).image && !c.busy());
        // Cancelled, and asked for again.
        for (int i = 0; i < 6; ++i) c.get("x" + std::to_string(i), big, 1280, 720, Fit::Crop);
        for (int i = 0; i < 6; ++i) c.cancel("x" + std::to_string(i), 1280, 720, Fit::Crop);
        c.cancel("never asked for", 1280, 720, Fit::Crop);
        settle(c);
        CHECK(!c.busy());
        c.get("x0", big, 1280, 720, Fit::Crop);
        settle(c);
        CHECK(c.get("x0", big, 1280, 720, Fit::Crop).image);
        // One that cannot be read fails once and is not tried again and again.
        IconSource none;
        none.realPath = "/nowhere/at/all.jpg";
        c.prepare({{"bad", none, 64, 64, Fit::Square}});
        settle(c);
        CHECK(c.get("bad", none, 64).failed && !c.busy());
    }
    CHECK(g_live == start);  // nothing left behind
    {
        // Everything given back, also with work left; then they load again.
        IconCache c(vg, 64 * size_t(1024) * 1024);
        c.beginFrame();
        c.prepare({{"a", big, 1280, 720, Fit::Crop}});
        c.get("b", small, 64);
        settle(c);
        for (int i = 0; i < 20; ++i) c.get("more" + std::to_string(i), big, 1280, 720, Fit::Crop);
        c.prepare({{"a", big, 1280, 720, Fit::Crop}, {"next", big, 1280, 720, Fit::Crop}});
        c.dropAll();
        CHECK(!c.busy() && c.count() == 0 && c.bytes() == 0 && g_live == start);
        c.pump();
        CHECK(g_live == start);
        c.beginFrame();
        c.get("a", big, 1280, 720, Fit::Crop);
        settle(c);
        CHECK(c.get("a", big, 1280, 720, Fit::Crop).image && c.count() == 1);
    }
    CHECK(g_live == start);
    {
        // Room for three backgrounds: the prepared one stays, the others go oldest first.
        IconCache c(vg, 3 * size_t(1280) * 720 * 4 + 1000);
        c.beginFrame();
        c.prepare({{"keep", big, 1280, 720, Fit::Crop}});
        settle(c);
        for (int i = 0; i < 6; ++i) {
            c.beginFrame();
            c.get("n" + std::to_string(i), big, 1280, 720, Fit::Crop);
            settle(c);
        }
        CHECK(c.bytes() <= 3 * size_t(1280) * 720 * 4 + 1000);
        CHECK(c.get("keep", big, 1280, 720, Fit::Crop).image);
        // Closing with work left does not hang.
        for (int i = 0; i < 20; ++i) c.get("late" + std::to_string(i), big, 1280, 720, Fit::Crop);
    }
    CHECK(g_live == start);
    nvgDeleteInternal(vg);
    if (!g_failed) std::printf("icon cache: all good\n");
    return g_failed ? 1 : 0;
}
