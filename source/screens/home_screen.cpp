// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/home_screen.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>

#include "core/fs.hpp"
#include "core/text.hpp"
#include "core/watch.hpp"
#include "screens/console_pages.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"

namespace ltnx {
namespace {

using ui::Symbol;
constexpr uint64_t kGrowMs = 220, kScrollMs = 280, kPanelMs = 240, kTabMs = 300, kHoldMs = 550;
constexpr int kPanelRows = 8;  // in the options panel
constexpr float kPanelPitch = ui::kRowPitch;
constexpr float kM = theme::kMargin;

// Cinema: covers along the bottom.
constexpr float kCoverSmall = 126, kCoverBig = 152, kCoverGap = 16, kCoverBottom = 644;
// Skyline.
constexpr float kIconSmall = 126, kIconBig = 164, kIconGap = 20, kIconTop = 90;
constexpr float kCardsY = 530, kCardH = 118;
// Library: a grid of covers right of a rail.
constexpr float kRailW = 96, kGridX = 132, kGridTop = 102, kGridBottom = 654;
constexpr int kCols = 6;
constexpr float kGridW = 158, kGridH = 237, kGridPitchX = (theme::kRight - kGridX - kGridW) / (kCols - 1), kGridPitchY = 265;
// Stage.
constexpr float kBigW = 880, kBigH = 404, kSideScale = 0.85f, kCardPitch = 840, kCardCy = 302;
constexpr float kStripY = 548, kStripSize = 72, kStripGap = 20;
// The options panel, as Quick settings.
constexpr float kPanelW = 400, kPanelX = 1280 - 20 - kPanelW;

void gradient(NVGcontext* vg, float x0, float y0, float x1, float y1, float from, float to) {
    nvgBeginPath(vg);
    nvgRect(vg, std::min(x0, x1), std::min(y0, y1), x0 == x1 ? 1280 : std::fabs(x1 - x0), y0 == y1 ? 720 : std::fabs(y1 - y0));
    nvgFillPaint(vg, nvgLinearGradient(vg, x0, y0, x1, y1, theme::shade(from), theme::shade(to)));
    nvgFill(vg);
}

// Never quite empty, so that it does not blink. come: see tabCome().
float tabAlpha(float come) { return 1 - 0.75f * std::fabs(come); }
// Slides and fades in what is on a new tab, from the side (x) or from above or below (y).
struct TabScope {
    TabScope(NVGcontext* v, float x, float y) : vg(v) {
        nvgSave(vg);
        if (x == 0 && y == 0) return;
        nvgTranslate(vg, x * 110, y * 70);
        nvgGlobalAlpha(vg, tabAlpha(x + y));
    }
    ~TabScope() { end(); }
    void end() {
        if (vg) nvgRestore(vg);
        vg = nullptr;
    }
    TabScope(const TabScope&) = delete;
    TabScope& operator=(const TabScope&) = delete;
    NVGcontext* vg;
};

}  // namespace

// ---- data ----

void HomeScreen::setData(const StartLayout& layout, const std::vector<AppEntry>& catalog) {
    keepSelected();  // by its place in the catalog that is still here
    layout_ = layout;
    catalog_ = catalog;
    touch_ = false;  // indexes change
    rebuild();
}

void HomeScreen::setUsage(std::map<std::string, TileUsage> usage, std::map<std::string, std::string> texts) {
    usage_ = std::move(usage);
    texts_ = std::move(texts);
    if (touch_) return;
    keepSelected();
    rebuild();
}

void HomeScreen::setSettings(const AppSettings& s) {
    const bool other = s.style != settings_.style;
    settings_ = s;
    if (other) zone_ = Zone::Apps, options_open_ = false;
    keepSelected();
    rebuild();
}

void HomeScreen::keepSelected() {
    if (tabs_.empty()) {
        if (!pending_.selected.empty()) chosen_[pending_.tab] = pending_.selected;
    } else if (const AppEntry* e = selected()) {
        chosen_[tabs_[size_t(tab_)].name] = entryKey(*e);
    }
}

void HomeScreen::rebuild() {
    const std::string tabName = tabs_.empty() ? pending_.tab : tabs_[size_t(tab_)].name;

    std::map<std::string, int> byKey;  // a merged forwarder can also be there by its game ID
    for (size_t i = 0; i < catalog_.size(); ++i)
        for (const auto& k : keysOf(catalog_[i])) byKey.emplace(k, int(i));

    tabs_.clear();
    std::map<std::string, std::string> names;
    if (settings_.tileOrder == 3)
        for (const AppEntry& e : catalog_) names.emplace(entryKey(e), e.name);
    for (const auto& g : layout_.groups) {
        Tab t {g.name.empty() ? "Apps" : g.name, {}};
        for (const int i : orderTiles(g, settings_.tileOrder, usage_, names))
            if (const auto it = byKey.find(g.tiles[size_t(i)].key); it != byKey.end()) t.entries.push_back(it->second);  // else not installed now
        if (!t.entries.empty()) tabs_.push_back(std::move(t));
    }

    tab_ = 0;
    if (!pending_.tab.empty()) waitTab_ = pending_.tab;
    const auto there = [&](const std::string& name) { return std::any_of(tabs_.begin(), tabs_.end(), [&](const Tab& t) { return t.name == name; }); };
    const std::string& open = there(waitTab_) ? waitTab_ : tabName;
    for (size_t i = 0; i < tabs_.size(); ++i)
        if (tabs_[i].name == open) tab_ = int(i);
    buildShortcuts();
    entries_ = tabs_.empty() ? std::vector<int>() : tabs_[size_t(tab_)].entries;
    if (tabs_.empty()) {
        sel_ = 0, options_open_ = false;
        return;
    }
    pending_ = {};
    const bool onAllApps = settings_.style == kSkyline && sel_ == int(entries_.size()) && sel_ > 0;
    sel_ = 0;
    const std::string& key = chosen_[tabs_[size_t(tab_)].name];
    bool found = key.empty();
    for (size_t i = 0; i < entries_.size(); ++i)
        if (entryKey(catalog_[size_t(entries_[i])]) == key) sel_ = int(i), found = true;
    if (!found && !usersOpen_) options_open_ = groups_ = false;  // they were for an app that is gone
    if (onAllApps) sel_ = int(entries_.size());
    before_ = sel_;
    grow_.set(1);
    showSelected(0);
    scroll_.set(scroll_.to);
}

std::vector<std::string> HomeScreen::tabNames() const {
    std::vector<std::string> names;
    names.reserve(tabs_.size());
    for (const Tab& t : tabs_) names.push_back(t.name);
    return names;
}

UiState HomeScreen::state() const {
    if (tabs_.empty()) return pending_;
    const AppEntry* e = selected();
    return {e ? entryKey(*e) : std::string(), tabs_[size_t(tab_)].name};
}

const AppEntry* HomeScreen::selected() const {
    return sel_ >= 0 && sel_ < int(entries_.size()) && entries_[size_t(sel_)] < int(catalog_.size()) ? &catalog_[size_t(entries_[size_t(sel_)])] : nullptr;
}

const AppEntry* HomeScreen::target() const { return target_ >= 0 && target_ < int(catalog_.size()) ? &catalog_[size_t(target_)] : nullptr; }

void HomeScreen::select(const AppEntry& e) {
    const std::string key = entryKey(e);
    auto in = [&](const std::vector<int>& list) {
        for (size_t i = 0; i < list.size(); ++i)
            if (entryKey(catalog_[size_t(list[i])]) == key) return int(i);
        return -1;
    };
    if (tabs_.empty()) return;
    if (in(entries_) < 0) {
        for (size_t t = 0; t < tabs_.size(); ++t)
            if (in(tabs_[t].entries) >= 0) {
                openTab(int(t), 0);
                break;
            }
    }
    if (const int i = in(entries_); i >= 0) moveTo(i, 0);
    grow_.set(1);
    scroll_.set(scroll_.to);
}

// How far what is on a new tab still has to come: 1 or -1 when it opens, 0 when it is there.
float HomeScreen::tabCome(uint64_t now) const { return tabMove_.running(now) ? float(tabSide_) * (1 - tabMove_.value(now)) : 0; }

void HomeScreen::openTab(int tab, uint64_t now) {
    if (tab < 0 || tab >= int(tabs_.size()) || tab == tab_) return;
    if (const AppEntry* e = selected()) chosen_[tabs_[size_t(tab_)].name] = entryKey(*e);
    tabSide_ = tab > tab_ ? 1 : -1;
    tabLineFrom_ = tabLine_;
    if (settings_.motion) tabMove_.animate(0, 1, now, kTabMs);
    else tabMove_.set(1);
    tab_ = tab;
    entries_ = tabs_[size_t(tab)].entries;
    sel_ = 0;
    const std::string& key = chosen_[tabs_[size_t(tab)].name];
    for (size_t i = 0; i < entries_.size(); ++i)
        if (entryKey(catalog_[size_t(entries_[i])]) == key) sel_ = int(i);
    before_ = sel_;
    grow_.set(1);
    showSelected(now);
    scroll_.set(scroll_.to);
}

// ---- the row ----

float HomeScreen::itemSize(int i, uint64_t now, float small, float big) const {
    const float t = grow_.value(now);
    const float k = i == sel_ ? (before_ == sel_ ? 1 : t) : i == before_ ? 1 - t : 0;
    return small + (big - small) * k;
}

float HomeScreen::rowX(int index, uint64_t now, float small, float big, float gap) const {
    float x = kM + float(index) * (small + gap);
    if (sel_ < index) x += itemSize(sel_, now, small, big) - small;
    if (before_ < index && before_ != sel_) x += itemSize(before_, now, small, big) - small;
    return x;
}

float HomeScreen::maxScroll() const {
    const int n = count();
    if (settings_.style == kStage) return float(std::max(0, n - 1));
    if (settings_.style == kArcade) return std::max(0.0f, (ui::rowOf(size_t(n - 1), kCols) + 1) * kGridPitchY - (kGridPitchY - kGridH) + 24 - (kGridBottom - kGridTop));
    const float small = settings_.style == kSkyline ? kIconSmall : kCoverSmall, big = settings_.style == kSkyline ? kIconBig : kCoverBig;
    const float gap = settings_.style == kSkyline ? kIconGap : kCoverGap;
    return std::max(0.0f, float(n) * (small + gap) - gap + big - small - (1280 - 2 * kM));
}

void HomeScreen::scrollTo(float target, uint64_t now, bool animate) {
    target = std::clamp(target, 0.0f, maxScroll());
    const float at = scroll_.value(now);
    if (animate && settings_.motion && std::fabs(target - at) > 0.001f) scroll_.animate(at, target, now, kScrollMs);
    else scroll_.set(target);
}

// Moves only as far as needed, with a look at the next one.
void HomeScreen::showSelected(uint64_t now) {
    float to = scroll_.to;
    if (settings_.style == kStage) {
        to = float(sel_);
    } else if (settings_.style == kArcade) {
        const float y = ui::rowOf(size_t(sel_), kCols) * kGridPitchY;
        if (y - 12 < to) to = y - 12;
        if (y + kGridH + 24 > to + kGridBottom - kGridTop) to = y + kGridH + 24 - (kGridBottom - kGridTop);
    } else {
        const bool icons = settings_.style == kSkyline;
        const float small = icons ? kIconSmall : kCoverSmall, big = icons ? kIconBig : kCoverBig, step = small + (icons ? kIconGap : kCoverGap);
        const float x = float(sel_) * step;
        if (x - step < to) to = x - step;
        if (x + big + step > to + 1280 - 2 * kM) to = x + big + step - (1280 - 2 * kM);
    }
    scrollTo(to, now, true);
}

void HomeScreen::moveTo(int index, uint64_t now, bool scroll) {
    index = std::clamp(index, 0, std::max(0, count() - 1));
    if (index != sel_) {
        before_ = sel_;
        sel_ = index;
        if (settings_.motion) grow_.animate(0, 1, now, kGrowMs);
        else grow_.set(1);
    }
    if (scroll) showSelected(now);
}

bool HomeScreen::animating(uint64_t now) const { return grow_.running(now) || scroll_.running(now) || panel_.running(now) || tabMove_.running(now) || (touch_ && dragging_); }

int HomeScreen::wakeMs(uint64_t now) const {
    if (!touch_ || dragging_ || held_) return 1000;
    return now >= touchStart_ + kHoldMs ? 0 : int(touchStart_ + kHoldMs - now);
}

// ---- shortcuts and options ----

void HomeScreen::buildShortcuts() {
    shortcuts_.clear();
    shortcuts_.push_back({Symbol::Grid, "All apps", Action::AllApps});
    shortcuts_.push_back({Symbol::Search, "Search", Action::Search});
    // Tools that are installed: the first of each kind.
    static const struct {
        Symbol symbol;
        const char* label;
        std::vector<const char*> names;
    } kTools[] = {{Symbol::Folder, "Files", {"nx-shell", "dbi", "sphaira", "nxmp"}},
                  {Symbol::Store, "App store", {"homebrew app store", "hb app store", "hb-appstore", "appstore", "app store"}},
                  {Symbol::Save, "Saves", {"jksv", "checkpoint"}}};
    for (const auto& tool : kTools) {
        int found = -1;
        for (const char* name : tool.names)
            for (size_t i = 0; i < catalog_.size() && found < 0; ++i)
                if (catalog_[i].kind == AppEntry::Kind::Homebrew && lower(catalog_[i].realName()) == name) found = int(i);
        if (found >= 0) shortcuts_.push_back({tool.symbol, tool.label, Action::Launch, found});
    }
    shortcuts_.push_back({Symbol::Picture, "Album", Action::Screenshots});
    shortcuts_.push_back({Symbol::Usb, "File transfer", Action::Transfer});
    shortcuts_.push_back({Symbol::Gear, "Settings", Action::Settings});
}

std::vector<HomeScreen::Shortcut> HomeScreen::cards() const {
    const AppEntry* e = selected();
    if (!e) return {};
    std::vector<Shortcut> out;
    out.push_back({Symbol::Clock, "Play time", Action::Details});
    if (e->kind == AppEntry::Kind::Homebrew) out.push_back({Symbol::Cpu, "Starts with", Action::Details});
    else out.push_back({Symbol::Info, "Version", Action::Details});
    out.push_back({Symbol::Sd, "Size", Action::Storage});
    return out;
}

std::vector<HomeScreen::Shortcut> HomeScreen::rail() const {
    std::vector<Shortcut> out {{Symbol::Search, "Search", Action::Search}};
    for (const auto& t : tabs_) {
        const std::string n = lower(t.name);
        out.push_back({n.find("game") != std::string::npos ? Symbol::Controller
                       : n.find("homebrew") != std::string::npos || n.find("tool") != std::string::npos ? Symbol::Module : Symbol::Folder,
                       t.name, Action::None});
        if (out.size() == 7) break;  // ZL and ZR reach the others
    }
    out.push_back({Symbol::Grid, "All apps", Action::AllApps});
    out.push_back({Symbol::User, user_.empty() ? "Users" : user_, Action::Users});
    out.push_back({Symbol::Gear, "Settings", Action::Settings});
    return out;
}

std::vector<HomeScreen::Option> HomeScreen::optionList() const {
    std::vector<Option> o {Option::Start};
    const AppEntry* e = selected();
    if (!e) return o;
    if (isRunning(*e)) o.push_back(Option::Close);
    o.push_back(Option::Details);
    o.push_back(Option::Look);
    o.push_back(Option::Group);
    o.push_back(Option::Pin);
    if (e->kind == AppEntry::Kind::Game) o.push_back(Option::Manage);
    else if (fs::canDeleteHomebrew(e->nroPath)) o.push_back(Option::Delete);
    return o;
}

void HomeScreen::openOptions(uint64_t now) {
    if (!selected()) return;
    options_open_ = true;
    closeArmed_ = groups_ = usersOpen_ = false;
    optionFocus_ = 0;
    slidePanel(now);
}

void HomeScreen::slidePanel(uint64_t now) {
    if (settings_.motion) panel_.animate(0, 1, now, kPanelMs);
    else panel_.set(1);
}

void HomeScreen::openUsers(std::vector<ConsoleUser> users, const std::string& current, uint64_t now) {
    if (users.empty()) return;
    people_ = std::move(users);
    const auto it = std::find_if(people_.begin(), people_.end(), [&](const ConsoleUser& u) { return u.id == current; });
    person_ = optionFocus_ = it == people_.end() ? 0 : int(it - people_.begin());
    options_open_ = usersOpen_ = true;
    closeArmed_ = groups_ = false;
    slidePanel(now);
}

bool HomeScreen::leaveModes() {
    const bool open = options_open_;
    options_open_ = false;
    return open;
}

HomeScreen::Action HomeScreen::start(int entry) {
    target_ = entry;
    return Action::Launch;
}

HomeScreen::Action HomeScreen::run(const Shortcut& s) {
    target_ = s.entry >= 0 ? s.entry : selected() ? entries_[size_t(sel_)] : -1;
    return s.action;
}

HomeScreen::Action HomeScreen::runOption(Option o) {
    target_ = selected() ? entries_[size_t(sel_)] : -1;
    if (o == Option::Close && !closeArmed_) {
        closeArmed_ = true;
        return Action::Redraw;
    }
    if (o == Option::Group) {
        groups_ = true;
        optionFocus_ = 0;
        for (size_t g = 0; g < layout_.groups.size(); ++g)  // on the first one it can go to
            if (!inGroup(layout_, int(g), *selected())) {
                optionFocus_ = int(g);
                break;
            }
        return Action::Redraw;
    }
    options_open_ = false;
    switch (o) {
        case Option::Group: break;
        case Option::Start: return Action::Launch;
        case Option::Details: return Action::Details;
        case Option::Look: return Action::Look;
        case Option::Pin: return Action::TogglePin;
        case Option::Manage: return Action::Manage;
        case Option::Delete: return Action::Delete;
        case Option::Close: return Action::CloseApp;
    }
    return Action::Redraw;
}

int HomeScreen::firstRow() const { return std::clamp(optionFocus_ - kPanelRows + 2, 0, std::max(0, panelRows() - kPanelRows)); }

int HomeScreen::panelRows() const { return usersOpen_ ? int(people_.size()) + 1 : groups_ ? int(layout_.groups.size()) + 1 : int(optionList().size()); }

HomeScreen::Action HomeScreen::pickRow(int i) {
    if (i < 0 || i >= panelRows()) return Action::Redraw;
    if (usersOpen_) {
        options_open_ = false;
        if (i == int(people_.size())) return Action::PlayTime;
        person_ = i;
        return Action::SwitchUser;
    }
    if (!groups_) return runOption(optionList()[size_t(i)]);
    target_ = selected() ? entries_[size_t(sel_)] : -1;
    group_ = i < int(layout_.groups.size()) ? i : -1;
    groups_ = options_open_ = false;
    return group_ >= 0 && selected() && inGroup(layout_, group_, *selected()) ? Action::Redraw : Action::MoveToGroup;
}

// ---- input ----

const HomeScreen::Hit* HomeScreen::hitAt(float x, float y) const {
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)  // the last drawn is on top
        if (it->rect.has(x, y)) return &*it;
    return nullptr;
}

