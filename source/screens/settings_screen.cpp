#include "screens/settings_screen.hpp"

#include <nanovg.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ui/anim.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

#ifndef LTNX_VERSION
#define LTNX_VERSION "dev"
#endif

namespace ltnx {
namespace {

constexpr float kNavW = 360;
constexpr float kLeft = kNavW + 56;  // 416
constexpr float kRight = 1280 - 56;
constexpr float kWidth = kRight - kLeft;
constexpr float kTabsTop = 104, kTabH = 58;
constexpr float kListTop = 136, kListBottom = 720 - 72;
constexpr float kModRowH = 70, kInfoRowH = 54;
constexpr float kFooterCy = 720 - 36;
// Personalize: a preview, then colour swatches, pattern and picture rows.
constexpr float kPreviewW = 320, kPreviewH = 180;
constexpr float kPersonalizeTop = kListTop + kPreviewH + 22;
constexpr float kSwatch = 34, kSwatchGap = 6.4f;
constexpr float kColourRowH = 30 + kSwatch + 16;

NVGcolor ink() { return nvgRGB(0x12, 0x29, 0x2c); }
NVGcolor muted() { return nvgRGB(0x42, 0x58, 0x5b); }
NVGcolor rule() { return nvgRGB(0xcd, 0xd8, 0xd9); }
NVGcolor accent() { return theme::highlight(); }        // focus on the dark sidebar
NVGcolor accentOnLight() { return theme::chosen(); }  // focus on the light page

const char* tabName(SettingsScreen::Tab t) {
    switch (t) {
        case SettingsScreen::Tab::Personalize: return "Personalize";
        case SettingsScreen::Tab::Sysmodules: return "Sysmodules";
        case SettingsScreen::Tab::System: return "System";
        case SettingsScreen::Tab::Launcher: return "Launcher";
    }
    return "";
}
const char* tabIntro(SettingsScreen::Tab t) {
    switch (t) {
        case SettingsScreen::Tab::Personalize: return "Colour, pattern and pictures for Start, All apps and the lock screen.";
        case SettingsScreen::Tab::Sysmodules:
            return "Start at boot when boot2.flag is present in /atmosphere/contents/<title id>/flags. View only for now.";
        case SettingsScreen::Tab::System: return "Versions on this console and SD card.";
        case SettingsScreen::Tab::Launcher: return "How TilesNX starts and where it looks for apps.";
    }
    return "";
}

// A footer hint for the light page: dark circle, white letter, dark label. Returns its left edge.
float lightHint(NVGcontext* vg, float right, const char* glyph, const char* label) {
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    const float lw = nvgTextBounds(vg, 0, 0, label, nullptr, nullptr);
    const float lx = right - lw, cx = lx - 9 - 13;
    nvgBeginPath(vg);
    nvgCircle(vg, cx, kFooterCy, 13);
    nvgFillColor(vg, ink());
    nvgFill(vg);
    nvgFontFace(vg, theme::kSemiBold);
    nvgFontSize(vg, 15);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, cx, kFooterCy, glyph, nullptr);
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, ink());
    nvgText(vg, lx, kFooterCy, label, nullptr);
    return cx - 13;
}

void drawSwitch(NVGcontext* vg, float x, float cy, bool on, float alpha) {
    nvgGlobalAlpha(vg, alpha);
    nvgBeginPath(vg);
    nvgRect(vg, x + 1, cy - 12, 58, 24);
    nvgStrokeColor(vg, nvgRGB(0x5c, 0x73, 0x76));
    nvgStrokeWidth(vg, 2);
    nvgStroke(vg);
    nvgBeginPath(vg);
    nvgRect(vg, x + 4, cy - 9, 52, 18);
    nvgFillColor(vg, on ? theme::chosen() : nvgRGB(0xb9, 0xc7, 0xc9));
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, on ? x + 46 : x, cy - 15, 14, 30);
    nvgFillColor(vg, ink());
    nvgFill(vg);
    nvgGlobalAlpha(vg, 1);
}

}  // namespace

