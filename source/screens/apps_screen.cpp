#include "screens/apps_screen.hpp"

#include <nanovg.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "core/log.hpp"
#include "ui/chrome.hpp"
#include "ui/anim.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

// The mockup's grid: 8 rows of 58 px (6 px apart), 272 px columns (20 px apart).
constexpr int kRows = 8;
constexpr float kTop = 124;
constexpr float kRowH = 58;
constexpr float kRowPitch = 64;
constexpr float kColW = 272;
constexpr float kColPitch = 292;
constexpr float kPad = 72;
constexpr float kScreenW = 1280;
constexpr uint64_t kScrollMs = 250;
constexpr uint64_t kLongPressMs = 600;

constexpr float kHeaderCy = 30 + 76 / 2.0f;
constexpr float kFilterW = 300, kFilterH = 48;
constexpr float kFilterX = kScreenW - theme::kMarginRight - kFilterW;
constexpr float kFilterY = kHeaderCy - kFilterH / 2;

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}

// Section for "by type".
int typeRank(const AppEntry& e) {
    if (e.kind == AppEntry::Kind::Builtin) return 4;
    if (e.kind == AppEntry::Kind::Game) return e.forwarder ? 3 : 0;
    return e.appId ? 1 : 2;
}
const char* typeHeader(int rank) {
    static const char* kNames[] = {"Games", "With forwarder", "Homebrew", "Forwarders", "System"};
    return kNames[rank];
}

std::string letterHeader(const std::string& name) {
    unsigned char c = name.empty() ? '#' : uint8_t(name[0]);
    if (std::isalpha(c)) return std::string(1, char(std::toupper(c)));
    return "#";
}

float colX(int col) { return kPad + float(col) * kColPitch; }
float rowY(int row) { return kTop + float(row) * kRowPitch; }

float sortLabelX(NVGcontext* vg, const char* title) {
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 54);
    nvgTextLetterSpacing(vg, -1);
    float w = nvgTextBounds(vg, 0, 0, title, nullptr, nullptr);
    nvgTextLetterSpacing(vg, 0);
    return theme::kMarginLeft + w + 28;
}

}  // namespace

void AppsScreen::setEntries(const std::vector<AppEntry>& entries) {
    std::string keep = selected() ? entryKey(*selected()) : "";
    entries_ = entries;
    sel_ = -1;
    for (size_t i = 0; i < entries_.size(); ++i)
        if (entryKey(entries_[i]) == keep) sel_ = int(i);
    rebuild();
}

void AppsScreen::setShowHidden(bool show) {
    if (showHidden_ == show) return;
    showHidden_ = show;
    rebuild();
}

void AppsScreen::setStatus(std::string text, bool error) {
    status_ = std::move(text);
    statusError_ = error;
}

void AppsScreen::select(const AppEntry& e) {
    const std::string key = entryKey(e);
    for (size_t i = 0; i < entries_.size(); ++i)
        if (entryKey(entries_[i]) == key) sel_ = int(i);
    if (focusCell() < 0) rebuild();  // filtered out: rebuild picks the first shown
    ensureVisible(0);
    scrollAnim_.set(scrollAnim_.to);
}

const AppEntry* AppsScreen::selected() const {
    return sel_ >= 0 && sel_ < int(entries_.size()) ? &entries_[size_t(sel_)] : nullptr;
}

void AppsScreen::rebuild() {
    const std::string f = lower(filter_);
    std::vector<int> shown;
    for (size_t i = 0; i < entries_.size(); ++i) {
        const AppEntry& e = entries_[i];
        if (!showHidden_ && looks_.get(entryKey(e)).hidden) continue;
        if (!f.empty() && lower(e.name).find(f) == std::string::npos && lower(e.author).find(f) == std::string::npos)
            continue;
        shown.push_back(int(i));
    }
    if (byType_)  // the catalog is sorted by name, so a stable sort keeps names in order
        std::stable_sort(shown.begin(), shown.end(),
                         [&](int a, int b) { return typeRank(entries_[size_t(a)]) < typeRank(entries_[size_t(b)]); });
    shown_ = int(shown.size());

    cells_.clear();
    std::string last;
    for (int i : shown) {
        const AppEntry& e = entries_[size_t(i)];
        std::string h = byType_ ? typeHeader(typeRank(e)) : letterHeader(e.name);
        if (h != last) {
            if (cells_.size() % kRows == kRows - 1) cells_.push_back({});  // no header at a column's foot
            cells_.push_back({-1, h});
            last = h;
        }
        cells_.push_back({i, ""});
    }
    if (focusCell() < 0) sel_ = shown.empty() ? -1 : shown.front();
    scrollAnim_.set(std::clamp(scrollAnim_.to, 0.0f, maxScroll()));
}