HomeScreen::Action HomeScreen::handleTouch(const Input& in, uint64_t now, bool& used) {
    Action result = Action::None;
    if (in.touchBegan) {
        touch_ = true;
        dragging_ = held_ = false;
        touchStart_ = now;
        touchX0_ = in.tx, touchY0_ = in.ty;
        scroll0_ = scroll_.value(now);
        const Hit* h = hitAt(in.tx, in.ty);
        pressed_ = h ? 0 : -1;
        if (h) pressedHit_ = *h;
        if (h && h->kind == Hit::Kind::App && !options_open_) {  // highlighted at once; lifting starts it
            zone_ = Zone::Apps;
            if (settings_.style != kStage) moveTo(h->index, now, false);
        }
        result = Action::Redraw;
    }
    used = touch_;
    if (!touch_) return result;
    const float dx = in.tx - touchX0_, dy = in.ty - touchY0_;
    if (!dragging_ && !held_ && (std::fabs(dx) > 12 || std::fabs(dy) > 12)) {
        dragging_ = true;
        scroll_.set(scroll0_);
    }
    if (dragging_ && !options_open_) {
        if (settings_.style == kStage) scroll_.set(std::clamp(scroll0_ - dx / 500, -0.3f, maxScroll() + 0.3f));
        else if (settings_.style == kArcade) scrollTo(scroll0_ - dy, now, false);
        else scrollTo(scroll0_ - dx, now, false);
        result = Action::Redraw;
    }
    if (!dragging_ && !held_ && pressed_ >= 0 && pressedHit_.kind == Hit::Kind::App && !options_open_ && now >= touchStart_ + kHoldMs) {
        held_ = true;
        moveTo(pressedHit_.index, now);
        openOptions(now);
        return Action::Redraw;
    }
    if (!in.touchEnded) return result;
    touch_ = false;
    if (dragging_) {
        if (settings_.style == kStage && !options_open_) {  // a flick goes one further
            const float at = scroll_.value(now);
            moveTo(int(std::lround(at + (std::fabs(dx) > 60 ? (dx < 0 ? 0.35f : -0.35f) : 0))), now);
        }
        return Action::Redraw;
    }
    if (held_) return Action::Redraw;
    if (options_open_ && in.tx < kPanelX) {  // beside the panel
        options_open_ = false;
        return Action::Redraw;
    }
    if (pressed_ < 0) return Action::Redraw;
    const int i = pressedHit_.index;
    switch (pressedHit_.kind) {
        case Hit::Kind::App:
            if (settings_.style == kStage && i != sel_) {  // the one beside it comes to the middle
                moveTo(i, now);
                return Action::Redraw;
            }
            showSelected(now);
            return i < int(entries_.size()) ? start(entries_[size_t(i)]) : Action::AllApps;
        case Hit::Kind::Tab: openTab(i, now); return Action::Redraw;
        case Hit::Kind::Start: return selected() ? start(entries_[size_t(sel_)]) : Action::Redraw;
        case Hit::Kind::Options: openOptions(now); return Action::Redraw;
        case Hit::Kind::Card: {
            const auto c = cards();
            return i < int(c.size()) ? run(c[size_t(i)]) : Action::Redraw;
        }
        case Hit::Kind::Shortcut: return run(shortcuts_[size_t(i)]);
        case Hit::Kind::Rail: {
            const auto r = rail();
            if (i >= int(r.size())) return Action::Redraw;
            if (r[size_t(i)].action != Action::None) return run(r[size_t(i)]);
            openTab(i - 1, now);
            return Action::Redraw;
        }
        case Hit::Kind::Option: {
            optionFocus_ = i;
            return pickRow(i);
        }
        case Hit::Kind::User: return Action::Users;
    }
    return Action::Redraw;
}