void SettingsScreen::open(Tab tab, const AppSettings& settings, const SystemInfo& si, const std::string& layoutInfo) {
    settings_ = settings;
    si_ = si;
    layoutInfo_ = layoutInfo;
    facts_ = p_.systemFacts();
    mods_ = scanSysmodules(p_.sdRoot());
    pictures_.clear();  // the built-in photos, then the user's own pictures
    for (const auto& ph : ui::bundledPhotos()) pictures_.push_back(ph.id);
    for (auto& name : ui::listBackgroundPictures(p_.sdRoot())) pictures_.push_back(std::move(name));
    running_.clear();
    for (const auto& m : mods_) {
        bool known = false;
        bool running = p_.isProgramRunning(m.id, known);
        running_.push_back(known ? (running ? 1 : 0) : -1);
    }
    selectTab(tab);
}

void SettingsScreen::selectTab(Tab t) {
    tab_ = t;
    gallery_ = Gallery::None;
    inContent_ = false;
    focus_ = scroll_ = 0;
    note_.clear();
}

std::vector<SettingsScreen::Row> SettingsScreen::rows() const {
    std::vector<Row> r;
    char buf[128];
    if (tab_ == Tab::System) {
        if (!facts_.firmware.empty()) r.push_back({"System version", facts_.firmware});
        if (!facts_.atmosphere.empty()) r.push_back({"Atmosph\xC3\xA8re", facts_.atmosphere});
        if (!facts_.storage.empty()) r.push_back({"Running from", facts_.storage});
        if (sys_.hasSd) {
            std::snprintf(buf, sizeof buf, "%.0f GB free of %.0f GB", double(sys_.sdFree) / 1e9, double(sys_.sdTotal) / 1e9);
            r.push_back({"SD card", buf});
        }
        if (sys_.hasNet) r.push_back({"IP address", sys_.ip.empty() ? "Not connected" : sys_.ip});
        if (sys_.battery >= 0) {
            std::snprintf(buf, sizeof buf, "%d%%%s", sys_.battery, sys_.charging ? ", charging" : "");
            r.push_back({"Battery", buf});
        }
        if (sys_.hasTemp) {
            if (sys_.hasPcbTemp)
                std::snprintf(buf, sizeof buf, "SoC %.0f \xC2\xB0" "C, board %.0f \xC2\xB0" "C", double(sys_.socC), double(sys_.pcbC));
            else
                std::snprintf(buf, sizeof buf, "SoC %.0f \xC2\xB0" "C", double(sys_.socC));
            r.push_back({"Temperature", buf});
        }
        std::snprintf(buf, sizeof buf, "%s, %llu MB", si_.appletMode ? "Applet mode" : "Full memory",
                      static_cast<unsigned long long>(si_.memTotal >> 20));
        r.push_back({"Memory", buf});
        r.push_back({"TilesNX", LTNX_VERSION});
    } else if (tab_ == Tab::Launcher) {
        r.push_back({"Installed as", "/switch/TilesNX/TilesNX.nro"});
        r.push_back({"App folders", "/switch and /switch/*"});
        r.push_back({"Opened as", si_.appletType});
        r.push_back({"Start layout", layoutInfo_});
        r.push_back({"Live tiles", settings_.liveTiles ? "On" : "Off", 2});
        r.push_back({"Motion", settings_.motion ? "On" : "Off", 1});
        r.push_back({"Lock screen after a restart of the console", settings_.lockScreen ? "On" : "Off", 3});
    }
    return r;
}

int SettingsScreen::itemCount() const {
    if (tab_ == Tab::Personalize) return 5;
    if (tab_ == Tab::Sysmodules) return int(mods_.size());
    int n = 0;
    for (const auto& row : rows()) n += row.toggle ? 1 : 0;
    return n;
}

bool SettingsScreen::activateRow(int index) {
    if (tab_ == Tab::Sysmodules) {
        note_ = "View only: turning sysmodules on or off comes in a later version.";
        return false;
    }
    int n = 0;
    for (const auto& row : rows()) {
        if (!row.toggle) continue;
        if (n++ != index) continue;
        if (row.toggle == 1) settings_.motion = !settings_.motion;
        else if (row.toggle == 2) settings_.liveTiles = !settings_.liveTiles;
        else settings_.lockScreen = !settings_.lockScreen;
        return true;
    }
    return false;
}

