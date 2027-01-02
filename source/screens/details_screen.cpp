// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/details_screen.hpp"
#include "core/i18n.hpp"

#include <nanovg.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>

#include "screens/console_pages.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/anim.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr float kCoverX = theme::kMargin, kCoverY = 112, kCoverWide = 300, kCoverHigh = 450;
constexpr float kLeft = 412, kWidth = theme::kRight - kLeft;
constexpr float kButtonsY = 140, kModesY = 250, kModeH = 104, kGap = 12, kRowH = 60, kRowPitch = 68, kButtonH = 52;
constexpr float kPanelX = 290, kPanelY = 86, kPanelW = 700;  // the Custom panel
constexpr size_t kMaxArgs = 400;

std::string hexId(uint64_t id) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016" PRIX64, id);
    return buf;
}

// Text over as many lines as it needs, from the top.
void paragraph(NVGcontext* vg, float x, float y, float w, const std::string& s, float size, NVGcolor color) {
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, size);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    nvgTextLineHeight(vg, 1.25f);
    nvgFillColor(vg, color);
    nvgTextBox(vg, x, y, w, s.c_str(), nullptr);
}

void dimPage(NVGcontext* vg) {
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, theme::shade(0.6f));
    nvgFill(vg);
}

}  // namespace

void DetailsScreen::open(const AppEntry& e, const LaunchOptions& saved, bool pinned) {
    entry_ = e;
    opts_ = saved;
    pinned_ = pinned;
    row_ = col_ = 0;
    panel_ = Panel::None;
    status_.clear();
}

std::string DetailsScreen::blocker(int cores, int addressSpace) const {
    if (isGame()) return p_.gameBlocker(entry_.appId, cores, addressSpace);
    if (!isHomebrew() && opens().empty()) return tr("Pick the homebrew it opens first.");
    return blocker_;
}

bool DetailsScreen::refused(const LaunchOptions& o) {
    if (!o.special()) return false;
    const std::string why = blocker(o.cores, o.addressSpace);
    if (!why.empty()) setStatus(why, true);
    return !why.empty();
}

void DetailsScreen::setStatus(std::string text, bool error) {
    status_ = std::move(text);
    statusError_ = error;
}

std::vector<DetailsScreen::Cell> DetailsScreen::modes() const {
    std::vector<Cell> m;
    m.push_back({Item::Mode, int(StartMode::Normal)});
    m.push_back({Item::Mode, int(StartMode::FullPower)});
    if (isHomebrew() && entry_.appId) m.push_back({Item::Mode, int(StartMode::Forwarder)});
    m.push_back({Item::Mode, int(StartMode::Custom)});
    return m;
}

DetailsScreen::Rows DetailsScreen::rows() const {
    Rows r;
    const auto row = [&r](std::vector<Cell> cells) { r.push_back(std::move(cells)); };
    if (panel_ == Panel::Delete) {
        row({Cell {Item::Keep}, Cell {Item::Delete}});
        return r;
    }
    if (panel_ == Panel::Custom) {
        row({Cell {Item::Cores, 0}, Cell {Item::Cores, 3}, Cell {Item::Cores, 4}});
        row({Cell {Item::AddressSpace, 0}, Cell {Item::AddressSpace, 39}, Cell {Item::AddressSpace, 36}, Cell {Item::AddressSpace, 32}});
        row({Cell {Item::Args}});
        row({Cell {Item::Always}, Cell {Item::OnlyOnce}});
        return r;
    }
    row({Cell {Item::Launch}, Cell {Item::Pin}});
    row(modes());
    if (!isHomebrew() && entry_.forwarder) row({Cell {Item::Opens}});
    for (size_t i = 0; i < entry_.forwarders.size(); ++i) row({Cell {Item::Forwarder, int(i)}});
    row({Cell {Item::Name}, Cell {Item::Look}, Cell {Item::Hidden}});
    return r;
}

DetailsScreen::Cell DetailsScreen::focused() const {
    const auto r = rows();
    const auto& row = r[std::min(size_t(row_), r.size() - 1)];
    return row[std::min(size_t(col_), row.size() - 1)];
}

void DetailsScreen::openPanel(Panel panel, int row, int col) {
    pageRow_ = row_, pageCol_ = col_;
    panel_ = panel, row_ = row, col_ = col;
}

void DetailsScreen::closePanel() {
    panel_ = Panel::None, row_ = pageRow_, col_ = pageCol_;
}

