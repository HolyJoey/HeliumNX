// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/setup_screen.hpp"
#include "core/i18n.hpp"

#include <algorithm>

#include "core/config.hpp"
#include "screens/phone_screen.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/styles.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr float kLeft = theme::kMargin;
constexpr float kScale = 1.3f, kCardGap = 38, kCardsTop = 252;
constexpr float kCardStep = ui::kStyleW * kScale + kCardGap;

const char* aboutStyle(int style) {
    switch (style) {
        case kCinema: return tr("Big artwork, covers below");
        case kSkyline: return tr("Icons on top, details below");
        case kArcade: return tr("A wall of covers");
        default: return tr("One game at a time");
    }
}

}  // namespace

void SetupScreen::openFirst(int style, bool hasKey) {
    first_ = welcome_ = true, onKey_ = touch_ = tour_ = false;
    hasKey_ = hasKey;
    style_ = style;
    note_.clear();
}

void SetupScreen::openKey() {
    first_ = welcome_ = touch_ = tour_ = false;
    toKey();
}

void SetupScreen::toKey() {
    onKey_ = true;
    note_.clear();
    offer_ = loadSteamGridKey().empty() ? otherSteamGridKey(p_.sdRoot()) : OtherKey {};
    if (offer_.key.empty()) askPhone();
}

void SetupScreen::askPhone() {
    offer_ = {};
    code_.clear(), note_.clear();
    phone_.start({}, [this] { p_.setupWorkerThread(1); });
}

SetupScreen::Action SetupScreen::save(const std::string& key) {
    if (saveSteamGridKey(key)) return Action::KeySaved;
    note_ = tr("Could not save the key on the SD card.");
    return Action::Redraw;
}

SetupScreen::Action SetupScreen::poll(const std::string& ip) {
    if (!onKey_ || !offer_.key.empty()) return Action::None;
    if (std::string key; phone_.takeKey(key)) return save(key);
    return code_.set(phone_.url(ip), !ip.empty()) ? Action::Redraw : Action::None;
}

SetupScreen::Action SetupScreen::handle(const Input& in) {
    if (welcome_) {
        if (!(in.down & (BtnA | BtnB))) return in.redraw ? Action::Redraw : Action::None;
        tour_ = (in.down & BtnA) != 0, welcome_ = false;
        return Action::Redraw;
    }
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
        if (in.down & BtnB) {
            welcome_ = true;
            return Action::Redraw;
        }
        return in.redraw ? Action::Redraw : Action::None;
    }
    if (!offer_.key.empty() && (in.down & BtnA)) return save(offer_.key);
    if (!offer_.key.empty() && (in.down & BtnX)) {
        askPhone();
        return Action::Redraw;
    }
    if (in.down & BtnX) {
        std::string text;
        if (!p_.keyboard(tr("Your key from steamgriddb.com, Preferences, API"), "", 64, text)) return Action::Redraw;
        const std::string key = cleanSteamGridKey(text);
        if (!key.empty()) return save(key);
        note_ = tr("That is not a key. A key is 32 letters and digits.");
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
    if (welcome_) ui::drawWelcome(vg, music_);
    else if (onKey_ && !offer_.key.empty()) drawOffer(vg);
    else if (onKey_) drawKey(vg);
    else drawStyles(vg);
}

void SetupScreen::drawStyles(NVGcontext* vg) {
    ui::text(vg, kLeft, 116, tr("Pick a style"), 44, theme::kBold, theme::white());
    ui::text(vg, kLeft, 168, tr("This is how your home screen looks. You can change it later in Settings."), 21, theme::kMedium, theme::muted());
    for (int i = 0; i < int(homeStyles().size()); ++i) {
        const float x = kLeft + float(i) * kCardStep;
        ui::drawStyleCard(vg, i, x, kCardsTop, kScale, i == style_, i == style_);
        ui::text(vg, x + ui::kStyleW * kScale / 2, kCardsTop + (ui::kStyleH + 22) * kScale + 32, aboutStyle(i), 17, theme::kMedium, theme::muted(), NVG_ALIGN_CENTER);
    }
    ui::drawHintLeft(vg, ui::drawHintLeft(vg, kLeft, "B", tr("Back")), "Y", ui::musicHint(music_));
    ui::drawHint(vg, theme::kRight, "A", hasKey_ && !tour_ ? tr("Start") : tr("Next"));
}

void SetupScreen::drawOffer(NVGcontext* vg) {
    ui::text(vg, kLeft, 116, tr("Use your key from ") + offer_.from + "?", 44, theme::kBold, theme::white());
    ui::text(vg, kLeft, 168, tr("Backgrounds, covers and logos from SteamGridDB need a free key. ") + offer_.from + tr(" on this SD card has one already."), 21, theme::kMedium, theme::muted());
    ui::text(vg, kLeft, 232, tr("Yes: HeliumNX keeps a copy of it in its own folder. Nothing changes in ") + offer_.from + ".", 21, theme::kMedium, theme::white(0.9f));
    ui::text(vg, kLeft, 270, tr("No: you can fill in another key, or do without."), 21, theme::kMedium, theme::white(0.9f));
    ui::text(vg, kLeft, 334, tr("The key is only sent to steamgriddb.com."), 18, theme::kMedium, theme::muted());
    if (!note_.empty()) ui::text(vg, kLeft, 560, note_, 20, theme::kSemiBold, theme::warning());
    const float left = ui::drawHintLeft(vg, kLeft, "B", tr("Back"));
    if (first_) ui::drawHintLeft(vg, left, "Y", ui::musicHint(music_));
    ui::drawHint(vg, ui::drawHint(vg, theme::kRight, "A", tr("Yes, use it")), "X", tr("No"));
}

void SetupScreen::drawKey(NVGcontext* vg) {
    const float y = drawPhoneText(vg, first_ ? tr("Artwork for your games") : tr("Your SteamGridDB key"), tr("Backgrounds, covers and logos from SteamGridDB need a free key."),
                                  {tr("Scan the code with your phone. It has to be on the same network."), tr("Open SteamGridDB from that page, sign in and copy your key."), tr("Paste it on the page and send it.")});
    ui::text(vg, kLeft, y, tr("The key goes straight to this console and stays on its SD card."), 18, theme::kMedium, theme::muted());
    if (first_) ui::text(vg, kLeft, y + 30, tr("You can also do this later in Settings, under Look."), 18, theme::kMedium, theme::muted());
    code_.draw(vg, kPhoneCodeX, kPhoneCodeY, tr("Press X to type the key here."));
    if (!note_.empty()) ui::text(vg, kLeft, 560, note_, 20, theme::kSemiBold, theme::warning());
    const float left = ui::drawHintLeft(vg, kLeft, "B", tr("Back"));
    if (first_) ui::drawHintLeft(vg, left, "Y", ui::musicHint(music_));
    float right = theme::kRight;
    if (first_) right = ui::drawHint(vg, right, "A", tr("Skip"));
    ui::drawHint(vg, right, "X", tr("Type it here"));
}

}  // namespace ltnx