SettingsScreen::Action SettingsScreen::handle(const Input& in, uint64_t) {
    if (in.down & BtnPlus) return Action::Exit;
    if (gallery_ != Gallery::None) return handleGallery(in);

    if (in.touchBegan) touchActive_ = true;
    if (in.touchEnded && touchActive_) {
        touchActive_ = false;
        const float x = in.tx, y = in.ty;
        if (x < 40 + 44 + 10 && y < 34 + 44 + 10) return Action::Back;
        if (tab_ == Tab::Personalize && x >= kLeft && y >= kPersonalizeTop) {
            // Swatches: tap one to pick it; rows below: tap for the gallery.
            const float sy = kPersonalizeTop + 30;
            if (y >= sy && y < sy + kSwatch) {
                const int i = int((x - kLeft) / (kSwatch + kSwatchGap));
                if (i >= 0 && i < int(backgroundColours().size())) {
                    settings_.background = backgroundColours()[size_t(i)];
                    inContent_ = true;
                    focus_ = 0;
                    return Action::SettingsChanged;
                }
            }
            const int row = 1 + int((y - (kPersonalizeTop + kColourRowH)) / kInfoRowH);
            if (y >= kPersonalizeTop + kColourRowH && row >= 1 && row <= 4) {
                inContent_ = true;
                focus_ = row;
                if (row == 4) {
                    personalize(4, x > kLeft + kWidth / 2 ? 1 : -1);
                    return Action::SettingsChanged;
                }
                openGallery(Gallery(row));
                return Action::Redraw;
            }
            return Action::Redraw;
        }
        if (x < kNavW && y >= kTabsTop && y < kTabsTop + kTabCount * kTabH) {
            selectTab(Tab(int((y - kTabsTop) / kTabH)));
            return Action::Redraw;
        }
        if (x >= kLeft && y >= kListTop && y < kListBottom) {
            if (tab_ == Tab::Sysmodules) {
                int i = scroll_ + int((y - kListTop) / kModRowH);
                if (i < int(mods_.size())) {
                    inContent_ = true;
                    focus_ = i;
                    activateRow(i);
                }
                return Action::Redraw;
            }
            const auto r = rows();
            int i = int((y - kListTop) / kInfoRowH), n = 0;
            for (int k = 0; k < int(r.size()); ++k) {
                if (r[size_t(k)].toggle && k == i) {
                    inContent_ = true;
                    focus_ = n;
                    return activateRow(n) ? Action::SettingsChanged : Action::Redraw;
                }
                n += r[size_t(k)].toggle ? 1 : 0;
            }
        }
        return Action::Redraw;
    }
    if (touchActive_) return Action::None;

    if (!inContent_) {
        if (in.down & BtnB) return Action::Back;
        if (in.down & (BtnUp | BtnDown)) {
            int t = std::clamp(int(tab_) + ((in.down & BtnDown) ? 1 : -1), 0, kTabCount - 1);
            selectTab(Tab(t));
            return Action::Redraw;
        }
        if ((in.down & (BtnA | BtnRight)) && itemCount() > 0) {
            inContent_ = true;
            focus_ = 0;
            return Action::Redraw;
        }
        return in.redraw ? Action::Redraw : Action::None;
    }
    if (tab_ == Tab::Personalize && focus_ > 0 && focus_ < 4 && (in.down & BtnA)) {
        openGallery(Gallery(focus_));
        return Action::Redraw;
    }
    if (tab_ == Tab::Personalize && (in.down & (BtnLeft | BtnRight | BtnA))) {
        personalize(focus_, (in.down & BtnLeft) ? -1 : 1);
        return Action::SettingsChanged;
    }
    if (in.down & (BtnB | BtnLeft)) {
        inContent_ = false;
        note_.clear();
        return Action::Redraw;
    }
    if (in.down & BtnA) return activateRow(focus_) ? Action::SettingsChanged : Action::Redraw;
    if (in.down & (BtnUp | BtnDown)) {
        focus_ = std::clamp(focus_ + ((in.down & BtnDown) ? 1 : -1), 0, std::max(0, itemCount() - 1));
        if (tab_ == Tab::Sysmodules) {  // keep the focused row on screen
            const int visible = int((kListBottom - kListTop) / kModRowH);
            if (focus_ < scroll_) scroll_ = focus_;
            if (focus_ >= scroll_ + visible) scroll_ = focus_ - visible + 1;
        }
        note_.clear();
        return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

void SettingsScreen::draw(NVGcontext* vg) {
    // Page and section list.
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, nvgRGB(0xf4, 0xf6, 0xf6));
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, kNavW, 720);
    nvgFillColor(vg, theme::deep());
    nvgFill(vg);
    ui::drawGlyph(vg, ui::Glyph::Back, 40, 34, 44, theme::white());
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 38);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, 40 + 44 + 18, 34 + 22, "Settings", nullptr);
    for (int i = 0; i < kTabCount; ++i) {
        const float y = kTabsTop + float(i) * kTabH;
        if (int(tab_) == i) {
            nvgBeginPath(vg);
            nvgRect(vg, 0, y, kNavW, kTabH);
            nvgFillColor(vg, theme::chosen());
            nvgFill(vg);
        }
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 20);
        nvgFillColor(vg, theme::white());
        nvgText(vg, 40, y + kTabH / 2, tabName(Tab(i)), nullptr);
        if (int(tab_) == i && !inContent_) {
            nvgBeginPath(vg);
            nvgRect(vg, 1.5f, y + 1.5f, kNavW - 3, kTabH - 3);
            nvgStrokeColor(vg, accent());
            nvgStrokeWidth(vg, 3);
            nvgStroke(vg);
        }
    }

    // Content.
    const ui::EnterScope enter(vg, 90);
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 34);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, ink());
    nvgText(vg, kLeft, 38 + 22, tabName(tab_), nullptr);
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 16);
    nvgFillColor(vg, muted());
    nvgText(vg, kLeft, 38 + 46 + 18, ui::fitText(vg, tabIntro(tab_), kWidth).c_str(), nullptr);

    nvgSave(vg);
    nvgScissor(vg, kNavW, kListTop - 2, 1280 - kNavW, kListBottom - kListTop + 2);
    if (tab_ == Tab::Personalize) {
        nvgRestore(vg);
        if (gallery_ != Gallery::None) drawGallery(vg);
        else drawPersonalize(vg);
        nvgSave(vg);
    } else if (tab_ == Tab::Sysmodules) {
        if (mods_.empty()) {
            nvgFontSize(vg, 18);
            nvgFillColor(vg, muted());
            nvgText(vg, kLeft, kListTop + 30, "No sysmodules with a flags folder or toolbox.json.", nullptr);
        }
        for (int i = scroll_; i < int(mods_.size()); ++i) {
            const float y = kListTop + float(i - scroll_) * kModRowH;
            if (y >= kListBottom) break;
            const Sysmodule& m = mods_[size_t(i)];
            nvgBeginPath(vg);
            nvgRect(vg, kLeft, y, kWidth, 1);
            nvgFillColor(vg, rule());
            nvgFill(vg);
            const float idX = kRight - 60 - 118 - 200;
            nvgFontFace(vg, theme::kRegular);
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            nvgFontSize(vg, 19);
            nvgFillColor(vg, ink());
            nvgText(vg, kLeft, y + 24, ui::fitText(vg, m.name, idX - kLeft - 16).c_str(), nullptr);
            const int run = running_[size_t(i)];
            nvgFontSize(vg, 15);
            nvgFillColor(vg, muted());
            nvgText(vg, kLeft, y + 47, run < 0 ? "" : run ? "Running now" : "Not running", nullptr);
            nvgText(vg, idX, y + kModRowH / 2, m.idText.c_str(), nullptr);
            nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, ink());
            nvgText(vg, kRight - 60 - 16, y + kModRowH / 2, m.bootFlag ? "At boot" : "Off", nullptr);
            drawSwitch(vg, kRight - 60, y + kModRowH / 2, m.bootFlag, 0.5f);  // greyed: view only
            if (inContent_ && focus_ == i) {
                nvgBeginPath(vg);
                nvgRect(vg, kLeft - 8 + 1.5f, y + 1.5f, kWidth + 16 - 3, kModRowH - 3);
                nvgStrokeColor(vg, accentOnLight());
                nvgStrokeWidth(vg, 3);
                nvgStroke(vg);
            }
        }
    } else {
        const auto r = rows();
        int n = 0;
        for (size_t i = 0; i < r.size(); ++i) {
            const float y = kListTop + float(i) * kInfoRowH;
            nvgBeginPath(vg);
            nvgRect(vg, kLeft, y, kWidth, 1);
            nvgFillColor(vg, rule());
            nvgFill(vg);
            nvgFontFace(vg, theme::kRegular);
            nvgFontSize(vg, 18);
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, ink());
            nvgText(vg, kLeft, y + kInfoRowH / 2, r[i].key.c_str(), nullptr);
            const float keyW = nvgTextBounds(vg, 0, 0, r[i].key.c_str(), nullptr, nullptr);
            nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, muted());
            const float valueRight = r[i].toggle ? kRight - 60 - 16 : kRight;
            nvgText(vg, valueRight, y + kInfoRowH / 2, ui::fitText(vg, r[i].value, valueRight - kLeft - keyW - 24).c_str(),
                    nullptr);
            if (r[i].toggle) {
                const bool on = r[i].toggle == 1 ? settings_.motion : r[i].toggle == 2 ? settings_.liveTiles : settings_.lockScreen;
                drawSwitch(vg, kRight - 60, y + kInfoRowH / 2, on, 1);
                if (inContent_ && focus_ == n) {
                    nvgBeginPath(vg);
                    nvgRect(vg, kLeft - 8 + 1.5f, y + 1.5f, kWidth + 16 - 3, kInfoRowH - 3);
                    nvgStrokeColor(vg, accentOnLight());
                    nvgStrokeWidth(vg, 3);
                    nvgStroke(vg);
                }
                ++n;
            }
        }
    }
    nvgRestore(vg);

    // Footer.
    if (!note_.empty()) {
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 16);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, ink());
        nvgText(vg, kLeft, kFooterCy, ui::fitText(vg, note_, kWidth - 260).c_str(), nullptr);
    }
    float x = kRight;
    if (inContent_ && tab_ == Tab::Launcher) x = lightHint(vg, x, "A", "Change") - 28;
    if (inContent_ && tab_ == Tab::Personalize) x = lightHint(vg, x, "A", gallery_ != Gallery::None ? "Pick" : focus_ > 0 && focus_ < 4 ? "Browse" : "Change") - 28;
    lightHint(vg, x, "B", "Back");
}

