#include "screens/start_screen.hpp"

#include <nanovg.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <unordered_map>

#include "core/clock.hpp"
#include "core/log.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr float kStripTop = 118;
constexpr const char* kNameless = "Name this group";  // in edit mode
constexpr float kGridTop = kStripTop + kGroupHeader;  // 156
constexpr float kScreenW = 1280;
constexpr float kScreenH = 720;
constexpr uint64_t kScrollMs = 250;
constexpr uint64_t kLongPressMs = 600;

// Tile options bar, as in the mockup: 112 px at the bottom, 92 px buttons 20 px apart.
constexpr float kBarH = 112;
constexpr float kBarTop = 720 - kBarH;
constexpr float kBarItemW = 92;
constexpr float kBarItemGap = 20;
constexpr float kBarIcon = 46;
constexpr float kBarIconTop = kBarTop + 20;

int iconPx(TileSize s) {
    switch (s) {
        case TileSize::Small: return 70;
        case TileSize::Medium:
        case TileSize::Wide: return 148;
        case TileSize::Large: return 256;  // NRO icons are 256: drawn slightly larger
    }
    return 148;
}

const char* sizeWord(TileSize s) {
    switch (s) {
        case TileSize::Small: return "Small tile";
        case TileSize::Medium: return "Medium tile";
        case TileSize::Wide: return "Wide tile";
        case TileSize::Large: return "Large tile";
    }
    return "";
}

float doneWidth(NVGcontext* vg) {
    nvgFontFace(vg, theme::kSemiBold);
    nvgFontSize(vg, 17);
    return nvgTextBounds(vg, 0, 0, "Done", nullptr, nullptr) + 44;
}

}  // namespace

void StartScreen::setData(const StartLayout& layout, const std::vector<AppEntry>& catalog) {
    // Tiles arrive in parts (system tiles first). Until the user does something the view is
    // the saved one, or the left end.
    const std::string keep = !touched_ || tiles_.empty() ? pendingKey_ : tiles_[size_t(sel_)].key;
    bool found = false;
    catalog_ = catalog;
    // Mid-move the screen's own copy is newer; it is saved when the tile is put down.
    if (!held_ && !zoomHeld_) layout_ = layout;
    if (edit_ && touchActive_) touchActive_ = dragging_ = false;  // tile numbers change below
    relayout();
    if (zoom_) layoutZoom();
    sel_ = 0;
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (tiles_[i].key == keep) {
            sel_ = int(i);
            found = true;
            break;
        }
    if (tiles_.empty()) {
        bar_ = false;
        return;  // keep pendingKey_/pendingScroll_ until tiles exist
    }
    if (!touched_) scroll_ = found ? pendingScroll_ : 0;
    scroll_ = std::clamp(scroll_, 0.0f, maxScroll());
    scrollAnim_.set(scroll_);
    // The saved view should show the selected tile; if not (layout changed), bring it in.
    const Rect& r = tiles_[size_t(sel_)].rect;
    if (r.x - scroll_ < 0 || r.x + r.w - scroll_ > kScreenW) {
        scrollAnim_.set(std::clamp(r.x - kStripPad, 0.0f, maxScroll()));
        scroll_ = scrollAnim_.to;
    }
}

void StartScreen::relayout() {
    tiles_.clear();
    groups_.clear();

    // Look up entries by key. A merged forwarder can also be pinned by its game ID.
    std::unordered_map<std::string, int> byKey;
    for (size_t i = 0; i < catalog_.size(); ++i)
        for (const auto& k : keysOf(catalog_[i])) byKey.emplace(k, int(i));

    NVGcontext* vg = p_.nvg();
    float x = kStripPad;
    for (size_t gi = 0; gi < layout_.groups.size(); ++gi) {
        const auto& g = layout_.groups[gi];
        std::vector<TileSize> sizes;
        std::vector<int> refs;
        for (int shown : orderTiles(g, edit_ ? 0 : settings_.tileOrder, usage_)) {
            const size_t ti = size_t(shown);
            if (!byKey.count(g.tiles[ti].key)) continue;  // not installed now: kept in start.json, not shown
            sizes.push_back(g.tiles[ti].size);
            refs.push_back(int(ti));
        }
        if (refs.empty()) continue;
        GroupGrid grid = placeTiles(sizes);
        float gridW = float(grid.columns) * kPitch - kGap;
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 20);
        const char* name = edit_ && g.name.empty() ? kNameless : g.name.c_str();
        float nameW = nvgTextBounds(vg, 0, 0, name, nullptr, nullptr);
        for (size_t i = 0; i < refs.size(); ++i) {
            Span sp = spanOf(sizes[i]);
            Tile t;
            t.key = g.tiles[size_t(refs[i])].key;
            t.size = sizes[i];
            t.entry = byKey[t.key];
            t.group = int(gi);
            t.index = refs[i];
            t.rect = {x + float(grid.cells[i].col) * kPitch, kGridTop + float(grid.cells[i].row) * kPitch,
                      float(sp.cols) * kPitch - kGap, float(sp.rows) * kPitch - kGap};
            tiles_.push_back(std::move(t));
        }
        float w = std::max(gridW, nameW);
        groups_.push_back({g.name, x, w, int(gi)});
        x += w + kGroupGap;
    }
    contentW_ = groups_.empty() ? 0 : x - kGroupGap + kStripPad;
    addRect_ = {x, kGridTop, 2 * kPitch - kGap, 2 * kPitch - kGap};
    if (edit_) contentW_ = x + addRect_.w + kStripPad;
    if (sel_ >= int(tiles_.size())) sel_ = std::max(0, int(tiles_.size()) - 1);
}

