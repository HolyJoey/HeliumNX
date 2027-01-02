// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "ui/phone_code.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "ui/theme.hpp"
#include "ui/widgets.hpp"

extern "C" {
#include "qrcodegen.h"
}

namespace ltnx::ui {
namespace {
constexpr int kMaxVersion = 14;  // plenty for an address
}

bool PhoneCode::set(const std::string& url, bool online) {
    if (url == url_ && online == online_) return false;
    url_ = url, online_ = online;
    code_.clear();
    if (url_.empty()) return true;
    std::vector<uint8_t> temp(qrcodegen_BUFFER_LEN_FOR_VERSION(kMaxVersion)), code(temp.size());
    if (qrcodegen_encodeText(url_.c_str(), temp.data(), code.data(), qrcodegen_Ecc_MEDIUM, 1, kMaxVersion, qrcodegen_Mask_AUTO, true)) code_ = std::move(code);
    return true;
}

void PhoneCode::draw(NVGcontext* vg, float left, float top, const char* offline, bool showUrl) const {
    const float middle = left + kSide / 2;
    if (code_.empty()) {
        fillRound(vg, left, top, kSide, kSide, 20, theme::card());
        text(vg, middle, top + kSide / 2 - (online_ ? 0 : 14), online_ ? tr("One moment\xE2\x80\xA6") : tr("The console is offline."), 20, theme::kSemiBold, theme::white(), NVG_ALIGN_CENTER);
        if (!online_) text(vg, middle, top + kSide / 2 + 16, offline, 17, theme::kMedium, theme::muted(), NVG_ALIGN_CENTER, kSide - 20);
        return;
    }
    fillRound(vg, left, top, kSide, kSide, 20, nvgRGB(255, 255, 255));
    const int n = qrcodegen_getSize(code_.data());
    const float cell = std::floor(kSide / float(n + 8)), side = cell * float(n);  // whole pixels, with the empty edge a code needs
    const float x0 = left + std::floor((kSide - side) / 2), y0 = top + std::floor((kSide - side) / 2);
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
    if (!showUrl) return;
    text(vg, middle, top + kSide + 28, tr("Or type this in the browser:"), 16, theme::kMedium, theme::muted(), NVG_ALIGN_CENTER);
    text(vg, middle, top + kSide + 56, url_.substr(url_.find("//") + 2), 20, theme::kSemiBold, theme::white(), NVG_ALIGN_CENTER);
}

}  // namespace ltnx::ui