void SettingsScreen::personalize(int row, int dir) {
    auto step = [dir](int i, int n) { return ((i + dir) % n + n) % n; };
    if (row == 0) {
        const auto& c = backgroundColours();
        int i = int(std::find(c.begin(), c.end(), settings_.background) - c.begin());
        if (i >= int(c.size())) i = 0;
        settings_.background = c[size_t(step(i, int(c.size())))];
    } else if (row == 1) {
        settings_.pattern = step(settings_.pattern, int(backgroundPatterns().size()));
    } else if (row == 4) {
        settings_.tileOrder = step(settings_.tileOrder, int(tileOrders().size()));
    } else {
        // "None" (or "Same as Start"), then each picture.
        std::string& value = row == 2 ? settings_.picture : settings_.lockPicture;
        int i = 0;
        for (size_t k = 0; k < pictures_.size(); ++k)
            if (pictures_[k] == value) i = int(k) + 1;
        i = step(i, int(pictures_.size()) + 1);
        value = i == 0 ? std::string() : pictures_[size_t(i - 1)];
    }
}

void SettingsScreen::drawPersonalize(NVGcontext* vg) {
    // Preview: the background with a few tiles on it.
    const float px = kLeft, py = kListTop;
    ui::drawBackgroundIn(vg, px, py, kPreviewW, kPreviewH, 0, &settings_);
    const float k = kPreviewW / 1280.0f;
    static const NVGcolor kTiles[] = {nvgRGB(0x1b, 0x58, 0xb8), nvgRGB(0x0b, 0x71, 0x6c), nvgRGB(0xc2, 0x3a, 0x1f),
                                      nvgRGB(0x4c, 0x5b, 0x12), nvgRGB(0x69, 0x1b, 0xb8)};
    const float tx = px + 72 * k, ty = py + 172 * k, cell = 148 * k, gap = 8 * k;
    const float rects[][4] = {{0, 0, 2, 1}, {2, 0, 1, 1}, {0, 1, 1, 1}, {1, 1, 2, 1}, {3, 0, 2, 2}};
    for (int i = 0; i < 5; ++i) {
        nvgBeginPath(vg);
        nvgRect(vg, tx + rects[i][0] * (cell + gap), ty + rects[i][1] * (cell + gap), rects[i][2] * cell + (rects[i][2] - 1) * gap,
                rects[i][3] * cell + (rects[i][3] - 1) * gap);
        nvgFillColor(vg, kTiles[i]);
        nvgFill(vg);
    }
    nvgBeginPath(vg);  // the user tile and name
    nvgRect(vg, tx, py + 38 * k, 60 * k, 60 * k);
    nvgFillColor(vg, theme::chosen());
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, tx + 78 * k, py + 60 * k, 130 * k, 16 * k);
    nvgFillColor(vg, theme::white());
    nvgFill(vg);

    // Beside the preview: where pictures go.
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 16);
    nvgFillColor(vg, muted());
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    const ui::BundledPhoto* photo = ui::findBundledPhoto(settings_.picture);
    std::string help = "Pick a drawn scene or a photo, or copy your own .jpg or .png pictures to /config/TilesNX/backgrounds on the SD card.";
    if (photo) help += (photo->id.rfind("photo:scene-", 0) == 0 ? "\n\n" : "\n\nPhoto: ") + photo->credit;
    nvgTextBox(vg, px + kPreviewW + 28, py + 4, kWidth - kPreviewW - 28, help.c_str(), nullptr);

    auto ring = [&](float x, float y, float w, float h) {
        nvgBeginPath(vg);
        nvgRect(vg, x + 1.5f, y + 1.5f, w - 3, h - 3);
        nvgStrokeColor(vg, accentOnLight());
        nvgStrokeWidth(vg, 3);
        nvgStroke(vg);
    };

    // Colour swatches.
    float y = kPersonalizeTop;
    nvgFontSize(vg, 18);
    nvgFillColor(vg, ink());
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgText(vg, kLeft, y + 12, "Colour", nullptr);
    const auto& colours = backgroundColours();
    for (size_t i = 0; i < colours.size(); ++i) {
        uint8_t r, g, b;
        parseHexColour(colours[i], r, g, b);
        const float sx = kLeft + float(i) * (kSwatch + kSwatchGap), sy = y + 30;
        nvgBeginPath(vg);
        nvgRect(vg, sx, sy, kSwatch, kSwatch);
        nvgFillColor(vg, nvgRGB(r, g, b));
        nvgFill(vg);
        if (colours[i] == settings_.background) {  // the chosen one: a dark frame inside a light gap
            nvgBeginPath(vg);
            nvgRect(vg, sx - 3, sy - 3, kSwatch + 6, kSwatch + 6);
            nvgStrokeColor(vg, ink());
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
        }
    }
    if (inContent_ && focus_ == 0) ring(kLeft - 8, y, kWidth + 16, kColourRowH - 6);

    // Pattern and picture.
    y += kColourRowH;
    const ui::BundledPhoto* lock = ui::findBundledPhoto(settings_.lockPicture);
    const std::string values[4] = {
        backgroundPatterns()[size_t(std::clamp(settings_.pattern, 0, int(backgroundPatterns().size()) - 1))],
        settings_.picture.empty() ? "None" : photo ? photo->name : settings_.picture,
        settings_.lockPicture.empty() ? "Same as Start" : lock ? lock->name : settings_.lockPicture,
        tileOrders()[size_t(std::clamp(settings_.tileOrder, 0, int(tileOrders().size()) - 1))]};
    const char* names[4] = {"Pattern", "Picture", "Lock screen", "Tile order"};
    for (int i = 0; i < 4; ++i) {
        nvgBeginPath(vg);
        nvgRect(vg, kLeft, y, kWidth, 1);
        nvgFillColor(vg, rule());
        nvgFill(vg);
        nvgFontSize(vg, 18);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, ink());
        nvgText(vg, kLeft, y + kInfoRowH / 2, names[i], nullptr);
        std::string v = values[i];
        if (i == 0 && !settings_.picture.empty()) v += " (under the picture: hidden)";
        nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, muted());
        const float right = kRight - 22;
        nvgText(vg, right, y + kInfoRowH / 2, ui::fitText(vg, v, kWidth - 200).c_str(), nullptr);
        const float left = right - nvgTextBounds(vg, 0, 0, ui::fitText(vg, v, kWidth - 200).c_str(), nullptr, nullptr) - 18;
        const float cy = y + kInfoRowH / 2;
        nvgBeginPath(vg);
        nvgMoveTo(vg, left + 5, cy - 6), nvgLineTo(vg, left, cy), nvgLineTo(vg, left + 5, cy + 6);
        nvgMoveTo(vg, right + 9, cy - 6), nvgLineTo(vg, right + 14, cy), nvgLineTo(vg, right + 9, cy + 6);
        nvgStrokeColor(vg, ink());
        nvgStrokeWidth(vg, 2);
        nvgStroke(vg);
        if (inContent_ && focus_ == i + 1) ring(kLeft - 8, y, kWidth + 16, kInfoRowH);
        y += kInfoRowH;
    }
}