void StartScreen::refresh() {
    const std::string keep = tiles_.empty() ? std::string() : tiles_[size_t(sel_)].key;
    relayout();
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (tiles_[i].key == keep) {
            sel_ = int(i);
            break;
        }
    scrollAnim_.set(std::clamp(scrollAnim_.to, 0.0f, maxScroll()));
}

void StartScreen::setUsage(std::map<std::string, TileUsage> usage) {
    usage_ = std::move(usage);
    if (settings_.tileOrder && !edit_ && !touchActive_) refresh();
}

void StartScreen::setHeader(std::string user,
                            const SystemInfo& si) {
    user_ = std::move(user);
    si_ = si;
}

bool StartScreen::leaveModes(uint64_t now) {
    bool left = false;
    Input b;
    b.down = BtnB;  // what B does: put down, then close
    for (int i = 0; i < 4 && (bar_ || edit_ || zoom_); ++i) left = true, handle(b, now);
    return left;
}

void StartScreen::setStatus(std::string text, bool error) {
    status_ = std::move(text);
    statusError_ = error;
}

void StartScreen::restore(const UiState& s) {
    pendingKey_ = s.selected;
    pendingScroll_ = s.scroll;
}

UiState StartScreen::state() const {
    UiState s;
    s.selected = tiles_.empty() ? pendingKey_ : tiles_[size_t(sel_)].key;
    s.scroll = tiles_.empty() ? pendingScroll_ : scrollAnim_.to;
    return s;
}

void StartScreen::select(const AppEntry& e) {
    touched_ = true;
    auto keys = keysOf(e);
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (std::find(keys.begin(), keys.end(), tiles_[i].key) != keys.end()) {
            sel_ = int(i);
            ensureVisible(sel_, 0);
            scrollAnim_.set(scrollAnim_.to);
            return;
        }
}

const AppEntry* StartScreen::selected() const {
    if (tiles_.empty()) return nullptr;
    return &catalog_[size_t(tiles_[size_t(sel_)].entry)];
}

float StartScreen::maxScroll() const { return std::max(0.0f, contentW_ - kScreenW); }

void StartScreen::scrollTo(float target, uint64_t now, bool animate) {
    target = std::clamp(target, 0.0f, maxScroll());
    float current = scrollAnim_.value(now);
    if (animate && std::fabs(target - current) > 0.5f) scrollAnim_.animate(current, target, now, kScrollMs);
    else scrollAnim_.set(target);
}

// Like CSS scrollIntoView with 72 px scroll padding: move only as far as needed.
void StartScreen::ensureVisible(int index, uint64_t now) {
    const Rect& r = tiles_[size_t(index)].rect;
    float target = scrollAnim_.to;
    if (r.x - target < kStripPad) target = r.x - kStripPad;
    if (r.x + r.w - target > kScreenW - kStripPad) target = r.x + r.w - (kScreenW - kStripPad);
    scrollTo(target, now, true);
}

int StartScreen::hitTest(float x, float y) const {
    float sx = x + scrollAnim_.to;
    for (size_t i = 0; i < tiles_.size(); ++i) {
        const Rect& r = tiles_[i].rect;
        if (sx >= r.x && sx < r.x + r.w && y >= r.y && y < r.y + r.h) return int(i);
    }
    return -1;
}

// ---- Tile options bar ----

std::vector<StartScreen::BarItem> StartScreen::barItems() const {
    std::vector<BarItem> items {BarItem::Resize, BarItem::Unpin, BarItem::Reset};
    const AppEntry* sel = selected();
    if (!sel || sel->kind != AppEntry::Kind::Builtin) {
        items.push_back(BarItem::Details);
        items.push_back(BarItem::Look);
    }
    if (const AppEntry* e = sel; e && e->kind == AppEntry::Kind::Homebrew) {
        items.push_back(BarItem::LaunchOnce);
        if (e->appId) items.push_back(BarItem::Forwarder);
    }
    if (sel && isRunning(*sel)) items.push_back(BarItem::Close);
    items.push_back(BarItem::Done);
    return items;
}

int StartScreen::barHit(float x, float y) const {
    if (y < kBarTop) return -1;
    auto items = barItems();
    for (size_t i = 0; i + 1 < items.size(); ++i) {
        float ix = theme::kMarginLeft + float(i) * (kBarItemW + kBarItemGap);
        if (x >= ix && x < ix + kBarItemW) return int(i);
    }
    float dw = doneWidth(p_.nvg());
    if (x >= kScreenW - theme::kMarginRight - dw && x < kScreenW - theme::kMarginRight && y >= kBarTop + 32 &&
        y < kBarTop + 80)
        return int(items.size()) - 1;
    return -1;
}

void StartScreen::openBar() {
    if (tiles_.empty()) return;
    bar_ = true;
    barFocus_ = 0;
    resetArmed_ = closeArmed_ = false;
    if (settings_.motion) barAnim_.animate(0, 1, lastNow_, 250);
    else barAnim_.set(1);
}

void StartScreen::setSettings(const AppSettings& s) {
    const bool reorder = settings_.tileOrder != s.tileOrder;
    settings_ = s;
    if (reorder) refresh();
    if (!s.motion) {  // settle every slide where it is heading
        for (auto& [key, st] : live_) st.slide.set(st.back ? 1.0f : 0.0f);
        barAnim_.set(1);
    }
}

