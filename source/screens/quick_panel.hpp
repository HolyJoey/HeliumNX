// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Quick settings (R on the home screen): brightness, volume, toggles, MTP, NSP Installer, sleep and power,
// on a panel over the home screen. Every control that the system does not offer here is hidden.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "core/config.hpp"
#include "platform/platform.hpp"
#include "ui/anim.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class QuickPanel {
public:
    enum class Action { None, Redraw, Close, OpenSettings, SettingsChanged, NetworkChanged, Controllers, UsbPc, Install, CloseApp, Screenshots, PlayTime, Sleep, Exit };

    explicit QuickPanel(Platform& p) : p_(p) {}

    // Reads the current values; hides what is not available.
    void open(const AppSettings& settings, uint64_t now);
    void readAgain();  // the console's settings, after one of Nintendo's screens
    bool follow(uint64_t now);  // the volume buttons work here too; true: the slider moved
    void setSystemStatus(const SystemStatus& st) { sys_ = st; }
    const AppSettings& settings() const { return settings_; }
    // The game or app that is open behind HeliumNX; empty if none.
    void setRunning(std::string name) { runningName_ = std::move(name); }
    // MTP: is it on, its line of text, and how the setting is saved.
    void setUsbPc(bool on, std::string text, bool saved) { usbOn_ = on, usbText_ = std::move(text), settings_.usbPc = saved; }
    // Keeps a brightness that was changed. Cheap: call whenever the panel is not in use.
    void flush();

    Action handle(const Input& in, uint64_t now);
    bool animating(uint64_t now) const { return slide_.running(now); }
    int takeFlip() { return std::exchange(flip_, -1); }  // a switch was changed: 1 on, 0 off, -1 none
    // Draws over whatever is already on screen (the home screen).
    void draw(NVGcontext* vg, uint64_t now);
    static ui::Rect area();

private:
    enum class Item {
        Brightness, Volume, Wifi, Bluetooth, AutoBrightness, Nfc, Vibration, StayAwake, Motion, Blur,
        Controllers, UsbPc, Install, CloseApp, Screenshots, PlayTime, Settings, Sleep, Reboot, PowerOff
    };
    static bool isToggle(Item i) { return i >= Item::Wifi && i <= Item::Controllers; }
    struct Hit {
        Item item;
        float x, y, w, h;
    };

    std::vector<std::vector<Item>> panelRows() const;
    Action activate(Item item);
    Action press(Item item);
    int flip_ = -1;
    void adjust(Item item, float delta);
    void setSlider(Item item, float v);
    bool toggleOn(Item item) const;
    const Hit* hitAt(float x, float y) const;

    Platform& p_;
    AppSettings settings_;
    SystemStatus sys_;
    bool hasBrightness_ = false, hasVolume_ = false, hasWifi_ = false, hasAuto_ = false;
    bool canSleep_ = false, canReboot_ = false, canPowerOff_ = false;
    bool hasBt_ = false, hasNfc_ = false, hasVibration_ = false, hasStayAwake_ = false, canControllers_ = false;
    bool bt_ = false, nfc_ = false, vibration_ = false, stayAwake_ = false;
    bool btArmed_ = false, powerArmed_ = false, closeArmed_ = false;  // asked, waiting for a second press
    bool brightnessUnsaved_ = false;
    std::string runningName_;
    bool usbOn_ = false;
    std::string usbText_;
    void disarm();
    void leaveItem();
    float brightness_ = 0, volume_ = 0;
    float heard_ = 0;  // the volume the console gave last: it has fewer steps than the slider
    uint64_t followAt_ = 0;
    bool wifi_ = false, autoBrightness_ = false;
    bool rebootArmed_ = false;
    std::string error_;

    int row_ = 0, col_ = 0;
    ui::Tween slide_;
    std::vector<Hit> hits_;
    bool touchActive_ = false;
    bool draggingSlider_ = false;  // a finger on a slider: it follows the finger
    Item dragItem_ = Item::Brightness;
    float dragX_ = 0, dragW_ = 0;
    int pressedHit_ = -1;
};

}  // namespace ltnx
