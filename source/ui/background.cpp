// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "ui/background.hpp"

#include <dirent.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "core/fs.hpp"
#include "core/log.hpp"
#include "gfx/pixels.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx::ui {
namespace {

constexpr int kPicW = 1280, kPicH = 720;

AppSettings g_settings;
struct Slot {  // one loaded full-size picture
    std::string name;
    int image = 0;
};
Slot g_own, g_paused;

NVGcolor colourOf(const std::string& hex) {
    uint8_t r, g, b;
    return parseHexColour(hex, r, g, b) ? nvgRGB(r, g, b) : nvgRGB(0x03, 0x34, 0x3b);
}

// Decodes one of the user's pictures to exactly w x h. 0 if it cannot.
int loadImage(NVGcontext* vg, const std::string& name, int w, int h) {
    std::string data;
    if (!fs::readFile("/config/HolyLauncher/backgrounds/" + name, data, 24 * size_t(1024) * 1024)) {
        LOG("background: cannot read %s", name.c_str());
        return 0;
    }
    const Pixels px = cropTo(decodePicture(reinterpret_cast<const uint8_t*>(data.data()), data.size()), w, h);
    if (px.empty()) {
        LOG("background: could not read %s", name.c_str());
        return 0;
    }
    return nvgCreateImageRGBA(vg, px.w, px.h, 0, px.rgba.data());
}

void loadPicture(NVGcontext* vg, Slot& slot, const std::string& name) {
    if (name == slot.name) return;
    if (slot.image) nvgDeleteImage(vg, slot.image);
    slot.name = name;
    slot.image = name.empty() ? 0 : loadImage(vg, name, kPicW, kPicH);
    if (slot.image) LOG("background: %s", name.c_str());
}

}  // namespace

void applyBackground(NVGcontext* vg, const AppSettings& s) {
    g_settings = s;
    loadPicture(vg, g_own, s.backdrop == kBackPicture ? s.picture : std::string());
}

int loadBackgroundThumb(NVGcontext* vg, const std::string& name) {
    return loadImage(vg, name, kThumbW, kThumbH);
}