HomeScreen::Action HomeScreen::handleOptions(const Input& in) {
    if ((in.down & BtnB) && groups_) {  // back to the options
        groups_ = false;
        const auto o = optionList();
        optionFocus_ = int(std::find(o.begin(), o.end(), Option::Group) - o.begin());
        return Action::Redraw;
    }
    if (in.down & (BtnB | BtnX)) {
        options_open_ = false;
        return Action::Redraw;
    }
    if (in.down & BtnA) return pickRow(std::clamp(optionFocus_, 0, panelRows() - 1));
    if (in.down & (BtnUp | BtnDown)) {
        optionFocus_ = std::clamp(optionFocus_ + ((in.down & BtnDown) ? 1 : -1), 0, panelRows() - 1);
        closeArmed_ = false;
        return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

HomeScreen::Action HomeScreen::handle(const Input& in, uint64_t now) {
    if (in.down || in.touchBegan) waitTab_.clear();
    Action result = in.redraw ? Action::Redraw : Action::None;
    if ((in.down || in.touchBegan) && !status_.empty()) {
        status_.clear();
        result = Action::Redraw;
    }
    bool used = false;
    if (const Action a = handleTouch(in, now, used); used || a != Action::None) return a == Action::None ? result : a;
    if (options_open_) {
        const Action a = handleOptions(in);
        return a == Action::None ? result : a;
    }

    if (in.down & BtnY) return Action::AllApps;
    if (in.down & BtnR) return Action::Quick;
    if (in.down & BtnMinus) return Action::Arrange;
    if (in.down & BtnPlus) return Action::Settings;
    if (in.down & (BtnZL | BtnZR)) {
        if (tabs_.size() < 2) return result;
        zone_ = Zone::Apps;
        const int n = int(tabs_.size());
        openTab((tab_ + ((in.down & BtnZR) ? 1 : n - 1)) % n, now);
        return Action::Redraw;
    }
    if (in.down & BtnX) {
        openOptions(now);
        return Action::Redraw;
    }
    const int dx = (in.down & BtnRight) ? 1 : (in.down & BtnLeft) ? -1 : 0;
    const int dy = dx ? 0 : (in.down & BtnDown) ? 1 : (in.down & BtnUp) ? -1 : 0;

    if (zone_ == Zone::User) {
        if (in.down & BtnA) return Action::Users;
        if (!(in.down & BtnB) && dy <= 0) return result;
        zone_ = Zone::Apps;
        return Action::Redraw;
    }
    if (zone_ != Zone::Apps) {
        const auto list = zone_ == Zone::Cards ? cards() : zone_ == Zone::Rail ? rail() : shortcuts_;
        if (list.empty()) zone_ = Zone::Apps;
        zoneIndex_ = std::clamp(zoneIndex_, 0, std::max(0, int(list.size()) - 1));
        const bool vertical = zone_ == Zone::Rail;
        const int along = vertical ? dy : dx, back = vertical ? dx : -dy;
        if ((in.down & BtnB) || back > 0) {
            zone_ = Zone::Apps;
            return Action::Redraw;
        }
        if (along) {
            zoneIndex_ = std::clamp(zoneIndex_ + along, 0, int(list.size()) - 1);
            return Action::Redraw;
        }
        if ((in.down & BtnA) && !list.empty()) {
            const Shortcut& s = list[size_t(zoneIndex_)];
            if (s.action != Action::None) return run(s);
            openTab(zoneIndex_ - 1, now);
            zone_ = Zone::Apps;
            return Action::Redraw;
        }
        return result;
    }

    if (in.down & BtnA) {
        if (selected()) return start(entries_[size_t(sel_)]);
        return count() ? Action::AllApps : Action::Redraw;
    }
    if (!dx && !dy) return result;
    if (settings_.style == kArcade) {
        if (dx < 0 && sel_ % kCols == 0) {
            zone_ = Zone::Rail;
            zoneIndex_ = tabs_.empty() ? 0 : std::min(tab_ + 1, 6);
        } else if (dx) {
            if (dx < 0 || sel_ % kCols < kCols - 1) moveTo(sel_ + dx, now);
        } else if (dy < 0 ? sel_ >= kCols : sel_ / kCols < (count() - 1) / kCols) {
            moveTo(sel_ + dy * kCols, now);
        }
        return Action::Redraw;
    }
    if (dx) {
        moveTo(sel_ + dx, now);
    } else if (dy > 0 && settings_.style == kSkyline && selected()) {
        zone_ = Zone::Cards, zoneIndex_ = 0;
    } else if (dy > 0 && settings_.style == kStage) {
        zone_ = Zone::Strip, zoneIndex_ = 0;
    } else if (dy < 0) {
        zone_ = Zone::User;
    }
    return Action::Redraw;
}

// ---- drawing ----

std::string HomeScreen::playText(const AppEntry& e) const {
    const auto it = texts_.find(entryKey(e));
    return it == texts_.end() ? std::string() : it->second;
}

GreenyCounts HomeScreen::greenyOf(const AppEntry& e) const {
    const auto it = e.kind == AppEntry::Kind::Game ? greeny_.find(e.appId) : greeny_.end();
    return it == greeny_.end() ? GreenyCounts {} : it->second;
}

std::string HomeScreen::lineOf(const AppEntry& e) const {
    if (e.kind == AppEntry::Kind::Game)
        for (const auto& d : sys_.downloads)
            if (d.appId == e.appId) return downloadText(d);
    std::string line = playText(e);
    if (line.empty()) line = ui::kindLabel(e);
    if (e.kind == AppEntry::Kind::Game && std::find(sys_.cardApps.begin(), sys_.cardApps.end(), e.appId) != sys_.cardApps.end()) line += ", game card in";
    return line;
}

// What the hits of these kinds cover together, a bit wider and inside the screen.
ui::Rect HomeScreen::areaOf(std::initializer_list<Hit::Kind> kinds, float left, float right) const {
    float x0 = 1280, y0 = 720, x1 = 0, y1 = 0;
    for (const Hit& h : hits_) {
        if (std::find(kinds.begin(), kinds.end(), h.kind) == kinds.end()) continue;
        x0 = std::min(x0, h.rect.x - left), y0 = std::min(y0, h.rect.y);
        x1 = std::max(x1, h.rect.x + h.rect.w + right), y1 = std::max(y1, h.rect.y + h.rect.h);
    }
    if (x1 <= x0) return {};
    x0 = std::max(x0, 10.0f), y0 = std::max(y0, 10.0f), x1 = std::min(x1, 1270.0f), y1 = std::min(y1, 710.0f);
    return {x0, y0, x1 - x0, y1 - y0};
}

ui::Rect HomeScreen::selectedArea() const {
    const auto it = std::find_if(hits_.begin(), hits_.end(), [this](const Hit& h) { return h.kind == Hit::Kind::App && h.index == sel_; });
    return it == hits_.end() ? ui::Rect {} : it->rect;
}

ui::Rect HomeScreen::appsArea() const {
    using K = Hit::Kind;
    ui::Rect r = areaOf({K::App, K::Start, K::Options}, 12, 12);
    if (r.w > 0) r.y = std::max(10.0f, r.y - 12), r.h = std::min(710 - r.y, r.h + 24);
    return r;
}

// Arcade has its tabs at the side, without ZL and ZR next to them.
ui::Rect HomeScreen::tabsArea() const {
    return settings_.style == kArcade ? areaOf({Hit::Kind::Rail}, 0, 0) : areaOf({Hit::Kind::Tab}, 44, 34);
}

// The tabs with ZL and ZR beside them. Those that do not fit stay out, never the open one.
float HomeScreen::drawTabs(NVGcontext* vg, uint64_t now, float x, float right) {
    if (tabs_.size() < 2) return x;
    auto widthOf = [&](int i) { return ui::textWidth(vg, tabs_[size_t(i)].name, 20, theme::kSemiBold) + 30; };
    const float cy = 50, room = right - x - 100;
    int first = tab_, last = tab_;
    for (float used = widthOf(tab_);;) {
        const bool more = last + 1 < int(tabs_.size()) && used + widthOf(last + 1) <= room;
        if (more) used += widthOf(++last);
        const bool before = first > 0 && used + widthOf(first - 1) <= room;
        if (before) used += widthOf(--first);
        if (!more && !before) break;
    }
    auto bumper = [&](float bx, const char* name) {
        const bool left = name[1] == 'L';
        nvgBeginPath(vg);
        nvgRoundedRectVarying(vg, bx, cy - 11, 32, 22, left ? 11 : 5, left ? 5 : 11, 5, 5);
        nvgFillColor(vg, theme::white(0.22f));
        nvgFill(vg);
        ui::text(vg, bx + 16, cy, name, 14, theme::kBold, theme::white(), NVG_ALIGN_CENTER);
    };
    bumper(x, "ZL");
    x += 32 + 18;
    for (int i = first; i <= last; ++i) {
        const float w = widthOf(i);
        ui::text(vg, x, cy, tabs_[size_t(i)].name, 20, theme::kSemiBold, theme::white(i == tab_ ? 1 : 0.6f));
        if (i == tab_) {
            const float t = tabMove_.running(now) && tabLineFrom_.w > 0 ? tabMove_.value(now) : 1;
            tabLine_ = {tabLineFrom_.x + (x - tabLineFrom_.x) * t, tabLineFrom_.w + (w - 30 - tabLineFrom_.w) * t};
            ui::fillRound(vg, tabLine_.x, cy + 17, tabLine_.w, 3, 1.5f, theme::white());
        }
        hits_.push_back({Hit::Kind::Tab, i, {x - 15, cy - 24, w, 48}});
        x += w;
    }
    bumper(x - 12, "ZR");
    return x + 20;
}

void HomeScreen::drawTop(NVGcontext* vg, uint64_t now, int battery, Who who) {
    const float right = ui::drawStatus(vg, theme::kRight, 50, sys_, battery, settings_) - 30;
    float x = kM;
    if (who != Who::None) {
        nvgBeginPath(vg);
        nvgCircle(vg, x + 22, 50, 22);
        nvgFillColor(vg, theme::white());
        nvgFill(vg);
        ui::drawSymbol(vg, Symbol::User, x + 22, 50, 28, theme::ink(), 2);
        const std::string name = user_.empty() ? "HeliumNX" : user_;
        const bool named = who == Who::Name;
        float w = named ? ui::text(vg, x + 56, applet_ ? 41 : 50, name, 20, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, 240) : -12;
        if (applet_ && named) w = std::max(w, ui::text(vg, x + 56, 62, "Applet mode", 15, theme::kMedium, theme::warning()));  // less memory
        hits_.push_back({Hit::Kind::User, 0, {x, 26, w + 60, 48}});
        if (zone_ == Zone::User) ui::focusRing(vg, x - 4, 24, w + 60 + (named ? 12 : 4), 52, 26);
        x += 56 + w + 40;
    }
    drawTabs(vg, now, x, right);
}

void HomeScreen::drawPills(NVGcontext* vg, float x, float y) {
    const AppEntry* e = selected();
    if (!e) return;
    // The button to press is on them, so the bottom line does not repeat it.
    auto button = [&](const char* label, const char* glyph, bool main, Hit::Kind kind) {
        const char* font = main ? theme::kBold : theme::kSemiBold;
        const float w = ui::textWidth(vg, label, 20, font) + 26 + 10 + 44;
        ui::fillRound(vg, x, y, w, ui::kPillH, ui::kPillH / 2, main ? theme::white() : theme::card());
        nvgBeginPath(vg);
        nvgCircle(vg, x + 18 + 13, y + ui::kPillH / 2, 13);
        nvgFillColor(vg, main ? theme::ink() : theme::white());
        nvgFill(vg);
        ui::text(vg, x + 31, y + ui::kPillH / 2, glyph, 15, theme::kBold, main ? theme::white() : theme::ink(), NVG_ALIGN_CENTER);
        ui::text(vg, x + 54, y + ui::kPillH / 2, label, 20, font, main ? theme::ink() : theme::white());
        hits_.push_back({kind, 0, {x, y, w, ui::kPillH}});
        x += w + 12;
    };
    button(isRunning(*e) ? "Go back to it" : "Start", "A", true, Hit::Kind::Start);
    button("Options", "X", false, Hit::Kind::Options);
}

void HomeScreen::drawFooter(NVGcontext* vg, bool pills, float left) {
    float right = theme::kRight;
    if (!pills && selected()) {
        right = ui::drawHint(vg, right, "A", isRunning(*selected()) ? "Go back to it" : "Start");
        right = ui::drawHint(vg, right, "X", "Options");
    }
    if (!status_.empty()) return ui::drawFooterNote(vg, left, status_, statusError_, right - left);
    left = ui::drawHintLeft(vg, left, "Y", "All apps");
    left = ui::drawHintLeft(vg, left, "R", "Quick settings");
    left = ui::drawHintLeft(vg, left, "\xE2\x80\x93", "Edit");
    ui::drawHintLeft(vg, left, "+", "Settings");
}

void HomeScreen::drawEmpty(NVGcontext* vg, float x, float y) {
    ui::text(vg, x, y, loading_ ? "Looking for apps and games\xE2\x80\xA6" : "Nothing here yet", 30, theme::kBold, theme::white());
    if (!loading_) ui::text(vg, x, y + 38, "Press Y for all apps, or \xE2\x80\x93 to put some on this screen.", 20, theme::kMedium, theme::muted());
}

// The glow and the label, over the covers and under the white frame. Nothing when no app is open here.
void HomeScreen::drawOpen(NVGcontext* vg, const ui::Rect& cover, float r, bool selected) const {
    if (cover.w <= 0) return;
    ui::openGlow(vg, cover, r, selected && zone_ == Zone::Apps);
    constexpr float kText = 15, kEdge = 8;
    ui::drawOpenBadge(vg, cover.x + kEdge, cover.y + cover.h - kEdge - ui::openBadgeH(kText), kText);
}

void HomeScreen::drawCinema(NVGcontext* vg, uint64_t now, int battery) {
    ui::drawBackdrop(vg, ui::Behind::Home, now);
    gradient(vg, 0, 0, 800, 0, 0.88f, 0);
    gradient(vg, 0, 720, 0, 270, 0.96f, 0);
    gradient(vg, 0, 0, 0, 130, 0.6f, 0);
    drawTop(vg, now, battery, Who::Name);
    const AppEntry* e = selected();
    if (!e) return drawEmpty(vg, kM, 300);
    {
        const ui::EnterScope enter(vg, 60);
        const TabScope tab(vg, tabCome(now), 0);
        ui::drawLogo(vg, icons_, p_, *e, kM, 268, 520, 172);
        const std::string line = lineOf(*e);
        const float wide = ui::text(vg, kM, 298, line, 20, theme::kMedium, theme::white(), NVG_ALIGN_LEFT, 600);
        ui::drawCounts(vg, kM + wide + 24, 298, 20, greenyOf(*e), theme::white());
        drawPills(vg, kM, 326);
    }
    const ui::EnterScope enter(vg, 120, 60);
    TabScope tab(vg, tabCome(now), 0);
    const uint64_t today = uint64_t(std::time(nullptr));
    const float scroll = scroll_.value(now);
    ui::Rect focus, open;
    bool openSelected = false;
    for (int i = 0; i < int(entries_.size()); ++i) {
        const float w = itemSize(i, now, kCoverSmall, kCoverBig), h = w * 1.5f;
        const float x = rowX(i, now, kCoverSmall, kCoverBig, kCoverGap) - scroll, y = kCoverBottom - h;
        if (x > 1280 || x + w < 0) continue;
        const AppEntry& app = catalog_[size_t(entries_[size_t(i)])];
        ui::drawCover(vg, icons_, p_, app, x, y, w, h, 10);
        if (looks_.isNew(entryKey(app), today)) ui::drawNewBadge(vg, x + w - 6, y + 6);
        hits_.push_back({Hit::Kind::App, i, {x, y, w, h}});
        if (i == sel_) focus = {x, y, w, h};
        if (isRunning(app)) open = {x, y, w, h}, openSelected = i == sel_;
    }
    drawOpen(vg, open, 10, openSelected);
    if (zone_ == Zone::Apps) ui::focusRing(vg, focus.x, focus.y, focus.w, focus.h, 10);
    tab.end();  // the line below stays
    drawFooter(vg, true, kM);
}

void HomeScreen::drawSkyline(NVGcontext* vg, uint64_t now, int battery) {
    ui::drawBackdrop(vg, ui::Behind::Home, now);
    gradient(vg, 0, 0, 0, 350, 0.85f, 0);
    gradient(vg, 0, 720, 0, 290, 0.95f, 0);
    gradient(vg, 0, 0, 560, 0, 0.45f, 0);
    drawTop(vg, now, battery, Who::Icon);
    if (entries_.empty()) return drawEmpty(vg, kM, 300);
    TabScope tab(vg, tabCome(now), 0);
    const float scroll = scroll_.value(now);
    const uint64_t today = uint64_t(std::time(nullptr));
    ui::Rect focus;
    {
        const ui::EnterScope enter(vg, 120);
        ui::Rect open;
        bool openSelected = false;
        for (int i = 0; i < count(); ++i) {
            const float side = itemSize(i, now, kIconSmall, kIconBig);
            const float x = rowX(i, now, kIconSmall, kIconBig, kIconGap) - scroll, y = kIconTop + (kIconBig - side) / 2;
            if (x > 1280 || x + side < 0) continue;
            if (i < int(entries_.size())) {
                const AppEntry& app = catalog_[size_t(entries_[size_t(i)])];
                ui::drawIcon(vg, icons_, p_, app, x, y, side, 18);
                if (looks_.isNew(entryKey(app), today)) ui::drawNewBadge(vg, x + side - 4, y + 4);
                if (isRunning(app)) open = {x, y, side, side}, openSelected = i == sel_;
            } else {
                ui::fillRound(vg, x, y, side, side, 18, theme::card());
                ui::drawSymbol(vg, Symbol::Grid, x + side / 2, y + side / 2, 54, theme::white());
            }
            hits_.push_back({Hit::Kind::App, i, {x, y, side, side}});
            if (i == sel_) focus = {x, y, side, side};
        }
        drawOpen(vg, open, 18, openSelected);
    }
    if (zone_ == Zone::Apps) ui::focusRing(vg, focus.x, focus.y, focus.w, focus.h, 18);
    const AppEntry* e = selected();
    if (!e) {
        ui::text(vg, kM, 320, "All apps", 34, theme::kBold, theme::white());
        tab.end();
        return drawFooter(vg, false, kM);
    }
    {
        const ui::EnterScope enter(vg, 60);
        ui::drawLogo(vg, icons_, p_, *e, kM, 424, 440, 140);
        drawPills(vg, kM, 446);
        const auto list = cards();
        const float w = (1280 - 2 * kM - 16 * float(list.size() - 1)) / float(list.size());
        for (size_t i = 0; i < list.size(); ++i) {
            const float x = kM + float(i) * (w + 16);
            std::string value, side;  // side: small, at the right
            if (list[i].symbol == Symbol::Clock) {
                value = playText(*e);
                if (value.empty()) value = "Not opened yet";
                for (const auto& d : sys_.downloads)
                    if (e->kind == AppEntry::Kind::Game && d.appId == e->appId) value = downloadText(d);
            } else if (list[i].symbol == Symbol::Cpu) {
                const LaunchOptions o = options_ ? options_->get(entryKey(*e)) : LaunchOptions {};
                if (const StartMode mode = startModeOf(o, *e); !o.special())
                    value = mode == StartMode::Normal ? "Normal settings" : mode == StartMode::Forwarder ? "Its forwarder" : "Arguments";
                else {
                    if (o.cores) value = std::to_string(o.cores) + " cores";
                    if (o.addressSpace) value += (value.empty() ? "" : ", ") + std::to_string(o.addressSpace) + "-bit";
                }
            } else if (list[i].symbol == Symbol::Info) {
                value = e->version.empty() ? "Unknown" : e->version;
            } else {
                const AppSpace* s = space_ ? space_->find(*e) : nullptr;
                if (!s) value = "...";
                else if (!s->known) value = "Unknown";
                else if (!s->console && !s->sd) value = std::find(sys_.cardApps.begin(), sys_.cardApps.end(), e->appId) != sys_.cardApps.end() ? "On its game card" : "Not on this console";
                else value = sizeText(s->console + s->sd) + (s->console && s->sd ? "" : s->sd ? " on the SD card" : " on the console");
                if (sys_.hasSd) side = "SD: " + std::to_string(sys_.sdFree / 1000000000ULL) + " GB free";
            }
            ui::fillRound(vg, x, kCardsY, w, kCardH, 16, theme::card());
            ui::drawSymbol(vg, list[i].symbol, x + 20 + 11, kCardsY + 32, 22, theme::white());
            ui::text(vg, x + 52, kCardsY + 32, list[i].label, 17, theme::kMedium, theme::white(0.8f));
            if (const GreenyCounts c = greenyOf(*e); i == 0 && c.any()) ui::drawCounts(vg, x + w - 20 - ui::countsWidth(vg, 17, c), kCardsY + 32, 17, c, theme::white(0.8f));
            if (!side.empty()) ui::text(vg, x + w - 20, kCardsY + 32, side, 17, theme::kMedium, theme::white(0.8f), NVG_ALIGN_RIGHT);
            ui::text(vg, x + 20, kCardsY + 82, value, 23, theme::kBold, theme::white(), NVG_ALIGN_LEFT, w - 40);
            hits_.push_back({Hit::Kind::Card, int(i), {x, kCardsY, w, kCardH}});
            if (zone_ == Zone::Cards && zoneIndex_ == int(i)) ui::focusRing(vg, x, kCardsY, w, kCardH, 16);
        }
    }
    tab.end();  // the line below stays
    drawFooter(vg, true, kM);
}

// Arcade and Stage are made for a blurred background: a sharp one gets dark edges, so that the text on it can be read.
void HomeScreen::drawSoftBackdrop(NVGcontext* vg, uint64_t now, float bottom) {
    ui::drawBackdrop(vg, ui::Behind::HomeSoft, now);
    if (homeBlurred(settings_) || settings_.backdrop == kBackPlain) return;
    gradient(vg, 0, 0, 0, 150, 0.75f, 0);
    gradient(vg, 0, 720, 0, bottom, 0.95f, 0);
}

void HomeScreen::drawArcade(NVGcontext* vg, uint64_t now, int battery) {
    drawSoftBackdrop(vg, now, 560);
    const float right = ui::drawStatus(vg, theme::kRight, 50, sys_, battery, settings_) - 24;

    // The rail.
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, kRailW, 720);
    nvgFillColor(vg, theme::shade(0.45f));
    nvgFill(vg);
    const auto side = rail();
    const float railTop = (720 - float(side.size()) * 68 + 12) / 2;
    std::string railName;
    float railCy = 0;
    for (size_t i = 0; i < side.size(); ++i) {
        const float y = railTop + float(i) * 68, x = 20;
        const bool open = side[i].action == Action::None && int(i) - 1 == tab_;
        if (open) ui::fillRound(vg, x, y, 56, 56, 16, theme::white());
        ui::drawSymbol(vg, side[i].symbol, x + 28, y + 28, 28, open ? theme::ink() : theme::white());
        hits_.push_back({Hit::Kind::Rail, int(i), {x - 10, y - 6, 76, 68}});
        if (zone_ == Zone::Rail && zoneIndex_ == int(i)) {
            ui::focusRing(vg, x, y, 56, 56, 16);
            railName = side[i].label, railCy = y + 28;
        }
    }

    // The covers.
    if (entries_.empty()) {
        drawEmpty(vg, kGridX, 300);
    } else {
        const ui::EnterScope enter(vg, 100);
        const float scroll = scroll_.value(now);
        const uint64_t today = uint64_t(std::time(nullptr));
        nvgSave(vg);
        nvgScissor(vg, kRailW, kGridTop - 16, 1280 - kRailW, kGridBottom - kGridTop + 16);
        const TabScope tab(vg, 0, tabCome(now));  // the tabs are above each other here
        ui::Rect focus, open;
        bool openSelected = false;
        for (int i = std::max(0, int((scroll - kGridH) / kGridPitchY)) * kCols; i < int(entries_.size()); ++i) {
            const float x = kGridX + float(i % kCols) * kGridPitchX, y = kGridTop + ui::rowOf(size_t(i), kCols) * kGridPitchY - scroll;
            if (y > kGridBottom) break;
            const AppEntry& app = catalog_[size_t(entries_[size_t(i)])];
            ui::drawCover(vg, icons_, p_, app, x, y, kGridW, kGridH, 10);
            if (looks_.isNew(entryKey(app), today)) ui::drawNewBadge(vg, x + kGridW - 6, y + 6);
            const float y0 = std::max(y, kGridTop - 16), y1 = std::min(y + kGridH, kGridBottom);
            if (y1 > y0) hits_.push_back({Hit::Kind::App, i, {x, y0, kGridW, y1 - y0}});
            if (i == sel_) focus = {x, y, kGridW, kGridH};
            if (isRunning(app)) open = {x, y, kGridW, kGridH}, openSelected = i == sel_;
        }
        if (open.w > 0) {  // the glow of a row at the top goes on above it, one that scrolls away does not
            const float room = 24 * std::clamp(1 - (kGridTop - open.y) / 16, 0.0f, 1.0f);
            nvgSave(vg);
            nvgScissor(vg, kRailW, kGridTop - 16 - room, 1280 - kRailW, kGridBottom - kGridTop + 16 + room);
            drawOpen(vg, open, 10, openSelected);
            nvgRestore(vg);
        }
        if (zone_ == Zone::Apps && focus.w > 0) ui::focusRing(vg, focus.x, focus.y, focus.w, focus.h, 10);
        nvgRestore(vg);
    }
    if (!tabs_.empty()) {  // the tab, and what is selected
        const float x = kGridX + ui::text(vg, kGridX, 50, tabs_[size_t(tab_)].name, 34, theme::kBold, theme::white()) + 20;
        if (const AppEntry* e = selected()) {
            const std::string line = lineOf(*e);
            const GreenyCounts c = greenyOf(*e);
            const float room = right - x - (c.any() ? ui::countsWidth(vg, 19, c) + 20 : 0);
            const float wide = ui::text(vg, x, 53, e->name + ", " + line, 19, theme::kMedium, theme::white(0.85f), NVG_ALIGN_LEFT, room);
            ui::drawCounts(vg, x + wide + 20, 53, 19, c, theme::white(0.85f));
        }
    }
    if (!railName.empty()) {  // the name of the focused icon, over the covers
        const float w = ui::textWidth(vg, railName, 18, theme::kSemiBold) + 32;
        ui::fillRound(vg, kRailW + 4, railCy - 20, w, 40, 12, theme::panel());
        ui::text(vg, kRailW + 20, railCy, railName, 18, theme::kSemiBold, theme::white());
    }
    drawFooter(vg, false, kGridX);
}

void HomeScreen::drawCard(NVGcontext* vg, int index, float cx, float cy, float w, float h, float alpha, bool main) {
    const AppEntry& e = catalog_[size_t(entries_[size_t(index)])];
    const float x = cx - w / 2, y = cy - h / 2, k = w / kBigW, r = 26 * k;
    ui::fillRound(vg, x, y, w, h, r, nvgRGB(0x17, 0x1a, 0x22));  // solid: the cards overlap a little
    nvgSave(vg);
    nvgGlobalAlpha(vg, alpha);
    IconSource src;
    int image = 0;
    bool art = false;
    if (const std::string path = ui::artOf(p_, e, ArtKind::Card); !path.empty()) {
        src.realPath = path;
        image = icons_.get(path, src, int(kBigW), int(kBigH), Fit::Crop).image;
        art = true;
    } else if (ui::ownIconSource(p_, e, src)) {
        const Icon icon = icons_.get(entryKey(e), src, 0, 0, Fit::Strong);
        if (homeBlurred(settings_)) image = icon.image;
        else if (icon.image) ui::fillRound(vg, x, y, w, h, r, icon.edge);  // blur is off: its colour, as behind the screen
    }
    if (const int paused = main && isRunning(e) ? ui::pausedPicture(entryKey(e)) : 0) image = paused, art = true;
    if (image) {
        int iw = 0, ih = 0;
        nvgImageSize(vg, image, &iw, &ih);
        const float s = std::max(w / float(iw), h / float(ih)), pw = float(iw) * s, ph = float(ih) * s;
        ui::fillImageAt(vg, image, {x, y, w, h}, r, {x + (w - pw) / 2, y + (h - ph) / 2, pw, ph});
    }
    if (!art) ui::drawIcon(vg, icons_, p_, e, x + w - (260 + 60) * k, y + (h - 260 * k) / 2, 260 * k, 36 * k);
    if (main) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, y, w, h, r);
        nvgFillPaint(vg, nvgLinearGradient(vg, x, y, x + w * 0.65f, y, theme::shade(0.85f), theme::shade(0)));
        nvgFill(vg);
    }
    nvgRestore(vg);
}

