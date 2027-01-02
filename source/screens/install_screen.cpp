// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/install_screen.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <utility>

#include "core/log.hpp"
#include "screens/console_pages.hpp"
#include "screens/phone_screen.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"

namespace ltnx {
namespace {

constexpr float kLeft = theme::kMargin, kCardW = 380, kCardH = 230, kCardGap = 24, kCardsY = 230;
constexpr float kWhereY = kCardsY + kCardH + 32, kWhereH = 66, kWhereW = kCardW * 2 + kCardGap;
constexpr float kListW = kPhoneCodeX - kLeft - 50;
constexpr int kShown = 5;

ui::Rect cardAt(int i) { return i < 2 ? ui::Rect {kLeft + float(i) * (kCardW + kCardGap), kCardsY, kCardW, kCardH} : ui::Rect {kLeft, kWhereY, kWhereW, kWhereH}; }

std::string stateText(const InstallItem& i) {
    using S = InstallItem::State;
    switch (i.state) {
        case S::Receiving: return i.total ? std::to_string(std::min<uint64_t>(100, i.done * 100 / i.total)) + tr("% of ") + sizeText(i.total) : sizeText(i.done);
        case S::Finishing: return tr("Almost done\xE2\x80\xA6");
        case S::Done: return i.text.empty() ? tr("Installed") : tr("Installed. ") + i.text;
        default: return i.text;
    }
}

}  // namespace

ui::Rect wayCard(int i) { return cardAt(i); }

void drawWayCard(NVGcontext* vg, int i, ui::Symbol symbol, const char* name, const std::string& about, bool on) {
    const ui::Rect r = cardAt(i);
    ui::fillRound(vg, r.x, r.y, r.w, r.h, 20, on ? theme::white() : theme::card());
    ui::drawSymbol(vg, symbol, r.x + 50, r.y + 56, 46, on ? theme::ink() : theme::white());
    ui::text(vg, r.x + 28, r.y + 122, name, 27, theme::kBold, on ? theme::ink() : theme::white());
    nvgFontFace(vg, theme::kMedium);
    nvgFontSize(vg, 18);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    nvgFillColor(vg, on ? theme::ink() : theme::muted());
    nvgTextBox(vg, r.x + 28, r.y + 150, r.w - 56, about.c_str(), nullptr);
}

void InstallScreen::readSpace() {
    sd_ = console().sdSpace(), console_ = console().consoleSpace();
    const StorageSpace& s = toSd_ ? sd_ : console_;
    installer_.setSpace(s.free, s.total);
}

void InstallScreen::setTarget(bool toSd) {
    if (toSd ? !sd_.total : !console_.total) return;
    toSd_ = toSd;
    readSpace();
}

void InstallScreen::open() {
    way_ = Way::None;
    row_ = 0;
    items_.clear();
    readSpace();
    if (!sd_.total && console_.total) setTarget(false);
}

void InstallScreen::begin(Way way) {
    way_ = way;
    stopAsked_ = false;
    items_.clear();
    openGame_ = p_.runningApp();
    const uint64_t own = p_.processShape().programId;
    installer_.start([this, own](std::string& error) {
        return p_.openInstall(toSd_, [this, own](uint64_t game) { return game == own || game == openGame_; }, error);
    }, [this] { p_.setupWorkerThread(0); });
    if (way == Way::Usb) usb_.set(true);
    else {
        p_.keepRunning(true), p_.keepAwake(true);
        PhoneJob job;
        job.kind = PhoneJob::Kind::Install;
        job.nsp = &upload_;
        code_.clear();
        page_.start(std::move(job), [this] { p_.setupWorkerThread(1); });
    }
    LOG("install: open, over %s", way == Way::Usb ? "USB" : "Wi-Fi");
}

void InstallScreen::end() {
    if (way_ == Way::None) return;
    installer_.stop();  // first, so that nothing waits for it
    if (way_ == Way::Usb) usb_.set(false);
    else {
        page_.stop();
        p_.keepRunning(false), p_.keepAwake(false);
    }
    way_ = Way::None;
    stopAsked_ = false;
    LOG("install: closed");
}

void InstallScreen::rest() {
    if (way_ == Way::Usb) usb_.set(false);
    else if (way_ == Way::Wifi) page_.rest(), p_.keepAwake(false);
}

void InstallScreen::wake() {
    if (way_ == Way::Usb) usb_.set(true);
    else if (way_ == Way::Wifi) page_.wake(), p_.keepAwake(true);
}

void InstallScreen::close() { end(); }

bool InstallScreen::takeInstalled() {
    const uint32_t n = installer_.installed();
    if (installer_.busy()) return false;
    return std::exchange(installed_, n) != n;
}

bool InstallScreen::poll(uint64_t now, const std::string& ip) {
    if (way_ == Way::None) return false;
    openGame_ = p_.runningApp();
    bool changed = way_ == Way::Usb ? usb_.poll(now) : code_.set(page_.url(ip), !ip.empty());
    if (const uint32_t n = installer_.changes(); n != seen_) {
        seen_ = n;
        items_ = installer_.items();
        if (!installer_.busy()) readSpace(), stopAsked_ = false;
        changed = true;
    }
    return changed;
}

InstallScreen::Action InstallScreen::choose(int item) {
    row_ = item;
    if (item == 2) setTarget(!toSd_);
    else begin(item == 0 ? Way::Wifi : Way::Usb);
    return Action::Redraw;
}

InstallScreen::Action InstallScreen::handle(const Input& in) {
    if (way_ != Way::None) {
        if (in.down & BtnB) {
            if (busy() && !stopAsked_) stopAsked_ = true;
            else end();
            return Action::Redraw;
        }
        if (stopAsked_ && in.down) {
            stopAsked_ = false;
            return Action::Redraw;
        }
        return in.redraw ? Action::Redraw : Action::None;
    }
    if (in.down & BtnB) return Action::Done;
    if (in.touchBegan) touch_ = true;
    if (in.touchEnded && std::exchange(touch_, false)) {
        for (int i = 0; i < 3; ++i)
            if (cardAt(i).has(in.tx, in.ty)) return choose(i);
        return Action::None;
    }
    if (in.down & BtnA) return choose(row_);
    if (in.down & (BtnLeft | BtnRight)) {
        if (row_ == 2) return choose(2);
        row_ = (in.down & BtnRight) ? 1 : 0;
        return Action::Redraw;
    }
    if (in.down & BtnDown) {
        row_ = 2;
        return Action::Redraw;
    }
    if (in.down & BtnUp) {
        if (row_ == 2) row_ = 0;
        return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

void InstallScreen::draw(NVGcontext* vg, uint64_t now) {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    if (way_ == Way::None) return drawMenu(vg);
    const bool wifi = way_ == Way::Wifi;
    const std::string where = trf("Goes to the {0}, {1} free.", tr(toSd_ ? "SD card" : "console's memory"), sizeText(toSd_ ? sd_.free : console_.free));
    if (items_.empty()) {
        const float y = drawPhoneText(vg, wifi ? tr("Install over Wi-Fi") : tr("Install over USB"), where,
            wifi ? std::vector<std::string> {tr("Put your phone or PC on the same network as the Switch."), tr("Scan the code, or type the address in the browser."), tr("Drop your NSP or NSZ files on the page, or choose them there."), tr("They are installed one after another.")}
                 : std::vector<std::string> {tr("Connect the Switch to your PC with a USB cable."), tr("Open the drive \"Install NSP here\" of the Nintendo Switch."), tr("Copy your NSP or NSZ files to it, as many as you like.")});
        ui::text(vg, kLeft, y, wifi ? tr("Only while this page is open.") : tr("The drive is only there while this page is open."), 18, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, kListW);
    } else {
        drawPhoneText(vg, wifi ? tr("Install over Wi-Fi") : tr("Install over USB"), where, {});
        drawList(vg);
    }
    if (wifi) code_.draw(vg, kPhoneCodeX, kPhoneCodeY, tr("Connect it to Wi-Fi first."));
    else drawUsb(vg);
    const float left = ui::drawHintLeft(vg, kLeft, "B", stopAsked_ ? tr("Confirm stop") : busy() ? tr("Stop") : tr("Back"));
    if (stopAsked_) ui::text(vg, left + 8, ui::kFooterCy, tr("What is not complete yet is removed."), 18, theme::kMedium, theme::warning());
}

void InstallScreen::drawMenu(NVGcontext* vg) {
    ui::text(vg, kLeft, 116, tr("NSP Installer"), 44, theme::kBold, theme::white());
    ui::text(vg, kLeft, 168, tr("Games, updates and DLC from your PC or phone."), 21, theme::kMedium, theme::muted());
    const struct { ui::Symbol symbol; const char *name, *about; } ways[] = {
        {ui::Symbol::Wifi, tr("Over Wi-Fi"), tr("A page for your phone or PC. Drop the files on it.")},
        {ui::Symbol::Usb, tr("USB cable"), tr("A drive on your PC. Copy the files to it.")}};
    for (int i = 0; i < 2; ++i) drawWayCard(vg, i, ways[i].symbol, ways[i].name, ways[i].about, false);
    const ui::Rect r = cardAt(2);
    ui::fillRound(vg, r.x, r.y, r.w, r.h, 18, theme::card());
    ui::text(vg, r.x + 28, r.y + r.h / 2, tr("Install to"), 20, theme::kSemiBold, theme::white());
    const StorageSpace& s = toSd_ ? sd_ : console_;
    ui::drawChoice(vg, r.x + r.w - 24, r.y + r.h / 2, std::string(tr(toSd_ ? "SD card" : "Console memory")) + (s.total ? trf(", {0} free", sizeText(s.free)) : std::string()), 480);
    const ui::Rect f = cardAt(row_);
    ui::focusRing(vg, f.x, f.y, f.w, f.h, row_ == 2 ? 18 : 20);
    ui::drawHintLeft(vg, kLeft, "B", tr("Back"));
    ui::drawHint(vg, theme::kRight, "A", row_ == 2 ? tr("Change") : tr("Open"));
}

void InstallScreen::drawList(NVGcontext* vg) const {
    using S = InstallItem::State;
    float y = 214;
    const int n = int(items_.size()), first = std::max(0, n - kShown);
    for (int i = n - 1; i >= first; --i, y += 82) {  // the newest on top
        const InstallItem& item = items_[size_t(i)];
        const bool working = item.state == S::Receiving || item.state == S::Finishing;
        ui::fillRound(vg, kLeft, y, kListW, 74, 16, theme::card());
        ui::drawSymbol(vg, item.state == S::Done ? ui::Symbol::Check : item.state == S::Failed ? ui::Symbol::Cross : ui::Symbol::Download, kLeft + 34, y + 37, 26,
                       item.state == S::Failed ? theme::warning() : theme::white());
        ui::text(vg, kLeft + 66, y + 25, item.name, 19, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, kListW - 90);
        ui::text(vg, kLeft + 66, y + 49, stateText(item), 16, theme::kMedium, item.state == S::Failed ? theme::warning() : theme::muted(), NVG_ALIGN_LEFT, kListW - 90);
        if (!working) continue;
        const float w = kListW - 90, part = item.total ? float(double(std::min(item.done, item.total)) / double(item.total)) : 0;
        ui::fillRound(vg, kLeft + 66, y + 62, w, 5, 2.5f, theme::white(0.2f));
        if (part > 0) ui::fillRound(vg, kLeft + 66, y + 62, std::max(5.0f, w * part), 5, 2.5f, theme::white());
    }
    if (first > 0) ui::text(vg, kLeft, y + 10, trf("and {0} before", std::to_string(first)), 16, theme::kMedium, theme::muted());
}

void InstallScreen::drawUsb(NVGcontext* vg) const {
    constexpr float side = ui::PhoneCode::kSide, middle = kPhoneCodeX + side / 2;
    ui::fillRound(vg, kPhoneCodeX, kPhoneCodeY, side, side, 20, theme::card());
    ui::drawSymbol(vg, ui::Symbol::Usb, middle, kPhoneCodeY + 118, 104, usb_.connected() ? theme::white() : theme::white(0.5f));
    const bool on = usb_.on();
    ui::text(vg, middle, kPhoneCodeY + 218, !on ? tr("USB is not free") : busy() ? tr("Installing") : usb_.connected() ? tr("Connected") : tr("Plug in the USB cable"), 22, theme::kSemiBold, theme::white(), NVG_ALIGN_CENTER, side - 30);
    if (!on) ui::text(vg, middle, kPhoneCodeY + 252, usb_.text(), 16, theme::kMedium, theme::warning(), NVG_ALIGN_CENTER, side - 30);
    else if (usb_.connected()) ui::text(vg, middle, kPhoneCodeY + 252, tr("Leave the cable in"), 17, theme::kMedium, theme::muted(), NVG_ALIGN_CENTER, side - 30);
}

}  // namespace ltnx
