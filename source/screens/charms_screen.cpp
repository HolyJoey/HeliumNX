#include "screens/charms_screen.hpp"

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

constexpr float kNavW = 104;
constexpr float kPanelW = 360;
constexpr float kPanelX = 1280 - kNavW - kPanelW;  // 816
constexpr float kPad = 32;
constexpr float kInnerW = kPanelW - 2 * kPad;  // 296
constexpr float kToggleH = 74, kToggleGap = 6;
constexpr uint64_t kSlideMs = 250;

NVGcolor panelColor() { return theme::panel(); }
NVGcolor darkColor() { return nvgRGB(0x0b, 0x11, 0x13); }

void focusRing(NVGcontext* vg, float x, float y, float w, float h) {
    nvgBeginPath(vg);
    nvgRect(vg, x - 3, y - 3, w + 6, h + 6);
    nvgStrokeColor(vg, theme::white());
    nvgStrokeWidth(vg, 3);
    nvgStroke(vg);
}

}  // namespace

void CharmsScreen::open(const AppSettings& settings, uint64_t now) {
    settings_ = settings;
    hasBrightness_ = p_.getBrightness(brightness_);
    hasVolume_ = p_.getVolume(volume_);
    hasWifi_ = p_.getWifi(wifi_);
    hasAuto_ = p_.getAutoBrightness(autoBrightness_);
    canSleep_ = p_.canSleep();
    canReboot_ = p_.canReboot();
    canPowerOff_ = p_.canPowerOff();
    hasBt_ = p_.getBluetooth(bt_);
    hasNfc_ = p_.getNfc(nfc_);
    hasVibration_ = p_.getVibration(vibration_);
    hasStayAwake_ = p_.getStayAwake(stayAwake_);
    canControllers_ = p_.canShowControllers();
    disarm();
    error_.clear();
    inNav_ = false;
    row_ = col_ = 0;
    navIndex_ = 1;
    if (settings_.motion) slide_.animate(0, 1, now, kSlideMs);
    else slide_.set(1);
    LOG("charms: brightness %s, volume %s, Wi-Fi %s, auto-brightness %s, sleep %s", hasBrightness_ ? "yes" : "no",
        hasVolume_ ? "yes" : "no", hasWifi_ ? "yes" : "no", hasAuto_ ? "yes" : "no", canSleep_ ? "yes" : "no");
}

std::vector<std::vector<CharmsScreen::Item>> CharmsScreen::panelRows() const {
    std::vector<std::vector<Item>> rows;
    if (hasBrightness_) rows.push_back({Item::Brightness});
    if (hasVolume_) rows.push_back({Item::Volume});
    std::vector<Item> toggles;
    if (hasWifi_) toggles.push_back(Item::Wifi);
    if (hasBt_) toggles.push_back(Item::Bluetooth);
    if (hasAuto_) toggles.push_back(Item::AutoBrightness);
    if (hasNfc_) toggles.push_back(Item::Nfc);
    if (hasVibration_) toggles.push_back(Item::Vibration);
    if (hasStayAwake_) toggles.push_back(Item::StayAwake);
    toggles.push_back(Item::Motion);
    toggles.push_back(Item::LiveTiles);
    if (canControllers_) toggles.push_back(Item::Controllers);
    for (size_t i = 0; i < toggles.size(); i += 3)
        rows.emplace_back(toggles.begin() + long(i), toggles.begin() + long(std::min(i + 3, toggles.size())));
    rows.push_back({Item::UsbPc});
    std::vector<Item> buttons;
    if (canSleep_) buttons.push_back(Item::Sleep);
    if (canReboot_) buttons.push_back(Item::Reboot);
    if (canPowerOff_) buttons.push_back(Item::PowerOff);
    if (!runningName_.empty()) rows.push_back({Item::CloseApp});
    if (!buttons.empty()) rows.push_back(buttons);
    return rows;
}

bool CharmsScreen::toggleOn(Item item) const {
    switch (item) {
        case Item::Wifi: return wifi_;
        case Item::Bluetooth: return bt_;
        case Item::Nfc: return nfc_;
        case Item::Vibration: return vibration_;
        case Item::StayAwake: return stayAwake_;
        case Item::AutoBrightness: return autoBrightness_;
        case Item::Motion: return settings_.motion;
        case Item::LiveTiles: return settings_.liveTiles;
        default: return false;
    }
}

