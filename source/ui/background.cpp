#include "ui/background.hpp"

#include <dirent.h>
#include <stb_image.h>  // implementation is in nanovg.c

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "core/fs.hpp"
#include "core/log.hpp"
#include "ui/theme.hpp"

namespace ltnx::ui {
namespace {

constexpr int kPicW = 1440, kPicH = 810;  // a little wider than the screen, for the parallax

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
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return !out.empty();
}

NVGcolor colourOf(const std::string& hex) {
    uint8_t r, g, b;
    return parseHexColour(hex, r, g, b) ? nvgRGB(r, g, b) : nvgRGB(0x03, 0x34, 0x3b);
}

// Box-filter downscale of RGBA to cover the given size (crop the overflow).
std::vector<uint8_t> coverScale(const uint8_t* src, int sw, int sh, int kPicW, int kPicH) {
    std::vector<uint8_t> out(size_t(kPicW) * kPicH * 4);
    const double scale = std::max(double(kPicW) / sw, double(kPicH) / sh);
    const double cw = kPicW / scale, ch = kPicH / scale;  // source area used
    const double ox = (sw - cw) / 2, oy = (sh - ch) / 2;
    for (int y = 0; y < kPicH; ++y) {
        const int y0 = int(oy + y / scale), y1 = std::max(y0 + 1, std::min(sh, int(oy + (y + 1) / scale)));
        for (int x = 0; x < kPicW; ++x) {
            const int x0 = int(ox + x / scale), x1 = std::max(x0 + 1, std::min(sw, int(ox + (x + 1) / scale)));
            unsigned sum[4] = {0, 0, 0, 0}, n = 0;
            // At most 4x4 samples per pixel keeps big photos fast.
            const int sx = std::max(1, (x1 - x0) / 4), sy = std::max(1, (y1 - y0) / 4);
            for (int yy = y0; yy < y1; yy += sy)
                for (int xx = x0; xx < x1; xx += sx) {
                    const uint8_t* p = src + (size_t(std::min(yy, sh - 1)) * sw + std::min(xx, sw - 1)) * 4;
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                    ++n;
                }
            uint8_t* d = out.data() + (size_t(y) * kPicW + x) * 4;
            for (int c = 0; c < 4; ++c) d[c] = uint8_t(sum[c] / n);
            d[3] = 255;
        }
    }
    return out;
}

// Decodes a picture (built-in or the user's) to exactly w x h. 0 if it cannot.
int loadImage(NVGcontext* vg, const std::string& name, int w, int h) {
    std::string data;
    const BundledPhoto* photo = findBundledPhoto(name);
    if (photo ? !readWhole(g_photoDir + "/" + name.substr(6), data)
              : !fs::readFile("/config/TilesNX/backgrounds/" + name, data, 24 * 1024 * 1024)) {
        LOG("background: cannot read %s", name.c_str());
        return 0;
    }
    int sw = 0, sh = 0, n = 0;
    const auto* bytes = reinterpret_cast<const uint8_t*>(data.data());
    // Check the size before decoding: a huge picture would not fit in memory.
    if (!stbi_info_from_memory(bytes, int(data.size()), &sw, &sh, &n) || sw < 16 || sh < 16 || sw > 8192 || sh > 8192) {
        LOG("background: %s is not a picture TilesNX can read", name.c_str());
        return 0;
    }
    uint8_t* px = stbi_load_from_memory(bytes, int(data.size()), &sw, &sh, &n, 4);
    if (!px) {
        LOG("background: could not decode %s", name.c_str());
        return 0;
    }
    const std::vector<uint8_t> scaled = coverScale(px, sw, sh, w, h);
    stbi_image_free(px);
    return nvgCreateImageRGBA(vg, w, h, 0, scaled.data());
}

void loadPicture(NVGcontext* vg, Slot& slot, const std::string& name) {
    if (name == slot.name) return;
    if (slot.image) nvgDeleteImage(vg, slot.image);
    slot.name = name;
    slot.image = name.empty() ? 0 : loadImage(vg, name, kPicW, kPicH);
    if (slot.image) LOG("background: %s", name.c_str());
}

bool isScene(const std::string& id) { return id.rfind("photo:scene-", 0) == 0; }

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
            polygon(vg, {1240, 0, 1280, 0, 1280, 360, 1140, 720, 960, 720});
            break;
        case 2:  // circles, large and overlapping
            nvgCircle(vg, 1040, 180, 260);
            nvgCircle(vg, 300, 640, 220);
            nvgCircle(vg, 760, 820, 300);
            nvgPathWinding(vg, NVG_HOLE);
            break;
        case 3:  // triangles
            polygon(vg, {0, 720, 420, 300, 840, 720});
            polygon(vg, {640, 0, 1280, 0, 1280, 640});
            polygon(vg, {900, 720, 1150, 470, 1280, 600, 1280, 720});
            break;
        case 4:  // thin diagonal lines
            for (int x = -720; x < 1280; x += 64) {
                nvgMoveTo(vg, float(x), 720);
                nvgLineTo(vg, float(x + 720), 0);
            }
            nvgStrokeColor(vg, nvgRGBAf(1, 1, 1, 0.06f));
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
            return;
        case 5:  // dots
            for (int y = 24; y < 720; y += 48)
                for (int x = 24 + (y / 48 % 2) * 24; x < 1280; x += 48) nvgCircle(vg, float(x), float(y), 3);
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
    theme::setGround(colourOf(s.background));
    loadPicture(vg, g_start, s.picture);
}

