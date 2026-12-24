#include "screens/setup_screen.hpp"

#include <algorithm>

#include "core/config.hpp"
#include "core/steamgrid.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/styles.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

extern "C" {
#include "qrcodegen.h"
}

namespace ltnx {
namespace {

constexpr float kLeft = theme::kMargin;
constexpr float kScale = 1.3f, kCardGap = 38, kCardsTop = 252;
constexpr float kCardStep = ui::kStyleW * kScale + kCardGap;
constexpr float kCodeSide = 320, kCodeX = theme::kRight - kCodeSide - 40, kCodeY = 176;
constexpr int kMaxVersion = 6;  // plenty for an address

const char* aboutStyle(int style) {
    switch (style) {
        case kCinema: return "Big artwork, covers below";
        case kSkyline: return "Icons on top, details below";
        case kArcade: return "A wall of covers";
        default: return "One game at a time";
    }
}

}  // namespace

void SetupScreen::openFirst(int style, bool hasKey) {
    first_ = true, onKey_ = touch_ = false;
    hasKey_ = hasKey;
    style_ = style;
    note_.clear();
}

void SetupScreen::openKey() {
    first_ = touch_ = false;
    toKey();
}

void SetupScreen::toKey() {
    onKey_ = true;
    online_ = false;
    url_.clear(), code_.clear(), note_.clear();
    phone_.start([this] { p_.setupWorkerThread(1); });
}

SetupScreen::Action SetupScreen::save(const std::string& key) {
    if (saveSteamGridKey(key)) return Action::KeySaved;
    note_ = "Could not save the key on the SD card.";
    return Action::Redraw;
}

SetupScreen::Action SetupScreen::poll(const std::string& ip) {
    if (!onKey_) return Action::None;
    if (std::string key; phone_.take(key)) return save(key);
    const std::string url = phone_.url(ip);
    if (url == url_ && online_ == !ip.empty()) return Action::None;
    url_ = url, online_ = !ip.empty();
    code_.clear();
    if (!url_.empty()) {
        std::vector<uint8_t> temp(qrcodegen_BUFFER_LEN_FOR_VERSION(kMaxVersion)), code(temp.size());
        if (qrcodegen_encodeText(url_.c_str(), temp.data(), code.data(), qrcodegen_Ecc_MEDIUM, 1, kMaxVersion, qrcodegen_Mask_AUTO, true)) code_ = std::move(code);
    }
    return Action::Redraw;
}

SetupScreen::Action SetupScreen::handle(const Input& in) {
    if (!onKey_) {
        const int n = int(homeStyles().size());
        if (in.touchBegan) touch_ = true;
        if (in.touchEnded && touch_) {
            touch_ = false;
            const int i = in.tx < kLeft ? n : int((in.tx - kLeft) / kCardStep);
            if (i >= n || in.ty < kCardsTop || in.ty > kCardsTop + ui::kStyleH * kScale + 90) return Action::None;
            style_ = i;
            return Action::StyleChanged;
        }
        if (in.down & (BtnLeft | BtnRight)) {
            const int to = std::clamp(style_ + ((in.down & BtnRight) ? 1 : -1), 0, n - 1);
            if (to == style_) return Action::None;
            style_ = to;
            return Action::StyleChanged;
        }
        if (in.down & BtnA) {
            if (hasKey_) return Action::Done;
            toKey();
            return Action::Redraw;
        }
        return in.redraw ? Action::Redraw : Action::None;
    }
    if (in.down & BtnX) {
        std::string text;
        if (!p_.keyboard("Your key from steamgriddb.com, Preferences, API", "", 64, text)) return Action::Redraw;
        const std::string key = cleanSteamGridKey(text);
        if (!key.empty()) return save(key);
        note_ = "That is not a key. A key is 32 letters and digits.";
        return Action::Redraw;
    }
    if (in.down & BtnB) {
        phone_.stop();
        if (!first_) return Action::Done;
        onKey_ = false;
        return Action::Redraw;
    }
    if (first_ && (in.down & BtnA)) return Action::Done;
    return in.redraw ? Action::Redraw : Action::None;
}

void SetupScreen::draw(NVGcontext* vg, uint64_t now) {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    if (onKey_) drawKey(vg);
    else drawStyles(vg);
}

void SetupScreen::drawStyles(NVGcontext* vg) {
    ui::text(vg, kLeft, 116, "Welcome to HolyLauncher", 44, theme::kBold, theme::white());
    ui::text(vg, kLeft, 168, "Pick how your home screen looks. You can change it later in Settings.", 21, theme::kMedium, theme::muted());
    for (int i = 0; i < int(homeStyles().size()); ++i) {
        const float x = kLeft + float(i) * kCardStep;
        ui::drawStyleCard(vg, i, x, kCardsTop, kScale, i == style_, i == style_);
        ui::text(vg, x + ui::kStyleW * kScale / 2, kCardsTop + (ui::kStyleH + 22) * kScale + 32, aboutStyle(i), 17, theme::kMedium, theme::muted(), NVG_ALIGN_CENTER);
    }
    ui::drawHint(vg, theme::kRight, "A", hasKey_ ? "Start" : "Next");
}

void SetupScreen::drawKey(NVGcontext* vg) {
    ui::text(vg, kLeft, 116, first_ ? "Artwork for your games" : "Your SteamGridDB key", 44, theme::kBold, theme::white());
    ui::text(vg, kLeft, 168, "Backgrounds, covers and logos from SteamGridDB need a free key.", 21, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, kCodeX - kLeft - 50);
    const char* steps[] = {"Scan the code with your phone. It has to be on the same network.", "Open SteamGridDB from that page, sign in and copy your key.", "Paste it on the page and send it."};
    for (int i = 0; i < 3; ++i) {
        const float y = 252 + float(i) * 62;
        ui::fillRound(vg, kLeft, y - 18, 36, 36, 18, theme::soft());
        ui::text(vg, kLeft + 18, y, std::to_string(i + 1), 18, theme::kBold, theme::white(), NVG_ALIGN_CENTER);
        ui::text(vg, kLeft + 54, y, steps[i], 20, theme::kMedium, theme::white(), NVG_ALIGN_LEFT, kCodeX - kLeft - 100);
    }
    ui::text(vg, kLeft, 452, "The key goes straight to this console and stays on its SD card.", 18, theme::kMedium, theme::muted());
    if (first_) ui::text(vg, kLeft, 482, "You can also do this later in Settings, under Look.", 18, theme::kMedium, theme::muted());

    if (!code_.empty()) {
        ui::fillRound(vg, kCodeX, kCodeY, kCodeSide, kCodeSide, 20, nvgRGB(255, 255, 255));
        const int n = qrcodegen_getSize(code_.data());
        const float cell = float(int(kCodeSide) / (n + 8)), side = cell * float(n);  // whole pixels, with the empty edge a code needs
        const float x0 = kCodeX + float(int(kCodeSide - side) / 2), y0 = kCodeY + float(int(kCodeSide - side) / 2);
        nvgShapeAntiAlias(vg, 0);
        nvgBeginPath(vg);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n;) {  // a run of dark cells is one bar
                int end = x;
                while (end < n && qrcodegen_getModule(code_.data(), end, y)) ++end;
                if (end > x) nvgRect(vg, x0 + float(x) * cell, y0 + float(y) * cell, float(end - x) * cell, cell);
                x = std::max(end, x + 1);
            }
        nvgFillColor(vg, nvgRGB(0, 0, 0));
        nvgFill(vg);
        nvgShapeAntiAlias(vg, 1);
        ui::text(vg, kCodeX + kCodeSide / 2, kCodeY + kCodeSide + 28, url_, 16, theme::kMedium, theme::muted(), NVG_ALIGN_CENTER);
    } else {
        ui::fillRound(vg, kCodeX, kCodeY, kCodeSide, kCodeSide, 20, theme::card());
        ui::text(vg, kCodeX + kCodeSide / 2, kCodeY + kCodeSide / 2 - (online_ ? 0 : 14), online_ ? "One moment\xE2\x80\xA6" : "The console is offline.", 20, theme::kSemiBold, theme::white(), NVG_ALIGN_CENTER);
        if (!online_) ui::text(vg, kCodeX + kCodeSide / 2, kCodeY + kCodeSide / 2 + 16, "Press X to type the key here.", 17, theme::kMedium, theme::muted(), NVG_ALIGN_CENTER);
    }
    if (!note_.empty()) ui::text(vg, kLeft, 560, note_, 20, theme::kSemiBold, theme::warning());
    ui::drawHintLeft(vg, kLeft, "B", "Back");
    float right = theme::kRight;
    if (first_) right = ui::drawHint(vg, right, "A", "Skip");
    ui::drawHint(vg, right, "X", "Type it here");
}

}  // namespace ltnx