bool StartScreen::isLive(const Tile& t) const {
    if (t.size == TileSize::Small || !settings_.liveTiles) return false;
    std::string big, small;
    return liveFace(catalog_[size_t(t.entry)], big, small);
}

// What a live tile shows on its back: built-in tiles only for now.
bool StartScreen::liveFace(const AppEntry& e, std::string& big, std::string& small) const {
    if (e.kind != AppEntry::Kind::Builtin) {
        auto it = appFaces_.find(entryKey(e));
        if (it == appFaces_.end()) return false;
        big = it->second.first;
        small = it->second.second;
        return true;
    }
    char buf[96];
    auto gb = [](uint64_t bytes) { return double(bytes) / 1e9; };
    if (e.nroPath == "sdcard" && sys_.hasSd) {
        std::snprintf(buf, sizeof buf, "%.0f GB free", gb(sys_.sdFree));
        big = buf;
        std::snprintf(buf, sizeof buf, "of %.0f GB", gb(sys_.sdTotal));
        small = buf;
        return true;
    }
    if (e.nroPath == "temperature" && sys_.hasTemp) {
        big = temperatureText(sys_.socC, settings_);
        small = sys_.hasPcbTemp ? "SoC, board " + temperatureText(sys_.pcbC, settings_) : "SoC";
        return true;
    }
    if (e.nroPath == "network" && sys_.hasNet) {
        big = sys_.ip.empty() ? "Offline" : sys_.ip;
        small = !sys_.connected ? (sys_.ip.empty() ? "Not connected" : "No internet") : sys_.wired ? "Wired" : "Wi-Fi";
        return true;
    }
    return false;
}

bool StartScreen::animating(uint64_t now) const {
    if (scrollAnim_.running(now) || touchActive_ || zoomAnim_.running(now) || barAnim_.running(now)) return true;
    for (const auto& [key, st] : live_)
        if (st.slide.running(now)) return true;
    return false;
}

// The mockup's rhythm: every 3.5 s, wide live tiles show their live face three
// ticks out of four, other live tiles one tick out of three, staggered.
bool StartScreen::update(uint64_t now) {
    lastNow_ = now;
    if (!settings_.liveTiles || edit_) return false;  // tiles hold still while editing
    if (lastTick_ && now - lastTick_ < 3500) return false;
    const bool first = lastTick_ == 0;
    lastTick_ = now;
    ++tick_;
    bool changed = false;
    int n = 0;
    for (const auto& t : tiles_) {
        if (!isLive(t)) continue;
        const bool wide = t.size == TileSize::Wide || t.size == TileSize::Large;
        const bool back = !settings_.motion || (wide ? (tick_ + n) % 4 != 3 : (tick_ + n) % 3 == 0);
        ++n;
        LiveState& st = live_[t.key];
        if (back == st.back && !first) continue;
        st.back = back;
        const float x = t.rect.x - scrollAnim_.to;
        const bool visible = x < kScreenW && x + t.rect.w > 0;
        if (settings_.motion && visible && !first) st.slide.animate(st.slide.value(now), back ? 1 : 0, now, 350);
        else st.slide.set(back ? 1 : 0);
        changed = true;
    }
    return changed;
}

int StartScreen::nextWakeMs(uint64_t now) const {
    if (!settings_.liveTiles || !lastTick_ || edit_) return 1000;
    const uint64_t due = lastTick_ + 3500;
    return due > now ? int(due - now) : 0;
}

StartScreen::Action StartScreen::runBarItem(BarItem item, uint64_t now) {
    if (item != BarItem::Reset) resetArmed_ = false;
    if (item != BarItem::Close) closeArmed_ = false;
    switch (item) {
        case BarItem::Resize: {
            const Tile& t = tiles_[size_t(sel_)];
            TileRef& ref = layout_.groups[size_t(t.group)].tiles[size_t(t.index)];
            ref.size = nextTileSize(ref.size);
            relayout();
            ensureVisible(sel_, now);
            return Action::LayoutChanged;
        }
        case BarItem::Unpin: {
            const Tile t = tiles_[size_t(sel_)];
            auto& group = layout_.groups[size_t(t.group)];
            group.tiles.erase(group.tiles.begin() + t.index);
            if (group.tiles.empty()) layout_.groups.erase(layout_.groups.begin() + t.group);
            relayout();
            if (tiles_.empty()) bar_ = false;
            else {
                barFocus_ = std::min(barFocus_, int(barItems().size()) - 1);
                ensureVisible(sel_, now);
            }
            return Action::LayoutChanged;
        }
        case BarItem::Reset:
            if (!resetArmed_) {
                resetArmed_ = true;
                return Action::Redraw;
            }
            resetArmed_ = false;
            bar_ = false;
            return Action::ResetLayout;
        case BarItem::Details:
            bar_ = false;
            return Action::Details;
        case BarItem::Look:
            bar_ = false;
            return Action::Look;
        case BarItem::Close:
            if (!closeArmed_) {
                closeArmed_ = true;
                return Action::Redraw;
            }
            closeArmed_ = bar_ = false;
            return Action::CloseApp;
        case BarItem::LaunchOnce:
            bar_ = false;
            return Action::LaunchOnce;
        case BarItem::Forwarder:
            bar_ = false;
            return Action::LaunchForwarder;
        case BarItem::Done:
            bar_ = false;
            return Action::Redraw;
    }
    return Action::Redraw;
}