// ---- gallery ----

namespace {
constexpr int kCols = 4, kGalleryRows = 4;
constexpr float kCellW = 190, kCellH = 107, kCellGap = 16;  // 4 across = kWidth
}  // namespace

int SettingsScreen::galleryCount() const {
    return gallery_ == Gallery::Pattern ? int(backgroundPatterns().size()) : int(pictures_.size()) + 1;
}

std::string SettingsScreen::galleryName(int i) const {
    if (gallery_ == Gallery::Pattern) return backgroundPatterns()[size_t(i)];
    if (i == 0) return gallery_ == Gallery::Lock ? "Same as Start" : "None: show the pattern";
    const ui::BundledPhoto* ph = ui::findBundledPhoto(pictures_[size_t(i - 1)]);
    return ph ? ph->name + "  \xE2\x80\xA2  " + ph->credit : pictures_[size_t(i - 1)];
}

void SettingsScreen::openGallery(Gallery g) {
    gallery_ = g;
    dragged_ = false;
    galleryFocus_ = 0;
    if (g == Gallery::Pattern) {
        galleryFocus_ = settings_.pattern;
    } else {
        const std::string& now = g == Gallery::Lock ? settings_.lockPicture : settings_.picture;
        for (size_t k = 0; k < pictures_.size(); ++k)
            if (pictures_[k] == now) galleryFocus_ = int(k) + 1;
    }
    galleryRow_ = std::max(0, galleryFocus_ / kCols - kGalleryRows + 1);
    thumbsPending_ = true;
}