void CharmsScreen::setSlider(Item item, float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    if (item == Item::Brightness) {
        if (p_.setBrightness(v)) {
            brightness_ = v;
            brightnessUnsaved_ = true;
            autoBrightness_ = false;  // a manual level turns auto-brightness off
        }
    } else if (item == Item::Volume) {
        if (p_.setVolume(v)) volume_ = v;
    }
}

void CharmsScreen::adjust(Item item, float delta) {
    float v = item == Item::Brightness ? brightness_ : volume_;
    setSlider(item, std::round((v + delta) * 20) / 20);  // steps of 5%
}

void CharmsScreen::disarm() { rebootArmed_ = btArmed_ = powerArmed_ = closeArmed_ = false; }

// The focus moves on: a question that was waiting for a second press is off.
void CharmsScreen::leaveItem() {
    disarm();
    error_.clear();
    flush();
}

void CharmsScreen::flush() {
    if (brightnessUnsaved_) p_.saveBrightness();
    brightnessUnsaved_ = false;
}

CharmsScreen::Action CharmsScreen::activate(Item item) {
    if (item != Item::CloseApp) closeArmed_ = false;
    if (item != Item::Reboot) rebootArmed_ = false;
    if (item != Item::Bluetooth) btArmed_ = false;
    if (item != Item::PowerOff) powerArmed_ = false;
    error_.clear();
    switch (item) {
        case Item::Settings: return Action::OpenSettings;
        case Item::Search: return Action::Search;
        case Item::Brightness:
        case Item::Volume: return Action::Redraw;
        case Item::Wifi:
            if (p_.setWifi(!wifi_)) {
                wifi_ = !wifi_;
                LOG("charms: Wi-Fi %s", wifi_ ? "on" : "off");
                return Action::NetworkChanged;
            }
            error_ = "The system did not let TilesNX switch Wi-Fi.";
            return Action::Redraw;
        case Item::Bluetooth:
            if (bt_ && !btArmed_) {  // turning it off drops wireless controllers: ask once more
                btArmed_ = true;
                error_ = "Wireless controllers will disconnect. Press again to turn it off.";
                return Action::Redraw;
            }
            btArmed_ = false;
            if (p_.setBluetooth(!bt_)) bt_ = !bt_;
            else error_ = "The system did not let TilesNX switch Bluetooth.";
            return Action::Redraw;
        case Item::Nfc:
            if (p_.setNfc(!nfc_)) nfc_ = !nfc_;
            return Action::Redraw;
        case Item::Vibration:
            if (p_.setVibration(!vibration_)) vibration_ = !vibration_;
            return Action::Redraw;
        case Item::StayAwake:
            if (p_.setStayAwake(!stayAwake_, settings_.savedHandheldSleep, settings_.savedConsoleSleep)) {
                stayAwake_ = !stayAwake_;
                return Action::SettingsChanged;  // keeps the old sleep times in settings.json
            }
            return Action::Redraw;
        case Item::Controllers: return Action::Controllers;
        case Item::UsbPc: return Action::UsbPc;
        case Item::CloseApp:
            if (!closeArmed_) {
                closeArmed_ = true;
                error_ = "What you did not save in it is lost. Press again to close it.";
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
            if (p_.setAutoBrightness(!autoBrightness_)) autoBrightness_ = !autoBrightness_;
            return Action::Redraw;
        case Item::Motion:
            settings_.motion = !settings_.motion;
            return Action::SettingsChanged;
        case Item::LiveTiles:
            settings_.liveTiles = !settings_.liveTiles;
            return Action::SettingsChanged;
        case Item::Sleep: {
            std::string err;
            if (p_.sleep(err)) return Action::Close;
            error_ = err;
            return Action::Redraw;
        }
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

const CharmsScreen::Hit* CharmsScreen::hitAt(float x, float y) const {
    for (const auto& h : hits_)
        if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) return &h;
    return nullptr;
}

CharmsScreen::Action CharmsScreen::handle(const Input& in, uint64_t now) {
    if (in.down & BtnPlus) return Action::Exit;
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
        if (in.tx < kPanelX && pressedHit_ < 0) return Action::Close;  // a tap on the dimmed Start screen
        const Hit* h = hitAt(in.tx, in.ty);
        if (h && pressedHit_ >= 0 && h == &hits_[size_t(pressedHit_)]) return activate(h->item);
        return Action::Redraw;
    }
    if (touchActive_) return Action::None;

    static const Item kNav[] = {Item::Search, Item::Settings};
    if (inNav_) {
        if (in.down & BtnA) return activate(kNav[navIndex_]);
        if (in.down & (BtnUp | BtnDown)) {
            navIndex_ = std::clamp(navIndex_ + ((in.down & BtnDown) ? 1 : -1), 0, 1);
            return Action::Redraw;
        }
        if (in.down & BtnLeft) {
            inNav_ = false;
            return Action::Redraw;
        }
        return in.redraw ? Action::Redraw : Action::None;
    }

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
        if (dx > 0 && col_ == int(rows[size_t(row_)].size()) - 1) {
            inNav_ = true;  // past the right edge: the charms bar
            leaveItem();
            return Action::Redraw;
        }
        col_ = std::clamp(col_ + dx, 0, int(rows[size_t(row_)].size()) - 1);
        leaveItem();
        return Action::Redraw;
    }
    (void)now;
    return in.redraw ? Action::Redraw : Action::None;
}