void HomeScreen::drawStage(NVGcontext* vg, uint64_t now, int battery) {
    drawSoftBackdrop(vg, now, 400);
    drawTop(vg, now, battery, Who::Name);
    const AppEntry* e = selected();
    if (!e) {
        drawEmpty(vg, kM, 300);
    } else {
        const ui::EnterScope enter(vg, 100);
        const TabScope tab(vg, tabCome(now), 0);
        const float there = tabAlpha(tabCome(now));  // the cards have an alpha of their own
        const float at = scroll_.value(now);
        const int n = int(entries_.size()), middle = std::clamp(int(std::lround(at)), 0, n - 1);
        const auto drawOpenCard = [&](int i, const ui::Rect& card, float scale) {
            if (!isRunning(catalog_[size_t(entries_[size_t(i)])])) return;
            ui::openGlow(vg, card, 26 * scale, i == middle && zone_ == Zone::Apps);
            ui::drawOpenBadge(vg, card.x + 26 * scale, card.y + 22 * scale, 18 * scale);
        };
        for (int i = std::max(0, middle - 2); i <= std::min(n - 1, middle + 2); ++i) {
            if (i == middle) continue;
            const float d = float(i) - at;
            if (std::fabs(d) > 1.7f) continue;
            const float k = std::max(kSideScale, 1 - (1 - kSideScale) * std::fabs(d));
            const ui::Rect r {640 + d * kCardPitch - kBigW * k / 2, kCardCy - kBigH * k / 2, kBigW * k, kBigH * k};
            drawCard(vg, i, r.x + r.w / 2, kCardCy, r.w, r.h, 0.55f * there, false);
            drawOpenCard(i, r, k);
            hits_.push_back({Hit::Kind::App, i, r});
        }
        const float d = float(middle) - at, k = 1 - (1 - kSideScale) * std::min(1.0f, std::fabs(d));
        const ui::Rect r {640 + d * kCardPitch - kBigW * k / 2, kCardCy - kBigH * k / 2, kBigW * k, kBigH * k};
        drawCard(vg, middle, r.x + r.w / 2, kCardCy, r.w, r.h, there, true);
        drawOpenCard(middle, r, k);
        hits_.push_back({Hit::Kind::App, middle, r});
        if (zone_ == Zone::Apps) ui::focusRing(vg, r.x, r.y, r.w, r.h, 26 * k);
        if (middle == sel_ && std::fabs(d) < 0.5f) {
            nvgSave(vg);
            nvgGlobalAlpha(vg, (1 - 2 * std::fabs(d)) * there);
            const float x = r.x + 40, bottom = r.y + r.h - 34;
            drawPills(vg, x, bottom - ui::kPillH);
            const std::string line = lineOf(*e);
            const float wide = ui::text(vg, x, bottom - ui::kPillH - 30, line, 20, theme::kMedium, theme::white(), NVG_ALIGN_LEFT, 520);
            ui::drawCounts(vg, x + wide + 24, bottom - ui::kPillH - 30, 20, greenyOf(*e), theme::white());
            ui::drawLogo(vg, icons_, p_, *e, x, bottom - ui::kPillH - 60, 420, 170);
            nvgRestore(vg);
        }
    }
    const float w = float(shortcuts_.size()) * (kStripSize + kStripGap) - kStripGap;
    for (size_t i = 0; i < shortcuts_.size(); ++i) {
        const float x = 640 - w / 2 + float(i) * (kStripSize + kStripGap);
        const bool on = shortcuts_[i].action == Action::Transfer && usbOn_;
        const bool focused = zone_ == Zone::Strip && zoneIndex_ == int(i);
        ui::fillRound(vg, x, kStripY, kStripSize, kStripSize, 18, on ? theme::white() : theme::white(0.14f));
        ui::drawSymbol(vg, shortcuts_[i].symbol, x + kStripSize / 2, kStripY + kStripSize / 2, 32, on ? theme::ink() : theme::white());
        hits_.push_back({Hit::Kind::Shortcut, int(i), {x - 8, kStripY - 8, kStripSize + 16, kStripSize + 16}});
        if (focused) {
            ui::focusRing(vg, x, kStripY, kStripSize, kStripSize, 18);
            ui::text(vg, x + kStripSize / 2, kStripY + kStripSize + 24, shortcuts_[i].label, 18, theme::kSemiBold, theme::white(), NVG_ALIGN_CENTER);
        }
    }
    drawFooter(vg, true, kM);
}