std::vector<std::string> listBackgroundPictures(const std::string& sdRoot) {
    std::vector<std::string> out;
    DIR* d = opendir((sdRoot + "/config/HolyLauncher/backgrounds").c_str());
    if (!d) return out;
    while (dirent* e = readdir(d)) {
        std::string name = e->d_name;
        std::string lower = name;
        for (auto& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
        auto ends = [&](const char* ext) {
            const size_t n = std::char_traits<char>::length(ext);
            return lower.size() > n && lower.compare(lower.size() - n, n, ext) == 0;
        };
        if (name[0] != '.' && (ends(".jpg") || ends(".jpeg") || ends(".png"))) out.push_back(name);
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

// ---- the artwork ----

namespace {

struct Layer {  // one picture of one app
    std::string key;   // what it is of; empty = nothing
    IconSource src;
    bool art = false;  // real artwork: can be shown sharp. An icon only blurred
    bool operator==(const Layer& o) const { return key == o.key; }
};
IconCache* g_icons = nullptr;
Layer g_now, g_before, g_next;
std::string g_app;  // whose artwork is behind the screens
uint64_t g_fadeStart = 0, g_nextSince = 0;
bool g_lockGame = false;  // the open game shows, whatever the settings say
constexpr uint64_t kFadeMs = 320;
constexpr uint64_t kSettleMs = 140;  // a selection that only passes by loads nothing

int imageOf(const Layer& l, Fit fit) {
    if (l.key.empty() || !g_icons) return 0;
    return g_icons->get(l.key, l.src, kHeroW, kHeroH, fit == Fit::Crop && !l.art ? Fit::Strong : fit).image;
}

void drawLayer(NVGcontext* vg, const Layer& l, Fit fit, float alpha) {
    if (const int image = imageOf(l, fit)) {
        int w = 0, h = 0;
        nvgImageSize(vg, image, &w, &h);
        const float k = std::max(1280 / float(std::max(1, w)), 720 / float(std::max(1, h))), pw = float(w) * k, ph = float(h) * k;
        fillImageAt(vg, image, {0, 0, 1280, 720}, 0, {(1280 - pw) / 2, (720 - ph) / 2, pw, ph}, alpha);
    }
}

}  // namespace

void setPausedPicture(NVGcontext* vg, const std::string& key, const std::vector<uint8_t>& rgba) {
    if (g_paused.image) nvgDeleteImage(vg, g_paused.image);
    g_paused = {};
    if (!key.empty() && rgba.size() == size_t(kPicW) * kPicH * 4) g_paused = {key, nvgCreateImageRGBA(vg, kPicW, kPicH, 0, rgba.data())};
}

int pausedPicture(const std::string& key) { return !key.empty() && key == g_paused.name ? g_paused.image : 0; }

void setBackdropApp(IconCache& icons, const Platform& p, const AppEntry* e, uint64_t now) {
    g_icons = &icons;
    g_app = e ? entryKey(*e) : std::string();
    Layer l;
    if (e) {
        if (const std::string path = artOf(p, *e, ArtKind::Hero); !path.empty()) {
            l.key = path, l.src.realPath = path, l.art = true;
        } else if (ownIconSource(p, *e, l.src)) {
            l.key = entryKey(*e);
        }
    }
    if (l == g_next) return;
    g_next = std::move(l);
    g_nextSince = now;
}

// The artwork of the game is behind the screens. Also when "My own picture" has no picture yet.
static bool showsArtwork() { return g_settings.backdrop < kBackPicture || (g_settings.backdrop == kBackPicture && !g_own.image); }

bool backdropMoving(uint64_t now) {
    return now < g_fadeStart + kFadeMs || (!(g_next == g_now) && now >= g_nextSince + kSettleMs && (g_lockGame || showsArtwork()));
}

int backdropWakeMs(uint64_t now) {
    if (g_next == g_now || (!g_lockGame && !showsArtwork())) return -1;
    return now >= g_nextSince + kSettleMs ? 0 : int(g_nextSince + kSettleMs - now);
}

void drawBackdrop(NVGcontext* vg, Behind where, uint64_t now) {
    const bool page = where == Behind::Page, lock = where == Behind::Lock || where == Behind::LockGame;
    g_lockGame = where == Behind::LockGame;
    const bool own = g_settings.backdrop == kBackPicture && g_own.image && where != Behind::LockGame;
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, !showsArtwork() ? colourOf(g_settings.background) : theme::ground());
    nvgFill(vg);
    float dark = 0;
    if (own) {
        int image = g_own.image;
        if ((g_settings.pictureBlur || page) && g_icons) {  // sharp until the blurred one is there
            IconSource src;
            src.realPath = fs::root() + "/config/HolyLauncher/backgrounds/" + g_own.name;
            if (const int soft = g_icons->get("own:" + g_own.name, src, kHeroW, kHeroH, Fit::Strong).image) image = soft;
        }
        fillImage(vg, image, 0, 0, 1280, 720, 0);
        dark = page ? 0.62f : g_settings.pictureBlur || where == Behind::HomeSoft ? 0.35f : 0.1f;
    } else if (showsArtwork() || where == Behind::LockGame) {
        Fit fit = Fit::Strong;
        if (where == Behind::LockGame) fit = Fit::Crop;
        else if (!page && !lock) {
            if (g_settings.backdrop == kBackSharp || ((g_settings.backdrop == kBackAuto || g_settings.backdrop == kBackPicture) && where == Behind::Home)) fit = Fit::Crop;
            if (g_settings.backdrop == kBackSoft) fit = Fit::Soft;
        }
        if (!(g_next == g_now) && now >= g_nextSince + kSettleMs) {
            // The old one stays until the new one is there (or cannot be read).
            bool ready = g_next.key.empty();
            if (!ready) {
                const Icon icon = g_icons->get(g_next.key, g_next.src, kHeroW, kHeroH, fit == Fit::Crop && !g_next.art ? Fit::Strong : fit);
                ready = icon.image || icon.failed;
            }
            if (ready) {
                g_before = g_now, g_now = g_next;
                g_fadeStart = g_settings.motion ? now : 0;
            }
        }
        const float t = now >= g_fadeStart + kFadeMs ? 1 : float(now - g_fadeStart) / float(kFadeMs);
        const int paused = where == Behind::Home && fit == Fit::Crop ? pausedPicture(g_app) : 0;
        if (paused) fillImage(vg, paused, 0, 0, 1280, 720, 0);
        else if (t < 1) drawLayer(vg, g_before, fit, 1 - (g_now.key.empty() ? t : 0));
        if (!paused) drawLayer(vg, g_now, fit, t);
        dark = page ? 0.62f : fit == Fit::Crop ? 0 : lock ? 0.2f : 0.35f;
    }
    if (!page && !lock) dark += g_settings.dim == 0 ? -0.12f : g_settings.dim == 2 ? 0.28f : 0;
    if (dark > 0) {
        nvgBeginPath(vg);
        nvgRect(vg, 0, 0, 1280, 720);
        nvgFillColor(vg, theme::shade(std::min(dark, 0.9f)));
        nvgFill(vg);
    }
}

}  // namespace ltnx::ui
