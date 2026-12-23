#include "screens/details_screen.hpp"

#include <nanovg.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>

#include "ui/chrome.hpp"
#include "ui/anim.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

// The mockup's title screen: a 520 px picture on the left, text from x 568.
constexpr float kArtW = 520;
constexpr float kLeft = 568;
constexpr float kRight = 1280 - theme::kMarginRight;
constexpr float kWidth = kRight - kLeft;
constexpr float kButtonsY = 176, kButtonH = 72, kSmallButtonW = 176, kButtonGap = 8;
constexpr float kOptionsTitleY = 276;
constexpr float kOptionRowH = 52;
constexpr size_t kMaxArgs = 400;

NVGcolor background() { return nvgRGB(0x14, 0x20, 0x1c); }
NVGcolor muted() { return nvgRGB(0xc9, 0xd8, 0xd0); }

std::string hexId(uint64_t id) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016" PRIX64, id);
    return buf;
}

void sectionTitle(NVGcontext* vg, float y, const char* text) {
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 24);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    nvgFillColor(vg, theme::white());
    nvgText(vg, kLeft, y, text, nullptr);
}

void focusRing(NVGcontext* vg, float x, float y, float w, float h) {
    nvgBeginPath(vg);
    nvgRect(vg, x - 4, y - 4, w + 8, h + 8);
    nvgStrokeColor(vg, theme::white());
    nvgStrokeWidth(vg, 3);
    nvgStroke(vg);
}

}  // namespace

void DetailsScreen::open(const AppEntry& e, const LaunchOptions& saved, bool pinned, bool once) {
    entry_ = e;
    opts_ = saved;
    pinned_ = pinned;
    once_ = once;
    row_ = col_ = 0;
    status_.clear();
}

void DetailsScreen::setStatus(std::string text, bool error) {
    status_ = std::move(text);
    statusError_ = error;
}

std::vector<std::vector<DetailsScreen::Item>> DetailsScreen::rows() const {
    std::vector<std::vector<Item>> r;
    if (once_) r.push_back({Item::Launch});
    else if (isHomebrew()) r.push_back({Item::Launch, Item::Pin, Item::Once});
    else r.push_back({Item::Launch, Item::Pin});
    if (isHomebrew()) {
        r.push_back({Item::Args});
        if (entry_.appId) r.push_back({Item::Forwarder});
        if (!(entry_.appId && opts_.viaForwarder)) {  // a forwarder uses its own settings
            r.push_back({Item::Cores});
            r.push_back({Item::AddressSpace});
        }
    }
    return r;
}

DetailsScreen::Action DetailsScreen::activate(Item item) {
    switch (item) {
        case Item::Launch: return Action::Launch;
        case Item::Pin: return Action::TogglePin;
        case Item::Once:
            once_ = true;
            row_ = col_ = 0;
            return Action::Redraw;
        case Item::Args: {
            std::string text;
            if (!p_.keyboard("Arguments for " + entry_.name, opts_.args, kMaxArgs, text)) return Action::Redraw;
            opts_.args = text;
            return once_ ? Action::Redraw : Action::OptionsChanged;
        }
        case Item::Forwarder:
            opts_.viaForwarder = !opts_.viaForwarder;
            return once_ ? Action::Redraw : Action::OptionsChanged;
        case Item::Cores:
        case Item::AddressSpace: return cycle(item, 1);
    }
    return Action::Redraw;
}

// A and Right go forward through the values, Left back.
DetailsScreen::Action DetailsScreen::cycle(Item item, int dir) {
    if (!blocker_.empty()) {
        setStatus(blocker_, true);
        return Action::Redraw;
    }
    if (item == Item::Cores) {
        opts_.cores = opts_.cores == 4 ? 3 : 4;
    } else {
        static const int kValues[] = {0, 39, 36, 32};
        int i = 0;
        while (i < 4 && kValues[i] != opts_.addressSpace) ++i;
        opts_.addressSpace = kValues[(i + (dir > 0 ? 1 : 3)) % 4];
    }
    return once_ ? Action::Redraw : Action::OptionsChanged;
}

