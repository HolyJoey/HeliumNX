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
#include "core/text.hpp"
#include "gfx/at_end.hpp"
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
Slot g_own, g_ownLock, g_paused;

NVGcolor colourOf(const std::string& hex) {
    uint8_t r, g, b;
    return parseHexColour(hex, r, g, b) ? nvgRGB(r, g, b) : nvgRGB(0x03, 0x34, 0x3b);
}

// Decodes one of the user's pictures to exactly w x h. 0 if it cannot.
int loadImage(NVGcontext* vg, const std::string& name, int w, int h) {
    const AtEnd atEnd;  // only until it is on the GPU
    std::string data;
    if (!fs::readFile("/config/HeliumNX/backgrounds/" + name, data, 24 * size_t(1024) * 1024)) {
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
    // Only when it is another one than on the home screen: each takes 3.5 MB.
    loadPicture(vg, g_ownLock, s.lockBack == kLockPicture && s.lockPicture != g_own.name ? s.lockPicture : std::string());
}

int loadBackgroundThumb(NVGcontext* vg, const std::string& name) {
    return loadImage(vg, name, kThumbW, kThumbH);
}

std::vector<std::string> listBackgroundPictures(const std::string& sdRoot) {
    std::vector<std::string> out;
    DIR* d = opendir((sdRoot + "/config/HeliumNX/backgrounds").c_str());
    if (!d) return out;
    while (dirent* e = readdir(d)) {
        std::string name = e->d_name;
        if (name[0] != '.' && isPictureName(name)) out.push_back(name);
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
uint64_t g_fadeStart = 0;
uint64_t g_sharpStart = 0;  // the real picture came after its blurred copy
bool g_standIn = false;     // that copy is what shows
Fit g_homeFit = Fit::Crop;  // how the home screen shows it
constexpr uint64_t kFadeMs = 90, kGlideMs = 220;

struct Glide {  // where a picture still is on its way to its place: 1 = just starting
    float left = 0;
    int x = 0, y = 0;
};
Glide g_glide, g_beforeGlide;  // of g_now; of g_before, as it was when the next one came
int g_fromX = 0, g_fromY = 0;

Fit fitOf(const Layer& l, Fit fit) { return fit == Fit::Crop && !l.art ? Fit::Strong : fit; }

float fadeAt(uint64_t start, uint64_t now) {  // the first frame already shows some of it
    return start == 0 || now >= start + kFadeMs ? 1 : (float(now - start) + 16) / float(kFadeMs + 16);
}

float glideLeft(uint64_t now) {
    if (g_fadeStart == 0 || now >= g_fadeStart + kGlideMs) return 0;
    const float k = 1 - (float(now - g_fadeStart) + 16) / float(kGlideMs + 16);
    return k * k * k;
}

void drawPicture(NVGcontext* vg, int image, float alpha, const Glide& g) {
    if (image && alpha > 0) {
        int w = 0, h = 0;
        nvgImageSize(vg, image, &w, &h);
        const float k = std::max(1280 / float(std::max(1, w)), 720 / float(std::max(1, h))) * (1 + 0.06f * g.left), pw = float(w) * k, ph = float(h) * k;
        fillImageAt(vg, image, {0, 0, 1280, 720}, 0, {(1280 - pw) / 2 + 36 * g.left * float(g.x), (720 - ph) / 2 + 20 * g.left * float(g.y), pw, ph}, alpha);  // a bit larger, so no edge shows
    }
}

Icon pictureOf(const Layer& l, Fit fit) {
    return l.key.empty() || !g_icons ? Icon {} : g_icons->get(l.key, l.src, kHeroW, kHeroH, fitOf(l, fit));
}

// Its small blurred copy, for while the real one loads. 0: not there either.
int standInOf(const Layer& l) { return l.key.empty() || !g_icons ? 0 : g_icons->get(l.key, l.src, kHeroW, kHeroH, Fit::Strong).image; }

// flat: blur is off, and an icon is too small to fill the screen sharp: its colour instead.
void drawLayer(NVGcontext* vg, const Layer& l, Fit fit, float alpha, const Glide& g, bool flat) {
    const Icon icon = pictureOf(l, fit);
    if (flat && !l.art) {
        if (!icon.image || alpha <= 0) return;
        NVGcolor c = icon.edge;
        c.a = alpha;
        nvgBeginPath(vg);
        nvgRect(vg, 0, 0, 1280, 720);
        nvgFillColor(vg, c);
        nvgFill(vg);
        nvgFillColor(vg, theme::shade(0.45f * alpha));  // white text has to stay readable on it
        nvgFill(vg);
        return;
    }
    drawPicture(vg, icon.image ? icon.image : standInOf(l), alpha, g);
}

}  // namespace

void setPausedPicture(NVGcontext* vg, const std::string& key, const std::vector<uint8_t>& rgba) {
    if (g_paused.image) nvgDeleteImage(vg, g_paused.image);
    g_paused = {};
    if (!key.empty() && rgba.size() == size_t(kPicW) * kPicH * 4) g_paused = {key, nvgCreateImageRGBA(vg, kPicW, kPicH, 0, rgba.data())};
}

int pausedPicture(const std::string& key) { return !key.empty() && key == g_paused.name ? g_paused.image : 0; }

static Layer layerOf(const Platform& p, const AppEntry* e) {
    Layer l;
    if (!e) return l;
    if (const std::string path = artOf(p, *e, ArtKind::Hero); !path.empty()) l.key = path, l.src.realPath = path, l.art = true;
    else if (ownIconSource(p, *e, l.src)) l.key = entryKey(*e);
    return l;
}

void setBackdropApp(IconCache& icons, const Platform& p, const AppEntry* e, int fromX, int fromY) {
    g_icons = &icons;
    g_app = e ? entryKey(*e) : std::string();
    Layer l = layerOf(p, e);
    if (l == g_next) return;
    // Passed by before it was loaded: do not let the next one wait for it.
    if (!g_next.key.empty() && !(g_next == g_now && !g_standIn)) icons.cancel(g_next.key, kHeroW, kHeroH, fitOf(g_next, g_homeFit));
    g_next = std::move(l);
    g_fromX = fromX, g_fromY = fromY;
}

// The artwork of the game is behind the screens. Also when "My own picture" has no picture yet.
static bool showsArtwork() { return g_settings.backdrop < kBackPicture || (g_settings.backdrop == kBackPicture && !g_own.image); }

void prepareBackdrops(IconCache& icons, const Platform& p, const std::vector<const AppEntry*>& nearest, size_t sharp) {
    std::vector<IconCache::Want> wants, small;
    for (size_t i = 0; i < nearest.size(); ++i) {
        const Layer l = showsArtwork() ? layerOf(p, nearest[i]) : Layer {};
        if (!l.key.empty()) {
            const Fit fit = fitOf(l, g_homeFit);
            if (i < sharp && fit != Fit::Strong) wants.push_back({l.key, l.src, kHeroW, kHeroH, fit});
            small.push_back({l.key, l.src, kHeroW, kHeroH, Fit::Strong});
        }
        if (i >= sharp) continue;
        IconSource logo;
        logo.realPath = artOf(p, *nearest[i], ArtKind::Logo);
        if (!logo.realPath.empty()) wants.push_back({logo.realPath, logo, kLogoW, kLogoH, Fit::Logo});
    }
    wants.insert(wants.end(), small.begin(), small.end());
    icons.prepare(wants);
}

bool backdropMoving(uint64_t now) { return now < g_fadeStart + kGlideMs || now < g_sharpStart + kFadeMs; }

void drawBackdrop(NVGcontext* vg, Behind where, uint64_t now) {
    const bool page = where == Behind::Page, lock = where == Behind::Lock || where == Behind::LockGame;
    // The lock screen can have its own. Without a picture that can be read: the artwork.
    const bool apart = lock && g_settings.lockBack != kLockSame;
    const Slot& picture = apart && g_ownLock.image ? g_ownLock : g_own;
    const bool ownLock = apart && g_settings.lockBack == kLockPicture && picture.image && picture.name == g_settings.lockPicture;
    const bool own = apart ? ownLock : g_settings.backdrop == kBackPicture && g_own.image && where != Behind::LockGame;
    const bool artwork = !own && (apart || showsArtwork() || where == Behind::LockGame);
    const bool pictureSoft = apart ? g_settings.lockBlur : g_settings.pictureBlur;
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, !own && !artwork ? colourOf(g_settings.background) : theme::ground());
    nvgFill(vg);
    float dark = 0;
    if (own) {
        int image = picture.image;
        if ((pictureSoft || page) && g_icons) {  // sharp until the blurred one is there
            IconSource src;
            src.realPath = fs::root() + "/config/HeliumNX/backgrounds/" + picture.name;
            if (const int soft = g_icons->get("own:" + picture.name, src, kHeroW, kHeroH, Fit::Strong).image) image = soft;
        }
        fillImage(vg, image, 0, 0, 1280, 720, 0);
        dark = page ? 0.62f : pictureSoft || where == Behind::HomeSoft ? 0.35f : 0.1f;
    } else if (artwork) {
        Fit fit = Fit::Strong;
        bool flat = false;  // the user turned blur off for this screen
        if (lock) {
            flat = !(!apart && g_settings.backdrop == kBackPicture ? g_settings.pictureBlur : g_settings.lockBlur);
            if (flat || (!apart && where == Behind::LockGame)) fit = Fit::Crop;
        } else if (!page) {
            flat = g_settings.backdrop == kBackSharp || (g_settings.backdrop == kBackPicture && !g_settings.pictureBlur);
            if (flat || (g_settings.backdrop == kBackAuto && where == Behind::Home)) fit = Fit::Crop;
            if (g_settings.backdrop == kBackSoft) fit = Fit::Soft;
        }
        if (where == Behind::Home || where == Behind::HomeSoft) g_homeFit = fit;
        if (!(g_next == g_now)) {
            // The old one stays until there is something of the new one (or it cannot be read).
            const Icon icon = pictureOf(g_next, fit);
            const bool there = g_next.key.empty() || icon.image || icon.failed;
            if (there || standInOf(g_next)) {
                g_before = g_now, g_now = g_next;
                g_beforeGlide = g_glide, g_glide = {0, g_fromX, g_fromY};
                g_fadeStart = g_settings.motion ? now : 0;
                g_sharpStart = 0, g_standIn = !there;
            }
        } else if (g_standIn && pictureOf(g_now, fit).image) {
            g_standIn = false;
            g_sharpStart = g_settings.motion ? now : 0;
        }
        const float t = fadeAt(g_fadeStart, now), sharp = fadeAt(g_sharpStart, now);
        g_glide.left = glideLeft(now);
        const int paused = where == Behind::Home && fit == Fit::Crop ? pausedPicture(g_app) : 0;
        if (paused) fillImage(vg, paused, 0, 0, 1280, 720, 0);
        else {
            if (t < 1) drawLayer(vg, g_before, fit, 1 - (g_now.key.empty() ? t : 0), g_beforeGlide, flat);
            if (sharp < 1) drawPicture(vg, standInOf(g_now), t, g_glide);
            drawLayer(vg, g_now, fit, t * sharp, g_glide, flat);
        }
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