DetailsScreen::Action DetailsScreen::choose(StartMode mode, bool once) {
    if (mode == StartMode::Custom) {  // what is set now is where it begins
        draft_ = withStartMode(opts_, StartMode::Custom, entry_);
        openPanel(Panel::Custom, 0, draft_.cores == 4 ? 2 : draft_.cores == 3 ? 1 : 0);
        return Action::Redraw;
    }
    const LaunchOptions o = withStartMode(opts_, mode, entry_);
    if (refused(o)) return Action::Redraw;
    if (once) {
        once_ = o;
        return Action::LaunchOnce;
    }
    opts_ = o;
    setStatus(std::string(tr("Start uses \xE2\x80\x9C")) + startModeName(mode) + tr("\xE2\x80\x9D from now on."), false);
    return Action::OptionsChanged;
}

DetailsScreen::Action DetailsScreen::activate(Cell cell) {
    switch (cell.item) {
        case Item::Launch: return Action::Launch;
        case Item::Pin: return Action::TogglePin;
        case Item::Mode: return choose(StartMode(cell.value), false);
        case Item::Opens: {
            const auto at = std::find_if(homebrew_.begin(), homebrew_.end(), [&](const auto& h) { return h.first == opens(); });
            pick_ = at == homebrew_.end() ? 0 : int(at - homebrew_.begin()) + 1;
            pickTop_ = std::max(0, pick_ - 3);
            openPanel(Panel::Homebrew, row_, col_);
            break;
        }
        case Item::Forwarder:
            forwarder_ = entry_.forwarders[size_t(cell.value)].id;
            openPanel(Panel::Delete, 0, 0);
            break;
        case Item::Name: {
            std::string text;
            if (!p_.keyboard(tr("Name in HeliumNX (empty: its own name)"), entry_.name, 64, text)) break;
            text.erase(0, text.find_first_not_of(' '));
            text.erase(text.find_last_not_of(' ') + 1);
            newName_ = text == entry_.realName() ? std::string() : text;
            return Action::Rename;
        }
        case Item::Look: return Action::Look;
        case Item::Hidden: return Action::ToggleHidden;
        case Item::Cores:
        case Item::AddressSpace: {
            LaunchOptions o = draft_;
            (cell.item == Item::Cores ? o.cores : o.addressSpace) = cell.value;
            if (cell.value == 0 || !refused(o)) draft_ = o;
            break;
        }
        case Item::Args:
            if (std::string text; p_.keyboard(tr("Arguments for ") + entry_.name, draft_.args, kMaxArgs, text)) draft_.args = text;
            break;
        case Item::Always:
            closePanel();
            opts_ = draft_;
            setStatus(std::string(tr("Start uses \xE2\x80\x9C")) + startModeName(startModeOf(opts_, entry_)) + tr("\xE2\x80\x9D from now on."), false);
            return Action::OptionsChanged;
        case Item::OnlyOnce:
            closePanel();
            once_ = draft_;
            return Action::LaunchOnce;
        case Item::Keep: closePanel(); break;
        case Item::Delete: closePanel(); return Action::DeleteForwarder;
    }
    return Action::Redraw;
}

