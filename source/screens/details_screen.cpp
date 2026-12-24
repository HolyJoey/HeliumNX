// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/details_screen.hpp"

#include <nanovg.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>

#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/anim.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr float kCoverX = theme::kMargin, kCoverY = 112, kCoverWide = 300, kCoverHigh = 450;
constexpr float kLeft = 412, kWidth = theme::kRight - kLeft;
constexpr float kButtonsY = 178, kListY = 262, kRowH = 58, kRowPitch = 64;
constexpr size_t kMaxArgs = 400;

std::string hexId(uint64_t id) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016" PRIX64, id);
    return buf;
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
    if (!once_) {
        r.push_back({Item::Name});
        r.push_back({Item::Look});
        r.push_back({Item::Hidden});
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
        case Item::Name: {
            std::string text;
            if (!p_.keyboard("Name in HolyLauncher (empty: its own name)", entry_.name, 64, text)) return Action::Redraw;
            text.erase(0, text.find_first_not_of(' '));
            text.erase(text.find_last_not_of(' ') + 1);
            newName_ = text == entry_.realName() ? std::string() : text;
            return Action::Rename;
        }
        case Item::Look: return Action::Look;
        case Item::Hidden: return Action::ToggleHidden;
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
        // Default, 3, 4 and round again.
        const int now = opts_.cores == 0 ? 0 : opts_.cores - 2;
        const int next = (now + (dir > 0 ? 1 : 2)) % 3;
        opts_.cores = next == 0 ? 0 : next + 2;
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

void DetailsScreen::draw(NVGcontext* vg, uint64_t now) {
    hits_.clear();
    const auto r = rows();
    row_ = std::min(row_, int(r.size()) - 1);  // a row can go away
    col_ = std::min(col_, int(r[size_t(row_)].size()) - 1);
    const Item focused = r[size_t(row_)][size_t(col_)];

    ui::drawBackdrop(vg, ui::Behind::Page, now);
    const ui::EnterScope enter(vg, 90);
    ui::drawCover(vg, icons_, p_, entry_, kCoverX, kCoverY, kCoverWide, kCoverHigh, 18);
    if (!playText_.empty())
        ui::text(vg, kCoverX + kCoverWide / 2, kCoverY + kCoverHigh + 30, playText_, 17, theme::kMedium, theme::white(0.85f), NVG_ALIGN_CENTER, kCoverWide);

    ui::text(vg, kLeft, 62, entry_.name, 40, theme::kBold, theme::white(), NVG_ALIGN_LEFT, kWidth);
    std::string by = ui::kindLabel(entry_);
    if (!entry_.author.empty()) by += " by " + entry_.author;
    if (!entry_.version.empty()) by += ", version " + entry_.version;
    ui::text(vg, kLeft, 104, by, 18, theme::kMedium, theme::white(0.85f), NVG_ALIGN_LEFT, kWidth);
    ui::text(vg, kLeft, 132, isHomebrew() ? entry_.nroPath : "ID " + hexId(entry_.appId), 16, theme::kRegular, theme::muted(), NVG_ALIGN_LEFT, kWidth);

    float x = kLeft;
    for (const Item item : r[0]) {
        const char* label = item == Item::Launch ? (once_ ? "Launch once with these settings" : "Start")
                            : item == Item::Pin  ? (pinned_ ? "Remove from home" : "Keep on home")
                                                 : "Launch once with other settings\xE2\x80\xA6";
        const float w = ui::pill(vg, x, kButtonsY, label, item == Item::Launch, item == focused);
        hits_.push_back({item, x, kButtonsY, w, ui::kPillH});
        x += w + 14;
    }
    if (once_) ui::text(vg, x + 6, kButtonsY + ui::kPillH / 2, "Your saved settings stay as they are.", 18, theme::kMedium, theme::muted());

    const float pitch = r.size() > 7 ? 57 : kRowPitch, high = pitch - (kRowPitch - kRowH);  // seven options only just fit
    float y = kListY;
    for (size_t ri = 1; ri < r.size(); ++ri, y += pitch) {
        const Item item = r[ri][0];
        std::string name, note, value;
        ui::Symbol symbol = ui::Symbol::Gear;
        bool isSwitch = false, on = false;
        switch (item) {
            case Item::Args:
                symbol = ui::Symbol::Pencil, name = "Arguments";
                note = opts_.args.empty() ? "None. For homebrew that asks for them" : opts_.args;
                if (opts_.viaForwarder && !opts_.args.empty()) note += "   (not passed through the forwarder)";
                break;
            case Item::Forwarder:
                symbol = ui::Symbol::Forwarder, name = "Always start through its forwarder";
                note = "With the settings of " + hexId(entry_.appId);
                isSwitch = true, on = opts_.viaForwarder;
                break;
            case Item::Cores:
                symbol = ui::Symbol::Cpu, name = "CPU cores";
                value = opts_.cores ? std::to_string(opts_.cores) : "Normal (" + std::to_string(hostCores_) + ")";
                note = !blocker_.empty() ? blocker_ : opts_.cores == 4 ? "Shares a core with the system: only for homebrew made for it" : "4 for homebrew that needs it";
                break;
            case Item::AddressSpace:
                symbol = ui::Symbol::Module, name = "Address space";
                value = opts_.addressSpace ? std::to_string(opts_.addressSpace) + "-bit" : "Normal (" + std::to_string(hostAs_) + "-bit)";
                note = !blocker_.empty() ? blocker_ : "39-bit for ports that ask for it";
                break;
            case Item::Name:
                symbol = ui::Symbol::Pencil, name = "Name";
                note = entry_.ownName.empty() ? "Give it another name, only in HolyLauncher" : "Its own name: " + entry_.ownName + ". Leave it empty to get that back";
                break;
            case Item::Look: symbol = ui::Symbol::Picture, name = "Artwork and icon", note = "Background, cover, logo and icon"; break;
            case Item::Hidden:
                symbol = ui::Symbol::Eye, name = "Hide from All apps", note = "Settings > Launcher can show hidden apps";
                isSwitch = true, on = hidden_;
                break;
            default: break;
        }
        ui::fillRound(vg, kLeft, y, kWidth, high, 16, theme::card());
        ui::drawSymbol(vg, symbol, kLeft + 32, y + high / 2, 24, theme::white());
        const float tx = kLeft + 64, room = kWidth - 64 - (isSwitch ? 90 : !value.empty() ? 230 : 50);
        ui::text(vg, tx, y + high * 0.35f, name, 19, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, room);
        ui::text(vg, tx, y + high * 0.7f, note, 15, theme::kRegular, theme::muted(), NVG_ALIGN_LEFT, room);
        const float right = kLeft + kWidth - 20, cy = y + high / 2;
        if (isSwitch) ui::drawSwitch(vg, right, cy, on);
        if (!value.empty()) ui::drawChoice(vg, right, cy, value, 220);
        hits_.push_back({item, kLeft, y, kWidth, high});
        if (item == focused) ui::focusRing(vg, kLeft, y, kWidth, high, 16);
    }
    if (!isHomebrew()) ui::text(vg, kLeft + 4, y + 18, "Games always start with their own settings.", 17, theme::kMedium, theme::muted());

    const float right = ui::drawHint(vg, theme::kRight, "A", "Select");
    if (!status_.empty()) return ui::drawFooterNote(vg, theme::kMargin, status_, statusError_, right - theme::kMargin);
    ui::drawHintLeft(vg, theme::kMargin, "B", once_ ? "Cancel" : "Back");
}

}  // namespace ltnx