void SettingsScreen::closeGallery(NVGcontext* vg) {
    gallery_ = Gallery::None;
    for (const auto& [name, image] : thumbs_)
        if (image) nvgDeleteImage(vg, image);
    thumbs_.clear();
}

void SettingsScreen::pickFromGallery() {
    if (gallery_ == Gallery::Pattern) {
        settings_.pattern = galleryFocus_;
        settings_.picture.clear();  // a picture would hide the pattern just picked
    } else {
        const std::string name = galleryFocus_ == 0 ? std::string() : pictures_[size_t(galleryFocus_ - 1)];
        (gallery_ == Gallery::Lock ? settings_.lockPicture : settings_.picture) = name;
    }
    gallery_ = Gallery::None;  // the thumbnails stay loaded until the page closes
}

SettingsScreen::Action SettingsScreen::handleGallery(const Input& in) {
    const int count = galleryCount(), lastRow = std::max(0, (count - 1) / kCols - kGalleryRows + 1);
    if (in.touchBegan) {
        touchActive_ = true;
        dragged_ = false;
        touchY0_ = in.ty;
        galleryRow0_ = galleryRow_;
    }
    if (touchActive_) {
        const float dy = touchY0_ - in.ty;
        if (dy > 14 || dy < -14) dragged_ = true;
        if (dragged_) galleryRow_ = std::clamp(galleryRow0_ + int(std::lround(dy / (kCellH + kCellGap))), 0, lastRow);
        if (!in.touchEnded) return dragged_ ? Action::Redraw : Action::None;
        touchActive_ = false;
        if (dragged_) {  // keep the focus on a visible row
            galleryFocus_ = std::min(count - 1, std::clamp(galleryFocus_ / kCols, galleryRow_, galleryRow_ + kGalleryRows - 1) * kCols +
                                                    galleryFocus_ % kCols);
            return Action::Redraw;
        }
        const float x = in.tx - kLeft, y = in.ty - kListTop;
        const int col = int(x / (kCellW + kCellGap)), row = int(y / (kCellH + kCellGap));
        const int i = (galleryRow_ + row) * kCols + col;
        if (x >= 0 && y >= 0 && col < kCols && row < kGalleryRows && i < count) {
            galleryFocus_ = i;
            pickFromGallery();
            return Action::SettingsChanged;
        }
        if (in.tx < kNavW) gallery_ = Gallery::None;  // the sidebar: back to Personalize
        return Action::Redraw;
    }
    if (in.down & BtnB) {
        gallery_ = Gallery::None;
        return Action::Redraw;
    }
    if (in.down & BtnA) {
        pickFromGallery();
        return Action::SettingsChanged;
    }
    int to = galleryFocus_;
    if (in.down & BtnLeft) to -= to % kCols ? 1 : 0;
    if ((in.down & BtnRight) && to % kCols < kCols - 1) to += 1;
    if ((in.down & BtnUp) && to >= kCols) to -= kCols;
    if ((in.down & BtnDown) && to / kCols < (count - 1) / kCols) to += kCols;
    to = std::min(to, count - 1);
    if (to == galleryFocus_) return in.redraw ? Action::Redraw : Action::None;
    galleryFocus_ = to;
    const int row = to / kCols;
    if (row < galleryRow_) galleryRow_ = row;
    if (row >= galleryRow_ + kGalleryRows) galleryRow_ = row - kGalleryRows + 1;
    return Action::Redraw;
}