void HomeScreen::drawRow(NVGcontext* vg, int i, float y, Symbol symbol, const std::string& label, bool faint) {
    const float x = kPanelX + 26, w = kPanelW - 52;
    ui::panelRow(vg, x, y, w, symbol, label, faint, i == optionFocus_);
    hits_.push_back({Hit::Kind::Option, i, {x, y, w, 56}});
}

void HomeScreen::drawUsers(NVGcontext* vg) {
    ui::text(vg, kPanelX + 26, 70, "Who is playing?", 24, theme::kBold, theme::white());
    ui::text(vg, kPanelX + 26, 101, "Games start as this user.", 16, theme::kMedium, theme::muted());
    float y = 140;
    for (int i = firstRow(); i < std::min(panelRows(), firstRow() + kPanelRows); ++i, y += kPanelPitch)
        if (i == int(people_.size())) drawRow(vg, i, y, Symbol::Clock, "Play time", false);
        else drawRow(vg, i, y, i == person_ ? Symbol::Check : Symbol::User, people_[size_t(i)].name, false);
}

void HomeScreen::drawOptions(NVGcontext* vg, uint64_t now) {
    const AppEntry* e = selected();
    if (!e && !usersOpen_) return;
    const float t = panel_.value(now);
    ui::clearHints();
    hits_.clear();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, theme::shade(0.55f * t));
    nvgFill(vg);
    nvgSave(vg);
    nvgTranslate(vg, (1 - t) * (kPanelW + 20), 0);
    const auto list = optionList();
    ui::fillRound(vg, kPanelX, 20, kPanelW, 146 + float(std::min(panelRows(), kPanelRows)) * kPanelPitch, 28, theme::panel());
    if (usersOpen_) {
        drawUsers(vg);
        nvgRestore(vg);
        ui::drawHint(vg, theme::kRight, "B", "Back");
        return;
    }
    const float x = kPanelX + 26, w = kPanelW - 52;
    ui::drawIcon(vg, icons_, p_, *e, x, 46, 72, 14);
    ui::text(vg, x + 90, 70, e->name, 22, theme::kBold, theme::white(), NVG_ALIGN_LEFT, w - 90);
    ui::text(vg, x + 90, 97, lineOf(*e), 16, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, w - 90);
    float y = 140;
    if (groups_) {  // where it can go. More than fit: the list follows the focus
        const int n = panelRows(), first = firstRow();
        for (int i = first; i < std::min(n, first + kPanelRows); ++i, y += kPanelPitch) {
            const bool fresh = i == n - 1, here = !fresh && inGroup(layout_, i, *e);
            const std::string name = fresh ? "New group\xE2\x80\xA6" : layout_.groups[size_t(i)].name;
            drawRow(vg, i, y, fresh ? Symbol::Plus : here ? Symbol::Check : Symbol::Folder, name.empty() ? "No name" : name, here);
        }
        nvgRestore(vg);
        ui::drawHint(vg, theme::kRight, "B", "Back");
        return;
    }
    for (size_t i = 0; i < list.size(); ++i, y += kPanelPitch) {
        Symbol s = Symbol::Play;
        std::string label;
        switch (list[i]) {
            case Option::Start: label = isRunning(*e) ? "Go back to it" : "Start"; break;
            case Option::Details: s = Symbol::Gear, label = "Launch options"; break;
            case Option::Look: s = Symbol::Picture, label = "Artwork and icon"; break;
            case Option::Group: s = Symbol::Folder, label = isPinned(layout_, *e) ? "Move to a group" : "Add to a group"; break;
            case Option::Pin:
                s = isPinned(layout_, *e) ? Symbol::Unpin : Symbol::Pin;
                label = isPinned(layout_, *e) ? "Remove from this screen" : "Keep on this screen";
                break;
            case Option::Manage: s = Symbol::Sd, label = "Updates, save data and space"; break;
            case Option::Delete: s = Symbol::Sd, label = "Space and delete"; break;
            case Option::Close: s = Symbol::Cross, label = closeArmed_ ? "Confirm: unsaved play is lost" : "Close it"; break;
        }
        const bool main = i == 0, danger = list[i] == Option::Close;
        ui::fillRound(vg, x, y, w, 56, 16, main ? theme::white() : danger ? theme::danger() : theme::soft());
        ui::drawSymbol(vg, s, x + 30, y + 28, 24, main ? theme::ink() : theme::white());
        ui::text(vg, x + 58, y + 28, label, 18, theme::kSemiBold, main ? theme::ink() : theme::white(), NVG_ALIGN_LEFT, w - 70);
        if (list[i] == Option::Details && options_)  // what Start does
            ui::text(vg, x + w - 18, y + 28, startModeName(startModeOf(options_->get(entryKey(*e)), *e)), 16, theme::kMedium, theme::muted(), NVG_ALIGN_RIGHT);
        hits_.push_back({Hit::Kind::Option, int(i), {x, y, w, 56}});
        if (int(i) == optionFocus_) ui::focusRing(vg, x, y, w, 56, 16);
    }
    nvgRestore(vg);
    ui::drawHint(vg, theme::kRight, "B", "Back");
}