// The list of homebrew, over the page.
DetailsScreen::Action DetailsScreen::handlePicker(const Input& in) {
    const int count = int(homebrew_.size()) + 1;
    auto pick = [&] {
        closePanel();
        opts_.nro = pick_ > 0 ? homebrew_[size_t(pick_) - 1].first : std::string();
        if (opts_.nro == entry_.nroPath) opts_.nro.clear();  // it says so itself
        return Action::OptionsChanged;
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
    if (in.down & BtnB) closePanel();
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
    ui::text(vg, x + 28, 80, tr("Which homebrew does ") + entry_.name + tr(" open?"), 24, theme::kBold, theme::white(), NVG_ALIGN_LEFT, w - 56);
    for (int i = pickTop_; i < std::min(pickTop_ + kPickRows, int(homebrew_.size()) + 1); ++i) {
        const float y = y0 + float(i - pickTop_) * kPickH, high = kPickH - 8;
        const bool none = i == 0;
        ui::fillRound(vg, x + 20, y, w - 40, high, 14, theme::card());
        ui::text(vg, x + 40, y + high * 0.34f, none ? (entry_.nroPath.empty() ? tr("Not known") : tr("What it says itself")) : homebrew_[size_t(i) - 1].second, 18, theme::kSemiBold,
                 theme::white(), NVG_ALIGN_LEFT, w - 80);
        ui::text(vg, x + 40, y + high * 0.72f, none ? (entry_.nroPath.empty() ? tr("Always start it as it is installed") : entry_.nroPath) : homebrew_[size_t(i) - 1].first, 14,
                 theme::kRegular, theme::muted(), NVG_ALIGN_LEFT, w - 80);
        hits_.push_back({{Item::Opens}, x + 20, y, w - 40, high});
        if (i == pick_) ui::focusRing(vg, x + 20, y, w - 40, high, 14);
    }
    ui::drawHint(vg, theme::kRight, "A", tr("Pick"));
    ui::drawHintLeft(vg, theme::kMargin, "B", tr("Back"));
}

DetailsScreen::Action DetailsScreen::handle(const Input& in, uint64_t) {
    Action result = in.redraw ? Action::Redraw : Action::None;
    if (in.down && !status_.empty()) {
        status_.clear();
        result = Action::Redraw;
    }

    if (panel_ == Panel::Homebrew) return handlePicker(in);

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
        if (pressedHit_ >= 0 && size_t(pressedHit_) < hits_.size()) {
            const Hit h = hits_[size_t(pressedHit_)];
            if (in.tx >= h.x && in.tx < h.x + h.w && in.ty >= h.y && in.ty < h.y + h.h) {
                const auto r = rows();  // move focus there too
                for (size_t ri = 0; ri < r.size(); ++ri)
                    for (size_t ci = 0; ci < r[ri].size(); ++ci)
                        if (r[ri][ci] == h.cell) {
                            row_ = int(ri), col_ = int(ci);
                            return activate(h.cell);
                        }
            }
        }
        return Action::Redraw;
    }
    if (touchActive_) return result;

    if (in.down & BtnB) {
        if (panel_ == Panel::None) return Action::Back;
        closePanel();
        return Action::Redraw;
    }
    const auto r = rows();
    row_ = std::min(row_, int(r.size()) - 1);  // a row can go away
    col_ = std::min(col_, int(r[size_t(row_)].size()) - 1);
    const Cell now = focused();
    if (panel_ == Panel::Custom && (in.down & BtnY)) {
        draft_.args.clear();
        draft_.cores = draft_.addressSpace = 0;
        return Action::Redraw;
    }
    if (in.down & BtnX) {
        if (panel_ == Panel::Custom) return activate({Item::OnlyOnce});
        if (now.item == Item::Mode) return choose(StartMode(now.value), true);
    }
    if (in.down & BtnA) return activate(now);
    if (in.down & (BtnUp | BtnDown)) {
        const int before = row_;
        row_ = std::clamp(row_ + ((in.down & BtnDown) ? 1 : -1), 0, int(r.size()) - 1);
        const auto& row = r[size_t(row_)];
        col_ = std::min(col_, int(row.size()) - 1);
        if (row_ != before)  // on what is set now
            for (size_t i = 0; i < row.size(); ++i) {
                const Cell& c = row[i];
                if ((c.item == Item::Mode && c.value == int(startModeOf(opts_, entry_))) || (c.item == Item::Cores && c.value == draft_.cores) ||
                    (c.item == Item::AddressSpace && c.value == draft_.addressSpace)) col_ = int(i);
            }
        return Action::Redraw;
    }
    if (in.down & (BtnLeft | BtnRight)) {
        col_ = std::clamp(col_ + ((in.down & BtnRight) ? 1 : -1), 0, int(r[size_t(row_)].size()) - 1);
        return Action::Redraw;
    }
    return result;
}

void DetailsScreen::place(NVGcontext* vg, Cell cell, float x, float y, float w, float h, float r) {
    hits_.push_back({cell, x, y, w, h});
    if (cell == focused()) ui::focusRing(vg, x, y, w, h, r);
}

void DetailsScreen::drawButton(NVGcontext* vg, Cell cell, const std::string& label, float x, float y, float w, bool on, bool danger) {
    ui::fillRound(vg, x, y, w, kButtonH, 14, on ? theme::white() : danger ? theme::danger() : panel_ == Panel::None ? theme::card() : theme::soft());
    ui::text(vg, x + w / 2, y + kButtonH / 2, label, 18, theme::kSemiBold, on ? theme::ink() : theme::white(), NVG_ALIGN_CENTER, w - 20);
    place(vg, cell, x, y, w, kButtonH, 14);
}