void SettingsScreen::drawGallery(NVGcontext* vg) {
    const int count = galleryCount();
    const std::string& currentPicture = gallery_ == Gallery::Lock ? settings_.lockPicture : settings_.picture;
    float budget = 6;  // built-in thumbnails are small; one picture of the user's per frame
    thumbsPending_ = false;
    for (int i = galleryRow_ * kCols; i < std::min(count, (galleryRow_ + kGalleryRows) * kCols); ++i) {
        const float x = kLeft + float(i % kCols) * (kCellW + kCellGap);
        const float y = kListTop + float(i / kCols - galleryRow_) * (kCellH + kCellGap);
        bool current;
        if (gallery_ == Gallery::Pattern || i == 0) {  // drawn, not a file
            AppSettings s = settings_;
            if (gallery_ == Gallery::Pattern) s.pattern = i;
            if (gallery_ != Gallery::Lock) s.picture.clear();
            ui::drawBackgroundIn(vg, x, y, kCellW, kCellH, 0, &s);
            current = gallery_ == Gallery::Pattern ? settings_.picture.empty() && i == settings_.pattern : currentPicture.empty();
        } else {
            const std::string& name = pictures_[size_t(i - 1)];
            auto it = thumbs_.find(name);
            if (it == thumbs_.end() && budget > 0) {
                budget -= ui::findBundledPhoto(name) ? 1 : 6;
                it = thumbs_.emplace(name, ui::loadBackgroundThumb(vg, name)).first;
            }
            if (it == thumbs_.end()) thumbsPending_ = true;
            nvgBeginPath(vg);
            nvgRect(vg, x, y, kCellW, kCellH);
            if (it != thumbs_.end() && it->second) nvgFillPaint(vg, nvgImagePattern(vg, x, y, kCellW, kCellH, 0, it->second, 1));
            else nvgFillColor(vg, rule());
            nvgFill(vg);
            if (it != thumbs_.end() && !it->second) {
                nvgFontFace(vg, theme::kRegular);
                nvgFontSize(vg, 15);
                nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
                nvgFillColor(vg, muted());
                nvgText(vg, x + kCellW / 2, y + kCellH / 2, "Cannot read this file", nullptr);
            }
            current = name == currentPicture;
        }
        if (current) {  // a corner tick, as on a selected tile
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + kCellW - 34, y), nvgLineTo(vg, x + kCellW, y), nvgLineTo(vg, x + kCellW, y + 34);
            nvgClosePath(vg);
            nvgFillColor(vg, theme::chosen());
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + kCellW - 17, y + 9), nvgLineTo(vg, x + kCellW - 12, y + 14), nvgLineTo(vg, x + kCellW - 4, y + 4);
            nvgStrokeColor(vg, theme::white());
            nvgStrokeWidth(vg, 2.5f);
            nvgStroke(vg);
        }
        if (i == galleryFocus_) {
            nvgBeginPath(vg);
            nvgRect(vg, x - 4, y - 4, kCellW + 8, kCellH + 8);
            nvgStrokeColor(vg, accentOnLight());
            nvgStrokeWidth(vg, 4);
            nvgStroke(vg);
        }
    }
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 16);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, ink());
    nvgText(vg, kLeft, kFooterCy, ui::fitText(vg, galleryName(galleryFocus_), kWidth - 200).c_str(), nullptr);
}

}  // namespace ltnx
