// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/transfer_screen.hpp"
#include "core/i18n.hpp"

#include "screens/install_screen.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {
// Under the two cards, as wide as both.
ui::Rect shotsBar() {
    const ui::Rect a = wayCard(0), b = wayCard(1);
    return {a.x, a.y + a.h + (b.x - a.x - a.w), b.x + b.w - a.x, 92};
}
ui::Rect rectOf(int item) { return item < 2 ? wayCard(item) : shotsBar(); }
}  // namespace

TransferScreen::Action TransferScreen::choose(int item) {
    item_ = item;
    if (item < 2) above_ = item;
    return item == 0 ? Action::Wifi : item == 1 ? Action::Usb : Action::Shots;
}

TransferScreen::Action TransferScreen::handle(const Input& in) {
    if (in.down & BtnB) return Action::Done;
    if (in.touchBegan) touch_ = true;
    if (in.touchEnded && std::exchange(touch_, false)) {
        for (int i = 0; i < 3; ++i)
            if (rectOf(i).has(in.tx, in.ty)) return choose(i);
        return Action::None;
    }
    if (in.down & BtnA) return choose(item_);
    if ((in.down & (BtnLeft | BtnRight)) && item_ < 2) {
        item_ = above_ = (in.down & BtnRight) ? 1 : 0;
        return Action::Redraw;
    }
    if (in.down & (BtnUp | BtnDown)) {
        item_ = (in.down & BtnDown) ? 2 : above_;
        return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

void TransferScreen::draw(NVGcontext* vg, uint64_t now) const {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    ui::text(vg, theme::kMargin, 116, tr("File transfer"), 44, theme::kBold, theme::white());
    ui::text(vg, theme::kMargin, 168, tr("The SD card on your PC or phone, while the Switch stays on."), 21, theme::kMedium, theme::muted());
    drawWayCard(vg, 0, ui::Symbol::Wifi, tr("Over Wi-Fi"), tr("A page for your phone or PC. No cable, nothing to install."), false);
    drawWayCard(vg, 1, ui::Symbol::Usb, tr("USB cable (MTP)"), usbOn_ ? tr("On. ") + usbText_ + "." : (usbText_ == "Off" || usbText_ == tr("Off")) ? tr("A drive on your PC. The fastest for big files.") : usbText_, usbOn_);
    const ui::Rect r = shotsBar();
    ui::fillRound(vg, r.x, r.y, r.w, r.h, 20, theme::card());
    ui::drawSymbol(vg, ui::Symbol::Picture, r.x + 50, r.y + r.h / 2, 40, theme::white());
    ui::text(vg, r.x + 92, r.y + 33, tr("Screenshots and clips to your phone"), 24, theme::kBold, theme::white());
    ui::text(vg, r.x + 92, r.y + 64, note_.empty() ? tr("Scan a code and save your screenshots and clips on your phone.") : note_, 18, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, r.w - 120);
    ui::text(vg, theme::kMargin, r.y + r.h + 32, tr("Installed games and the emuMMC are safe: they cannot be deleted as a whole from here."), 18, theme::kMedium, theme::muted());
    const ui::Rect f = rectOf(item_);
    ui::focusRing(vg, f.x, f.y, f.w, f.h, 20);
    ui::drawHintLeft(vg, theme::kMargin, "B", tr("Back"));
    ui::drawHint(vg, theme::kRight, "A", item_ != 1 ? tr("Open") : usbOn_ ? tr("Turn off") : tr("Turn on"));
}

}  // namespace ltnx