StartScreen::Action StartScreen::handleBar(const Input& in, uint64_t now) {
    if (in.down & (BtnB | BtnX)) {
        bar_ = false;
        return Action::Redraw;
    }
    auto items = barItems();
    if (in.down & BtnA) return runBarItem(items[size_t(barFocus_)], now);
    int dx = (in.down & BtnRight) ? 1 : (in.down & BtnLeft) ? -1 : 0;
    if (dx) {
        barFocus_ = std::clamp(barFocus_ + dx, 0, int(items.size()) - 1);
        resetArmed_ = closeArmed_ = false;
        return Action::Redraw;
    }
    // L and R pick another tile without closing the bar.
    int step = (in.down & BtnR) ? 1 : (in.down & BtnL) ? -1 : 0;
    if (step) {
        sel_ = std::clamp(sel_ + step, 0, int(tiles_.size()) - 1);
        barFocus_ = std::min(barFocus_, int(barItems().size()) - 1);
        resetArmed_ = closeArmed_ = false;
        ensureVisible(sel_, now);
        return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

// ---- Input ----

bool StartScreen::jumpGroup(int dir, uint64_t now) {
    if (tiles_.empty()) return false;
    const int group = tiles_[size_t(sel_)].group;
    int at = -1;
    for (size_t i = 0; i < groups_.size(); ++i)
        if (groups_[i].index == group) at = int(i);
    at += dir;
    if (at < 0 || at >= int(groups_.size())) return false;
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (tiles_[i].group == groups_[size_t(at)].index) {
            sel_ = int(i);
            break;
        }
    // The group's start goes to the left edge, so its tiles are in view.
    scrollTo(groups_[size_t(at)].x - kStripPad, now, settings_.motion);
    return true;
}

StartScreen::Action StartScreen::handle(const Input& in, uint64_t now) {
    if ((in.down & ~uint32_t(BtnB)) || in.touchBegan) touched_ = true;  // B does nothing here
    lastNow_ = now;
    if (zoom_) return handleZoom(in, now);
    if (!held_ && !groups_.empty() && ((in.down & BtnStickR) || in.pinch < 0)) {
        openZoom(now);
        return Action::Redraw;
    }
    if (edit_) return handleEdit(in, now);
    if (in.down & BtnPlus) return Action::Exit;
    Action result = in.redraw ? Action::Redraw : Action::None;
    if (in.down && !status_.empty()) {
        status_.clear();
        result = Action::Redraw;
    }

    // Touch. A press selects the tile under the finger; lifting on that same
    // tile launches it. Holding it opens Tile options. Dragging scrolls.
    if (in.touchBegan) {
        touchActive_ = true;
        dragging_ = false;
        longPressed_ = false;
        touchStart_ = now;
        touchX0_ = in.tx;
        touchY0_ = in.ty;
        scroll0_ = scrollAnim_.value(now);
        scrollAnim_.set(scroll0_);
        const bool inBar = bar_ && in.ty >= kBarTop;
        pressed_ = inBar ? -1 : hitTest(in.tx, in.ty);
        if (pressed_ >= 0) {
            if (pressed_ != sel_) resetArmed_ = closeArmed_ = false;
            sel_ = pressed_;
            result = Action::Redraw;
        }
    }
    if (touchActive_ && (in.touching || in.touchEnded) && !(bar_ && touchY0_ >= kBarTop)) {
        float dx = in.tx - touchX0_;
        if (!dragging_ && !longPressed_ && (std::fabs(dx) > 12 || std::fabs(in.ty - touchY0_) > 12)) dragging_ = true;
        if (dragging_) {
            scrollTo(scroll0_ - dx, now, false);
            result = Action::Redraw;
        }
    }
    if (touchActive_ && in.touching && !dragging_ && !longPressed_ && pressed_ >= 0 && !bar_ &&
        now - touchStart_ >= kLongPressMs) {
        longPressed_ = true;
        openBar();
        return Action::Redraw;
    }
    if (in.touchEnded && touchActive_) {
        touchActive_ = false;
        if (longPressed_ || dragging_) return Action::Redraw;
        if (bar_) {
            if (touchY0_ >= kBarTop) {
                int i = barHit(in.tx, in.ty);
                if (i >= 0 && i == barHit(touchX0_, touchY0_)) {
                    barFocus_ = i;
                    return runBarItem(barItems()[size_t(i)], now);
                }
            }
            return Action::Redraw;  // a tap on a tile only selects it while the bar is open
        }
        int hit = hitTest(in.tx, in.ty);
        if (in.ty < 110 && in.tx >= userX0_ && in.tx < userX1_) return Action::Lock;  // the name or picture
        if (hit >= 0 && hit == pressed_) {
            sel_ = hit;
            return Action::Launch;
        }
        return Action::Redraw;
    }
    if (touchActive_) return result;  // buttons wait while a finger is down

    if (bar_) {
        Action a = handleBar(in, now);
        return a == Action::None ? result : a;
    }

    if (in.down & (BtnZL | BtnZR)) return jumpGroup((in.down & BtnZR) ? 1 : -1, now) ? Action::Redraw : result;
    if (in.down & BtnY) return Action::AllApps;
    if (in.down & BtnR) return Action::Charms;
    if (in.down & BtnMinus) {
        openEdit(now);
        return Action::Redraw;
    }
    if (tiles_.empty()) return result;
    if (in.down & BtnA) return Action::Launch;
    if (in.down & BtnL) {  // straight to the app's page
        const AppEntry* e = selected();
        return e && e->kind != AppEntry::Kind::Builtin ? Action::Details : result;
    }
    if (in.down & BtnX) {
        openBar();
        return Action::Redraw;
    }

    int dx = (in.down & BtnRight) ? 1 : (in.down & BtnLeft) ? -1 : 0;
    int dy = (in.down & BtnDown) ? 1 : (in.down & BtnUp) ? -1 : 0;
    if (dx || dy) {
        std::vector<Rect> rects;
        rects.reserve(tiles_.size());
        for (const auto& t : tiles_) rects.push_back(t.rect);
        // One direction at a time; horizontal wins when both are pressed.
        int next = moveFocus(rects, sel_, dx, dx ? 0 : dy);
        if (next >= 0) {
            sel_ = next;
            ensureVisible(sel_, now);
        }
        result = Action::Redraw;
    }
    return result;
}

// ---- Drawing ----

void StartScreen::drawTile(NVGcontext* vg, const Tile& t, float x, uint64_t now) {
    const AppEntry& e = catalog_[size_t(t.entry)];
    const Rect r {x, t.rect.y, t.rect.w, t.rect.h};

    if (e.kind == AppEntry::Kind::Builtin) {
        const NVGcolor bg = ui::builtinColor(e.nroPath);
        std::string big, small;
        const bool live = isLive(t) && liveFace(e, big, small);
        float v = 0;  // 0 = front, 1 = live face
        if (live) {
            auto it = live_.find(t.key);
            v = it == live_.end() ? (settings_.motion ? 0.0f : 1.0f) : it->second.slide.value(now);
        }
        nvgSave(vg);
        nvgScissor(vg, r.x, r.y, r.w, r.h);
        nvgBeginPath(vg);
        nvgRect(vg, r.x, r.y, r.w, r.h);
        nvgFillColor(vg, bg);
        nvgFill(vg);
        const float off = v * r.h;
        if (v < 1) {  // front: the symbol
            float size = t.size == TileSize::Small ? 34 : t.size == TileSize::Large ? 110 : 56;
            float lift = t.size == TileSize::Small ? 0 : 10;
            ui::drawSymbol(vg, ui::builtinSymbol(e.nroPath), r.cx(), r.cy() - lift - off, size, theme::white());
        }
        if (live && v > 0) {  // live face: big light text, a line under it
            const float fy = r.y + r.h - off;
            const bool wide = t.size == TileSize::Wide || t.size == TileSize::Large;
            nvgFontFace(vg, theme::kLight);
            float bigSize = wide ? 30 : 24;  // shrink a long value (an IP) until it fits
            nvgFontSize(vg, bigSize);
            while (bigSize > 16 && nvgTextBounds(vg, 0, 0, big.c_str(), nullptr, nullptr) > r.w - 28)
                nvgFontSize(vg, --bigSize);
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
            nvgFillColor(vg, theme::white());
            nvgText(vg, r.x + 14, fy + 12, ui::fitText(vg, big, r.w - 28).c_str(), nullptr);
            nvgFontFace(vg, theme::kRegular);
            nvgFontSize(vg, 15);
            nvgText(vg, r.x + 14, fy + 12 + (wide ? 33 : 26) + 4, ui::fitText(vg, small, r.w - 28).c_str(), nullptr);
        }
        if (t.size != TileSize::Small) {  // the name rides on each face
            nvgFontFace(vg, theme::kRegular);
            nvgFontSize(vg, 15);
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, theme::white());
            const std::string name = ui::fitText(vg, e.name, r.w - 24);
            const float ny = r.y + r.h - 8 - 10;
            if (v < 1) nvgText(vg, r.x + 12, ny - off, name.c_str(), nullptr);
            if (live && v > 0) nvgText(vg, r.x + 12, ny + r.h - off, name.c_str(), nullptr);
        }
        if (bar_ && &t == &tiles_[size_t(sel_)] && t.size != TileSize::Small) {
            float cx = r.x + r.w - 36, cy = r.y;
            nvgBeginPath(vg);
            nvgMoveTo(vg, cx, cy), nvgLineTo(vg, cx + 36, cy), nvgLineTo(vg, cx + 36, cy + 36), nvgClosePath(vg);
            nvgFillColor(vg, theme::white());
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgMoveTo(vg, cx + 18, cy + 9), nvgLineTo(vg, cx + 23, cy + 14), nvgLineTo(vg, cx + 32, cy + 4);
            nvgStrokeColor(vg, theme::ground());
            nvgStrokeWidth(vg, 3);
            nvgStroke(vg);
        }
        nvgRestore(vg);
        return;
    }

    const ui::EntryLook look = ui::lookOf(icons_, p_, e, iconPx(t.size));
    const Icon& icon = look.icon;

    // Live face (play time, last opened): the front slides up and away.
    std::string big, small;
    const bool live = isLive(t) && liveFace(e, big, small);
    float v = 0;
    if (live) {
        auto it = live_.find(t.key);
        v = it == live_.end() ? 0.0f : it->second.slide.value(now);
    }
    const float off = v * r.h;

    nvgSave(vg);
    nvgScissor(vg, r.x, r.y, r.w, r.h);
    if (live && v > 0) {
        const NVGcolor bg = look.colour;
        const float fy = r.y + r.h - off;
        nvgBeginPath(vg);
        nvgRect(vg, r.x, fy, r.w, r.h);
        nvgFillColor(vg, bg);
        nvgFill(vg);
        nvgBeginPath(vg);  // a light scrim keeps white text readable on pale icon colours
        nvgRect(vg, r.x, fy, r.w, r.h);
        nvgFillColor(vg, nvgRGBAf(0, 0, 0, 0.25f));
        nvgFill(vg);
        const bool wide = t.size == TileSize::Wide || t.size == TileSize::Large;
        nvgFontFace(vg, theme::kLight);
        float bigSize = wide ? 30 : 24;
        nvgFontSize(vg, bigSize);
        while (bigSize > 16 && nvgTextBounds(vg, 0, 0, big.c_str(), nullptr, nullptr) > r.w - 28) nvgFontSize(vg, --bigSize);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
        nvgFillColor(vg, theme::white());
        nvgText(vg, r.x + 14, fy + 12, ui::fitText(vg, big, r.w - 28).c_str(), nullptr);
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 15);
        nvgText(vg, r.x + 14, fy + 12 + (wide ? 37 : 30), ui::fitText(vg, small, r.w - 28).c_str(), nullptr);
        // Small icon and the name at the foot.
        float nameX = r.x + 12;
        if (icon.image) {
            nvgBeginPath(vg);
            nvgRect(vg, r.x + 12, fy + r.h - 8 - 24, 24, 24);
            nvgFillPaint(vg, nvgImagePattern(vg, r.x + 12, fy + r.h - 8 - 24, 24, 24, 0, icon.image, 1));
            nvgFill(vg);
            nameX += 32;
        }
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgText(vg, nameX, fy + r.h - 8 - 12, ui::fitText(vg, e.name, r.x + r.w - 12 - nameX).c_str(), nullptr);
    }
    nvgTranslate(vg, 0, -off);
    nvgBeginPath(vg);
    nvgRect(vg, r.x, r.y, r.w, r.h);
    nvgFillColor(vg, look.colour);
    nvgFill(vg);

    if (icon.image) {
        // Full-bleed, except wide tiles: the square icon centred on its own edge colour.
        float side = r.h;
        float ix = t.size == TileSize::Wide ? r.x + (r.w - side) / 2 : r.x;
        nvgBeginPath(vg);
        nvgRect(vg, ix, r.y, side, side);
        nvgFillPaint(vg, nvgImagePattern(vg, ix, r.y, side, side, 0, icon.image, 1));
        nvgFill(vg);
    } else {
        float size = t.size == TileSize::Small ? 30 : t.size == TileSize::Large ? 110 : 56;
        nvgFontFace(vg, theme::kLight);
        nvgFontSize(vg, size);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        float lift = t.size == TileSize::Small ? 0 : 10;
        nvgText(vg, r.cx(), r.cy() - lift, ui::initial(e.name).c_str(), nullptr);
    }

    if (t.size != TileSize::Small) {  // name label, with a scrim when it sits on art
        if (icon.image) {
            nvgBeginPath(vg);
            nvgRect(vg, r.x, r.y + r.h - 33, r.w, 33);
            nvgFillColor(vg, nvgRGBAf(4 / 255.0f, 20 / 255.0f, 28 / 255.0f, 0.72f));
            nvgFill(vg);
        }
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 15);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        nvgText(vg, r.x + 12, r.y + r.h - 8 - 10, ui::fitText(vg, e.name, r.w - 24).c_str(), nullptr);
    }

    // The tile Tile options works on: a white corner with a tick, as in the mockup.
    nvgTranslate(vg, 0, off);
    if (bar_ && &t == &tiles_[size_t(sel_)] && t.size != TileSize::Small) {
        float cx = r.x + r.w - 36, cy = r.y;
        nvgBeginPath(vg);
        nvgMoveTo(vg, cx, cy);
        nvgLineTo(vg, cx + 36, cy);
        nvgLineTo(vg, cx + 36, cy + 36);
        nvgClosePath(vg);
        nvgFillColor(vg, theme::white());
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgMoveTo(vg, cx + 18, cy + 9);
        nvgLineTo(vg, cx + 23, cy + 14);
        nvgLineTo(vg, cx + 32, cy + 4);
        nvgStrokeColor(vg, theme::ground());
        nvgStrokeWidth(vg, 3);
        nvgStroke(vg);
    }
    if (looks_.isNew(entryKey(e), uint64_t(std::time(nullptr))) && !(bar_ && &t == &tiles_[size_t(sel_)]))
        ui::drawNewBadge(vg, r.x + r.w, r.y);
    nvgRestore(vg);
}

