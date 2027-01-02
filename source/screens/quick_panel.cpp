// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/quick_panel.hpp"
#include "core/i18n.hpp"

#include <nanovg.h>

#include <algorithm>
#include <cmath>
#include <ctime>

#include "core/clock.hpp"
#include "core/log.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr float kPanelW = 400, kPanelX = 1280 - 20 - kPanelW, kPanelY = 20, kPanelH = 680;
constexpr float kX = kPanelX + 26, kInnerW = kPanelW - 52, kGap = 10;
constexpr uint64_t kSlideMs = 240;
constexpr int kWaitMs = 100;  // it normally takes a few ms
constexpr uint64_t kLateMs = 500;

}  // namespace

void QuickPanel::open(const AppSettings& settings, uint64_t now) {
    settings_ = settings;
    row_ = col_ = 0;
    readAgain();
    row_ = col_ = 0;
    disarm();
    error_.clear();
    if (settings_.motion) slide_.animate(0, 1, now, kSlideMs);
    else slide_.set(1);
    LOG("quick settings: brightness %s, volume %s, Wi-Fi %s, auto-brightness %s, sleep %s", is_.hasBrightness ? "yes" : "no",
        is_.hasVolume ? "yes" : "no", wifi_.has ? "yes" : "no", is_.hasAuto ? "yes" : "no", canSleep_ ? "yes" : "no");
}

QuickPanel::Values QuickPanel::readValues(Platform& p) {
    Values v;
    v.hasBrightness = p.getBrightness(v.brightness);
    v.hasVolume = p.getVolume(v.volume);
    v.hasAuto = p.getAutoBrightness(v.autoBrightness);
    v.hasBt = p.getBluetooth(v.bt);
    v.hasNfc = p.getNfc(v.nfc);
    v.hasVibration = p.getVibration(v.vibration);
    v.hasStayAwake = p.getStayAwake(v.stayAwake);
    return v;
}

void QuickPanel::readAgain() {
    canSleep_ = p_.canSleep();
    canReboot_ = p_.canReboot();
    canPowerOff_ = p_.canPowerOff();
    canControllers_ = p_.canShowControllers();
    ask_.start([this] {
        const uint64_t from = p_.nowMs();
        const Values v = readValues(p_);
        const uint64_t between = p_.nowMs();
        {
            const std::lock_guard lock(mutex_);
            newValues_ = v;
        }
        if (between - from > kLateMs) LOG("quick settings: the console took %d ms for brightness, volume and the switches", int(between - from));
        Wifi w;
        w.has = p_.getWifi(w.on);
        {
            const std::lock_guard lock(mutex_);
            newWifi_ = w;
        }
        if (p_.nowMs() - between > kLateMs) LOG("quick settings: the console took %d ms for Wi-Fi", int(p_.nowMs() - between));
    });
    if (!ask_.wait(kWaitMs)) LOG("quick settings: the console has not answered yet");
    take();
}

bool QuickPanel::take() {
    std::optional<Values> values;
    std::optional<Wifi> wifi;
    {
        const std::lock_guard lock(mutex_);
        values = std::exchange(newValues_, {});
        wifi = std::exchange(newWifi_, {});
    }
    if (!values && !wifi) return false;
    const Item at = focused();  // rows and switches may come in before it
    if (values) is_ = *values, heard_ = is_.volume;
    if (wifi) wifi_ = *wifi;
    focusOn(at);
    return true;
}

QuickPanel::Item QuickPanel::focused() const {
    const auto rows = panelRows();
    const auto& row = rows[size_t(std::clamp(row_, 0, int(rows.size()) - 1))];
    return row[size_t(std::clamp(col_, 0, int(row.size()) - 1))];
}

void QuickPanel::focusOn(Item item) {
    const auto rows = panelRows();
    for (size_t r = 0; r < rows.size(); ++r)
        for (size_t c = 0; c < rows[r].size(); ++c)
            if (rows[r][c] == item) row_ = int(r), col_ = int(c);
}

