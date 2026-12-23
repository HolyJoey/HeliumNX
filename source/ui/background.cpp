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
Slot g_start, g_lock;
std::string g_photoDir;
std::vector<BundledPhoto> g_photos;

bool readWhole(const std::string& path, std::string& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[16384];
    size_t n;
    do {
        n = std::fread(buf, 1, sizeof buf, f);
        out.append(buf, n);
    } while (n == sizeof buf);
    std::fclose(f);
    return !out.empty();
}

NVGcolor colourOf(const std::string& hex) {
    uint8_t r, g, b;
    return parseHexColour(hex, r, g, b) ? nvgRGB(r, g, b) : nvgRGB(0x03, 0x34, 0x3b);
}

// Decodes a picture (built-in or the user's) to exactly w x h. 0 if it cannot.
int loadImage(NVGcontext* vg, const std::string& name, int w, int h) {
    std::string data;
    const BundledPhoto* photo = findBundledPhoto(name);
    if (photo ? !readWhole(g_photoDir + "/" + name.substr(6), data)
              : !fs::readFile("/config/HolyLauncher/backgrounds/" + name, data, 24 * 1024 * 1024)) {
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


void polygon(NVGcontext* vg, std::initializer_list<float> xy) {
    auto it = xy.begin();
    nvgMoveTo(vg, it[0], it[1]);
    for (size_t i = 2; i + 1 < xy.size(); i += 2) nvgLineTo(vg, it[i], it[i + 1]);
    nvgClosePath(vg);
}

// A small fixed-seed random generator, so a pattern looks the same every frame.
struct Rng {
    uint32_t s;
    float next() {
        s = s * 1664525u + 1013904223u;
        return float(s >> 8) / float(1u << 24);
    }
};

NVGcolor lighten(NVGcolor c, float t) { return nvgLerpRGBA(c, nvgRGBf(1, 1, 1), t); }
NVGcolor darken(NVGcolor c, float t) { return nvgLerpRGBA(c, nvgRGBf(0, 0, 0), t); }

// Patterns in 1440x720 coordinates (wider than the screen: they slide a little
// as Start scrolls). base is the background colour; the caller scales for previews.
void drawPattern(NVGcontext* vg, int pattern, NVGcolor base) {
    const NVGcolor ink = nvgRGBAf(1, 1, 1, 0.045f);
    nvgBeginPath(vg);
    switch (pattern) {
        case 6: {  // gradient: lighter at the top left, darker at the bottom right
            nvgRect(vg, 0, 0, 1440, 720);
            nvgFillPaint(vg, nvgLinearGradient(vg, 0, 0, 1440, 720, lighten(base, 0.18f), darken(base, 0.35f)));
            nvgFill(vg);
            return;
        }
        case 7: {  // aurora: soft glowing blobs
            const float blobs[][4] = {{300, 200, 420, 0.30f}, {900, 120, 380, 0.22f}, {1200, 560, 460, 0.25f}, {600, 640, 360, 0.18f}};
            const NVGcolor glow[] = {nvgRGBf(0.2f, 0.9f, 0.7f), nvgRGBf(0.5f, 0.4f, 1.0f), nvgRGBf(0.1f, 0.6f, 1.0f), nvgRGBf(0.9f, 0.4f, 0.8f)};
            for (int i = 0; i < 4; ++i) {
                NVGcolor in = nvgLerpRGBA(base, glow[i], blobs[i][3]), out = base;
                out.a = 0;
                nvgBeginPath(vg);
                nvgCircle(vg, blobs[i][0], blobs[i][1], blobs[i][2]);
                nvgFillPaint(vg, nvgRadialGradient(vg, blobs[i][0], blobs[i][1], 0, blobs[i][2], in, out));
                nvgFill(vg);
            }
            return;
        }
        case 8: {  // mountains: three layered ridges, lighter at the back
            const float ridges[3][9] = {{0, 420, 260, 300, 520, 380, 820, 250, 1440},
                                        {0, 520, 340, 430, 640, 500, 1000, 400, 1440},
                                        {0, 620, 220, 560, 560, 640, 900, 560, 1440}};
            const float shade[3] = {0.10f, 0.20f, 0.32f};
            for (int r = 0; r < 3; ++r) {
                nvgBeginPath(vg);
                nvgMoveTo(vg, 0, 720);
                nvgLineTo(vg, ridges[r][0], ridges[r][1]);
                nvgLineTo(vg, ridges[r][2], ridges[r][3]);
                nvgLineTo(vg, ridges[r][4], ridges[r][5]);
                nvgLineTo(vg, ridges[r][6], ridges[r][7]);
                nvgLineTo(vg, 1200, ridges[r][1] + 40);
                nvgLineTo(vg, 1440, ridges[r][3] + 20);
                nvgLineTo(vg, 1440, 720);
                nvgClosePath(vg);
                nvgFillColor(vg, darken(base, shade[r]));
                nvgFill(vg);
            }
            return;
        }
        case 9: {  // waves: soft horizontal sine bands
            for (int w = 0; w < 5; ++w) {
                nvgBeginPath(vg);
                const float y0 = 300 + w * 90.0f;
                nvgMoveTo(vg, 0, 720);
                for (int x = 0; x <= 1440; x += 24)
                    nvgLineTo(vg, float(x), y0 + 34 * std::sin(x / 180.0f + w * 1.3f));
                nvgLineTo(vg, 1440, 720);
                nvgClosePath(vg);
                nvgFillColor(vg, nvgRGBAf(1, 1, 1, 0.035f));
                nvgFill(vg);
            }
            return;
        }
        case 10: {  // hexagons, outlined
            const float r = 44, h = r * 1.7320508f;
            for (int row = -1; row * h * 0.5f < 760; ++row)
                for (int col = -1; col * r * 3 < 1480; ++col) {
                    const float cx = col * r * 3 + (row % 2 ? r * 1.5f : 0), cy = row * h * 0.5f;
                    for (int i = 0; i < 6; ++i) {
                        const float a = i * 3.14159265f / 3;
                        if (i == 0) nvgMoveTo(vg, cx + r * std::cos(a), cy + r * std::sin(a));
                        else nvgLineTo(vg, cx + r * std::cos(a), cy + r * std::sin(a));
                    }
                    nvgClosePath(vg);
                }
            nvgStrokeColor(vg, nvgRGBAf(1, 1, 1, 0.06f));
            nvgStrokeWidth(vg, 1.5f);
            nvgStroke(vg);
            return;
        }
        case 11:  // wide vertical stripes
            for (int x = 0; x < 1440; x += 160) nvgRect(vg, float(x), 0, 80, 720);
            nvgFillColor(vg, nvgRGBAf(1, 1, 1, 0.03f));
            nvgFill(vg);
            return;
        case 12: {  // bubbles of many sizes
            Rng rng {7};
            for (int i = 0; i < 40; ++i) {
                nvgBeginPath(vg);
                nvgCircle(vg, rng.next() * 1440, rng.next() * 720, 10 + rng.next() * 70);
                nvgFillColor(vg, nvgRGBAf(1, 1, 1, 0.02f + rng.next() * 0.05f));
                nvgFill(vg);
            }
            return;
        }
        case 13:  // a fine grid
            for (int x = 0; x <= 1440; x += 48) nvgMoveTo(vg, float(x), 0), nvgLineTo(vg, float(x), 720);
            for (int y = 0; y <= 720; y += 48) nvgMoveTo(vg, 0, float(y)), nvgLineTo(vg, 1440, float(y));
            nvgStrokeColor(vg, nvgRGBAf(1, 1, 1, 0.05f));
            nvgStrokeWidth(vg, 1);
            nvgStroke(vg);
            return;
        case 14:  // rays from the bottom left
            for (int i = 0; i < 18; i += 2) {
                const float a0 = -i * 0.09f, a1 = -(i + 1) * 0.09f;
                nvgMoveTo(vg, -100, 820);
                nvgLineTo(vg, -100 + 2200 * std::cos(a0), 820 + 2200 * std::sin(a0));
                nvgLineTo(vg, -100 + 2200 * std::cos(a1), 820 + 2200 * std::sin(a1));
                nvgClosePath(vg);
            }
            nvgFillColor(vg, nvgRGBAf(1, 1, 1, 0.035f));
            nvgFill(vg);
            return;
        case 15: {  // low poly: a jittered triangle mesh in shades of the colour
            Rng rng {11};
            const int cols = 10, rows = 6;
            float px[rows + 1][cols + 1], py[rows + 1][cols + 1];
            for (int r = 0; r <= rows; ++r)
                for (int c = 0; c <= cols; ++c) {
                    const bool edgeX = c == 0 || c == cols, edgeY = r == 0 || r == rows;
                    px[r][c] = c * 144.0f + (edgeX ? 0 : (rng.next() - 0.5f) * 90);
                    py[r][c] = r * 120.0f + (edgeY ? 0 : (rng.next() - 0.5f) * 80);
                }
            for (int r = 0; r < rows; ++r)
                for (int c = 0; c < cols; ++c)
                    for (int t = 0; t < 2; ++t) {
                        nvgBeginPath(vg);
                        if (t == 0) {
                            nvgMoveTo(vg, px[r][c], py[r][c]), nvgLineTo(vg, px[r][c + 1], py[r][c + 1]);
                            nvgLineTo(vg, px[r + 1][c], py[r + 1][c]);
                        } else {
                            nvgMoveTo(vg, px[r][c + 1], py[r][c + 1]), nvgLineTo(vg, px[r + 1][c + 1], py[r + 1][c + 1]);
                            nvgLineTo(vg, px[r + 1][c], py[r + 1][c]);
                        }
                        nvgClosePath(vg);
                        const float v = rng.next();
                        nvgFillColor(vg, v < 0.5f ? lighten(base, v * 0.16f) : darken(base, (v - 0.5f) * 0.4f));
                        nvgFill(vg);
                    }
            return;
        }
        case 16: {  // confetti: small tilted squares in soft colours
            Rng rng {23};
            const NVGcolor tints[] = {nvgRGBAf(1, 1, 1, 0.10f), nvgRGBAf(1, 0.8f, 0.3f, 0.12f), nvgRGBAf(0.4f, 0.9f, 1, 0.12f),
                                      nvgRGBAf(1, 0.5f, 0.7f, 0.12f)};
            for (int i = 0; i < 90; ++i) {
                nvgSave(vg);
                nvgTranslate(vg, rng.next() * 1440, rng.next() * 720);
                nvgRotate(vg, rng.next() * 3.14159265f);
                nvgBeginPath(vg);
                nvgRect(vg, -6, -3, 12, 6);
                nvgFillColor(vg, tints[int(rng.next() * 4) % 4]);
                nvgFill(vg);
                nvgRestore(vg);
            }
            return;
        }
        case 17:  // rings around a point off to the right
            for (int r = 80; r < 1300; r += 70) nvgCircle(vg, 1180, 360, float(r));
            nvgStrokeColor(vg, nvgRGBAf(1, 1, 1, 0.05f));
            nvgStrokeWidth(vg, 16);
            nvgStroke(vg);
            return;
        case 1:  // the mockup's bands
            polygon(vg, {560, 0, 980, 0, 700, 720, 280, 720});
            polygon(vg, {1060, 0, 1180, 0, 900, 720, 780, 720});
            polygon(vg, {1240, 0, 1440, 0, 1440, 100, 1200, 720, 960, 720});
            break;
        case 2:  // circles, large and overlapping
            nvgCircle(vg, 1040, 180, 260);
            nvgCircle(vg, 300, 640, 220);
            nvgCircle(vg, 760, 820, 300);
            nvgPathWinding(vg, NVG_HOLE);
            break;
        case 3:  // triangles
            polygon(vg, {0, 720, 420, 300, 840, 720});
            polygon(vg, {640, 0, 1440, 0, 1440, 800});
            polygon(vg, {900, 720, 1150, 470, 1400, 720});
            break;
        case 4:  // thin diagonal lines
            for (int x = -720; x < 1440; x += 64) {
                nvgMoveTo(vg, float(x), 720);
                nvgLineTo(vg, float(x + 720), 0);
            }
            nvgStrokeColor(vg, nvgRGBAf(1, 1, 1, 0.06f));
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
            return;
        case 5:  // dots
            for (int y = 24; y < 720; y += 48)
                for (int x = 24 + (y / 48 % 2) * 24; x < 1440; x += 48) nvgCircle(vg, float(x), float(y), 3);
            nvgFillColor(vg, nvgRGBAf(1, 1, 1, 0.08f));
            nvgFill(vg);
            return;
        default: return;
    }
    nvgFillColor(vg, ink);
    nvgFill(vg);
}

}  // namespace

void loadBundledPhotos(const std::string& dir) {
    g_photoDir = dir;
    g_photos.clear();
    std::string text;
    if (!readWhole(dir + "/index.txt", text)) return;
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t end = std::min(text.find('\n', pos), text.size());
        const std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        const size_t a = line.find('|'), b = a == std::string::npos ? a : line.find('|', a + 1);
        if (b != std::string::npos) g_photos.push_back({"photo:" + line.substr(0, a), line.substr(a + 1, b - a - 1), line.substr(b + 1)});
    }
    LOG("background: %zu built-in photos", g_photos.size());
}

