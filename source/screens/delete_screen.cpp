// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/delete_screen.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <utility>

#include "screens/console_pages.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr float kLeft = theme::kMargin, kRowW = 900, kRowH = 92, kRowsTop = 226, kGap = 14;
constexpr float kButtonY = 470, kButtonW = 290, kButtonH = 64;

ui::Rect rowRect(int i) { return {kLeft, kRowsTop + float(i) * (kRowH + kGap), kRowW, kRowH}; }
ui::Rect buttonRect(int i) { return {kLeft + float(i) * (kButtonW + kGap), kButtonY, kButtonW, kButtonH}; }

std::string filesText(int n) { return std::to_string(n) + (n == 1 ? tr(" file") : tr(" files")); }

}  // namespace

void DeleteScreen::open(const AppEntry& e) {
    if (busy()) return;  // shows how far that is
    entry_ = e;
    folder_ = fs::homebrewFolder(e.nroPath);
    nroBytes_ = uint64_t(std::max(0L, fs::fileSize(e.nroPath)));
    step_ = Step::Choose;
    focus_ = 0, shown_ = -1;
    withFolder_ = touch_ = false;
    facts_ = {};
    looked_ = folder_.empty();
    if (looked_) return;
    stop_ = true;
    task_.wait(5000);  // the look from before gives up now
    if (!task_.done()) return void(looked_ = true);
    stop_ = false;
    task_.start([this, folder = folder_, nro = e.nroPath] {
        p_.setupWorkerThread(1);
        fs::FolderFacts f = fs::lookInFolder(folder, nro, stop_);
        const std::lock_guard lock(mutex_);
        found_ = std::move(f);
    });
}

DeleteScreen::Action DeleteScreen::poll(bool& finished, std::string& text, bool& ok) {
    finished = false;
    if (looking()) {
        if (!task_.done()) return Action::None;
        const std::lock_guard lock(mutex_);
        facts_ = std::exchange(found_, {});
        looked_ = true;
        return Action::Redraw;
    }
    if (!busy()) return Action::None;
    if (task_.done()) {
        step_ = Step::Choose;
        p_.keepAwake(false);
        finished = true, ok = result_;
        text = ok ? entry_.name + tr(" is deleted.") : tr("Not everything could be deleted. Try it again.");
        return Action::Redraw;
    }
    return std::exchange(shown_, gone_.load()) == gone_.load() ? Action::None : Action::Redraw;
}

void DeleteScreen::start() {
    stop_ = true;  // only the app goes, and the look is still on its way
    task_.wait(5000);
    gone_ = 0, result_ = false;
    p_.keepAwake(true);
    if (task_.start([this, nro = entry_.nroPath, folder = withFolder_] {
            p_.setupWorkerThread(1);
            result_ = fs::deleteHomebrew(nro, folder, gone_);
        }))
        step_ = Step::Busy;
    else p_.keepAwake(false);
}

DeleteScreen::Action DeleteScreen::choose(int i) {
    if (step_ == Step::Choose) {
        withFolder_ = i == 1;
        step_ = Step::Sure;
        focus_ = 0;  // Cancel
        return Action::Redraw;
    }
    if (i == 0) {
        step_ = Step::Choose;
        focus_ = withFolder_ ? 1 : 0;
        return Action::Redraw;
    }
    start();
    return Action::Redraw;
}