bool QuickPanel::follow(uint64_t now) {
    if (now < followAt_ || touchActive_ || !ask_.done()) return false;
    followAt_ = now + 100;
    float v = heard_;
    if (!is_.hasVolume || !p_.getVolume(v) || std::fabs(v - heard_) < 0.01f) return false;
    is_.volume = heard_ = v;
    return true;
}

std::vector<std::vector<QuickPanel::Item>> QuickPanel::panelRows() const {
    std::vector<std::vector<Item>> rows;
    if (is_.hasBrightness) rows.push_back({Item::Brightness});
    if (is_.hasVolume) rows.push_back({Item::Volume});
    std::vector<Item> toggles;
    if (wifi_.has) toggles.push_back(Item::Wifi);
    if (is_.hasBt) toggles.push_back(Item::Bluetooth);
    if (is_.hasAuto) toggles.push_back(Item::AutoBrightness);
    if (is_.hasNfc) toggles.push_back(Item::Nfc);
    if (is_.hasVibration) toggles.push_back(Item::Vibration);
    if (is_.hasStayAwake) toggles.push_back(Item::StayAwake);
    toggles.push_back(Item::Motion);
    toggles.push_back(Item::Blur);
    if (canControllers_) toggles.push_back(Item::Controllers);
    for (size_t i = 0; i < toggles.size(); i += 3)
        rows.emplace_back(toggles.begin() + long(i), toggles.begin() + long(std::min(i + 3, toggles.size())));
    rows.push_back({Item::Transfer, Item::Install, Item::Screenshots});
    rows.push_back({Item::Music});
    if (music_.on) rows.back().push_back(Item::MusicPlay);  // off: the bar itself opens its settings
    if (music_.on && music_.more) rows.back().push_back(Item::MusicNext);
    std::vector<Item> buttons;
    if (canSleep_) buttons.push_back(Item::Sleep);
    if (canReboot_) buttons.push_back(Item::Reboot);
    if (canPowerOff_) buttons.push_back(Item::PowerOff);
    if (!runningName_.empty()) rows.push_back({Item::CloseApp});
    if (!buttons.empty()) rows.push_back(buttons);
    return rows;
}

bool QuickPanel::toggleOn(Item item) const {
    switch (item) {
        case Item::Wifi: return wifi_.on;
        case Item::Bluetooth: return is_.bt;
        case Item::Nfc: return is_.nfc;
        case Item::Vibration: return is_.vibration;
        case Item::StayAwake: return is_.stayAwake;
        case Item::AutoBrightness: return is_.autoBrightness;
        case Item::Motion: return settings_.motion;
        case Item::Blur: return homeBlurred(settings_);
        default: return false;
    }
}

void QuickPanel::setSlider(Item item, float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    if (item == Item::Brightness) {
        if (p_.setBrightness(v)) {
            is_.brightness = v;
            brightnessUnsaved_ = true;
            is_.autoBrightness = false;  // a manual level turns auto-brightness off
        }
    } else if (item == Item::Volume) {
        if (p_.setVolume(v)) is_.volume = v, p_.getVolume(heard_);
    }
}

void QuickPanel::adjust(Item item, float delta) {
    float v = item == Item::Brightness ? is_.brightness : is_.volume;
    setSlider(item, std::round((v + delta) * 20) / 20);  // steps of 5%
}

void QuickPanel::disarm() { rebootArmed_ = btArmed_ = powerArmed_ = closeArmed_ = false; }

// The focus moves on: a question that was waiting for a second press is off.
void QuickPanel::leaveItem() {
    disarm();
    error_.clear();
    flush();
}

void QuickPanel::flush() {
    if (brightnessUnsaved_) p_.saveBrightness();
    brightnessUnsaved_ = false;
}

QuickPanel::Action QuickPanel::activate(Item item) {
    const bool before = toggleOn(item);
    const Action action = press(item);
    if (toggleOn(item) != before) flip_ = before ? 0 : 1;
    return action;
}