int AppsScreen::focusCell() const {
    if (sel_ < 0) return -1;
    for (size_t i = 0; i < cells_.size(); ++i)
        if (cells_[i].entry == sel_) return int(i);
    return -1;
}

float AppsScreen::maxScroll() const {
    int cols = (int(cells_.size()) + kRows - 1) / kRows;
    float content = kPad + float(cols) * kColPitch - (kColPitch - kColW) + kPad;
    return std::max(0.0f, content - kScreenW);
}

void AppsScreen::scrollTo(float target, uint64_t now, bool animate) {
    target = std::clamp(target, 0.0f, maxScroll());
    float current = scrollAnim_.value(now);
    if (animate && std::fabs(target - current) > 0.5f) scrollAnim_.animate(current, target, now, kScrollMs);
    else scrollAnim_.set(target);
}

void AppsScreen::ensureVisible(uint64_t now) {
    int c = focusCell();
    if (c < 0) return;
    float x = colX(c / kRows);
    float target = scrollAnim_.to;
    if (x - target < kPad) target = x - kPad;
    if (x + kColW - target > kScreenW - kPad) target = x + kColW - (kScreenW - kPad);
    scrollTo(target, now, true);
}

int AppsScreen::cellAt(float x, float y) const {
    if (y < kTop || y >= rowY(kRows)) return -1;
    float sx = x + scrollAnim_.to - kPad;
    if (sx < 0) return -1;
    int col = int(sx / kColPitch), row = int((y - kTop) / kRowPitch);
    if (sx - float(col) * kColPitch > kColW || y - rowY(row) > kRowH) return -1;  // in a gap
    int i = col * kRows + row;
    return i < int(cells_.size()) && cells_[size_t(i)].entry >= 0 ? i : -1;
}

bool AppsScreen::editFilter() {
    std::string text;
    if (!p_.keyboard("Filter apps", filter_, 32, text)) return false;
    filter_ = text;
    rebuild();
    scrollAnim_.set(0);
    ensureVisible(0);
    scrollAnim_.set(scrollAnim_.to);
    return true;
}

AppsScreen::Action AppsScreen::handle(const Input& in, uint64_t now) {
    if (in.down & BtnPlus) return Action::Exit;
    Action result = in.redraw ? Action::Redraw : Action::None;
    if (in.down && !status_.empty()) {
        status_.clear();
        result = Action::Redraw;
    }

    // Touch: as on Start. Hold a row for its details.
    if (in.touchBegan) {
        touchActive_ = true;
        dragging_ = false;
        longPressed_ = false;
        touchStart_ = now;
        touchX0_ = in.tx;
        touchY0_ = in.ty;
        scroll0_ = scrollAnim_.value(now);
        scrollAnim_.set(scroll0_);
        pressed_ = cellAt(in.tx, in.ty);
        if (pressed_ >= 0) {
            sel_ = cells_[size_t(pressed_)].entry;
            result = Action::Redraw;
        }
    }
    if (touchActive_ && (in.touching || in.touchEnded) && touchY0_ >= kTop && touchY0_ < rowY(kRows)) {
        float dx = in.tx - touchX0_;
        if (!dragging_ && !longPressed_ && (std::fabs(dx) > 12 || std::fabs(in.ty - touchY0_) > 12)) dragging_ = true;
        if (dragging_) {
            scrollTo(scroll0_ - dx, now, false);
            result = Action::Redraw;
        }
    }
    if (touchActive_ && in.touching && !dragging_ && !longPressed_ && pressed_ >= 0 && !addMode_ &&
        now - touchStart_ >= kLongPressMs) {
        longPressed_ = true;
        return Action::Details;
    }
    if (in.touchEnded && touchActive_) {
        touchActive_ = false;
        if (longPressed_ || dragging_) return Action::Redraw;
        const float x = in.tx, y = in.ty;
        NVGcontext* vg = p_.nvg();
        float sx = sortLabelX(vg, title());
        if (y >= 30 && y < 106 && x >= sx && x < sx + 160) {
            byType_ = !byType_;
            rebuild();
            ensureVisible(0);
            scrollAnim_.set(scrollAnim_.to);
            return Action::Redraw;
        }
        if (y >= kFilterY && y < kFilterY + kFilterH && x >= kFilterX && x < kFilterX + kFilterW) {
            editFilter();
            return Action::Redraw;
        }
        int c = cellAt(x, y);
        if (c >= 0 && c == pressed_) return addMode_ ? Action::TogglePin : Action::Launch;
        return Action::Redraw;
    }
    if (touchActive_) return result;

    if (in.down & BtnB) return Action::Back;
    if (in.down & BtnL) {
        byType_ = !byType_;
        rebuild();
        ensureVisible(0);
        scrollAnim_.set(scrollAnim_.to);
        return Action::Redraw;
    }
    if (in.down & BtnR) {
        editFilter();
        return Action::Redraw;
    }
    if (!selected()) return result;
    if (in.down & BtnA) return addMode_ ? Action::TogglePin : Action::Launch;
    if ((in.down & BtnX) && !addMode_) return Action::Details;
    if (in.down & BtnY) return Action::TogglePin;

    int c = focusCell();
    int next = -1;
    if (in.down & (BtnDown | BtnUp)) {  // the next row, flowing into the next column
        int step = (in.down & BtnDown) ? 1 : -1;
        for (int i = c + step; i >= 0 && i < int(cells_.size()); i += step)
            if (cells_[size_t(i)].entry >= 0) {
                next = i;
                break;
            }
    } else if (in.down & (BtnZL | BtnZR)) {  // the previous or next header (letter or type)
        const int step = (in.down & BtnZR) ? 1 : -1;
        int headers = step > 0 ? 1 : 2;  // backwards: past this section's own header
        for (int i = c; i >= 0 && i < int(cells_.size()); i += step) {
            if (cells_[size_t(i)].header.empty() || --headers > 0) continue;
            next = i + 1;  // a header is never the last cell of its section
            break;
        }
        if (next < 0 && step < 0) next = 1;
    } else if (in.down & (BtnLeft | BtnRight)) {  // same row in the next column, or the nearest row there
        int col = c / kRows + ((in.down & BtnRight) ? 1 : -1), row = c % kRows;
        int best = -1, bestDist = 99;
        for (int r = 0; col >= 0 && r < kRows; ++r) {
            int i = col * kRows + r;
            if (i >= int(cells_.size()) || cells_[size_t(i)].entry < 0) continue;
            if (std::abs(r - row) < bestDist) best = i, bestDist = std::abs(r - row);
        }
        next = best;
    }
    if (next >= 0) {
        sel_ = cells_[size_t(next)].entry;
        ensureVisible(now);
    }
    if (in.down & (BtnDown | BtnUp | BtnLeft | BtnRight | BtnZL | BtnZR)) result = Action::Redraw;
    return result;
}