DeleteScreen::Action DeleteScreen::handle(const Input& in) {
    if (busy()) return in.redraw ? Action::Redraw : Action::None;
    const bool sure = step_ == Step::Sure;
    if (in.down & BtnB) {
        if (sure) return choose(0);
        stop_ = true;
        return Action::Done;
    }
    if (in.touchBegan) touch_ = true;
    if (in.touchEnded && std::exchange(touch_, false)) {
        for (int i = 0; i < (sure ? 2 : rows()); ++i)
            if ((sure ? buttonRect(i) : rowRect(i)).has(in.tx, in.ty)) return choose(i);
        return Action::None;
    }
    if (in.down & BtnA) return choose(focus_);
    const uint64_t back = sure ? BtnLeft : BtnUp, on = sure ? BtnRight : BtnDown;
    if (in.down & (back | on)) {
        const int to = std::clamp(focus_ + ((in.down & on) ? 1 : -1), 0, (sure ? 2 : rows()) - 1);
        if (to != std::exchange(focus_, to)) return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

std::string DeleteScreen::aboutFolder() const { return folder_ + ", " + sizeText(facts_.bytes) + tr(" in ") + filesText(facts_.files); }

void DeleteScreen::draw(NVGcontext* vg, uint64_t now) const {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    if (step_ == Step::Busy) drawBusy(vg);
    else if (step_ == Step::Sure) drawSure(vg);
    else drawChoose(vg);
}

void DeleteScreen::drawChoose(NVGcontext* vg) const {
    ui::text(vg, kLeft, 116, tr("Space and delete"), 44, theme::kBold, theme::white());
    ui::text(vg, kLeft, 168, entry_.name, 21, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, kRowW);
    const std::pair<const char*, std::string> kRows[] = {{tr("Delete only the app"), entry_.nroPath + ", " + sizeText(nroBytes_)}, {tr("Delete the app and its folder"), aboutFolder()}};
    for (int i = 0; i < rows(); ++i) {
        const ui::Rect r = rowRect(i);
        ui::fillRound(vg, r.x, r.y, r.w, r.h, 18, theme::card());
        ui::text(vg, r.x + 28, r.y + 34, kRows[i].first, 23, theme::kBold, theme::white());
        ui::text(vg, r.x + 28, r.y + 64, kRows[i].second, 17, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, r.w - 56);
        if (focus_ == i) ui::focusRing(vg, r.x, r.y, r.w, r.h, 18);
    }
    const float y = kRowsTop + float(rows()) * (kRowH + kGap) + 26;
    const char* note = !looked_ ? tr("Looking in its folder\xE2\x80\xA6")
                     : folder_.empty() ? tr("It is not in a folder of its own.")
                     : facts_.own ? tr("Its folder cannot be deleted: HeliumNX is in it too.")
                     : !facts_.known ? tr("Its folder cannot be deleted: not all of it could be read.")
                                     : tr("Nothing goes before you confirm it on the next page.");
    ui::text(vg, kLeft, y, note, 18, theme::kMedium, theme::muted());
    ui::drawHintLeft(vg, kLeft, "B", tr("Back"));
    ui::drawHint(vg, theme::kRight, "A", tr("Next"));
}

void DeleteScreen::drawSure(NVGcontext* vg) const {
    ui::text(vg, kLeft, 116, withFolder_ ? tr("Delete this whole folder?") : tr("Delete this app?"), 44, theme::kBold, theme::white());
    ui::text(vg, kLeft, 168, entry_.name, 21, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, kRowW);
    ui::fillRound(vg, kLeft, 212, kRowW, 74, 18, theme::card());
    ui::text(vg, kLeft + 28, 249, withFolder_ ? aboutFolder() : entry_.nroPath + ", " + sizeText(nroBytes_), 21, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, kRowW - 56);
    float y = 322;
    const auto line = [&](const std::string& s, NVGcolor c) {
        ui::text(vg, kLeft, y, s, 20, theme::kMedium, c, NVG_ALIGN_LEFT, 1160);
        y += 34;
    };
    line(withFolder_ ? tr("Everything in it goes, also its game files, saves and settings. There is no way back.") : tr("There is no way back. Its folder with files and saves stays."), theme::warning());
    if (withFolder_ && !facts_.apps.empty()) {
        std::string also = tr("Other apps in it go too: ");
        const size_t most = std::min<size_t>(3, facts_.apps.size());
        for (size_t i = 0; i < most; ++i) also += (i ? ", " : "") + facts_.apps[i];
        if (facts_.apps.size() > most) also += tr(" and ") + std::to_string(facts_.apps.size() - most) + tr(" more");
        line(also + ".", theme::warning());
    }
    if (!entry_.forwarders.empty()) line(tr("Its forwarder on the HOME Menu stays. You can delete that one as a game afterwards."), theme::muted());
    const char* const kButtons[] = {tr("Cancel"), tr("Delete")};
    for (int i = 0; i < 2; ++i) {
        const ui::Rect r = buttonRect(i);
        ui::fillRound(vg, r.x, r.y, r.w, r.h, 18, i ? theme::warning() : theme::card());
        ui::text(vg, r.x + r.w / 2, r.y + r.h / 2, kButtons[i], 21, theme::kBold, i ? theme::ink() : theme::white(), NVG_ALIGN_CENTER);
        if (focus_ == i) ui::focusRing(vg, r.x, r.y, r.w, r.h, 18);
    }
    ui::drawHintLeft(vg, kLeft, "B", tr("Back"));
    ui::drawHint(vg, theme::kRight, "A", focus_ ? tr("Delete") : tr("Cancel"));
}

void DeleteScreen::drawBusy(NVGcontext* vg) const {
    ui::text(vg, kLeft, 116, tr("Deleting\xE2\x80\xA6"), 44, theme::kBold, theme::white());
    ui::text(vg, kLeft, 168, entry_.name, 21, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, kRowW);
    const int all = withFolder_ ? std::max(1, facts_.files) : 1, done = std::min(all, gone_.load());
    ui::fillRound(vg, kLeft, 250, kRowW, 12, 6, theme::card());
    if (done) ui::fillRound(vg, kLeft, 250, std::max(12.0f, kRowW * float(done) / float(all)), 12, 6, theme::white());
    ui::text(vg, kLeft, 296, std::to_string(done) + tr(" of ") + filesText(all) + tr(". Keep the Switch on."), 20, theme::kMedium, theme::muted());
}

}  // namespace ltnx