QuickPanel::Action QuickPanel::press(Item item) {
    if (item != Item::CloseApp) closeArmed_ = false;
    if (item != Item::Reboot) rebootArmed_ = false;
    if (item != Item::Bluetooth) btArmed_ = false;
    if (item != Item::PowerOff) powerArmed_ = false;
    error_.clear();
    switch (item) {
        case Item::Screenshots: return Action::Screenshots;
        case Item::Music: return Action::OpenMusic;
        case Item::MusicPlay: return Action::MusicPlay;
        case Item::MusicNext: return Action::MusicNext;
        case Item::Brightness:
        case Item::Volume: return Action::Redraw;
        case Item::Wifi:
            if (!ask_.done()) {  // it would wait along
                error_ = tr("The console is slow to answer. Try again in a moment.");
                return Action::Redraw;
            }
            if (p_.setWifi(!wifi_.on)) {
                wifi_.on = !wifi_.on;
                LOG("quick settings: Wi-Fi %s", wifi_.on ? "on" : "off");
                return Action::NetworkChanged;
            }
            error_ = tr("The system did not let HeliumNX switch Wi-Fi.");
            return Action::Redraw;
        case Item::Bluetooth:
            if (is_.bt && !btArmed_) {  // turning it off drops wireless controllers: ask once more
                btArmed_ = true;
                error_ = tr("Wireless controllers will disconnect. Press again to turn it off.");
                return Action::Redraw;
            }
            btArmed_ = false;
            if (p_.setBluetooth(!is_.bt)) is_.bt = !is_.bt;
            else error_ = tr("The system did not let HeliumNX switch Bluetooth.");
            return Action::Redraw;
        case Item::Nfc:
            if (p_.setNfc(!is_.nfc)) is_.nfc = !is_.nfc;
            return Action::Redraw;
        case Item::Vibration:
            if (p_.setVibration(!is_.vibration)) is_.vibration = !is_.vibration;
            return Action::Redraw;
        case Item::StayAwake:
            if (p_.setStayAwake(!is_.stayAwake, settings_.savedHandheldSleep, settings_.savedConsoleSleep)) {
                is_.stayAwake = !is_.stayAwake;
                return Action::SettingsChanged;  // keeps the old sleep times in settings.json
            }
            return Action::Redraw;
        case Item::Controllers: return Action::Controllers;
        case Item::Transfer: return Action::Transfer;
        case Item::Install: return Action::Install;
        case Item::CloseApp:
            if (!closeArmed_) {
                closeArmed_ = true;
                error_ = tr("What you did not save in it is lost. Press again to close it.");
                return Action::Redraw;
            }
            closeArmed_ = false;
            return Action::CloseApp;
        case Item::PowerOff:
            if (!powerArmed_) {
                powerArmed_ = true;
                return Action::Redraw;
            }
            powerArmed_ = false;
            p_.powerOff(error_);  // returns only if it failed
            return Action::Redraw;
        case Item::AutoBrightness:
            if (p_.setAutoBrightness(!is_.autoBrightness)) is_.autoBrightness = !is_.autoBrightness;
            return Action::Redraw;
        case Item::Motion:
            settings_.motion = !settings_.motion;
            return Action::SettingsChanged;
        case Item::Blur:
            if (settings_.backdrop == kBackPlain) {
                error_ = tr("The background is a plain colour. There is nothing to blur.");
                return Action::Redraw;
            }
            if (settings_.backdrop == kBackPicture) settings_.pictureBlur = !settings_.pictureBlur;
            else settings_.backdrop = toggleOn(Item::Blur) ? kBackSharp : kBackStrong;
            return Action::SettingsChanged;
        case Item::Sleep: return Action::Sleep;
        case Item::Reboot:
            if (!rebootArmed_) {
                rebootArmed_ = true;
                return Action::Redraw;
            }
            rebootArmed_ = false;
            p_.reboot(error_);  // returns only if it failed
            return Action::Redraw;
    }
    return Action::Redraw;
}

const QuickPanel::Hit* QuickPanel::hitAt(float x, float y) const {
    for (auto h = hits_.rbegin(); h != hits_.rend(); ++h)  // the last drawn is on top
        if (x >= h->x && x < h->x + h->w && y >= h->y && y < h->y + h->h) return &*h;
    return nullptr;
}