void CharmsScreen::draw(NVGcontext* vg, uint64_t now) {
    hits_.clear();
    const float v = slide_.value(now);
    const float off = (1 - v) * (kPanelW + kNavW);

    // Dim the Start screen.
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, nvgRGBAf(0, 14 / 255.0f, 17 / 255.0f, 0.6f * v));
    nvgFill(vg);

    // Clock and status, bottom left.
    {
        const float x = 72, y = 720 - 56 - 150, w = 530, h = 150;
        nvgGlobalAlpha(vg, v);
        nvgBeginPath(vg);
        nvgRect(vg, x, y, w, h);
        nvgFillColor(vg, darkColor());
        nvgFill(vg);
        // Wi-Fi arcs (hollow when offline) over a battery.
        const float gx = x + 28, gy = y + (h - 84) / 2;
        nvgStrokeColor(vg, theme::white());
        nvgStrokeWidth(vg, 2.5f);
        if (sys_.hasNet) {
            nvgStrokeColor(vg, sys_.connected ? theme::white() : nvgRGBAf(1, 1, 1, 0.35f));
            ui::drawSymbol(vg, ui::Symbol::Wifi, gx + 20, gy + 18, 40, sys_.connected ? theme::white() : nvgRGBAf(1, 1, 1, 0.35f), 1.6f);
        }
        if (sys_.battery >= 0) {
            nvgBeginPath(vg);
            nvgRect(vg, gx + 4, gy + 56, 28, 16);
            nvgMoveTo(vg, gx + 36, gy + 60);
            nvgLineTo(vg, gx + 36, gy + 68);
            nvgStrokeColor(vg, theme::white());
            nvgStrokeWidth(vg, 2.5f);
            nvgStroke(vg);
            nvgBeginPath(vg);
            nvgRect(vg, gx + 8, gy + 60, 20.0f * float(sys_.battery) / 100.0f, 8);
            nvgFillColor(vg, theme::white());
            nvgFill(vg);
        }
        std::time_t t = std::time(nullptr);
        std::tm tm {};
        localtime_r(&t, &tm);
        const ClockText clock = clockText(tm, settings_, false);
        nvgFontFace(vg, theme::kLight);
        nvgFontSize(vg, 88);
        nvgTextLetterSpacing(vg, -3);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        const float tx = gx + 40 + 26;
        nvgText(vg, tx, y + h / 2, clock.time.c_str(), nullptr);
        float tw = nvgTextBounds(vg, 0, 0, clock.time.c_str(), nullptr, nullptr);
        nvgTextLetterSpacing(vg, 0);
        if (!clock.suffix.empty()) {
            nvgFontSize(vg, 26);
            tw = nvgText(vg, tx + tw + 10, y + h / 2 + 20, clock.suffix.c_str(), nullptr) - tx;
        }
        nvgFontSize(vg, 22);
        nvgText(vg, tx + tw + 26, y + h / 2 - 14, dayText(tm).c_str(), nullptr);
        nvgText(vg, tx + tw + 26, y + h / 2 + 14, dateText(tm, settings_).c_str(), nullptr);
        nvgGlobalAlpha(vg, 1);
    }

    nvgSave(vg);
    nvgTranslate(vg, off, 0);

    // Quick settings.
    nvgBeginPath(vg);
    nvgRect(vg, kPanelX, 0, kPanelW, 720);
    nvgFillColor(vg, panelColor());
    nvgFill(vg);
    const auto rows = panelRows();
    const Item focused = inNav_ ? Item::Search : rows[size_t(std::clamp(row_, 0, int(rows.size()) - 1))]
                                                    [size_t(std::clamp(col_, 0, int(rows[size_t(std::clamp(row_, 0, int(rows.size()) - 1))].size()) - 1))];
    const float x0 = kPanelX + kPad;
    float y = 32;
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 30);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, x0, y + 22, "Quick settings", nullptr);
    y += 44 + 14;

    auto slider = [&](Item item, const char* name, float value) {
        char label[48];
        std::snprintf(label, sizeof label, "%s, %d%%", name, int(std::lround(value * 100)));
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 17);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        nvgText(vg, x0, y + 11, label, nullptr);
        const float ty = y + 24;
        nvgBeginPath(vg);
        nvgRect(vg, x0, ty + 17, kInnerW, 10);
        nvgFillColor(vg, theme::track());
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRect(vg, x0 + value * (kInnerW - 14), ty + 7, 14, 30);
        nvgFillColor(vg, theme::white());
        nvgFill(vg);
        hits_.push_back({item, x0, ty, kInnerW, 44});
        if (!inNav_ && focused == item) focusRing(vg, x0, y, kInnerW, 24 + 44);
        y += 24 + 44 + 8;
    };
    if (hasBrightness_) slider(Item::Brightness, autoBrightness_ ? "Brightness (auto)" : "Brightness", brightness_);
    if (hasVolume_) slider(Item::Volume, "Volume", volume_);

    // Toggles: three to a row, white when on.
    y += 12;
    const float tw = (kInnerW - 2 * kToggleGap) / 3;
    for (const auto& row : rows) {
        if (row.empty() || !isToggle(row[0])) continue;
        for (size_t i = 0; i < row.size(); ++i) {
            const Item item = row[i];
            const float tx = x0 + float(i) * (tw + kToggleGap);
            const bool on = toggleOn(item);
            nvgBeginPath(vg);
            nvgRect(vg, tx, y, tw, kToggleH);
            nvgFillColor(vg, on ? theme::white() : theme::deep());
            nvgFill(vg);
            const NVGcolor fg = on ? theme::deep() : theme::white();
            ui::Symbol sym = ui::Symbol::Tiles;
            const char* name = "";
            switch (item) {
                case Item::Wifi: sym = ui::Symbol::Wifi, name = "Wi-Fi"; break;
                case Item::Bluetooth: sym = ui::Symbol::Bluetooth, name = btArmed_ ? "Press again" : "Bluetooth"; break;
                case Item::AutoBrightness: sym = ui::Symbol::Sun, name = "Auto light"; break;
                case Item::Nfc: sym = ui::Symbol::Nfc, name = "NFC"; break;
                case Item::Vibration: sym = ui::Symbol::Vibration, name = "Vibration"; break;
                case Item::StayAwake: sym = ui::Symbol::Moon, name = "Stay awake"; break;
                case Item::Motion: sym = ui::Symbol::Motion, name = "Motion"; break;
                case Item::LiveTiles: sym = ui::Symbol::Tiles, name = "Live tiles"; break;
                case Item::Controllers: sym = ui::Symbol::Controller, name = "Controllers"; break;
                default: break;
            }
            ui::drawSymbol(vg, sym, tx + tw / 2, y + kToggleH / 2 - 10, 26, fg, 1.7f);
            nvgFontFace(vg, theme::kRegular);
            nvgFontSize(vg, 14);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, fg);
            nvgText(vg, tx + tw / 2, y + kToggleH / 2 + 22, name, nullptr);
            hits_.push_back({item, tx, y, tw, kToggleH});
            if (!inNav_ && focused == item) focusRing(vg, tx, y, tw, kToggleH);
        }
        y += kToggleH + kToggleGap;
    }

    {  // Connect to PC: a wide one, with how it goes
        const NVGcolor fg = usbOn_ ? theme::deep() : theme::white();
        nvgBeginPath(vg);
        nvgRect(vg, x0, y, kInnerW, 56);
        nvgFillColor(vg, usbOn_ ? theme::white() : theme::deep());
        nvgFill(vg);
        ui::drawSymbol(vg, ui::Symbol::Usb, x0 + 28, y + 28, 28, fg, 1.7f);
        nvgFontFace(vg, theme::kRegular);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, fg);
        nvgFontSize(vg, 16);
        nvgText(vg, x0 + 56, y + 18, "Connect to PC", nullptr);
        nvgFontSize(vg, 14);
        nvgText(vg, x0 + 56, y + 38, ui::fitText(vg, usbText_, kInnerW - 66).c_str(), nullptr);
        hits_.push_back({Item::UsbPc, x0, y, kInnerW, 56});
        if (!inNav_ && focused == Item::UsbPc) focusRing(vg, x0, y, kInnerW, 56);
        y += 56;
    }

    if (!runningName_.empty()) {  // the game or app that is open behind TilesNX
        y += 8;
        nvgBeginPath(vg);
        nvgRect(vg, x0, y, kInnerW, 44);
        nvgFillColor(vg, theme::deep());
        nvgFill(vg);
        ui::drawSymbol(vg, ui::Symbol::Cross, x0 + 24, y + 22, 16, theme::white(), 2);
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 16);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        const std::string label = closeArmed_ ? "Press again to close" : "Close " + runningName_;
        nvgText(vg, x0 + 46, y + 22, ui::fitText(vg, label, kInnerW - 60).c_str(), nullptr);
        hits_.push_back({Item::CloseApp, x0, y, kInnerW, 44});
        if (!inNav_ && focused == Item::CloseApp) focusRing(vg, x0, y, kInnerW, 44);
        y += 44;
    }

    // Sleep and reboot.
    const auto& last = rows.back();
    if (!last.empty() && (last[0] == Item::Sleep || last[0] == Item::Reboot || last[0] == Item::PowerOff)) {
        y += runningName_.empty() ? 14 : 8;
        const float bw = (kInnerW - kToggleGap * float(last.size() - 1)) / float(last.size());
        for (size_t i = 0; i < last.size(); ++i) {
            const Item item = last[i];
            const float bx = x0 + float(i) * (bw + kToggleGap);
            nvgBeginPath(vg);
            nvgRect(vg, bx, y, bw, 52);
            nvgFillColor(vg, item == Item::Sleep ? theme::deep() : nvgRGB(0xb3, 0x26, 0x1e));
            nvgFill(vg);
            nvgFontFace(vg, theme::kRegular);
            nvgFontSize(vg, 16);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, theme::white());
            const char* label = item == Item::Sleep ? "Sleep"
                                : item == Item::Reboot ? (rebootArmed_ ? "Press again" : "Reboot")
                                                       : (powerArmed_ ? "Press again" : "Power off");
            nvgText(vg, bx + bw / 2, y + 26, label, nullptr);
            hits_.push_back({item, bx, y, bw, 52});
            if (!inNav_ && focused == item) focusRing(vg, bx, y, bw, 52);
        }
        y += 52;
    }
    if (!error_.empty()) {
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 15);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
        nvgFillColor(vg, nvgRGB(0xff, 0xb4, 0xa8));
        nvgTextBox(vg, x0, y + 14, kInnerW, error_.c_str(), nullptr);
    }

    // The charms bar.
    const float nx = 1280 - kNavW;
    nvgBeginPath(vg);
    nvgRect(vg, nx, 0, kNavW, 720);
    nvgFillColor(vg, darkColor());
    nvgFill(vg);
    static const struct {
        Item item;
        ui::Symbol sym;
        const char* name;
    } kNav[] = {{Item::Search, ui::Symbol::Search, "Search"},
                {Item::Settings, ui::Symbol::Sliders, "Settings"}};
    const float navTop = (720.0f - (2 * 100 + 8)) / 2;
    for (int i = 0; i < 2; ++i) {
        const float iy = navTop + float(i) * 108;
        const NVGcolor fg = theme::white();
        if (inNav_ && navIndex_ == i) {
            nvgBeginPath(vg);
            nvgRect(vg, nx, iy, kNavW, 100);
            nvgFillColor(vg, nvgRGB(0x2b, 0x34, 0x37));
            nvgFill(vg);
        }
        ui::drawSymbol(vg, kNav[i].sym, nx + kNavW / 2, iy + 36, 42, fg, 1.6f);
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 15);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, fg);
        nvgText(vg, nx + kNavW / 2, iy + 76, kNav[i].name, nullptr);
        hits_.push_back({kNav[i].item, nx, iy, kNavW, 100});
        if (inNav_ && navIndex_ == i) focusRing(vg, nx + 3, iy + 3, kNavW - 6, 94);
    }
    nvgRestore(vg);
}

}  // namespace ltnx
