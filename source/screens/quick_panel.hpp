// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Quick settings (R on the home screen): brightness, volume, toggles, File transfer, NSP Installer, the album,
// music, sleep and power, on a panel over the home screen. Every control that the system does not offer here is hidden.
#pragma once

#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/config.hpp"
#include "core/side_task.hpp"
#include "platform/platform.hpp"
#include "ui/anim.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class QuickPanel {
public:
    enum class Action { None, Redraw, Close, OpenSettings, SettingsChanged, NetworkChanged, Controllers, Transfer, Install, CloseApp, Screenshots, OpenMusic, MusicPlay, MusicNext, Sleep };

    explicit QuickPanel(Platform& p) : p_(p) {}

    // Asks for the current values; hides what is not available. Does not wait for a late answer: see catchUp().
    void open(const AppSettings& settings, uint64_t now);
    void readAgain();  // the console's settings, after one of Nintendo's screens
    bool catchUp() { return take(); }  // true: a late answer is in
    bool follow(uint64_t now);  // the volume buttons work here too; true: the slider moved
    void setSystemStatus(const SystemStatus& st) { sys_ = st; }
    const AppSettings& settings() const { return settings_; }
    // The game or app that is open behind HeliumNX; empty if none.
    void setRunning(std::string name) { runningName_ = std::move(name); }
    // MTP is on: File transfer is lit up. saved: how the setting is saved.
    void setUsbPc(bool on, bool saved) { usbOn_ = on, settings_.usbPc = saved; }
    struct Music {
        std::string name, state;
        bool on = false, plays = false, more = false;  // more: there is a next song
        bool operator==(const Music&) const = default;
    };
    bool setMusic(Music m) { return music_ != m && (music_ = std::move(m), true); }  // true: it changed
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
        Controllers, Transfer, Install, Screenshots, Music, MusicPlay, MusicNext, CloseApp, Sleep, Reboot, PowerOff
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
    // What the console says. Wi-Fi apart: it can take minutes when the internet does not answer (issue 30).
    struct Values {
        bool hasBrightness = false, hasVolume = false, hasAuto = false;
        bool hasBt = false, hasNfc = false, hasVibration = false, hasStayAwake = false;
        bool autoBrightness = false, bt = false, nfc = false, vibration = false, stayAwake = false;
        float brightness = 0, volume = 0;
    };
    struct Wifi {
        bool has = false, on = false;
    };
    static Values readValues(Platform& p);
    bool take();  // what was answered since; true: there was something
    Item focused() const;
    void focusOn(Item item);
    Values is_;
    Wifi wifi_;
    std::mutex mutex_;  // for the two below
    std::optional<Values> newValues_;
    std::optional<Wifi> newWifi_;
    bool canSleep_ = false, canReboot_ = false, canPowerOff_ = false, canControllers_ = false;
    bool btArmed_ = false, powerArmed_ = false, closeArmed_ = false;  // asked, waiting for a second press
    bool brightnessUnsaved_ = false;
    std::string runningName_;
    bool usbOn_ = false;
    Music music_;
    void disarm();
    void leaveItem();
    float heard_ = 0;  // the volume the console gave last: it has fewer steps than the slider
    uint64_t followAt_ = 0;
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
    SideTask ask_;  // last: it writes to what is above
};

}  // namespace ltnx