QuickPanel::Action QuickPanel::handle(const Input& in, uint64_t now) {
    if (in.down & BtnPlus) return Action::OpenSettings;
    if (in.down & (BtnB | BtnR)) return Action::Close;

    // Touch: a slider follows the finger; other controls act when lifted on them.
    if (in.touchBegan) {
        touchActive_ = true;
        pressedHit_ = -1;
        draggingSlider_ = false;
        if (const Hit* h = hitAt(in.tx, in.ty)) {
            pressedHit_ = int(h - hits_.data());
            if (h->item == Item::Brightness || h->item == Item::Volume) {
                draggingSlider_ = true;
                dragItem_ = h->item;
                dragX_ = h->x;
                dragW_ = h->w;
            }
        }
    }
    if (touchActive_ && draggingSlider_ && (in.touching || in.touchEnded)) {
        setSlider(dragItem_, (in.tx - dragX_) / dragW_);
        if (in.touchEnded) {
            touchActive_ = draggingSlider_ = false;
            flush();
        }
        return Action::Redraw;
    }
    if (in.touchEnded && touchActive_) {
        touchActive_ = false;
        if (in.tx < kPanelX && pressedHit_ < 0) return Action::Close;  // a tap beside the panel
        const Hit* h = hitAt(in.tx, in.ty);
        if (h && pressedHit_ >= 0 && h == &hits_[size_t(pressedHit_)]) return activate(h->item);
        return Action::Redraw;
    }
    if (touchActive_) return Action::None;

    const auto rows = panelRows();
    row_ = std::clamp(row_, 0, int(rows.size()) - 1);
    col_ = std::clamp(col_, 0, int(rows[size_t(row_)].size()) - 1);
    const Item item = rows[size_t(row_)][size_t(col_)];
    const bool slider = item == Item::Brightness || item == Item::Volume;
    if (in.down & BtnA) return activate(item);
    if (in.down & (BtnUp | BtnDown)) {
        int r = std::clamp(row_ + ((in.down & BtnDown) ? 1 : -1), 0, int(rows.size()) - 1);
        if (r != row_) leaveItem();
        row_ = r;
        col_ = std::min(col_, int(rows[size_t(row_)].size()) - 1);
        return Action::Redraw;
    }
    if (in.down & (BtnLeft | BtnRight)) {
        const int dx = (in.down & BtnRight) ? 1 : -1;
        if (slider) {
            adjust(item, 0.05f * float(dx));
            return Action::Redraw;
        }
        col_ = std::clamp(col_ + dx, 0, int(rows[size_t(row_)].size()) - 1);
        leaveItem();
        return Action::Redraw;
    }
    (void)now;
    return in.redraw ? Action::Redraw : Action::None;
}

ui::Rect QuickPanel::area() { return {kPanelX - 6, kPanelY - 6, kPanelW + 12, kPanelH + 12}; }