// The backgrounds of the apps around the selected one, so that they are there when it moves.
void HomeScreen::prepareNext(uint64_t now) {
    const AppEntry* e = selected();
    std::string at = std::to_string(tab_) + "/" + std::to_string(sel_) + "/" + (e ? entryKey(*e) : std::string());
    if (at == preparedAt_ && now < preparedMs_ + 1000) return;  // artwork that was found meanwhile
    preparedAt_ = std::move(at), preparedMs_ = now;
    const int n = int(entries_.size()), row = settings_.style == kArcade ? kCols : 0;
    std::vector<int> order;
    auto add = [&](int i) {
        if (i >= 0 && i < n && i != sel_ && std::find(order.begin(), order.end(), i) == order.end()) order.push_back(i);
    };
    const int ahead = before_ > sel_ ? -1 : 1;  // it often goes on the same way
    add(sel_ + ahead), add(sel_ - ahead);
    if (row) add(sel_ + row), add(sel_ - row);
    add(sel_ + 2 * ahead);
    const size_t sharp = order.size();
    for (int d = 2; d < n && order.size() < 64; ++d) add(sel_ + d), add(sel_ - d);
    std::vector<const AppEntry*> apps;
    apps.reserve(order.size());
    for (const int i : order) apps.push_back(&catalog_[size_t(entries_[size_t(i)])]);
    ui::prepareBackdrops(icons_, p_, apps, sharp);
}

void HomeScreen::draw(NVGcontext* vg, uint64_t now, int battery) {
    hits_.clear();
    const int step = sel_ - before_;
    const bool rows = settings_.style == kArcade && (tabMove_.running(now) || ui::rowOf(size_t(sel_), kCols) != ui::rowOf(size_t(before_), kCols));
    const int side = tabMove_.running(now) ? tabSide_ : step > 0 ? 1 : step < 0 ? -1 : 0;
    ui::setBackdropApp(icons_, p_, selected(), rows ? 0 : side, rows ? side : 0);
    prepareNext(now);
    switch (settings_.style) {
        case kSkyline: drawSkyline(vg, now, battery); break;
        case kArcade: drawArcade(vg, now, battery); break;
        case kStage: drawStage(vg, now, battery); break;
        default: drawCinema(vg, now, battery); break;
    }
    if (options_open_) drawOptions(vg, now);
}

}  // namespace ltnx