void StartScreen::drawBar(NVGcontext* vg) {
    nvgSave(vg);
    nvgTranslate(vg, 0, (1 - barAnim_.value(lastNow_)) * kBarH);
    drawBarContent(vg);
    nvgRestore(vg);
}

void StartScreen::drawBarContent(NVGcontext* vg) {
    nvgBeginPath(vg);
    nvgRect(vg, 0, kBarTop, kScreenW, kBarH);
    nvgFillColor(vg, theme::bar());
    nvgFill(vg);

    auto items = barItems();
    for (size_t i = 0; i + 1 < items.size(); ++i) {
        float x = theme::kMarginLeft + float(i) * (kBarItemW + kBarItemGap);
        ui::Glyph g = ui::Glyph::Resize;
        const char* label = "";
        switch (items[i]) {
            case BarItem::Resize: g = ui::Glyph::Resize, label = "Resize"; break;
            case BarItem::Unpin: g = ui::Glyph::Unpin, label = "Unpin"; break;
            case BarItem::Reset: g = ui::Glyph::Reset, label = "Reset"; break;
            case BarItem::Details: g = ui::Glyph::Details, label = "App options"; break;
            case BarItem::LaunchOnce: g = ui::Glyph::PlayOnce, label = "Launch once"; break;
            case BarItem::Forwarder: g = ui::Glyph::Forwarder, label = "Forwarder"; break;
            case BarItem::Look: g = ui::Glyph::Picture, label = "Picture"; break;
            case BarItem::Close: g = ui::Glyph::Close, label = "Close"; break;
            case BarItem::Done: break;
        }
        ui::drawGlyph(vg, g, x + (kBarItemW - kBarIcon) / 2, kBarIconTop, kBarIcon, theme::white());
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 15);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgFillColor(vg, theme::white());
        nvgText(vg, x + kBarItemW / 2, kBarIconTop + kBarIcon + 6, label, nullptr);
        if (int(i) == barFocus_) {
            nvgBeginPath(vg);
            nvgRect(vg, x - 2, kBarTop + 12, kBarItemW + 4, kBarH - 24);
            nvgStrokeWidth(vg, 3);
            nvgStrokeColor(vg, theme::white());
            nvgStroke(vg);
        }
    }

    // Right: the tile's name and size, then Done.
    const float dw = doneWidth(vg);
    const float dx = kScreenW - theme::kMarginRight - dw, dy = kBarTop + (kBarH - 48) / 2;
    nvgBeginPath(vg);
    nvgRect(vg, dx, dy, dw, 48);
    nvgFillColor(vg, theme::white());
    nvgFill(vg);
    nvgFontFace(vg, theme::kSemiBold);
    nvgFontSize(vg, 17);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::ground());
    nvgText(vg, dx + dw / 2, dy + 24, "Done", nullptr);
    if (barFocus_ == int(items.size()) - 1) {
        nvgBeginPath(vg);
        nvgRect(vg, dx - 5, dy - 5, dw + 10, 58);
        nvgStrokeWidth(vg, 3);
        nvgStrokeColor(vg, theme::white());
        nvgStroke(vg);
    }

    const float right = dx - 28;
    const float left = theme::kMarginLeft + float(items.size() - 1) * (kBarItemW + kBarItemGap);
    const AppEntry* e = selected();
    nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 24);
    if (e) nvgText(vg, right, kBarTop + 44, ui::fitText(vg, e->name, right - left).c_str(), nullptr);
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 15);
    const char* sub = resetArmed_   ? "Press Reset again for the default layout"
                      : closeArmed_ ? "Unsaved progress is lost. Press again to close"
                                    : sizeWord(tiles_[size_t(sel_)].size);
    nvgText(vg, right, kBarTop + 74, ui::fitText(vg, sub, right - left).c_str(), nullptr);
}