void QuickPanel::draw(NVGcontext* vg, uint64_t now) {
    hits_.clear();
    const float v = slide_.value(now);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, theme::shade(0.55f * v));
    nvgFill(vg);
    if (!error_.empty()) {  // beside the panel, over the dimmed home screen
        nvgFontFace(vg, theme::kMedium);
        nvgFontSize(vg, 19);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
        float b[4];
        nvgTextBoxBounds(vg, 0, 0, 620, error_.c_str(), nullptr, b);
        const float h = b[3] - b[1] + 40, y = 700 - h;
        ui::fillRound(vg, kPanelX - 20 - 660, y, 660, h, 20, theme::panel());
        nvgFillColor(vg, theme::warning());
        nvgTextBox(vg, kPanelX - 660, y + 20, 620, error_.c_str(), nullptr);
    }

    nvgSave(vg);
    nvgTranslate(vg, (1 - v) * (kPanelW + 20), 0);
    ui::fillRound(vg, kPanelX, kPanelY, kPanelW, kPanelH, 28, theme::panel());
    const auto rows = panelRows();
    const auto& row = rows[size_t(std::clamp(row_, 0, int(rows.size()) - 1))];
    const Item focused = row[size_t(std::clamp(col_, 0, int(row.size()) - 1))];
    ui::Rect focus;
    float focusR = 16;
    auto spot = [&](Item item, float x, float y, float w, float h, float r) {
        hits_.push_back({item, x, y, w, h});
        if (item == focused) focus = {x, y, w, h}, focusR = r;
    };

    ui::text(vg, kX, 58, tr("Quick settings"), 28, theme::kBold, theme::white());
    const std::time_t t = std::time(nullptr);
    std::tm tm {};
    localtime_r(&t, &tm);
    const ClockText clock = clockText(tm, settings_, false);
    ui::text(vg, kX + kInnerW, 58, clock.suffix.empty() ? clock.time : clock.time + " " + clock.suffix, 22, theme::kSemiBold, theme::white(), NVG_ALIGN_RIGHT);

    float y = 84;
    auto slider = [&](Item item, ui::Symbol symbol, float value) {
        const float cy = y + 25, x = kX + 42, w = kInnerW - 42 - 56;
        ui::drawSymbol(vg, symbol, kX + 13, cy, 26, theme::white());
        ui::fillRound(vg, x, cy - 5, w, 10, 5, theme::white(0.22f));
        if (value > 0.005f) ui::fillRound(vg, x, cy - 5, std::max(10.0f, w * value), 10, 5, theme::white());
        nvgBeginPath(vg);
        nvgCircle(vg, x + w * value, cy, 10);
        nvgFillColor(vg, theme::white());
        nvgFill(vg);
        const bool automatic = item == Item::Brightness && is_.autoBrightness;
        ui::text(vg, kX + kInnerW, cy, automatic ? tr("Auto") : std::to_string(int(std::lround(value * 100))) + "%", 17, theme::kMedium, theme::white(), NVG_ALIGN_RIGHT);
        hits_.push_back({item, x, y, w, 50});
        if (item == focused) focus = {kX - 8, y + 3, kInnerW + 16, 44}, focusR = 22;
        y += 50;
    };
    if (is_.hasBrightness) slider(Item::Brightness, ui::Symbol::Sun, is_.brightness);
    if (is_.hasVolume) slider(Item::Volume, ui::Symbol::Volume, is_.volume);
    y += 12;

    const float tw = (kInnerW - 2 * kGap) / 3, th = runningName_.empty() ? 78 : 64;
    for (const auto& cells : rows) {
        if (!isToggle(cells[0])) continue;
        for (size_t i = 0; i < cells.size(); ++i) {
            const Item item = cells[i];
            ui::Symbol symbol = ui::Symbol::Wifi;
            const char* name = "Wi-Fi";
            switch (item) {
                case Item::Bluetooth: symbol = ui::Symbol::Bluetooth, name = btArmed_ ? tr("Confirm off") : "Bluetooth"; break;
                case Item::AutoBrightness: symbol = ui::Symbol::Sun, name = tr("Auto brightness"); break;
                case Item::Nfc: symbol = ui::Symbol::Nfc, name = "NFC"; break;
                case Item::Vibration: symbol = ui::Symbol::Vibration, name = tr("Vibration"); break;
                case Item::StayAwake: symbol = ui::Symbol::Moon, name = tr("Stay awake"); break;
                case Item::Motion: symbol = ui::Symbol::Motion, name = tr("Motion"); break;
                case Item::Blur: symbol = ui::Symbol::Blur, name = tr("Blur"); break;
                case Item::Controllers: symbol = ui::Symbol::Controller, name = tr("Controllers"); break;
                default: break;
            }
            const float x = kX + float(i) * (tw + kGap);
            const bool on = toggleOn(item);
            ui::fillRound(vg, x, y, tw, th, 16, on ? theme::white() : theme::soft());
            ui::drawSymbol(vg, symbol, x + tw / 2, y + th / 2 - 12, 25, on ? theme::ink() : theme::white());
            const float size = std::min(15.0f, 15 * (tw - 12) / ui::textWidth(vg, name, 15, theme::kSemiBold));  // a long name stays inside
            ui::text(vg, x + tw / 2, y + th / 2 + 19, name, size, theme::kSemiBold, on ? theme::ink() : theme::white(), NVG_ALIGN_CENTER);
            spot(item, x, y, tw, th, 16);
        }
        y += th + kGap;
    }
    const auto button = [&](Item item, ui::Symbol symbol, const char* label, int i, bool on) {
        const float x = kX + float(i) * (tw + kGap);
        const NVGcolor ink = on ? theme::ink() : theme::white();
        ui::fillRound(vg, x, y, tw, 66, 16, on ? theme::white() : theme::soft());
        ui::drawSymbol(vg, symbol, x + tw / 2, y + 23, 23, ink);
        ui::text(vg, x + tw / 2, y + 49, label, 15, theme::kSemiBold, ink, NVG_ALIGN_CENTER);
        spot(item, x, y, tw, 66, 16);
    };
    button(Item::Transfer, ui::Symbol::Usb, tr("File transfer"), 0, usbOn_);
    button(Item::Install, ui::Symbol::Download, tr("NSP Installer"), 1, false);
    button(Item::Screenshots, ui::Symbol::Picture, tr("Album"), 2, false);
    y += 66 + kGap;

    ui::fillRound(vg, kX, y, kInnerW, 66, 16, theme::soft());
    ui::drawSymbol(vg, ui::Symbol::Volume, kX + 26, y + 33, 24, theme::white());
    const float room = kInnerW - 50 - (!music_.on ? 16.0f : music_.more ? 116.0f : 64.0f);
    ui::text(vg, kX + 50, y + 23, music_.name, 17, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, room);
    ui::text(vg, kX + 50, y + 45, music_.state, 15, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, room);
    spot(Item::Music, kX, y, kInnerW, 66, 16);
    float right = kX + kInnerW - 34;
    const auto round = [&](Item item, ui::Symbol symbol) {
        ui::fillRound(vg, right - 22, y + 11, 44, 44, 22, theme::white(0.14f));
        ui::drawSymbol(vg, symbol, right, y + 33, 21, theme::white(), 2);
        spot(item, right - 22, y + 11, 44, 44, 22);
        right -= 52;
    };
    if (music_.on && music_.more) round(Item::MusicNext, ui::Symbol::Next);
    if (music_.on) round(Item::MusicPlay, music_.plays ? ui::Symbol::Pause : ui::Symbol::Play);
    y += 66 + kGap;
    if (!runningName_.empty()) {
        ui::fillRound(vg, kX, y, kInnerW, 50, 16, theme::soft());
        ui::drawSymbol(vg, ui::Symbol::Cross, kX + 32, y + 25, 26, theme::white());
        ui::text(vg, kX + 62, y + 25, closeArmed_ ? tr("Confirm close") : tr("Close ") + runningName_, 18, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, kInnerW - 76);
        spot(Item::CloseApp, kX, y, kInnerW, 50, 16);
        y += 50 + kGap;
    }
    const auto& last = rows.back();
    if (last[0] == Item::Sleep || last[0] == Item::Reboot || last[0] == Item::PowerOff) {
        // The one that asks for a second press has more to say: it is wider.
        auto share = [this](Item item) { return item == Item::Reboot && rebootArmed_ ? 1.6f : item == Item::PowerOff && powerArmed_ ? 1.9f : 1.0f; };
        float shares = 0;
        for (const Item item : last) shares += share(item);
        const float one = (kInnerW - kGap * float(last.size() - 1)) / shares;
        y = kPanelY + kPanelH - 22 - 50;
        float left = kX;
        for (const Item item : last) {
            const float w = one * share(item);
            ui::fillRound(vg, left, y, w, 50, 16, item == Item::PowerOff ? theme::danger() : theme::soft());
            const char* label = item == Item::Sleep ? tr("Sleep") : item == Item::Reboot ? (rebootArmed_ ? tr("Confirm restart") : tr("Restart")) : (powerArmed_ ? tr("Confirm power off") : tr("Power off"));
            ui::text(vg, left + w / 2, y + 25, label, 17, theme::kSemiBold, theme::white(), NVG_ALIGN_CENTER);
            spot(item, left, y, w, 50, 16);
            left += w + kGap;
        }
    }
    if (focus.w > 0) ui::focusRing(vg, focus.x, focus.y, focus.w, focus.h, focusR);
    nvgRestore(vg);
}

}  // namespace ltnx
