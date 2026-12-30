// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "gfx/pixels.hpp"

#include <stb_image.h>  // implementation is in nanovg.c

#ifdef __SWITCH__
#include <malloc.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <mutex>

#include "core/log.hpp"
#include "gfx/at_end.hpp"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "../../third_party/stb/stb_image_write.h"
#pragma GCC diagnostic pop

namespace ltnx {

bool memoryFor(size_t bytes) {
    constexpr size_t kOthers = 2 * size_t(1024) * 1024;
    if (bytes > size_t(1) << 30) return false;  // no picture is that large
    void* a = std::malloc(bytes);
    if (a) *static_cast<volatile uint8_t*>(a) = 0;  // used: else the compiler leaves all of this out
    void* b = a ? std::malloc(kOthers) : nullptr;
    if (b) *static_cast<volatile uint8_t*>(b) = 0;
    const bool room = b != nullptr;
    std::free(b);
    std::free(a);
    return room;
}

namespace {

size_t bytesOf(int w, int h) { return size_t(w) * size_t(h) * 4; }

Pixels noRoom() {
    Pixels p;
    p.noMemory = true;
    return p;
}

// Box filter from the area (x0, y0, w, h) of src to dw x dh, colour weighted by alpha.
Pixels shrink(const Pixels& src, double ox, double oy, double cw, double ch, int dw, int dh) {
    if (!memoryFor(bytesOf(dw, dh))) return noRoom();
    Pixels out {dw, dh, std::vector<uint8_t>(bytesOf(dw, dh))};
    const double sx = cw / dw, sy = ch / dh;
    for (int y = 0; y < dh; ++y) {
        const int y0 = std::clamp(int(oy + y * sy), 0, src.h - 1), y1 = std::clamp(int(oy + (y + 1) * sy), y0 + 1, src.h);
        const int stepY = std::max(1, (y1 - y0) / 4);  // at most about 4 x 4 samples a pixel
        for (int x = 0; x < dw; ++x) {
            const int x0 = std::clamp(int(ox + x * sx), 0, src.w - 1), x1 = std::clamp(int(ox + (x + 1) * sx), x0 + 1, src.w);
            const int stepX = std::max(1, (x1 - x0) / 4);
            unsigned sum[3] = {0, 0, 0}, alpha = 0, n = 0;
            for (int yy = y0; yy < y1; yy += stepY) {
                const uint8_t* p = src.rgba.data() + (size_t(yy) * size_t(src.w) + size_t(x0)) * 4;
                for (int xx = x0; xx < x1; xx += stepX, p += stepX * 4, ++n) {
                    for (int c = 0; c < 3; ++c) sum[c] += unsigned(p[c]) * p[3];
                    alpha += p[3];
                }
            }
            uint8_t* d = out.rgba.data() + (size_t(y) * size_t(dw) + size_t(x)) * 4;
            for (int c = 0; c < 3; ++c) d[c] = alpha ? uint8_t(sum[c] / alpha) : 0;
            d[3] = uint8_t(alpha / n);
        }
    }
    return out;
}

Pixels copyOf(const Pixels& src) { return memoryFor(src.rgba.size()) ? src : noRoom(); }

// One box blur along lines: `count` lines of `n` pixels, `step` bytes between pixels, `line` between lines.
void boxBlur(uint8_t* px, int n, int count, size_t step, size_t line, int r) {
    std::vector<uint8_t> row(size_t(n) * 4);
    const int size = 2 * r + 1;
    for (int l = 0; l < count; ++l) {
        uint8_t* base = px + size_t(l) * line;
        for (int c = 0; c < 4; ++c) {
            auto at = [&](int i) { return base[size_t(std::clamp(i, 0, n - 1)) * step + size_t(c)]; };
            int sum = 0;
            for (int i = -r; i <= r; ++i) sum += at(i);
            for (int i = 0; i < n; ++i) {
                row[size_t(i) * 4 + size_t(c)] = uint8_t(sum / size);
                sum += at(i + r + 1) - at(i - r);
            }
        }
        for (int i = 0; i < n; ++i) std::copy_n(&row[size_t(i) * 4], 4, base + size_t(i) * step);
    }
}

// Is there room to unpack it? Two copies exist for a moment: first what a PNG holds and the pixels, then the
// pixels and ours. A `new` that finds no memory ends the whole program, and as the HOME menu that takes the
// console's apps along (issue 16: a large picture from SteamGridDB).
bool roomFor(int w, int h) {
    const size_t pixels = size_t(w) * size_t(h) * 4;
    // Apart, as they will be: one piece as large as all of them is rarely left. The last one is for everybody else.
    std::array<void*, 3> probe {};
    const std::array<size_t, 3> sizes {pixels, pixels, 16 * size_t(1024) * 1024};
    bool room = true;
    for (size_t i = 0; i < probe.size(); ++i) {
        probe[i] = std::malloc(sizes[i]);
        if (probe[i]) *static_cast<volatile uint8_t*>(probe[i]) = 0;  // used: else the compiler leaves all of this out
        else room = false;
    }
    for (void* p : probe) std::free(p);
    return room;
}

size_t usedMegabytes() {
#ifdef __SWITCH__
    return (mallinfo().uordblks + endUsed()) >> 20;
#else
    return 0;
#endif
}

void append(void* to, void* data, int size) { static_cast<std::string*>(to)->append(static_cast<const char*>(data), size_t(size)); }

}  // namespace

Pixels decodePicture(const uint8_t* data, size_t size) {
    Pixels out;
    int w = 0, h = 0, n = 0;
    if (size > 64 * 1024 * 1024 || !stbi_info_from_memory(data, int(size), &w, &h, &n)) return out;
    if (w < 1 || h < 1 || w > 4096 || h > 4096) return out;
    static std::mutex large;  // one at a time, else each of them finds the same free memory
    std::unique_lock lock(large, std::defer_lock);
    if (size_t(w) * size_t(h) > 1024 * 1024) {
        lock.lock();
        if (!roomFor(w, h)) {
            LOG("picture: no memory for one of %d x %d, HeliumNX uses %zu MB", w, h, usedMegabytes());
            return noRoom();
        }
    } else if (!memoryFor(2 * bytesOf(w, h))) {
        return noRoom();
    }
    uint8_t* px = stbi_load_from_memory(data, int(size), &w, &h, &n, 4);
    if (!px) return out;
    if (!memoryFor(bytesOf(w, h))) {
        stbi_image_free(px);
        return noRoom();
    }
    out.w = w, out.h = h;
    out.rgba.assign(px, px + size_t(w) * size_t(h) * 4);
    stbi_image_free(px);
    return out;
}

Pixels cropTo(const Pixels& src, int w, int h, float focusX, float focusY, float zoom) {
    if (src.empty()) return {};
    if (src.w == w && src.h == h && zoom <= 1) return copyOf(src);
    double scale = std::max(double(w) / src.w, double(h) / src.h) * std::max(1.0, double(zoom));
    if (scale > 1) {  // smaller than asked: the GPU scales it up
        w = std::max(1, int(w / scale)), h = std::max(1, int(h / scale));
        scale = 1;
    }
    const double cw = w / scale, ch = h / scale;
    return shrink(src, (src.w - cw) * double(focusX), (src.h - ch) * double(focusY), cw, ch, w, h);
}

Pixels fitInto(const Pixels& src, int w, int h) {
    if (src.empty()) return {};
    const double scale = std::min({1.0, double(w) / src.w, double(h) / src.h});
    if (scale == 1) return copyOf(src);
    return shrink(src, 0, 0, src.w, src.h, std::max(1, int(src.w * scale)), std::max(1, int(src.h * scale)));
}

Pixels fitSquare(const Pixels& src, int side) {
    const Pixels in = fitInto(src, side, side);
    if (in.empty() || !memoryFor(bytesOf(side, side))) return {};
    Pixels out {side, side, std::vector<uint8_t>(size_t(side) * size_t(side) * 4)};
    const int ox = (side - in.w) / 2, oy = (side - in.h) / 2;
    for (int y = 0; y < in.h; ++y)
        std::copy_n(in.rgba.data() + size_t(y) * size_t(in.w) * 4, size_t(in.w) * 4,
                    out.rgba.data() + (size_t(y + oy) * size_t(side) + size_t(ox)) * 4);
    return out;
}

Pixels trimClear(const Pixels& src) {
    int x0 = src.w, y0 = src.h, x1 = 0, y1 = 0;
    for (int y = 0; y < src.h; ++y)
        for (int x = 0; x < src.w; ++x)
            if (src.rgba[(size_t(y) * size_t(src.w) + size_t(x)) * 4 + 3] > 8)
                x0 = std::min(x0, x), x1 = std::max(x1, x + 1), y0 = std::min(y0, y), y1 = std::max(y1, y + 1);
    if (x1 <= x0 || (x1 - x0 == src.w && y1 - y0 == src.h)) return copyOf(src);
    if (!memoryFor(bytesOf(x1 - x0, y1 - y0))) return {};
    Pixels out {x1 - x0, y1 - y0, std::vector<uint8_t>(size_t(x1 - x0) * size_t(y1 - y0) * 4)};
    for (int y = 0; y < out.h; ++y)
        std::copy_n(src.rgba.data() + (size_t(y + y0) * size_t(src.w) + size_t(x0)) * 4, size_t(out.w) * 4,
                    out.rgba.data() + size_t(y) * size_t(out.w) * 4);
    return out;
}

void clearBackground(Pixels& p) {
    constexpr int kPlain = 16, kOpen = 48;  // JPEG is not exact: how far from black or white still is background
    if (p.w < 3 || p.h < 3) return;
    const size_t w = size_t(p.w), h = size_t(p.h), n = w * h;
    for (size_t i = 0; i < n; ++i)
        if (p.rgba[i * 4 + 3] != 255) return;  // it has see-through parts
    const int back = p.rgba[0] < 128 ? 0 : 255;
    const auto far = [&](size_t i) {
        int d = 0;
        for (size_t c = 0; c < 3; ++c) d = std::max(d, std::abs(int(p.rgba[i * 4 + c]) - back));
        return d;
    };
    std::vector<size_t> open;  // from the edge inwards
    std::vector<uint8_t> seen(n);
    size_t plain = 0, edge = 0;
    const auto start = [&](size_t i) {
        ++edge;
        if (far(i) <= kPlain) ++plain;
        if (far(i) <= kOpen && !seen[i]) seen[i] = 1, open.push_back(i);
    };
    for (size_t x = 0; x < w; ++x) start(x), start((h - 1) * w + x);
    for (size_t y = 0; y < h; ++y) start(y * w), start(y * w + w - 1);
    if (plain * 10 < edge * 8) return;  // the logo may touch the edge here and there
    std::vector<size_t> rim;            // the first pixels of the logo: half background
    while (!open.empty()) {
        const size_t i = open.back(), x = i % w, y = i / w;
        open.pop_back();
        const auto next = [&](size_t j) {
            if (seen[j]) return;
            seen[j] = 1;
            (far(j) <= kOpen ? open : rim).push_back(j);
        };
        if (x > 0) next(i - 1);
        if (x + 1 < w) next(i + 1);
        if (y > 0) next(i - w);
        if (y + 1 < h) next(i + w);
        rim.push_back(i);
    }
    for (const size_t i : rim) {  // as much of it as it differs from the background
        uint8_t* c = &p.rgba[i * 4];
        const int alpha = far(i) <= kPlain ? 0 : far(i);
        for (int k = 0; k < 3; ++k) c[k] = alpha ? uint8_t(std::clamp(back + (int(c[k]) - back) * 255 / alpha, 0, 255)) : 0;
        c[3] = uint8_t(alpha);
    }
}

void blur(Pixels& p, int radius) {
    if (p.empty() || radius < 1) return;
    for (int pass = 0; pass < 3; ++pass) {
        boxBlur(p.rgba.data(), p.w, p.h, 4, size_t(p.w) * 4, radius);
        boxBlur(p.rgba.data(), p.h, p.w, size_t(p.w) * 4, 4, radius);
    }
}

float busiestX(const Pixels& src, int w, int h) {
    const double scale = std::max(double(w) / src.w, double(h) / src.h);
    const double view = w / scale, room = src.w - view;  // both in source pixels
    if (src.empty() || room < 1) return 0.5f;
    const int step = std::max(1, src.w / 480);
    double total = 0, weighted = 0;
    auto light = [&](int x, int y) {
        const uint8_t* p = src.rgba.data() + (size_t(y) * size_t(src.w) + size_t(x)) * 4;
        return p[0] * 2 + p[1] * 5 + p[2];
    };
    for (int x = 0; x + step < src.w; x += step) {
        double column = 0;
        for (int y = 0; y + step < src.h; y += step)
            column += std::abs(light(x, y) - light(x + step, y)) + std::abs(light(x, y) - light(x, y + step));
        column *= column;  // the subject counts, not an even texture
        total += column, weighted += column * x;
    }
    if (total <= 0) return 0.5f;
    return float(std::clamp((weighted / total - view * 0.58) / room, 0.0, 1.0));
}

std::string toJpeg(const Pixels& p, int quality) {
    std::string out;
    if (!p.empty() && !stbi_write_jpg_to_func(append, &out, p.w, p.h, 4, p.rgba.data(), quality)) out.clear();
    return out;
}

std::string toPng(const Pixels& p) {
    std::string out;
    if (!p.empty() && !stbi_write_png_to_func(append, &out, p.w, p.h, 4, p.rgba.data(), p.w * 4)) out.clear();
    return out;
}

}  // namespace ltnx