const std::vector<BundledPhoto>& bundledPhotos() { return g_photos; }

const BundledPhoto* findBundledPhoto(const std::string& id) {
    for (const auto& ph : g_photos)
        if (ph.id == id) return &ph;
    return nullptr;
}

void applyBackground(NVGcontext* vg, const AppSettings& s) {
    g_settings = s;
    loadPicture(vg, g_start, s.backdrop == kBackWallpaper ? s.picture : std::string());
}

void loadLockBackground(NVGcontext* vg, const std::string& picture) { loadPicture(vg, g_lock, picture); }

bool hasLockBackground() { return g_lock.image != 0; }

void drawLockBackground(NVGcontext* vg) {
    if (g_lock.image) fillImage(vg, g_lock.image, 0, 0, 1280, 720, 0);
}

int loadBackgroundThumb(NVGcontext* vg, const std::string& name) {
    if (findBundledPhoto(name)) {  // these ship with small copies
        const std::string base = name.substr(6, name.rfind('.') - 6);
        return nvgCreateImage(vg, (g_photoDir + "/../thumbs/" + base + ".jpg").c_str(), 0);
    }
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

void drawWallpaper(NVGcontext* vg, float x, float y, float w, float h, const AppSettings* preview) {
    const AppSettings& s = preview ? *preview : g_settings;
    nvgSave(vg);
    nvgIntersectScissor(vg, x, y, w, h);
    if (g_start.image && !s.picture.empty() && s.picture == g_start.name) {
        fillImage(vg, g_start.image, x, y, w, h, 0);
    } else {  // also in a preview of a picture that is not loaded
        const NVGcolor base = colourOf(s.background);
        nvgBeginPath(vg);
        nvgRect(vg, x, y, w, h);
        nvgFillColor(vg, base);
        nvgFill(vg);
        nvgTranslate(vg, x, y);
        nvgScale(vg, w / 1440, h / 720);  // patterns are 1440 wide
        drawPattern(vg, s.pattern, base);
    }
    nvgRestore(vg);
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
uint64_t g_fadeStart = 0, g_nextSince = 0;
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

void setBackdropApp(IconCache& icons, const Platform& p, const AppEntry* e, uint64_t now) {
    g_icons = &icons;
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

bool backdropMoving(uint64_t now) {
    return now < g_fadeStart + kFadeMs || (!(g_next == g_now) && now >= g_nextSince + kSettleMs && g_settings.backdrop < kBackWallpaper);
}

int backdropWakeMs(uint64_t now) {
    if (g_next == g_now || g_settings.backdrop >= kBackWallpaper) return -1;
    return now >= g_nextSince + kSettleMs ? 0 : int(g_nextSince + kSettleMs - now);
}

void drawBackdrop(NVGcontext* vg, Behind where, uint64_t now) {
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, g_settings.backdrop == kBackPlain ? colourOf(g_settings.background) : theme::ground());
    nvgFill(vg);
    const bool page = where == Behind::Page;
    float dark = 0;
    if (g_settings.backdrop == kBackWallpaper) {
        drawWallpaper(vg, 0, 0, 1280, 720);
        dark = page ? 0.62f : where == Behind::HomeSoft ? 0.35f : 0.1f;
    } else if (g_settings.backdrop != kBackPlain) {
        Fit fit = Fit::Strong;
        if (!page) {
            if (g_settings.backdrop == kBackSharp || (g_settings.backdrop == kBackAuto && where == Behind::Home)) fit = Fit::Crop;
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
        if (t < 1) drawLayer(vg, g_before, fit, 1 - (g_now.key.empty() ? t : 0));
        drawLayer(vg, g_now, fit, t);
        dark = page ? 0.62f : fit == Fit::Crop ? 0 : 0.35f;
    }
    if (!page) dark += g_settings.dim == 0 ? -0.12f : g_settings.dim == 2 ? 0.28f : 0;
    if (dark > 0) {
        nvgBeginPath(vg);
        nvgRect(vg, 0, 0, 1280, 720);
        nvgFillColor(vg, theme::shade(std::min(dark, 0.9f)));
        nvgFill(vg);
    }
}

}  // namespace ltnx::ui