void StartScreen::drawHeader(NVGcontext* vg, int battery) {
    const float cy = 30 + 76 / 2.0f;
    float right = kScreenW - theme::kMarginRight;

    std::time_t now = std::time(nullptr);
    std::tm tm {};
    localtime_r(&now, &tm);
    const ClockText parts = clockText(tm, settings_, true);
    const std::string clock = parts.suffix.empty() ? parts.time : parts.time + " " + parts.suffix;
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 26);
    nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, kScreenW - theme::kMarginRight, cy, clock.c_str(), nullptr);
    right = kScreenW - theme::kMarginRight - nvgTextBounds(vg, 0, 0, clock.c_str(), nullptr, nullptr) - 8 - 12;

    if (battery >= 0) {
        char pct[16];
        std::snprintf(pct, sizeof pct, "%d%%", std::clamp(battery, 0, 100));
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 18);
        nvgText(vg, right, cy, pct, nullptr);
        right -= nvgTextBounds(vg, 0, 0, pct, nullptr, nullptr) + 12;
        // Battery glyph, 30 x 24 as in the mockup.
        float bx = right - 30, by = cy - 12;
        nvgBeginPath(vg);
        nvgRect(vg, bx + 2, by + 7, 22, 10);
        nvgStrokeWidth(vg, 2);
        nvgStrokeColor(vg, theme::white());
        nvgStroke(vg);
        nvgBeginPath(vg);
        nvgRect(vg, bx + 4, by + 9, 18.0f * float(std::clamp(battery, 0, 100)) / 100.0f, 6);
        nvgRect(vg, bx + 26, by + 10, 3, 4);
        nvgFillColor(vg, theme::white());
        nvgFill(vg);
        right = bx - 24;
    }

    if (edit_) return drawEditHeader(vg);

    // Top left, where Windows 8 says "Start": a plain user tile and the name.
    const float av = 60, ax = theme::kMarginLeft, ay = cy - av / 2, tx = ax + av + 18;
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    float modeRight = 0;
    if (si_.appletMode) {  // worth a warning: less memory, and some launches cannot work
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 16);
        modeRight = nvgText(vg, tx + 1, cy + 21, "Applet mode", nullptr);
    }
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 36);
    const std::string name = ui::fitText(vg, user_.empty() ? "TilesNX" : user_, right - tx - 40);
    const float nameRight = nvgText(vg, tx, si_.appletMode ? cy - 11 : cy, name.c_str(), nullptr);

    nvgSave(vg);
    nvgIntersectScissor(vg, ax, ay, av, av);
    nvgBeginPath(vg);
    nvgRect(vg, ax, ay, av, av);
    nvgFillColor(vg, theme::chosen());
    nvgFill(vg);
    nvgBeginPath(vg);  // head, and shoulders cut off by the tile's edge
    nvgCircle(vg, ax + av / 2, ay + 22, 11.5f);
    nvgFillColor(vg, theme::white());
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRoundedRectVarying(vg, ax + 9, ay + 38, av - 18, 34, 17, 17, 0, 0);
    nvgFill(vg);
    nvgRestore(vg);
    userX0_ = ax - 10;
    userX1_ = std::max(nameRight, modeRight) + 10;
}