DetailsScreen::Action DetailsScreen::handle(const Input& in, uint64_t) {
    if (in.down & BtnPlus) return Action::Exit;
    Action result = in.redraw ? Action::Redraw : Action::None;
    if (in.down && !status_.empty()) {
        status_.clear();
        result = Action::Redraw;
    }

    if (in.touchBegan) {
        touchActive_ = true;
        pressedHit_ = -1;
        for (size_t i = 0; i < hits_.size(); ++i) {
            const Hit& h = hits_[i];
            if (in.tx >= h.x && in.tx < h.x + h.w && in.ty >= h.y && in.ty < h.y + h.h) pressedHit_ = int(i);
        }
    }
    if (in.touchEnded && touchActive_) {
        touchActive_ = false;
        if (in.tx < 40 + 52 + 10 && in.ty < 32 + 52 + 10) return Action::Back;  // the back arrow
        if (in.ty >= 720 - 72 && in.tx >= kRight - 120) return Action::Back;    // footer "B Back"
        if (pressedHit_ >= 0) {
            const Hit& h = hits_[size_t(pressedHit_)];
            if (in.tx >= h.x && in.tx < h.x + h.w && in.ty >= h.y && in.ty < h.y + h.h) {
                auto r = rows();  // move focus there too
                for (size_t ri = 0; ri < r.size(); ++ri)
                    for (size_t ci = 0; ci < r[ri].size(); ++ci)
                        if (r[ri][ci] == h.item) row_ = int(ri), col_ = int(ci);
                return activate(h.item);
            }
        }
        return Action::Redraw;
    }
    if (touchActive_) return result;

    if (in.down & BtnB) return Action::Back;
    auto r = rows();
    if (in.down & BtnA) return activate(r[size_t(row_)][size_t(col_)]);
    if (in.down & (BtnUp | BtnDown)) {
        row_ = std::clamp(row_ + ((in.down & BtnDown) ? 1 : -1), 0, int(r.size()) - 1);
        col_ = std::min(col_, int(r[size_t(row_)].size()) - 1);
        return Action::Redraw;
    }
    if ((in.down & (BtnLeft | BtnRight)) && row_ > 0 && row_ < int(r.size())) {
        const Item item = r[size_t(row_)][0];
        if (item == Item::Cores || item == Item::AddressSpace) return cycle(item, (in.down & BtnRight) ? 1 : -1);
    }
    if (in.down & (BtnLeft | BtnRight)) {
        col_ = std::clamp(col_ + ((in.down & BtnRight) ? 1 : -1), 0, int(r[size_t(row_)].size()) - 1);
        return Action::Redraw;
    }
    return result;
}

