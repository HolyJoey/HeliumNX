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
    picking_ = false;
    status_.clear();
}

std::string DetailsScreen::blocker(int cores, int addressSpace) const {
    if (isGame()) return p_.gameBlocker(entry_.appId, cores, addressSpace);
    if (!isHomebrew() && opens().empty()) return "Pick the homebrew it opens first.";
    return blocker_;
}

void DetailsScreen::setStatus(std::string text, bool error) {
    status_ = std::move(text);
    statusError_ = error;
}

std::vector<std::vector<DetailsScreen::Item>> DetailsScreen::rows() const {
    std::vector<std::vector<Item>> r;
    if (once_) r.push_back({Item::Launch});
    else r.push_back({Item::Launch, Item::Pin, Item::Once});
    if (!isHomebrew() && entry_.forwarder) r.push_back({Item::Opens});
    r.push_back({Item::Args});
    if (isHomebrew() && entry_.appId) r.push_back({Item::Forwarder});
    r.push_back({Item::Cores});
    r.push_back({Item::AddressSpace});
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
            return changed();
        }
        case Item::Forwarder:
            opts_.viaForwarder = !opts_.viaForwarder;
            return changed();
        case Item::Opens: {
            const auto at = std::find_if(homebrew_.begin(), homebrew_.end(), [&](const auto& h) { return h.first == opens(); });
            picking_ = true;
            pick_ = at == homebrew_.end() ? 0 : int(at - homebrew_.begin()) + 1;
            pickTop_ = std::max(0, pick_ - 3);
            return Action::Redraw;
        }
        case Item::Cores:
        case Item::AddressSpace: return cycle(item, 1);
        case Item::Name: {
            std::string text;
            if (!p_.keyboard("Name in HeliumNX (empty: its own name)", entry_.name, 64, text)) return Action::Redraw;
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
    if (const std::string why = blocker(0, 0); !why.empty()) {
        setStatus(why, true);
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
        std::string why;
        for (int n = 0; n < 4; ++n) {  // over what a game cannot do
            i = (i + (dir > 0 ? 1 : 3)) % 4;
            const std::string no = isGame() ? blocker(0, kValues[i]) : std::string();
            if (no.empty()) break;
            why = no;
        }
        if (opts_.addressSpace == kValues[i]) setStatus(why, true);
        opts_.addressSpace = kValues[i];
    }
    return changed();
}

// The list of homebrew, over the page.
DetailsScreen::Action DetailsScreen::handlePicker(const Input& in) {
    const int count = int(homebrew_.size()) + 1;
    auto pick = [&] {
        picking_ = false;
        opts_.nro = pick_ > 0 ? homebrew_[size_t(pick_) - 1].first : std::string();
        if (opts_.nro == entry_.nroPath) opts_.nro.clear();  // it says so itself
        return changed();
    };
    if (in.touchBegan) {
        pressedHit_ = -1;
        for (size_t i = 0; i < hits_.size(); ++i)
            if (in.tx >= hits_[i].x && in.tx < hits_[i].x + hits_[i].w && in.ty >= hits_[i].y && in.ty < hits_[i].y + hits_[i].h) pressedHit_ = int(i);
        dragY_ = in.ty, dragTop_ = pickTop_;
        return Action::Redraw;
    }
    if (in.touching) {
        const int moved = int((dragY_ - in.ty) / kPickH);
        if (moved) pressedHit_ = -1;
        pickTop_ = std::clamp(dragTop_ + moved, 0, std::max(0, count - kPickRows));
        pick_ = std::clamp(pick_, pickTop_, pickTop_ + kPickRows - 1);
        return Action::Redraw;
    }
    if (in.touchEnded) {
        if (pressedHit_ < 0 || pickTop_ + pressedHit_ >= count) return Action::Redraw;
        pick_ = pickTop_ + pressedHit_;
        return pick();
    }
    if (in.down & BtnB) picking_ = false;
    else if (in.down & BtnA) return pick();
    else if (in.down & (BtnUp | BtnDown | BtnL | BtnR)) {
        const int step = in.down & (BtnL | BtnR) ? kPickRows : 1;
        pick_ = std::clamp(pick_ + (in.down & (BtnDown | BtnR) ? step : -step), 0, count - 1);
        pickTop_ = std::clamp(pickTop_, std::max(0, pick_ - kPickRows + 1), pick_);
    } else {
        return in.redraw ? Action::Redraw : Action::None;
    }
    return Action::Redraw;
}