std::string DetailsScreen::about(StartMode mode) const {
    switch (mode) {
        case StartMode::Normal: return isGame() ? tr("As the game is made") : isHomebrew() ? tr("For most homebrew") : tr("As it is installed");
        case StartMode::FullPower: return isGame() ? tr("4 cores, its own address space. Some games refuse it") : tr("4 cores, 39-bit. For game ports");
        case StartMode::Forwarder: return tr("Like its icon on the HOME Menu");
        case StartMode::Custom: break;
    }
    if (startModeOf(opts_, entry_) != StartMode::Custom) return tr("Pick cores, address space and arguments");
    std::string s;
    if (opts_.cores) s = std::to_string(opts_.cores) + tr(" cores");
    if (opts_.addressSpace) s += (s.empty() ? "" : ", ") + std::to_string(opts_.addressSpace) + tr("-bit");
    if (!opts_.args.empty()) s += s.empty() ? tr("With arguments") : tr(", with arguments");
    return s;
}

void DetailsScreen::drawModes(NVGcontext* vg, float y) {
    const auto cells = modes();
    const float w = (kWidth - kGap * float(cells.size() - 1)) / float(cells.size());
    float x = kLeft;
    for (const Cell& c : cells) {
        const StartMode mode = StartMode(c.value);
        const bool on = mode == startModeOf(opts_, entry_);
        ui::fillRound(vg, x, y, w, kModeH, 16, on ? theme::white() : theme::card());
        ui::text(vg, x + 16, y + 26, startModeName(mode), 19, theme::kSemiBold, on ? theme::ink() : theme::white(), NVG_ALIGN_LEFT, w - 56);
        paragraph(vg, x + 16, y + 44, w - 28, about(mode), 15, on ? nvgRGBA(0x14, 0x16, 0x1c, 190) : theme::muted());
        if (on) {
            ui::fillRound(vg, x + w - 38, y + 14, 24, 24, 12, theme::ink());
            ui::drawSymbol(vg, ui::Symbol::Check, x + w - 26, y + 26, 16, theme::white(), 3);
        }
        place(vg, c, x, y, w, kModeH, 16);
        x += w + kGap;
    }
}

float DetailsScreen::drawForwarders(NVGcontext* vg, float y, int shown) {
    const int n = int(entry_.forwarders.size());
    if (!n) return y;
    const Cell at = focused();
    const int focus = at.item == Item::Forwarder ? at.value : at.item == Item::Name || at.item == Item::Look || at.item == Item::Hidden ? n - 1 : 0;
    const int first = std::clamp(focus - shown + 1, 0, std::max(0, n - shown));
    std::string title = !isHomebrew() ? tr("On the HOME Menu") : n == 1 ? tr("On the HOME Menu: 1 forwarder") : tr("On the HOME Menu: ") + std::to_string(n) + tr(" forwarders");
    if (n > shown) title += ", " + std::to_string(first + 1) + tr(" to ") + std::to_string(first + shown) + tr(" shown");
    ui::text(vg, kLeft, y + 10, title, 17, theme::kSemiBold, theme::white(0.85f));
    y += 28;
    for (int i = first; i < std::min(n, first + shown); ++i, y += kRowPitch) {
        const Forwarder& f = entry_.forwarders[size_t(i)];
        const auto size = sizes_.find(f.id);
        ui::fillRound(vg, kLeft, y, kWidth, kRowH, 16, theme::card());
        ui::drawSymbol(vg, ui::Symbol::Forwarder, kLeft + 32, y + kRowH / 2, 24, theme::white());
        ui::text(vg, kLeft + 64, y + kRowH * 0.35f, f.name, 19, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, kWidth - 200);
        ui::text(vg, kLeft + 64, y + kRowH * 0.7f, hexId(f.id) + (size == sizes_.end() || !size->second ? "" : ", " + sizeText(size->second)), 15, theme::kRegular, theme::muted());
        ui::fillRound(vg, kLeft + kWidth - 106, y + 12, 90, 36, 12, theme::danger());
        ui::text(vg, kLeft + kWidth - 61, y + 30, tr("Delete"), 17, theme::kSemiBold, theme::white(), NVG_ALIGN_CENTER);
        place(vg, {Item::Forwarder, i}, kLeft, y, kWidth, kRowH, 16);
    }
    return y + 8;
}