void DetailsScreen::draw(NVGcontext* vg) {
    hits_.clear();
    const auto r = rows();
    const Item focused = r[size_t(row_)][size_t(col_)];

    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, background());
    nvgFill(vg);

    // The picture: the icon on its own edge colour.
    IconSource src;
    const std::string key = entryKey(entry_);
    Icon icon = ui::iconSourceFor(p_, entry_, src) ? icons_.get(key, src, 256) : Icon {};
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, kArtW, 720);
    nvgFillColor(vg, icon.image ? icon.edge : ui::colorFor(key));
    nvgFill(vg);
    const float side = 400, ix = (kArtW - side) / 2, iy = (720 - side) / 2;
    if (icon.image) {
        nvgBeginPath(vg);
        nvgRect(vg, ix, iy, side, side);
        nvgFillPaint(vg, nvgImagePattern(vg, ix, iy, side, side, 0, icon.image, 1));
        nvgFill(vg);
    } else {
        nvgFontFace(vg, theme::kLight);
        nvgFontSize(vg, 200);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        nvgText(vg, kArtW / 2, 360, ui::initial(entry_.name).c_str(), nullptr);
    }

    // Back arrow, top left, on a dark disc.
    nvgBeginPath(vg);
    nvgCircle(vg, 40 + 26, 32 + 26, 26);
    nvgFillColor(vg, background());
    nvgFill(vg);
    ui::drawGlyph(vg, ui::Glyph::Back, 40 + 3, 32 + 3, 46, theme::white());

    const ui::EnterScope enter(vg, 90);
    // Title and where it comes from.
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 60);
    nvgTextLetterSpacing(vg, -1);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, kLeft, 32 + 33, ui::fitText(vg, entry_.name, kWidth).c_str(), nullptr);
    nvgTextLetterSpacing(vg, 0);
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 18);
    nvgFillColor(vg, muted());
    std::string by = entry_.author.empty() ? std::string(ui::kindLabel(entry_)) : "By " + entry_.author;
    std::string where = isHomebrew() ? entry_.nroPath : "Application ID " + hexId(entry_.appId);
    nvgText(vg, kLeft, 116, ui::fitText(vg, by, kWidth).c_str(), nullptr);
    nvgText(vg, kLeft, 141, ui::fitText(vg, where, kWidth).c_str(), nullptr);

    // Buttons.
    {
        const auto& buttons = r[0];
        float smallCount = float(buttons.size() - 1);
        float launchW = kWidth - smallCount * (kSmallButtonW + kButtonGap);
        float x = kLeft;
        for (Item item : buttons) {
            float w = item == Item::Launch ? launchW : kSmallButtonW;
            nvgBeginPath(vg);
            nvgRect(vg, x, kButtonsY, w, kButtonH);
            nvgFillColor(vg, item == Item::Launch ? nvgRGB(0xc2, 0x3a, 0x1f) : nvgRGB(0x2f, 0x5d, 0x46));
            nvgFill(vg);
            nvgFillColor(vg, theme::white());
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            const float cy = kButtonsY + kButtonH / 2;
            if (item == Item::Launch) {
                const char* label = once_ ? "Launch once" : "Launch";
                nvgFontFace(vg, theme::kRegular);
                nvgFontSize(vg, 24);
                float lw = nvgTextBounds(vg, 0, 0, label, nullptr, nullptr);
                float start = x + (w - (22 + 14 + lw)) / 2;
                nvgBeginPath(vg);
                nvgMoveTo(vg, start + 2, cy - 11);
                nvgLineTo(vg, start + 20, cy);
                nvgLineTo(vg, start + 2, cy + 11);
                nvgClosePath(vg);
                nvgFill(vg);
                nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
                nvgText(vg, start + 22 + 14, cy, label, nullptr);
            } else {
                nvgFontFace(vg, theme::kRegular);
                nvgFontSize(vg, 18);
                nvgText(vg, x + w / 2, cy, item == Item::Pin ? (pinned_ ? "Unpin" : "Pin to Start") : "Launch once\xE2\x80\xA6",
                        nullptr);
            }
            hits_.push_back({item, x, kButtonsY, w, kButtonH});
            if (item == focused) focusRing(vg, x, kButtonsY, w, kButtonH);
            x += w + kButtonGap;
        }
    }

    // Launch options.
    float y = kOptionsTitleY;
    sectionTitle(vg, y, once_ ? "Launch options for this launch only" : "Launch options");
    y += 40;
    if (!isHomebrew()) {
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 17);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, muted());
        nvgText(vg, kLeft, y + 14, "Games always start with their own settings.", nullptr);
        y += 40;
    }
    for (size_t ri = 1; ri < r.size(); ++ri) {
        const Item item = r[ri][0];
        std::string name, note, value;
        bool isSwitch = false, on = false;
        if (item == Item::Args) {
            name = "Arguments";
            note = opts_.args.empty() ? "None. Press A to add some." : opts_.args;
            if (opts_.viaForwarder && !opts_.args.empty()) note += "   (not passed through the forwarder)";
        } else if (item == Item::Forwarder) {
            name = "Start through the forwarder";
            note = "Uses the forwarder's own settings, as from the HOME menu";
            isSwitch = true;
            on = opts_.viaForwarder;
        } else if (item == Item::Cores) {
            name = "CPU cores";
            value = opts_.cores == 4 ? "4" : "3 (default)";
            note = !blocker_.empty() ? blocker_
                   : opts_.cores == 4 ? "Shares a core with the system: only for homebrew made for it"
                                      : "4 cores, like sphaira's forwarder option";
        } else {
            name = "Address space";
            char buf[48];
            if (opts_.addressSpace) std::snprintf(buf, sizeof buf, "%d-bit", opts_.addressSpace);
            else std::snprintf(buf, sizeof buf, "Default (%d-bit)", hostAs_);
            value = buf;
            note = !blocker_.empty() ? blocker_ : "Default is what the app TilesNX runs in uses";
        }
        nvgFontFace(vg, theme::kRegular);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFontSize(vg, 18);
        nvgFillColor(vg, theme::white());
        nvgText(vg, kLeft, y + 15, name.c_str(), nullptr);
        nvgFontSize(vg, 15);
        nvgFillColor(vg, muted());
        nvgText(vg, kLeft, y + 37, ui::fitText(vg, note, kWidth - (isSwitch ? 90 : !value.empty() ? 230 : 0)).c_str(), nullptr);
        if (!value.empty()) {  // a value that A or Left/Right changes
            nvgFontSize(vg, 18);
            nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, blocker_.empty() ? theme::white() : muted());
            const float cy = y + kOptionRowH / 2, right = kRight - 34;
            nvgText(vg, right, cy, value.c_str(), nullptr);
            const float left = right - nvgTextBounds(vg, 0, 0, value.c_str(), nullptr, nullptr) - 18;
            nvgBeginPath(vg);  // < and > either side: Left and Right change it
            nvgMoveTo(vg, left + 5, cy - 6), nvgLineTo(vg, left, cy), nvgLineTo(vg, left + 5, cy + 6);
            nvgMoveTo(vg, right + 13, cy - 6), nvgLineTo(vg, right + 18, cy), nvgLineTo(vg, right + 13, cy + 6);
            nvgStrokeColor(vg, blocker_.empty() ? theme::white() : muted());
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
        }
        if (isSwitch) {  // the mockup's switch: 60 x 26, filled red when on
            const float sx = kRight - 60, sy = y + (kOptionRowH - 26) / 2;
            nvgBeginPath(vg);
            nvgRect(vg, sx + 1, sy + 1, 58, 24);
            nvgStrokeColor(vg, theme::white());
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
            nvgBeginPath(vg);
            nvgRect(vg, sx + 4, sy + 4, 52, 18);
            nvgFillColor(vg, on ? nvgRGB(0xc2, 0x3a, 0x1f) : nvgRGB(0x4d, 0x63, 0x59));
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgRect(vg, on ? sx + 46 : sx, sy - 2, 14, 30);
            nvgFillColor(vg, theme::white());
            nvgFill(vg);
        }
        hits_.push_back({item, kLeft, y, kWidth, kOptionRowH});
        if (item == focused) focusRing(vg, kLeft, y, kWidth, kOptionRowH);
        y += kOptionRowH + 4;
    }

    // About.
    y += 14;
    sectionTitle(vg, y, "About");
    y += 40;
    std::vector<std::pair<std::string, std::string>> facts {{"Type", ui::kindLabel(entry_)}};
    if (!entry_.version.empty()) facts.push_back({"Version", entry_.version});
    if (isHomebrew() && entry_.appId) facts.push_back({"Forwarder", hexId(entry_.appId)});
    if (!entry_.folder.empty()) facts.push_back({"Folder", entry_.folder});
    const float colW = (kWidth - 40) / 2;
    for (size_t i = 0; i < facts.size(); ++i) {
        float fx = kLeft + float(i % 2) * (colW + 40), fy = y + float(i / 2) * 36;
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 17);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        nvgText(vg, fx, fy + 15, facts[i].first.c_str(), nullptr);
        float nameW = nvgTextBounds(vg, 0, 0, facts[i].first.c_str(), nullptr, nullptr);
        nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, muted());
        nvgText(vg, fx + colW, fy + 15, ui::fitText(vg, facts[i].second, colW - nameW - 12).c_str(), nullptr);
    }

    // Footer, over the right side only.
    if (!status_.empty()) {
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 15);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, statusError_ ? nvgRGB(0xff, 0xb4, 0xa8) : theme::white());
        nvgText(vg, kLeft, ui::kFooterCy, ui::fitText(vg, status_, kWidth - 260).c_str(), nullptr);
    }
    float x = ui::drawHint(vg, kRight, "A", "Select");
    ui::drawHint(vg, x - 28, "B", once_ ? "Cancel" : "Back");
}

}  // namespace ltnx