void DetailsScreen::drawPicker(NVGcontext* vg) {
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, theme::shade(0.6f));
    nvgFill(vg);
    hits_.clear();
    ui::clearHints();
    const float x = 290, w = 700, y0 = 118;
    ui::fillRound(vg, x, 40, w, y0 - 40 + kPickRows * kPickH + 20, 24, theme::panel());
    ui::text(vg, x + 28, 80, "Which homebrew does " + entry_.name + " open?", 24, theme::kBold, theme::white(), NVG_ALIGN_LEFT, w - 56);
    for (int i = pickTop_; i < std::min(pickTop_ + kPickRows, int(homebrew_.size()) + 1); ++i) {
        const float y = y0 + float(i - pickTop_) * kPickH, high = kPickH - 8;
        const bool none = i == 0;
        ui::fillRound(vg, x + 20, y, w - 40, high, 14, theme::card());
        ui::text(vg, x + 40, y + high * 0.34f, none ? (entry_.nroPath.empty() ? "Not known" : "What it says itself") : homebrew_[size_t(i) - 1].second, 18, theme::kSemiBold,
                 theme::white(), NVG_ALIGN_LEFT, w - 80);
        ui::text(vg, x + 40, y + high * 0.72f, none ? (entry_.nroPath.empty() ? "Always start it as it is installed" : entry_.nroPath) : homebrew_[size_t(i) - 1].first, 14,
                 theme::kRegular, theme::muted(), NVG_ALIGN_LEFT, w - 80);
        hits_.push_back({Item::Opens, x + 20, y, w - 40, high});
        if (i == pick_) ui::focusRing(vg, x + 20, y, w - 40, high, 14);
    }
    ui::drawHint(vg, theme::kRight, "A", "Pick");
    ui::drawHintLeft(vg, theme::kMargin, "B", "Back");
}

DetailsScreen::Action DetailsScreen::handle(const Input& in, uint64_t) {
    if (in.down & BtnPlus) return Action::Exit;
    Action result = in.redraw ? Action::Redraw : Action::None;
    if (in.down && !status_.empty()) {
        status_.clear();
        result = Action::Redraw;
    }

    if (picking_) return handlePicker(in);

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
    if ((in.down & BtnY) && opts_.changesStart()) {  // back to the normal settings
        opts_.args.clear();
        opts_.cores = opts_.addressSpace = 0;
        return changed();
    }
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
    const std::string why = blocker(0, 0);
    float y = kListY;
    for (size_t ri = 1; ri < r.size(); ++ri, y += pitch) {
        const Item item = r[ri][0];
        std::string name, note, value;
        ui::Symbol symbol = ui::Symbol::Gear;
        bool isSwitch = false, on = false;
        switch (item) {
            case Item::Args:
                symbol = ui::Symbol::Pencil, name = "Arguments";
                note = !opts_.args.empty() ? opts_.args : isGame() ? "None. Most games do not read them" : "None. For homebrew that asks for them";
                break;
            case Item::Forwarder:
                symbol = ui::Symbol::Forwarder, name = "Always start through its forwarder";
                note = opts_.viaForwarder && opts_.changesStart() ? "Not now: with other settings, HeliumNX starts the homebrew itself" : "With the settings of " + hexId(entry_.appId);
                isSwitch = true, on = opts_.viaForwarder;
                break;
            case Item::Opens:
                symbol = ui::Symbol::Forwarder, name = "The homebrew it opens";
                note = opens().empty() ? "Not known. Pick it here to use the settings below" : opens();
                break;
            case Item::Cores:
                symbol = ui::Symbol::Cpu, name = "CPU cores";
                value = opts_.cores ? std::to_string(opts_.cores) : isGame() ? "Its own" : "Normal (" + std::to_string(hostCores_) + ")";
                note = !why.empty() ? why : isGame() ? "4 shares a core with the system. A game may not start with it" : opts_.cores == 4 ? "Shares a core with the system: only for homebrew made for it" : "4 for homebrew that needs it";
                break;
            case Item::AddressSpace:
                symbol = ui::Symbol::Module, name = "Address space";
                value = opts_.addressSpace ? std::to_string(opts_.addressSpace) + "-bit" : isGame() ? "Its own" : "Normal (" + std::to_string(hostAs_) + "-bit)";
                note = !why.empty() ? why : isGame() ? "Few games need another one. A game may not start with it" : "39-bit for ports that ask for it";
                break;
            case Item::Name:
                symbol = ui::Symbol::Pencil, name = "Name";
                note = entry_.ownName.empty() ? "Give it another name, only in HeliumNX" : "Its own name: " + entry_.ownName + ". Leave it empty to get that back";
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

    if (picking_) return drawPicker(vg);
    const float right = ui::drawHint(vg, theme::kRight, "A", "Select");
    if (!status_.empty()) return ui::drawFooterNote(vg, theme::kMargin, status_, statusError_, right - theme::kMargin);
    const float next = ui::drawHintLeft(vg, theme::kMargin, "B", once_ ? "Cancel" : "Back");
    if (opts_.changesStart()) ui::drawHintLeft(vg, next, "Y", isGame() ? "Its own settings again" : "Normal settings again");
}

}  // namespace ltnx