void DetailsScreen::drawCustom(NVGcontext* vg) {
    dimPage(vg);
    hits_.clear();
    ui::clearHints();
    const float x = kPanelX + 32, w = kPanelW - 64;
    ui::fillRound(vg, kPanelX, kPanelY, kPanelW, 508, 28, theme::panel());
    ui::text(vg, x, kPanelY + 44, tr("Custom start"), 26, theme::kBold, theme::white());
    ui::text(vg, x, kPanelY + 76, isGame() ? tr("A game may not start with these. Its files stay as they are.") : tr("Only needed if the homebrew asks for it."), 16, theme::kMedium, theme::muted());
    const auto grid = rows();
    float y = kPanelY + 122;
    const auto choices = [&](const char* title, const std::vector<Cell>& cells, int value, const std::string& normal, const char* unit) {
        ui::text(vg, x, y, title, 17, theme::kSemiBold, theme::white(0.85f));
        const float cw = (w - 10 * float(cells.size() - 1)) / float(cells.size());
        for (size_t i = 0; i < cells.size(); ++i)
            drawButton(vg, cells[i], cells[i].value ? std::to_string(cells[i].value) + unit : normal, x + float(i) * (cw + 10), y + 16, cw, cells[i].value == value);
        y += 98;
    };
    const auto normal = [&](int host, const char* unit) { return isGame() ? std::string(tr("Its own")) : tr("Normal (") + std::to_string(host) + unit + ")"; };
    choices(tr("CPU cores"), grid[0], draft_.cores, normal(hostCores_, ""), "");
    choices(tr("Address space"), grid[1], draft_.addressSpace, normal(hostAs_, tr("-bit")), tr("-bit"));
    ui::text(vg, x, y, tr("Arguments"), 17, theme::kSemiBold, theme::white(0.85f));
    ui::fillRound(vg, x, y + 16, w, kButtonH, 14, theme::soft());
    const float hint = ui::textWidth(vg, tr("Type them"), 16, theme::kMedium);
    ui::text(vg, x + 18, y + 16 + kButtonH / 2, draft_.args.empty() ? tr("None") : draft_.args, 18, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, w - hint - 60);
    ui::text(vg, x + w - 18, y + 16 + kButtonH / 2, tr("Type them"), 16, theme::kMedium, theme::muted(), NVG_ALIGN_RIGHT);
    place(vg, {Item::Args}, x, y + 16, w, kButtonH, 14);
    y += 98;
    y += 2;
    drawButton(vg, {Item::Always}, tr("Always start like this"), x, y, (w - 10) / 2, true);
    drawButton(vg, {Item::OnlyOnce}, tr("Start it like this once"), x + (w + 10) / 2, y, (w - 10) / 2, false);
    const float right = ui::drawHint(vg, ui::drawHint(vg, theme::kRight, "A", tr("Select")), "X", tr("Only this once"));
    if (!status_.empty()) return ui::drawFooterNote(vg, theme::kMargin, status_, statusError_, right - theme::kMargin);
    ui::drawHintLeft(vg, ui::drawHintLeft(vg, theme::kMargin, "B", tr("Cancel")), "Y", tr("Reset"));
}

void DetailsScreen::drawDelete(NVGcontext* vg) {
    dimPage(vg);
    hits_.clear();
    ui::clearHints();
    std::string name = entry_.name;
    for (const Forwarder& f : entry_.forwarders)
        if (f.id == forwarder_) name = f.name;
    const float x = 340, y = 220, w = 600;
    ui::fillRound(vg, x, y, w, 236, 28, theme::panel());
    ui::text(vg, x + 32, y + 46, tr("Delete this forwarder?"), 26, theme::kBold, theme::white());
    paragraph(vg, x + 32, y + 76, w - 64, "\xE2\x80\x9C" + name + tr("\xE2\x80\x9D goes from the HOME Menu. The homebrew it opens and its files stay on the SD card."), 18, theme::muted());
    drawButton(vg, {Item::Keep}, tr("Keep it"), x + 32, y + 152, (w - 74) / 2, false);
    drawButton(vg, {Item::Delete}, tr("Delete"), x + 42 + (w - 74) / 2, y + 152, (w - 74) / 2, false, true);
    ui::drawHint(vg, theme::kRight, "A", tr("Select"));
    ui::drawHintLeft(vg, theme::kMargin, "B", tr("Back"));
}