void StartScreen::draw(NVGcontext* vg, uint64_t now, int battery) {
    lastNow_ = now;
    scroll_ = scrollAnim_.value(now);
    const float maxS = maxScroll();
    ui::drawBackground(vg, maxS > 0 ? scroll_ / maxS : 0);
    drawHeader(vg, battery);
    if (zoom_) return drawZoom(vg, now);

    if (tiles_.empty() && !edit_) {
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 20);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        nvgText(vg, theme::kMarginLeft, kGridTop + 20,
                loading_ ? "Looking for apps and games\xE2\x80\xA6" : "Nothing on Start yet. Press \xE2\x80\x93 to add tiles.",
                nullptr);
    }

    // Group names and tiles: only what is on screen, plus one column either side.
    nvgSave(vg);
    nvgScissor(vg, 0, kStripTop, kScreenW, 720 - kStripTop - 72 + 6);
    for (const auto& g : groups_) {
        float gx = g.x - scroll_;
        if (gx > kScreenW || gx + g.w < 0) continue;
        const ui::EnterScope enter(vg, 160, std::clamp(gx / kScreenW, 0.0f, 1.0f) * ui::kEnterStaggerMs);
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 20);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        const bool nameless = edit_ && g.name.empty();
        nvgFillColor(vg, nameless ? nvgRGBAf(1, 1, 1, 0.55f) : theme::white());
        nvgText(vg, gx, kStripTop + 15, nameless ? kNameless : g.name.c_str(), nullptr);
    }
    for (const auto& t : tiles_) {
        float x = t.rect.x - scroll_;
        if (x > kScreenW + kPitch || x + t.rect.w < -kPitch) continue;
        // Tiles further right arrive a little later.
        const ui::EnterScope enter(vg, 160, std::clamp(x / kScreenW, 0.0f, 1.0f) * ui::kEnterStaggerMs);
        // The tile press: the selected tile (or the one under the finger) sinks a little.
        float scale = 1;
        if (&t == &tiles_[size_t(sel_)] && pressScale_ < 1) scale = pressScale_;
        if (settings_.motion && touchActive_ && !dragging_ && pressed_ >= 0 && &t == &tiles_[size_t(pressed_)])
            scale = 0.96f;
        if (edit_) {  // tiles shrink and dim a little; the selected one does not
            const bool lifted = dragging_ && touchActive_ && pressed_ >= 0 && &t == &tiles_[size_t(pressed_)];
            const bool chosen = &t == &tiles_[size_t(sel_)];
            scale = chosen ? 1 : 0.94f;
            if (lifted) nvgGlobalAlpha(vg, 0.25f);
            else if (!chosen) nvgGlobalAlpha(vg, 0.75f);
        }
        if (scale < 1) {
            nvgSave(vg);
            nvgTranslate(vg, x + t.rect.w / 2, t.rect.y + t.rect.h / 2);
            nvgScale(vg, scale, scale);
            nvgTranslate(vg, -(x + t.rect.w / 2), -(t.rect.y + t.rect.h / 2));
            drawTile(vg, t, x, now);
            nvgRestore(vg);
        } else {
            drawTile(vg, t, x, now);
        }
    }
    nvgRestore(vg);

    if (edit_) {
        nvgSave(vg);
        nvgIntersectScissor(vg, 0, kStripTop, kScreenW, kScreenH - kStripTop - 60);
    }
    if (!tiles_.empty() && !(edit_ && touchActive_ && dragging_ && pressed_ >= 0)) {  // focus: a 4 px white outline, outside the tile
        const Tile& t = tiles_[size_t(sel_)];
        const ui::EnterScope enter(vg, 160, std::clamp((t.rect.x - scroll_) / kScreenW, 0.0f, 1.0f) * ui::kEnterStaggerMs);
        nvgBeginPath(vg);
        nvgRect(vg, t.rect.x - scroll_ - 2, t.rect.y - 2, t.rect.w + 4, t.rect.h + 4);
        nvgStrokeWidth(vg, held_ ? 7 : 4);
        nvgStrokeColor(vg, held_ ? theme::highlight() : theme::white());
        nvgStroke(vg);
    }
    if (edit_) {
        drawEditOverlay(vg, now);
        nvgRestore(vg);
        drawEditFooter(vg);
        return;
    }

    if (bar_) {
        drawBar(vg);
        return;
    }

    // Footer.
    if (!status_.empty()) {
        ui::drawFooterNote(vg, status_.c_str(), statusError_ ? nvgRGB(0xff, 0xb4, 0xa8) : theme::white());
    } else {
        const float right = ui::drawHintLeft(vg, theme::kMarginLeft, "Y", "All apps");
        ui::drawHintLeft(vg, right + 28, "\xE2\x80\x93", "Edit");
    }
    float x = home_ ? kScreenW - theme::kMarginRight + 28 : ui::drawHint(vg, kScreenW - theme::kMarginRight, "+", "Exit");
    if (!tiles_.empty()) {
        const AppEntry* sel = selected();
        x = ui::drawHint(vg, x - 28, "A", sel && home_ && isRunning(*sel) ? "Go back to it" : "Launch");
        if (status_.empty()) {  // a message needs the room
            if (const AppEntry* e = selected(); e && e->kind != AppEntry::Kind::Builtin) x = ui::drawHint(vg, x - 28, "L", "App options");
            x = ui::drawHint(vg, x - 28, "X", "Tile options");
        }
    }
    ui::drawHint(vg, x - 28, "R", "Charms");
}

}  // namespace ltnx