void loadLockBackground(NVGcontext* vg, const std::string& picture) { loadPicture(vg, g_lock, picture); }

void drawLockBackground(NVGcontext* vg) {
    if (!g_lock.image) return drawBackgroundIn(vg, 0, 0, 1280, 720, 0);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillPaint(vg, nvgImagePattern(vg, -(kPicW - 1280) / 2.0f, -(kPicH - 720) / 2.0f, kPicW, kPicH, 0, g_lock.image, 1));
    nvgFill(vg);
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
    DIR* d = opendir((sdRoot + "/config/TilesNX/backgrounds").c_str());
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

void drawBackgroundIn(NVGcontext* vg, float x, float y, float w, float h, float parallax, const AppSettings* preview) {
    const AppSettings& s = preview ? *preview : g_settings;
    nvgSave(vg);
    nvgScissor(vg, x, y, w, h);
    nvgBeginPath(vg);
    nvgRect(vg, x, y, w, h);
    nvgFillColor(vg, preview ? colourOf(s.background) : theme::ground());
    nvgFill(vg);
    const float k = w / 1280.0f;
    // A preview of an unloaded picture falls back to the pattern.
    const bool picture = g_start.image && !s.picture.empty() && s.picture == g_start.name;
    if (picture) {
        const float pw = kPicW * k, ph = kPicH * k;
        const float px = x - std::clamp(parallax, 0.0f, 1.0f) * (pw - w), py = y - (ph - h) / 2;
        nvgBeginPath(vg);
        nvgRect(vg, x, y, w, h);
        nvgFillPaint(vg, nvgImagePattern(vg, px, py, pw, ph, 0, g_start.image, 1));
        nvgFill(vg);
        // Tint a photo with the colour so tiles and white text stay readable.
        // The drawn scenes are dark enough and keep their own colours.
        if (!isScene(s.picture)) {
            NVGcolor tint = preview ? colourOf(s.background) : theme::ground();
            tint.a = 0.35f;
            nvgBeginPath(vg);
            nvgRect(vg, x, y, w, h);
            nvgFillColor(vg, tint);
            nvgFill(vg);
        }
    } else {
        nvgTranslate(vg, x, y);
        nvgScale(vg, k, h / 720.0f);
        nvgTranslate(vg, -std::clamp(parallax, 0.0f, 1.0f) * 160, 0);  // patterns are 1440 wide
        drawPattern(vg, s.pattern, preview ? colourOf(s.background) : theme::ground());
    }
    nvgRestore(vg);
}

}  // namespace ltnx::ui