ui::Rect DetailsScreen::modesArea() { return {kLeft - 14, kModesY - 42, kWidth + 28, kModeH + 56}; }

void DetailsScreen::draw(NVGcontext* vg, uint64_t now) {
    hits_.clear();
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    const ui::EnterScope enter(vg, 90);
    ui::drawCover(vg, icons_, p_, entry_, kCoverX, kCoverY, kCoverWide, kCoverHigh, 18);
    if (!playText_.empty())
        ui::text(vg, kCoverX + kCoverWide / 2, kCoverY + kCoverHigh + 30, playText_, 17, theme::kMedium, theme::white(0.85f), NVG_ALIGN_CENTER, kCoverWide);

    ui::text(vg, kLeft, 62, entry_.name, 40, theme::kBold, theme::white(), NVG_ALIGN_LEFT, kWidth);
    std::string by = ui::kindLabel(entry_);
    if (!entry_.author.empty()) by += tr(" by ") + entry_.author;
    if (!entry_.version.empty()) by += tr(", version ") + entry_.version;
    by += isHomebrew() ? ", " + entry_.nroPath : isGame() ? ", ID " + hexId(entry_.appId) : "";
    ui::text(vg, kLeft, 104, by, 17, theme::kMedium, theme::white(0.85f), NVG_ALIGN_LEFT, kWidth);

    const auto pill = [&](Cell cell, float x, const char* label, bool main) {
        const float w = ui::pill(vg, x, kButtonsY, label, main, false);
        place(vg, cell, x, kButtonsY, w, ui::kPillH, ui::kPillH / 2);
        return x + w + 14;
    };
    pill({Item::Pin}, pill({Item::Launch}, kLeft, tr("Start"), true), pinned_ ? tr("Remove from home") : tr("Keep on home"), false);

    ui::text(vg, kLeft, kModesY - 20, tr("How it starts"), 17, theme::kSemiBold, theme::white(0.85f));
    drawModes(vg, kModesY);
    float y = kModesY + kModeH + 20;
    const bool asks = !isHomebrew() && entry_.forwarder;
    if (asks) {
        ui::fillRound(vg, kLeft, y, kWidth, kRowH, 16, theme::card());
        ui::drawSymbol(vg, ui::Symbol::Module, kLeft + 32, y + kRowH / 2, 24, theme::white());
        ui::text(vg, kLeft + 64, y + kRowH * 0.35f, tr("The homebrew it opens"), 19, theme::kSemiBold, theme::white());
        ui::text(vg, kLeft + 64, y + kRowH * 0.7f, opens().empty() ? tr("Not known. Pick it here to use Full power or Custom") : opens(), 15, theme::kRegular, theme::muted(), NVG_ALIGN_LEFT, kWidth - 90);
        place(vg, {Item::Opens}, kLeft, y, kWidth, kRowH, 16);
        y += kRowPitch + 8;
    }
    y = drawForwarders(vg, y, asks ? 1 : 2);
    const float w = (kWidth - 2 * kGap) / 3;
    drawButton(vg, {Item::Name}, tr("Name"), kLeft, y, w, false);
    drawButton(vg, {Item::Look}, tr("Artwork and icon"), kLeft + w + kGap, y, w, false);
    drawButton(vg, {Item::Hidden}, hidden_ ? tr("Show in All apps") : tr("Hide from All apps"), kLeft + 2 * (w + kGap), y, w, false);

    if (panel_ == Panel::Homebrew) return drawPicker(vg);
    if (panel_ == Panel::Custom) return drawCustom(vg);
    if (panel_ == Panel::Delete) return drawDelete(vg);
    const Cell at = focused();
    const bool mode = at.item == Item::Mode, custom = mode && StartMode(at.value) == StartMode::Custom;
    float right = ui::drawHint(vg, theme::kRight, "A", at.item == Item::Forwarder ? tr("Delete") : mode && !custom ? tr("Always start like this") : tr("Select"));
    if (mode && !custom) right = ui::drawHint(vg, right, "X", tr("Only this once"));
    if (!status_.empty()) return ui::drawFooterNote(vg, theme::kMargin, status_, statusError_, right - theme::kMargin);
    ui::drawHintLeft(vg, theme::kMargin, "B", tr("Back"));
}

}  // namespace ltnx