void AppsScreen::draw(NVGcontext* vg, uint64_t now) {
    const float scroll = scrollAnim_.value(now);
    ui::drawBackground(vg);
    const ui::EnterScope enter(vg, 90);
    ui::drawTitle(vg, title());

    // Sort, as a label with a chevron: "by name" / "by type".
    const float sx = sortLabelX(vg, title());
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 22);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    const char* sortLabel = byType_ ? "by type" : "by name";
    nvgText(vg, sx, kHeaderCy + 8, sortLabel, nullptr);
    float cx = sx + nvgTextBounds(vg, 0, 0, sortLabel, nullptr, nullptr) + 10;
    nvgBeginPath(vg);
    nvgMoveTo(vg, cx, kHeaderCy + 5);
    nvgLineTo(vg, cx + 7, kHeaderCy + 12);
    nvgLineTo(vg, cx + 14, kHeaderCy + 5);
    nvgStrokeColor(vg, theme::white());
    nvgStrokeWidth(vg, 2);
    nvgStroke(vg);

    // Filter box.
    nvgBeginPath(vg);
    nvgRect(vg, kFilterX, kFilterY, kFilterW, kFilterH);
    nvgFillColor(vg, theme::white());
    nvgFill(vg);
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 18);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, filter_.empty() ? nvgRGBAf(3 / 255.0f, 52 / 255.0f, 59 / 255.0f, 0.55f) : theme::ground());
    nvgText(vg, kFilterX + 14, kHeaderCy,
            filter_.empty() ? "Filter apps" : ui::fitText(vg, filter_, kFilterW - 64).c_str(), nullptr);
    const float mx = kFilterX + kFilterW - 12 - 24, my = kFilterY + 12;
    nvgBeginPath(vg);
    nvgCircle(vg, mx + 10, my + 10, 6);
    nvgMoveTo(vg, mx + 14.5f, my + 14.5f);
    nvgLineTo(vg, mx + 21, my + 21);
    nvgStrokeColor(vg, theme::ground());
    nvgStrokeWidth(vg, 2);
    nvgStroke(vg);

    if (cells_.empty()) {
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 20);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        std::string line = filter_.empty() ? "No apps found in /switch, and no games."
                                           : "Nothing matches \xE2\x80\x9C" + filter_ + "\xE2\x80\x9D. Press R to change the filter.";
        nvgText(vg, theme::kMarginLeft, kTop + kRowH / 2, line.c_str(), nullptr);
    }

    nvgSave(vg);
    nvgScissor(vg, 0, kTop, kScreenW, rowY(kRows));
    const int firstCol = std::max(0, int((scroll - kPad) / kColPitch) - 1);
    const int lastCol = int((scroll + kScreenW) / kColPitch) + 1;
    const int fc = focusCell();
    const uint64_t nowUnix = uint64_t(std::time(nullptr));
    for (int col = firstCol; col <= lastCol; ++col)
        for (int row = 0; row < kRows; ++row) {
            const size_t i = size_t(col) * size_t(kRows) + size_t(row);
            if (i >= cells_.size()) break;
            const Cell& cell = cells_[i];
            const float x = colX(col) - scroll, y = rowY(row);
            if (cell.entry < 0) {
                if (cell.header.empty()) continue;
                nvgFontFace(vg, theme::kLight);
                nvgFontSize(vg, 30);
                nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
                nvgFillColor(vg, theme::highlight());
                nvgText(vg, x + 5, y + kRowH / 2, cell.header.c_str(), nullptr);
                continue;
            }
            const AppEntry& e = entries_[size_t(cell.entry)];
            const bool focused = int(i) == fc;
            if (focused) {
                nvgBeginPath(vg);
                nvgRect(vg, x, y, kColW, kRowH);
                nvgFillColor(vg, nvgRGBAf(1, 1, 1, 0.2f));
                nvgFill(vg);
            }
            ui::drawIconSquare(vg, icons_, p_, e, x + 5, y + 5, 48, 48);
            const bool pinned = isPinned(layout_, e);
            const AppLook& look = looks_.get(entryKey(e));
            const bool isNew = looks_.isNew(entryKey(e), nowUnix);
            const float textW = kColW - 65 - (pinned ? 36 : 8) - (isNew ? 40 : 0);
            if (look.hidden) nvgGlobalAlpha(vg, 0.55f);
            nvgFontFace(vg, theme::kRegular);
            nvgFontSize(vg, 18);
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, theme::white());
            nvgText(vg, x + 65, y + 5 + 12, ui::fitText(vg, e.name, textW).c_str(), nullptr);
            nvgFontSize(vg, 14);
            nvgFillColor(vg, nvgRGB(0xc4, 0xdc, 0xdc));
            std::string sub = e.author.empty() ? ui::kindLabel(e) : e.author;
            if (look.hidden) sub = "Hidden";
            else if (!e.folder.empty()) sub = e.folder;  // two apps with the same name: show where each lives
            nvgText(vg, x + 65, y + 5 + 24 + 9.5f, ui::fitText(vg, sub, textW).c_str(), nullptr);
            nvgGlobalAlpha(vg, 1);
            if (isNew) ui::drawNewBadge(vg, x + kColW - (pinned ? 36 : 6), y + 19);
            if (pinned) {  // "Pinned to Start": a tick
                const float tx = x + kColW - 6 - 22, ty = y + (kRowH - 22) / 2;
                nvgBeginPath(vg);
                nvgMoveTo(vg, tx + 3, ty + 11);
                nvgLineTo(vg, tx + 8, ty + 16);
                nvgLineTo(vg, tx + 19, ty + 5);
                nvgStrokeColor(vg, theme::white());
                nvgStrokeWidth(vg, 2.5f);
                nvgStroke(vg);
            }
            if (focused) {
                nvgBeginPath(vg);
                nvgRect(vg, x + 1.5f, y + 1.5f, kColW - 3, kRowH - 3);
                nvgStrokeColor(vg, theme::white());
                nvgStrokeWidth(vg, 3);
                nvgStroke(vg);
            }
        }
    nvgRestore(vg);

    // Footer.
    if (!status_.empty())
        ui::drawFooterNote(vg, status_.c_str(), statusError_ ? nvgRGB(0xff, 0xb4, 0xa8) : theme::white());
    else {  // left: the page; right: the selected app
        float left = ui::drawHintLeft(vg, theme::kMarginLeft, "B", addMode_ ? "Done" : "Back") + 28;
        left = ui::drawHintLeft(vg, left, "L", byType_ ? "By name" : "By type") + 28;
        left = ui::drawHintLeft(vg, left, "R", "Filter") + 28;
        char count[32];
        std::snprintf(count, sizeof count, "%d %s", shown_, shown_ == 1 ? "app" : "apps");
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 17);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGBAf(1, 1, 1, 0.7f));
        nvgText(vg, left, ui::kFooterCy, count, nullptr);
    }
    float x = kScreenW - theme::kMarginRight;
    if (const AppEntry* e = selected()) {
        const bool pinned = isPinned(layout_, *e);
        if (addMode_) {
            ui::drawHint(vg, x, "A", pinned ? "Remove" : "Add");
        } else {
            x = ui::drawHint(vg, x, "A", "Launch") - 28;
            x = ui::drawHint(vg, x, "X", "App options") - 28;
            ui::drawHint(vg, x, "Y", pinned ? "Unpin" : "Pin");
        }
    }
}

}  // namespace ltnx
