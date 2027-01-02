// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/phone_screen.hpp"
#include "core/i18n.hpp"

#include <utility>

#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

float drawPhoneText(NVGcontext* vg, const std::string& title, const std::string& about, const std::vector<std::string>& steps) {
    constexpr float left = theme::kMargin, width = kPhoneCodeX - left - 50;
    ui::text(vg, left, 116, title, 44, theme::kBold, theme::white(), NVG_ALIGN_LEFT, width);
    ui::text(vg, left, 168, about, 21, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, width);
    float y = 252;
    for (size_t i = 0; i < steps.size(); ++i, y += 62) {
        ui::fillRound(vg, left, y - 18, 36, 36, 18, theme::soft());
        ui::text(vg, left + 18, y, std::to_string(i + 1), 18, theme::kBold, theme::white(), NVG_ALIGN_CENTER);
        ui::text(vg, left + 54, y, steps[i], 20, theme::kMedium, theme::white(), NVG_ALIGN_LEFT, width - 54);
    }
    return y + 14;
}

void PhoneScreen::open(PhoneJob job, Text text, std::string direct) {
    text_ = std::move(text);
    direct_ = std::move(direct);
    note_.clear(), picture_.clear();
    code_.clear();
    isDirect_ = false;
    link_.start(std::move(job), [this] { p_.setupWorkerThread(1); });
}

PhoneScreen::Action PhoneScreen::poll(const std::string& ip) {
    if (link_.takePicture(picture_)) return Action::Picture;
    isDirect_ = ip.empty() && !direct_.empty();
    return code_.set(isDirect_ ? direct_ : link_.url(ip), !ip.empty()) ? Action::Redraw : Action::None;
}

PhoneScreen::Action PhoneScreen::handle(const Input& in) const {
    if (in.down & BtnB) return Action::Done;
    return in.redraw ? Action::Redraw : Action::None;
}

void PhoneScreen::draw(NVGcontext* vg, uint64_t now) {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    const float y = drawPhoneText(vg, text_.title, text_.about, isDirect_ ? text_.offlineSteps : text_.steps);
    ui::text(vg, theme::kMargin, y, isDirect_ ? text_.offline : text_.end, 18, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, kPhoneCodeX - theme::kMargin - 50);
    if (!note_.empty()) ui::text(vg, theme::kMargin, 560, note_, 22, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, kPhoneCodeX - theme::kMargin - 50);
    code_.draw(vg, kPhoneCodeX, kPhoneCodeY, tr("Connect it to Wi-Fi first."), !isDirect_);
    ui::drawHintLeft(vg, theme::kMargin, "B", tr("Back"));
}

}  // namespace ltnx
