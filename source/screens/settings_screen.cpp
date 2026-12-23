#include "screens/settings_screen.hpp"

#include <nanovg.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/backup.hpp"
#include "core/clock.hpp"
#include "ui/anim.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

#ifndef LTNX_VERSION
#define LTNX_VERSION "dev"
#endif

namespace ltnx {
namespace {

constexpr float kNavW = 360;
constexpr float kLeft = kNavW + 56;  // 416
constexpr float kRight = 1280 - 56;
constexpr float kWidth = kRight - kLeft;
constexpr float kTabsTop = 96, kTabH = 43, kTabGap = 14;  // the gap: before the console's settings
constexpr float kListTop = 136, kListBottom = 720 - 72;
constexpr float kModRowH = 70, kInfoRowH = 54;
constexpr float kFooterCy = 720 - 36;
constexpr const char* kViewOnly = "View only: turning sysmodules on or off comes in a later version.";
// Personalize: a preview, then colour swatches, pattern and picture rows.
constexpr float kPreviewW = 320, kPreviewH = 180;
constexpr float kPersonalizeTop = kListTop + kPreviewH + 22;
constexpr float kSwatch = 34, kSwatchGap = 6.4f;
constexpr float kColourRowH = 30 + kSwatch + 16;

constexpr float kLookRowH = 46;  // the rows under the colours
constexpr int kDarkRow = 5;      // Personalize: 0 colours, 1-3 galleries, 4 tile order, 5 dark mode

bool g_dark = false;  // set at the start of draw()
NVGcolor page() { return g_dark ? nvgRGB(0x12, 0x16, 0x17) : nvgRGB(0xf4, 0xf6, 0xf6); }
NVGcolor ink() { return g_dark ? nvgRGB(0xf1, 0xf5, 0xf5) : nvgRGB(0x12, 0x29, 0x2c); }
NVGcolor muted() { return g_dark ? nvgRGB(0xa9, 0xb8, 0xba) : nvgRGB(0x42, 0x58, 0x5b); }
NVGcolor rule() { return g_dark ? nvgRGB(0x2f, 0x39, 0x3b) : nvgRGB(0xcd, 0xd8, 0xd9); }
NVGcolor accent() { return theme::highlight(); }        // focus on the dark sidebar
NVGcolor accentOnPage() { return g_dark ? theme::highlight() : theme::chosen(); }  // focus on the page

const char* tabName(SettingsScreen::Tab t) {
    switch (t) {
        case SettingsScreen::Tab::Personalize: return "Personalize";
        case SettingsScreen::Tab::Sysmodules: return "Sysmodules";
        case SettingsScreen::Tab::System: return "System";
        case SettingsScreen::Tab::Launcher: return "Launcher";
        case SettingsScreen::Tab::Internet: return "Internet";
        case SettingsScreen::Tab::Bluetooth: return "Bluetooth";
        case SettingsScreen::Tab::Controllers: return "Controllers";
        case SettingsScreen::Tab::Screen: return "Screen and TV";
        case SettingsScreen::Tab::Sound: return "Sound";
        case SettingsScreen::Tab::Sleep: return "Sleep";
        case SettingsScreen::Tab::Storage: return "Storage";
        case SettingsScreen::Tab::Users: return "Users";
        case SettingsScreen::Tab::Time: return "Date and time";
        case SettingsScreen::Tab::Backup: return "Backup";
    }
    return "";
}
const char* tabIntro(SettingsScreen::Tab t) {
    switch (t) {
        case SettingsScreen::Tab::Personalize: return "Colour, pattern and pictures for Start, All apps and the lock screen.";
        case SettingsScreen::Tab::Sysmodules:
            return "Start at boot when boot2.flag is present in /atmosphere/contents/<title id>/flags. View only for now.";
        case SettingsScreen::Tab::System: return "This console, and the versions on it.";
        case SettingsScreen::Tab::Launcher: return "How TilesNX behaves and where it looks for apps.";
        case SettingsScreen::Tab::Internet: return "Wi-Fi, saved networks and connection details.";
        case SettingsScreen::Tab::Bluetooth: return "Headphones and speakers. Controllers have their own page.";
        case SettingsScreen::Tab::Controllers: return "Pairing, button mapping and updates open Nintendo's own screens.";
        case SettingsScreen::Tab::Screen: return "The console's screen, and the picture on a TV.";
        case SettingsScreen::Tab::Sound: return "Every output keeps its own volume.";
        case SettingsScreen::Tab::Sleep: return "When the console goes to sleep by itself.";
        case SettingsScreen::Tab::Storage: return "Space on the console and the SD card.";
        case SettingsScreen::Tab::Users: return "These open Nintendo's own screens.";
        case SettingsScreen::Tab::Time: return "The console's clock, and how TilesNX shows time, date and temperature.";
        case SettingsScreen::Tab::Backup: return "Your tiles, settings and launch options, kept in /config/TilesNX/backups on the SD card.";
    }
    return "";
}

float tabY(int i) { return kTabsTop + float(i) * kTabH + (i >= SettingsScreen::kOwnTabs ? kTabGap : 0); }

bool consolePage(SettingsScreen::Tab t, ConsolePage& out) {
    if (int(t) < SettingsScreen::kOwnTabs) return false;
    out = ConsolePage(int(t) - SettingsScreen::kOwnTabs);  // the same order
    return true;
}

// A footer hint in the page's colours. Returns its left edge.
float pageHint(NVGcontext* vg, float right, const char* glyph, const char* label) {
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    const float lw = nvgTextBounds(vg, 0, 0, label, nullptr, nullptr);
    const float lx = right - lw, half = ui::buttonHalfWidth(glyph), cx = lx - 9 - half;
    ui::drawButton(vg, cx, kFooterCy, glyph, ink(), page());
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, ink());
    nvgText(vg, lx, kFooterCy, label, nullptr);
    ui::addHint(vg, cx - half, right, kFooterCy, glyph);
    return cx - half;
}

void drawSwitch(NVGcontext* vg, float x, float cy, bool on, float alpha) {
    nvgGlobalAlpha(vg, alpha);
    nvgBeginPath(vg);
    nvgRect(vg, x + 1, cy - 12, 58, 24);
    nvgStrokeColor(vg, nvgRGB(0x5c, 0x73, 0x76));
    nvgStrokeWidth(vg, 2);
    nvgStroke(vg);
    nvgBeginPath(vg);
    nvgRect(vg, x + 4, cy - 9, 52, 18);
    nvgFillColor(vg, on ? theme::chosen() : g_dark ? nvgRGB(0x39, 0x45, 0x47) : nvgRGB(0xb9, 0xc7, 0xc9));
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, on ? x + 46 : x, cy - 15, 14, 30);
    nvgFillColor(vg, ink());
    nvgFill(vg);
    nvgGlobalAlpha(vg, 1);
}

}  // namespace

void SettingsScreen::open(Tab tab, const AppSettings& settings, const SystemInfo& si, const std::string& layoutInfo) {
    settings_ = settings;
    si_ = si;
    layoutInfo_ = layoutInfo;
    facts_ = p_.systemFacts();
    mods_ = scanSysmodules(p_.sdRoot());
    backups_ = listBackups(p_.sdRoot());
    homeMenuOn_ = fs::isHomeMenuOn();
    readUsb3();
    pictures_.clear();  // the built-in photos, then the user's own pictures
    for (const auto& ph : ui::bundledPhotos()) pictures_.push_back(ph.id);
    for (auto& name : ui::listBackgroundPictures(p_.sdRoot())) pictures_.push_back(std::move(name));
    running_.clear();
    for (const auto& m : mods_) {
        bool known = false;
        bool running = p_.isProgramRunning(m.id, known);
        running_.push_back(known ? (running ? 1 : 0) : -1);
    }
    selectTab(tab);
}

void SettingsScreen::readUsb3() {
    hasUsb3_ = fs::exists("/atmosphere");
    if (!fs::readUsb3(usb3On_)) usb3On_ = facts_.usb3 == 1;  // no line: as it is now (hekate can turn it on too)
    if (facts_.usb3 >= 0) usb3Waits_ = usb3On_ != (facts_.usb3 == 1);
}

void SettingsScreen::selectTab(Tab t) {
    tab_ = t;
    gallery_ = Gallery::None;
    inContent_ = false;
    focus_ = scroll_ = 0;
    focusBefore_.clear();
    ConsolePage page {};
    if (consolePage(t, page)) pages_.open(page);
    else pages_.close();
    armedBackup_ = -1;
    armedHome_ = armedRestart_ = false;
    note_.clear();
}

std::vector<SettingsScreen::Row> SettingsScreen::systemRows() const {
    std::vector<Row> r;
    char buf[128];
    if (!facts_.firmware.empty()) r.push_back({"System version", facts_.firmware});
    if (!facts_.atmosphere.empty()) r.push_back({"Atmosph\xC3\xA8re", facts_.atmosphere});
    if (!facts_.storage.empty()) r.push_back({"Running from", facts_.storage});
    if (sys_.hasSd) {
        std::snprintf(buf, sizeof buf, "%.0f GB free of %.0f GB", double(sys_.sdFree) / 1e9, double(sys_.sdTotal) / 1e9);
        r.push_back({"SD card", buf});
    }
    if (sys_.hasNet) r.push_back({"IP address", sys_.ip.empty() ? "Not connected" : sys_.ip});
    if (sys_.battery >= 0) {
        std::snprintf(buf, sizeof buf, "%d%%%s", sys_.battery, sys_.charging ? ", charging" : "");
        r.push_back({"Battery", buf});
    }
    if (sys_.hasTemp) {
        std::string t = "SoC " + temperatureText(sys_.socC, settings_);
        if (sys_.hasPcbTemp) t += ", board " + temperatureText(sys_.pcbC, settings_);
        r.push_back({"Temperature", t});
    }
    std::snprintf(buf, sizeof buf, "%s, %llu MB", si_.appletMode ? "Applet mode" : "Full memory",
                  static_cast<unsigned long long>(si_.memTotal >> 20));
    r.push_back({"Memory", buf});
    r.push_back({"TilesNX", LTNX_VERSION});
    return r;
}

SettingsScreen::Row SettingsScreen::switchRow(std::string key, RowId id, bool on) {
    return {std::move(key), on ? "On" : "Off", id, RowKind::Switch, on};
}

std::vector<SettingsScreen::Row> SettingsScreen::rows() const {
    std::vector<Row> r;
    addConsoleRows(r);
    if (!pages_.listTitle().empty()) return r;  // a list fills the page
    if (tab_ == Tab::System) {
        if (hasUsb3_) {
            Row usb = switchRow("USB 3 for homebrew", RowId::Usb3, usb3On_);
            if (usb3Waits_) usb.value += " after a restart";
            r.push_back(std::move(usb));
            if (usb3Waits_ && p_.canReboot())
                r.push_back({"Restart the console now", armedRestart_ ? "Press again" : "Restart", RowId::RestartNow, RowKind::Button});
        }
        for (auto& row : systemRows()) r.push_back(std::move(row));
    } else if (tab_ == Tab::Storage) {
        Row usb = switchRow("Connect to PC over USB", RowId::UsbPc, usbOn_);
        usb.value = usbText_;
        r.push_back(std::move(usb));
    } else if (tab_ == Tab::Time) {
        const std::time_t now = std::time(nullptr);
        std::tm tm {};
        localtime_r(&now, &tm);
        r.push_back({"24-hour or 12-hour clock", settings_.clock12 ? "12-hour" : "24-hour", RowId::Clock12, RowKind::Choice});
        r.push_back(switchRow("Seconds on the Start screen", RowId::ClockSeconds, settings_.clockSeconds));
        r.push_back({"Date", dateText(tm, settings_), RowId::MonthFirst, RowKind::Choice});
        r.push_back({"Temperature", settings_.fahrenheit ? "Fahrenheit" : "Celsius", RowId::Fahrenheit, RowKind::Choice});
    } else if (tab_ == Tab::Launcher) {
        r.push_back(switchRow("Live tiles", RowId::LiveTiles, settings_.liveTiles));
        r.push_back(switchRow("Motion", RowId::Motion, settings_.motion));
        r.push_back(switchRow(p_.isHome() ? "Lock screen after a restart or sleep" : "Lock screen after a restart of the console", RowId::LockScreen, settings_.lockScreen));
        r.push_back(switchRow("Show hidden apps in All apps", RowId::ShowHidden, settings_.showHidden));
        std::string host = "Automatic";
        if (settings_.hostGame) {
            const auto it = std::find_if(hostGames_.begin(), hostGames_.end(), [&](const auto& g) { return g.first == settings_.hostGame; });
            host = it != hostGames_.end() ? it->second : "A game that cannot be used now: automatic";
        }
        Row home = switchRow("TilesNX as the HOME menu (always on)", RowId::HomeMenu, homeMenuOn_);
        if (armedHome_) home.value = "Press again";
        r.push_back(std::move(home));
        r.push_back({"Start 4-core and 39-bit apps in", host, RowId::HostGame, RowKind::Choice});
        r.push_back({"Installed as", "/switch/TilesNX/TilesNX.nro"});
        r.push_back({"App folders", "/switch and /switch/*"});
        r.push_back({"Opened as", si_.appletType});
        r.push_back({"Start layout", layoutInfo_});
    } else if (tab_ == Tab::Backup) {
        r.push_back({"Back up now", "", RowId::BackupNow, RowKind::Button});
        for (size_t i = 0; i < backups_.size(); ++i)
            r.push_back({backupTitle(backups_[i]), int(i) == armedBackup_ ? "Press again to restore" : "Restore", RowId::Restore,
                         RowKind::Button, false, int(i)});
        if (backups_.empty()) r.push_back({"No backups yet", ""});
    }
    return r;
}

void SettingsScreen::addConsoleRows(std::vector<Row>& r) const {
    ConsolePage page {};
    if (!consolePage(tab_, page)) return;
    using K = ConsoleRow::Kind;
    int i = 0;
    for (const auto& c : pages_.rows()) {
        const RowKind kind = c.kind == K::Switch ? RowKind::Switch : c.kind == K::Choice ? RowKind::Choice : c.kind == K::Button ? RowKind::Button
                           : c.kind == K::Bar    ? RowKind::Bar : RowKind::Info;
        r.push_back({c.key, c.value, RowId::Console, kind, c.on, i++, c.used});
    }
}

int SettingsScreen::maxScroll() const {
    const bool modules = tab_ == Tab::Sysmodules;
    const int count = modules ? int(mods_.size()) : int(rows().size());
    return std::max(0, count - int((kListBottom - kListTop) / (modules ? kModRowH : kInfoRowH)));
}

bool SettingsScreen::leaveList() {
    if (!pages_.back()) return false;
    focus_ = focusBefore_.empty() ? 0 : focusBefore_.back();
    if (!focusBefore_.empty()) focusBefore_.pop_back();
    scroll_ = 0;
    note_.clear();
    showFocus();
    return true;
}

bool SettingsScreen::tick(uint64_t now) {
    ConsolePage page {};
    if (touchActive_ || !consolePage(tab_, page) || !pages_.tick(now)) return false;
    focus_ = std::clamp(focus_, 0, std::max(0, itemCount() - 1));
    scroll_ = std::min(scroll_, maxScroll());
    return true;
}

int SettingsScreen::itemCount() const {
    if (tab_ == Tab::Personalize) return kDarkRow + 1;
    if (tab_ == Tab::Sysmodules) return int(mods_.size());
    const auto r = rows();
    return int(std::count_if(r.begin(), r.end(), canFocus));
}

int SettingsScreen::rowOfFocus() const {
    const auto r = rows();
    int n = 0;
    for (size_t i = 0; i < r.size(); ++i)
        if (canFocus(r[i]) && n++ == focus_) return int(i);
    return -1;
}

void SettingsScreen::showFocus() {
    const bool modules = tab_ == Tab::Sysmodules;
    const int row = modules ? focus_ : rowOfFocus();
    if (tab_ == Tab::Personalize || row < 0) return;
    const int visible = int((kListBottom - kListTop) / (modules ? kModRowH : kInfoRowH));
    scroll_ = std::clamp(scroll_, std::max(0, row - visible + 1), row);
}

void SettingsScreen::stepHostGame(int dir) {
    int i = 0;  // 0 = automatic
    for (size_t k = 0; k < hostGames_.size(); ++k)
        if (hostGames_[k].first == settings_.hostGame) i = int(k) + 1;
    const int n = int(hostGames_.size()) + 1;
    i = (i + dir + n) % n;
    settings_.hostGame = i == 0 ? 0 : hostGames_[size_t(i - 1)].first;
}

// A, Left, Right or a tap on a row.
SettingsScreen::Action SettingsScreen::change(const Row& row, int dir) {
    note_.clear();
    if (row.id != RowId::Restore) armedBackup_ = -1;
    if (row.id != RowId::HomeMenu) armedHome_ = false;
    if (row.id != RowId::RestartNow) armedRestart_ = false;
    switch (row.id) {
        case RowId::Info: return Action::Redraw;
        case RowId::Console: {
            const std::string list = pages_.listTitle();
            const int at = focus_;
            note_ = pages_.press(size_t(row.arg), dir);
            const std::string now = pages_.listTitle();
            if (now != list) {
                if (now.empty()) {  // picked something: back on the page, where the list was opened
                    focus_ = focusBefore_.empty() ? 0 : focusBefore_.front();
                    focusBefore_.clear();
                } else {
                    focusBefore_.push_back(at);
                    focus_ = 0;
                }
                scroll_ = 0;
            }
            focus_ = std::clamp(focus_, 0, std::max(0, itemCount() - 1));
            scroll_ = std::min(scroll_, maxScroll());
            showFocus();
            return Action::Redraw;
        }
        case RowId::Motion: settings_.motion = !settings_.motion; break;
        case RowId::LiveTiles: settings_.liveTiles = !settings_.liveTiles; break;
        case RowId::LockScreen: settings_.lockScreen = !settings_.lockScreen; break;
        case RowId::ShowHidden: settings_.showHidden = !settings_.showHidden; break;
        case RowId::Clock12: settings_.clock12 = !settings_.clock12; break;
        case RowId::ClockSeconds: settings_.clockSeconds = !settings_.clockSeconds; break;
        case RowId::MonthFirst: settings_.monthFirst = !settings_.monthFirst; break;
        case RowId::Fahrenheit: settings_.fahrenheit = !settings_.fahrenheit; break;
        case RowId::HostGame:
            if (hostGames_.empty()) note_ = "No installed game can be used for it.";
            stepHostGame(dir);
            break;
        case RowId::HomeMenu: {
            if (!homeMenuOn_ && !armedHome_) {  // turning it off needs no second thought
                armedHome_ = true;
                note_ = "New and not tested on a console yet. Your HOME menu now is kept.";
                return Action::Redraw;
            }
            armedHome_ = false;
            const bool on = !homeMenuOn_;
            std::string error;
            if (!p_.setHomeMenu(on, error)) note_ = error;
            else note_ = on ? "Done. Restart the console to use it." : "Done. Your old HOME menu is back after a restart.";
            homeMenuOn_ = fs::isHomeMenuOn();
            return Action::Redraw;
        }
        case RowId::Usb3: {
            std::string error;
            if (!fs::setUsb3(!usb3On_, error)) {
                note_ = error;
                return Action::Redraw;
            }
            usb3Waits_ = true;  // the console did not say how it is now: a restart is always right
            readUsb3();
            note_ = !usb3Waits_ ? "Back to how it is now. No restart needed."
                    : usb3On_   ? "Restart the console to use it. USB 3 can disturb Wi-Fi and Bluetooth."
                                : "Restart the console to turn it off.";
            if (usb3Waits_) {  // the restart button below it too
                ++focus_;
                showFocus();
                --focus_;
            }
            showFocus();
            return Action::Redraw;
        }
        case RowId::UsbPc: return Action::UsbPc;
        case RowId::RestartNow:
            armedRestart_ = !armedRestart_;
            if (armedRestart_) note_ = "Save your game first if one is open.";
            else p_.reboot(note_);  // returns only if it failed
            return Action::Redraw;
        case RowId::BackupNow:
            note_ = makeBackup(std::time(nullptr)).empty() ? "Could not write the backup." : "Backed up.";
            backups_ = listBackups(p_.sdRoot());
            return Action::Redraw;
        case RowId::Restore:
            if (armedBackup_ != row.arg) {
                armedBackup_ = row.arg;
                note_ = "This replaces your tiles and settings. What you have now is backed up first.";
                return Action::Redraw;
            }
            armedBackup_ = -1;
            if (!restoreBackup(backups_[size_t(row.arg)], std::time(nullptr))) {
                note_ = "Could not restore it.";
                backups_ = listBackups(p_.sdRoot());
                return Action::Redraw;
            }
            return Action::Restored;
    }
    return Action::SettingsChanged;
}

SettingsScreen::Action SettingsScreen::handle(const Input& in, uint64_t) {
    if (in.down & BtnPlus) return Action::Exit;
    if (gallery_ != Gallery::None) return handleGallery(in);

    if (in.touchBegan) {
        touchActive_ = true;
        dragged_ = false;
        touchY0_ = in.ty;
        scroll0_ = scroll_;
    }
    if (touchActive_ && tab_ != Tab::Personalize) {  // dragging the rows scrolls them
        const float dy = touchY0_ - in.ty;
        if (dy > 14 || dy < -14) dragged_ = true;
        if (dragged_) {
            scroll_ = std::clamp(scroll0_ + int(std::lround(dy / (tab_ == Tab::Sysmodules ? kModRowH : kInfoRowH))), 0, maxScroll());
            if (in.touchEnded) touchActive_ = false;
            return Action::Redraw;
        }
    }
    if (in.touchEnded && touchActive_) {
        touchActive_ = false;
        const float x = in.tx, y = in.ty;
        if (x < 40 + 44 + 10 && y < 34 + 44 + 10) return leaveList() ? Action::Redraw : Action::Back;
        if (tab_ == Tab::Personalize && x >= kLeft && y >= kPersonalizeTop) {
            // Swatches: tap one to pick it; rows below: tap for the gallery.
            const float sy = kPersonalizeTop + 30;
            if (y >= sy && y < sy + kSwatch) {
                const int i = int((x - kLeft) / (kSwatch + kSwatchGap));
                if (i >= 0 && i < int(backgroundColours().size())) {
                    settings_.background = backgroundColours()[size_t(i)];
                    inContent_ = true;
                    focus_ = 0;
                    return Action::SettingsChanged;
                }
            }
            const int row = 1 + int((y - (kPersonalizeTop + kColourRowH)) / kLookRowH);
            if (y >= kPersonalizeTop + kColourRowH && row >= 1 && row <= kDarkRow) {
                inContent_ = true;
                focus_ = row;
                if (row >= 4) {
                    personalize(row, x > kLeft + kWidth / 2 ? 1 : -1);
                    return Action::SettingsChanged;
                }
                openGallery(Gallery(row));
                return Action::Redraw;
            }
            return Action::Redraw;
        }
        if (x < kNavW) {
            for (int i = 0; i < kTabCount; ++i)
                if (y >= tabY(i) && y < tabY(i) + kTabH) selectTab(Tab(i));
            return Action::Redraw;
        }
        if (x >= kLeft && y >= kListTop && y < kListBottom) {
            if (tab_ == Tab::Sysmodules) {
                int i = scroll_ + int((y - kListTop) / kModRowH);
                if (i < int(mods_.size())) {
                    inContent_ = true;
                    focus_ = i;
                    note_ = kViewOnly;
                }
                return Action::Redraw;
            }
            const auto r = rows();
            const int i = scroll_ + int((y - kListTop) / kInfoRowH);
            if (i >= int(r.size()) || !canFocus(r[size_t(i)])) return Action::Redraw;
            inContent_ = true;
            focus_ = int(std::count_if(r.begin(), r.begin() + i, canFocus));
            const auto arrow = arrows_.find(i);
            return change(r[size_t(i)], r[size_t(i)].kind == RowKind::Choice && arrow != arrows_.end() && x > kLeft + kWidth / 2 && x < arrow->second ? -1 : 1);
        }
        return Action::Redraw;
    }
    if (touchActive_) return Action::None;

    if (!inContent_) {
        if (in.down & BtnB) return Action::Back;
        if (in.down & (BtnUp | BtnDown)) {
            int t = std::clamp(int(tab_) + ((in.down & BtnDown) ? 1 : -1), 0, kTabCount - 1);
            selectTab(Tab(t));
            return Action::Redraw;
        }
        if ((in.down & (BtnA | BtnRight)) && itemCount() > 0) {
            inContent_ = true;
            focus_ = 0;
            return Action::Redraw;
        }
        return in.redraw ? Action::Redraw : Action::None;
    }
    if (tab_ == Tab::Personalize && focus_ > 0 && focus_ < 4 && (in.down & BtnA)) {
        openGallery(Gallery(focus_));
        return Action::Redraw;
    }
    if (tab_ == Tab::Personalize && (in.down & (BtnLeft | BtnRight | BtnA))) {
        personalize(focus_, (in.down & BtnLeft) ? -1 : 1);
        return Action::SettingsChanged;
    }
    const auto r = rows();
    const int at = tab_ == Tab::Sysmodules ? -1 : rowOfFocus();
    const bool choice = at >= 0 && r[size_t(at)].kind == RowKind::Choice;
    if ((in.down & BtnB) || ((in.down & BtnLeft) && !choice)) {
        if (leaveList()) return Action::Redraw;
        pages_.disarm();
        inContent_ = false;
        armedBackup_ = -1;
        armedHome_ = armedRestart_ = false;
        note_.clear();
        return Action::Redraw;
    }
    if (at >= 0 && ((in.down & BtnA) || (choice && (in.down & (BtnLeft | BtnRight))))) return change(r[size_t(at)], (in.down & BtnLeft) ? -1 : 1);
    if ((in.down & BtnA) && tab_ == Tab::Sysmodules) {
        note_ = kViewOnly;
        return Action::Redraw;
    }
    if (in.down & (BtnUp | BtnDown)) {
        const int step = (in.down & BtnDown) ? 1 : -1;
        pages_.disarm();
        if (itemCount() == 0 || (step > 0 && focus_ == itemCount() - 1)) {  // rows that only tell something: scroll
            scroll_ = std::clamp(scroll_ + step, 0, std::max(scroll_, maxScroll()));
            return Action::Redraw;
        }
        if (step > 0 || at >= scroll_) focus_ = std::clamp(focus_ + step, 0, std::max(0, itemCount() - 1));
        armedBackup_ = -1;
        armedHome_ = armedRestart_ = false;
        showFocus();
        note_.clear();
        return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

void SettingsScreen::draw(NVGcontext* vg) {
    // Page and section list.
    g_dark = settings_.darkMode;
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, page());
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, kNavW, 720);
    nvgFillColor(vg, theme::deep());
    nvgFill(vg);
    ui::drawGlyph(vg, ui::Glyph::Back, 40, 34, 44, theme::white());
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 38);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, 40 + 44 + 18, 34 + 22, "Settings", nullptr);
    for (int i = 0; i < kTabCount; ++i) {
        const float y = tabY(i);
        if (i == kOwnTabs) {  // from here: the console's own settings
            nvgBeginPath(vg);
            nvgRect(vg, 40, y - kTabGap / 2, kNavW - 80, 1);
            nvgFillColor(vg, nvgRGBA(255, 255, 255, 70));
            nvgFill(vg);
        }
        if (int(tab_) == i) {
            nvgBeginPath(vg);
            nvgRect(vg, 0, y, kNavW, kTabH);
            nvgFillColor(vg, theme::chosen());
            nvgFill(vg);
        }
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 19);
        nvgFillColor(vg, theme::white());
        nvgText(vg, 40, y + kTabH / 2, tabName(Tab(i)), nullptr);
        if (int(tab_) == i && !inContent_) {
            nvgBeginPath(vg);
            nvgRect(vg, 1.5f, y + 1.5f, kNavW - 3, kTabH - 3);
            nvgStrokeColor(vg, accent());
            nvgStrokeWidth(vg, 3);
            nvgStroke(vg);
        }
    }

    // Content.
    const ui::EnterScope enter(vg, 90);
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 34);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, ink());
    const std::string list = pages_.listTitle();
    nvgText(vg, kLeft, 38 + 22, list.empty() ? tabName(tab_) : list.c_str(), nullptr);
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 16);
    nvgFillColor(vg, muted());
    nvgText(vg, kLeft, 38 + 46 + 18, ui::fitText(vg, tabIntro(tab_), kWidth).c_str(), nullptr);

    nvgSave(vg);
    nvgScissor(vg, kNavW, kListTop - 2, 1280 - kNavW, kListBottom - kListTop + 2);
    if (tab_ == Tab::Personalize) {
        nvgRestore(vg);
        if (gallery_ != Gallery::None) drawGallery(vg);
        else drawPersonalize(vg);
        nvgSave(vg);
    } else if (tab_ == Tab::Sysmodules) {
        drawModules(vg);
    } else {
        drawRows(vg);
    }
    nvgRestore(vg);

    // Footer.
    if (!note_.empty()) {
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 16);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, ink());
        nvgText(vg, kLeft, kFooterCy, ui::fitText(vg, note_, kWidth - 260).c_str(), nullptr);
    }
    float x = kRight;
    if (inContent_ && tab_ != Tab::Personalize && tab_ != Tab::Sysmodules && itemCount() > 0) x = pageHint(vg, x, "A", tab_ == Tab::Backup || (rowOfFocus() >= 0 && rows()[size_t(rowOfFocus())].kind == RowKind::Button) ? "Select" : "Change") - 28;
    if (inContent_ && tab_ == Tab::Personalize) x = pageHint(vg, x, "A", gallery_ != Gallery::None ? "Pick" : focus_ > 0 && focus_ < 4 ? "Browse" : "Change") - 28;
    pageHint(vg, x, "B", "Back");
}

void SettingsScreen::drawModules(NVGcontext* vg) {
    if (mods_.empty()) {
        nvgFontSize(vg, 18);
        nvgFillColor(vg, muted());
        nvgText(vg, kLeft, kListTop + 30, "No sysmodules with a flags folder or toolbox.json.", nullptr);
    }
    for (int i = scroll_; i < int(mods_.size()); ++i) {
        const float y = kListTop + float(i - scroll_) * kModRowH;
        if (y >= kListBottom) break;
        const Sysmodule& m = mods_[size_t(i)];
        nvgBeginPath(vg);
        nvgRect(vg, kLeft, y, kWidth, 1);
        nvgFillColor(vg, rule());
        nvgFill(vg);
        const float idX = kRight - 60 - 118 - 200;
        nvgFontFace(vg, theme::kRegular);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFontSize(vg, 19);
        nvgFillColor(vg, ink());
        nvgText(vg, kLeft, y + 24, ui::fitText(vg, m.name, idX - kLeft - 16).c_str(), nullptr);
        const int run = running_[size_t(i)];
        nvgFontSize(vg, 15);
        nvgFillColor(vg, muted());
        nvgText(vg, kLeft, y + 47, run < 0 ? "" : run ? "Running now" : "Not running", nullptr);
        nvgText(vg, idX, y + kModRowH / 2, m.idText.c_str(), nullptr);
        nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, ink());
        nvgText(vg, kRight - 60 - 16, y + kModRowH / 2, m.bootFlag ? "At boot" : "Off", nullptr);
        drawSwitch(vg, kRight - 60, y + kModRowH / 2, m.bootFlag, 0.5f);  // greyed: view only
        if (inContent_ && focus_ == i) {
            nvgBeginPath(vg);
            nvgRect(vg, kLeft - 8 + 1.5f, y + 1.5f, kWidth + 16 - 3, kModRowH - 3);
            nvgStrokeColor(vg, accentOnPage());
            nvgStrokeWidth(vg, 3);
            nvgStroke(vg);
        }
    }
}

void SettingsScreen::drawRows(NVGcontext* vg) {
    const auto r = rows();
    const int focused = inContent_ ? rowOfFocus() : -1;
    arrows_.clear();
    if (r.empty()) {
        nvgFontSize(vg, 18);
        nvgFillColor(vg, muted());
        nvgText(vg, kLeft, kListTop + 30, "The console does not let TilesNX change these.", nullptr);
    }
    for (size_t i = size_t(scroll_); i < r.size(); ++i) {
        const float y = kListTop + float(int(i) - scroll_) * kInfoRowH, cy = y + kInfoRowH / 2;
        if (y >= kListBottom) break;
        nvgBeginPath(vg);
        nvgRect(vg, kLeft, y, kWidth, 1);
        nvgFillColor(vg, rule());
        nvgFill(vg);
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 18);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, ink());
        nvgText(vg, kLeft, cy, r[i].key.c_str(), nullptr);
        const float keyW = nvgTextBounds(vg, 0, 0, r[i].key.c_str(), nullptr, nullptr);
        nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, r[i].kind == RowKind::Button ? accentOnPage() : muted());
        const float valueRight = r[i].kind == RowKind::Switch ? kRight - 60 - 16 : r[i].kind == RowKind::Choice ? kRight - 22 : kRight;
        const std::string value = ui::fitText(vg, r[i].value, valueRight - kLeft - keyW - 44);
        nvgText(vg, valueRight, cy, value.c_str(), nullptr);
        if (r[i].kind == RowKind::Switch) drawSwitch(vg, kRight - 60, cy, r[i].on, 1);
        if (r[i].kind == RowKind::Bar) {  // how full it is, along the bottom of the row
            nvgBeginPath(vg);
            nvgRect(vg, kLeft, y + kInfoRowH - 9, kWidth, 6);
            nvgFillColor(vg, rule());
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgRect(vg, kLeft, y + kInfoRowH - 9, kWidth * std::clamp(r[i].used, 0.0f, 1.0f), 6);
            nvgFillColor(vg, r[i].used > 0.9f ? nvgRGB(0xc2, 0x3a, 0x1f) : accentOnPage());
            nvgFill(vg);
        }
        if (r[i].kind == RowKind::Choice) {  // < and >: Left and Right change it
            const float left = valueRight - nvgTextBounds(vg, 0, 0, value.c_str(), nullptr, nullptr) - 18;
            arrows_[int(i)] = (left + valueRight + 14) / 2;
            nvgBeginPath(vg);
            nvgMoveTo(vg, left + 5, cy - 6), nvgLineTo(vg, left, cy), nvgLineTo(vg, left + 5, cy + 6);
            nvgMoveTo(vg, valueRight + 9, cy - 6), nvgLineTo(vg, valueRight + 14, cy), nvgLineTo(vg, valueRight + 9, cy + 6);
            nvgStrokeColor(vg, ink());
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
        }
        if (int(i) == focused) {
            nvgBeginPath(vg);
            nvgRect(vg, kLeft - 8 + 1.5f, y + 1.5f, kWidth + 16 - 3, kInfoRowH - 3);
            nvgStrokeColor(vg, accentOnPage());
            nvgStrokeWidth(vg, 3);
            nvgStroke(vg);
        }
    }
}

void SettingsScreen::personalize(int row, int dir) {
    auto step = [dir](int i, int n) { return ((i + dir) % n + n) % n; };
    if (row == 0) {
        const auto& c = backgroundColours();
        int i = int(std::find(c.begin(), c.end(), settings_.background) - c.begin());
        if (i >= int(c.size())) i = 0;
        settings_.background = c[size_t(step(i, int(c.size())))];
    } else if (row == 1) {
        settings_.pattern = step(settings_.pattern, int(backgroundPatterns().size()));
    } else if (row == 4) {
        settings_.tileOrder = step(settings_.tileOrder, int(tileOrders().size()));
    } else if (row == kDarkRow) {
        settings_.darkMode = !settings_.darkMode;
    } else {
        // "None" (or "Same as Start"), then each picture.
        std::string& value = row == 2 ? settings_.picture : settings_.lockPicture;
        int i = 0;
        for (size_t k = 0; k < pictures_.size(); ++k)
            if (pictures_[k] == value) i = int(k) + 1;
        i = step(i, int(pictures_.size()) + 1);
        value = i == 0 ? std::string() : pictures_[size_t(i - 1)];
    }
}

void SettingsScreen::drawPersonalize(NVGcontext* vg) {
    // Preview: the background with a few tiles on it.
    const float px = kLeft, py = kListTop;
    ui::drawBackgroundIn(vg, px, py, kPreviewW, kPreviewH, 0, &settings_);
    const float k = kPreviewW / 1280.0f;
    static const NVGcolor kTiles[] = {nvgRGB(0x1b, 0x58, 0xb8), nvgRGB(0x0b, 0x71, 0x6c), nvgRGB(0xc2, 0x3a, 0x1f),
                                      nvgRGB(0x4c, 0x5b, 0x12), nvgRGB(0x69, 0x1b, 0xb8)};
    const float tx = px + 72 * k, ty = py + 172 * k, cell = 148 * k, gap = 8 * k;
    const float rects[][4] = {{0, 0, 2, 1}, {2, 0, 1, 1}, {0, 1, 1, 1}, {1, 1, 2, 1}, {3, 0, 2, 2}};
    for (int i = 0; i < 5; ++i) {
        nvgBeginPath(vg);
        nvgRect(vg, tx + rects[i][0] * (cell + gap), ty + rects[i][1] * (cell + gap), rects[i][2] * cell + (rects[i][2] - 1) * gap,
                rects[i][3] * cell + (rects[i][3] - 1) * gap);
        nvgFillColor(vg, kTiles[i]);
        nvgFill(vg);
    }
    nvgBeginPath(vg);  // the user tile and name
    nvgRect(vg, tx, py + 38 * k, 60 * k, 60 * k);
    nvgFillColor(vg, theme::chosen());
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, tx + 78 * k, py + 60 * k, 130 * k, 16 * k);
    nvgFillColor(vg, theme::white());
    nvgFill(vg);

    // Beside the preview: where pictures go.
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 16);
    nvgFillColor(vg, muted());
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    const ui::BundledPhoto* photo = ui::findBundledPhoto(settings_.picture);
    std::string help = "Pick a drawn scene or a photo, or copy your own .jpg or .png pictures to /config/TilesNX/backgrounds on the SD card.";
    if (photo) help += (photo->id.rfind("photo:scene-", 0) == 0 ? "\n\n" : "\n\nPhoto: ") + photo->credit;
    nvgTextBox(vg, px + kPreviewW + 28, py + 4, kWidth - kPreviewW - 28, help.c_str(), nullptr);

    auto ring = [&](float x, float y, float w, float h) {
        nvgBeginPath(vg);
        nvgRect(vg, x + 1.5f, y + 1.5f, w - 3, h - 3);
        nvgStrokeColor(vg, accentOnPage());
        nvgStrokeWidth(vg, 3);
        nvgStroke(vg);
    };

    // Colour swatches.
    float y = kPersonalizeTop;
    nvgFontSize(vg, 18);
    nvgFillColor(vg, ink());
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgText(vg, kLeft, y + 12, "Colour", nullptr);
    const auto& colours = backgroundColours();
    for (size_t i = 0; i < colours.size(); ++i) {
        uint8_t r, g, b;
        parseHexColour(colours[i], r, g, b);
        const float sx = kLeft + float(i) * (kSwatch + kSwatchGap), sy = y + 30;
        nvgBeginPath(vg);
        nvgRect(vg, sx, sy, kSwatch, kSwatch);
        nvgFillColor(vg, nvgRGB(r, g, b));
        nvgFill(vg);
        if (colours[i] == settings_.background) {  // the chosen one: a dark frame inside a light gap
            nvgBeginPath(vg);
            nvgRect(vg, sx - 3, sy - 3, kSwatch + 6, kSwatch + 6);
            nvgStrokeColor(vg, ink());
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
        }
    }
    if (inContent_ && focus_ == 0) ring(kLeft - 8, y, kWidth + 16, kColourRowH - 6);

    // Pattern and picture.
    y += kColourRowH;
    const ui::BundledPhoto* lock = ui::findBundledPhoto(settings_.lockPicture);
    const std::string values[kDarkRow] = {
        backgroundPatterns()[size_t(std::clamp(settings_.pattern, 0, int(backgroundPatterns().size()) - 1))],
        settings_.picture.empty() ? "None" : photo ? photo->name : settings_.picture,
        settings_.lockPicture.empty() ? "Same as Start" : lock ? lock->name : settings_.lockPicture,
        tileOrders()[size_t(std::clamp(settings_.tileOrder, 0, int(tileOrders().size()) - 1))],
        settings_.darkMode ? "On" : "Off"};
    const char* names[kDarkRow] = {"Pattern", "Picture", "Lock screen", "Tile order", "Dark mode for Settings"};
    for (int i = 0; i < kDarkRow; ++i) {
        nvgBeginPath(vg);
        nvgRect(vg, kLeft, y, kWidth, 1);
        nvgFillColor(vg, rule());
        nvgFill(vg);
        nvgFontSize(vg, 18);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, ink());
        nvgText(vg, kLeft, y + kLookRowH / 2, names[i], nullptr);
        std::string v = values[i];
        if (i == 0 && !settings_.picture.empty()) v += " (under the picture: hidden)";
        nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, muted());
        if (i + 1 == kDarkRow) {  // a switch, not a choice
            nvgText(vg, kRight - 60 - 16, y + kLookRowH / 2, v.c_str(), nullptr);
            drawSwitch(vg, kRight - 60, y + kLookRowH / 2, settings_.darkMode, 1);
            if (inContent_ && focus_ == kDarkRow) ring(kLeft - 8, y, kWidth + 16, kLookRowH);
            break;
        }
        const float right = kRight - 22;
        nvgText(vg, right, y + kLookRowH / 2, ui::fitText(vg, v, kWidth - 200).c_str(), nullptr);
        const float left = right - nvgTextBounds(vg, 0, 0, ui::fitText(vg, v, kWidth - 200).c_str(), nullptr, nullptr) - 18;
        const float cy = y + kLookRowH / 2;
        nvgBeginPath(vg);
        nvgMoveTo(vg, left + 5, cy - 6), nvgLineTo(vg, left, cy), nvgLineTo(vg, left + 5, cy + 6);
        nvgMoveTo(vg, right + 9, cy - 6), nvgLineTo(vg, right + 14, cy), nvgLineTo(vg, right + 9, cy + 6);
        nvgStrokeColor(vg, ink());
        nvgStrokeWidth(vg, 2);
        nvgStroke(vg);
        if (inContent_ && focus_ == i + 1) ring(kLeft - 8, y, kWidth + 16, kLookRowH);
        y += kLookRowH;
    }
}

// ---- gallery ----

namespace {
constexpr int kCols = 4, kGalleryRows = 4;
constexpr float kCellW = 190, kCellH = 107, kCellGap = 16;  // 4 across = kWidth
}  // namespace

int SettingsScreen::galleryCount() const {
    return gallery_ == Gallery::Pattern ? int(backgroundPatterns().size()) : int(pictures_.size()) + 1;
}

std::string SettingsScreen::galleryName(int i) const {
    if (gallery_ == Gallery::Pattern) return backgroundPatterns()[size_t(i)];
    if (i == 0) return gallery_ == Gallery::Lock ? "Same as Start" : "None: show the pattern";
    const ui::BundledPhoto* ph = ui::findBundledPhoto(pictures_[size_t(i - 1)]);
    return ph ? ph->name + "  \xE2\x80\xA2  " + ph->credit : pictures_[size_t(i - 1)];
}

void SettingsScreen::openGallery(Gallery g) {
    gallery_ = g;
    dragged_ = false;
    galleryFocus_ = 0;
    if (g == Gallery::Pattern) {
        galleryFocus_ = settings_.pattern;
    } else {
        const std::string& now = g == Gallery::Lock ? settings_.lockPicture : settings_.picture;
        for (size_t k = 0; k < pictures_.size(); ++k)
            if (pictures_[k] == now) galleryFocus_ = int(k) + 1;
    }
    galleryRow_ = std::max(0, galleryFocus_ / kCols - kGalleryRows + 1);
    thumbsPending_ = true;
}

void SettingsScreen::closeGallery(NVGcontext* vg) {
    pages_.close();
    gallery_ = Gallery::None;
    for (const auto& [name, image] : thumbs_)
        if (image) nvgDeleteImage(vg, image);
    thumbs_.clear();
}

void SettingsScreen::pickFromGallery() {
    if (gallery_ == Gallery::Pattern) {
        settings_.pattern = galleryFocus_;
        settings_.picture.clear();  // a picture would hide the pattern just picked
    } else {
        const std::string name = galleryFocus_ == 0 ? std::string() : pictures_[size_t(galleryFocus_ - 1)];
        (gallery_ == Gallery::Lock ? settings_.lockPicture : settings_.picture) = name;
    }
    gallery_ = Gallery::None;  // the thumbnails stay loaded until the page closes
}

SettingsScreen::Action SettingsScreen::handleGallery(const Input& in) {
    const int count = galleryCount(), lastRow = std::max(0, (count - 1) / kCols - kGalleryRows + 1);
    if (in.touchBegan) {
        touchActive_ = true;
        dragged_ = false;
        touchY0_ = in.ty;
        galleryRow0_ = galleryRow_;
    }
    if (touchActive_) {
        const float dy = touchY0_ - in.ty;
        if (dy > 14 || dy < -14) dragged_ = true;
        if (dragged_) galleryRow_ = std::clamp(galleryRow0_ + int(std::lround(dy / (kCellH + kCellGap))), 0, lastRow);
        if (!in.touchEnded) return dragged_ ? Action::Redraw : Action::None;
        touchActive_ = false;
        if (dragged_) {  // keep the focus on a visible row
            galleryFocus_ = std::min(count - 1, std::clamp(galleryFocus_ / kCols, galleryRow_, galleryRow_ + kGalleryRows - 1) * kCols +
                                                    galleryFocus_ % kCols);
            return Action::Redraw;
        }
        const float x = in.tx - kLeft, y = in.ty - kListTop;
        const int col = int(x / (kCellW + kCellGap)), row = int(y / (kCellH + kCellGap));
        const int i = (galleryRow_ + row) * kCols + col;
        if (x >= 0 && y >= 0 && col < kCols && row < kGalleryRows && i < count) {
            galleryFocus_ = i;
            pickFromGallery();
            return Action::SettingsChanged;
        }
        if (in.tx < kNavW) gallery_ = Gallery::None;  // the sidebar: back to Personalize
        return Action::Redraw;
    }
    if (in.down & BtnB) {
        gallery_ = Gallery::None;
        return Action::Redraw;
    }
    if (in.down & BtnA) {
        pickFromGallery();
        return Action::SettingsChanged;
    }
    int to = galleryFocus_;
    if (in.down & BtnLeft) to -= to % kCols ? 1 : 0;
    if ((in.down & BtnRight) && to % kCols < kCols - 1) to += 1;
    if ((in.down & BtnUp) && to >= kCols) to -= kCols;
    if ((in.down & BtnDown) && to / kCols < (count - 1) / kCols) to += kCols;
    to = std::min(to, count - 1);
    if (to == galleryFocus_) return in.redraw ? Action::Redraw : Action::None;
    galleryFocus_ = to;
    const int row = to / kCols;
    if (row < galleryRow_) galleryRow_ = row;
    if (row >= galleryRow_ + kGalleryRows) galleryRow_ = row - kGalleryRows + 1;
    return Action::Redraw;
}

void SettingsScreen::drawGallery(NVGcontext* vg) {
    const int count = galleryCount();
    const std::string& currentPicture = gallery_ == Gallery::Lock ? settings_.lockPicture : settings_.picture;
    float budget = 6;  // built-in thumbnails are small; one picture of the user's per frame
    thumbsPending_ = false;
    for (int i = galleryRow_ * kCols; i < std::min(count, (galleryRow_ + kGalleryRows) * kCols); ++i) {
        const float x = kLeft + float(i % kCols) * (kCellW + kCellGap);
        const int row = i / kCols;
        const float y = kListTop + float(row - galleryRow_) * (kCellH + kCellGap);
        bool current;
        if (gallery_ == Gallery::Pattern || i == 0) {  // drawn, not a file
            AppSettings s = settings_;
            if (gallery_ == Gallery::Pattern) s.pattern = i;
            if (gallery_ != Gallery::Lock) s.picture.clear();
            ui::drawBackgroundIn(vg, x, y, kCellW, kCellH, 0, &s);
            current = gallery_ == Gallery::Pattern ? settings_.picture.empty() && i == settings_.pattern : currentPicture.empty();
        } else {
            const std::string& name = pictures_[size_t(i - 1)];
            auto it = thumbs_.find(name);
            if (it == thumbs_.end() && budget > 0) {
                budget -= ui::findBundledPhoto(name) ? 1 : 6;
                it = thumbs_.emplace(name, ui::loadBackgroundThumb(vg, name)).first;
            }
            if (it == thumbs_.end()) thumbsPending_ = true;
            nvgBeginPath(vg);
            nvgRect(vg, x, y, kCellW, kCellH);
            if (it != thumbs_.end() && it->second) nvgFillPaint(vg, nvgImagePattern(vg, x, y, kCellW, kCellH, 0, it->second, 1));
            else nvgFillColor(vg, rule());
            nvgFill(vg);
            if (it != thumbs_.end() && !it->second) {
                nvgFontFace(vg, theme::kRegular);
                nvgFontSize(vg, 15);
                nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
                nvgFillColor(vg, muted());
                nvgText(vg, x + kCellW / 2, y + kCellH / 2, "Cannot read this file", nullptr);
            }
            current = name == currentPicture;
        }
        if (current) {  // a corner tick, as on a selected tile
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + kCellW - 34, y), nvgLineTo(vg, x + kCellW, y), nvgLineTo(vg, x + kCellW, y + 34);
            nvgClosePath(vg);
            nvgFillColor(vg, theme::chosen());
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + kCellW - 17, y + 9), nvgLineTo(vg, x + kCellW - 12, y + 14), nvgLineTo(vg, x + kCellW - 4, y + 4);
            nvgStrokeColor(vg, theme::white());
            nvgStrokeWidth(vg, 2.5f);
            nvgStroke(vg);
        }
        if (i == galleryFocus_) {
            nvgBeginPath(vg);
            nvgRect(vg, x - 4, y - 4, kCellW + 8, kCellH + 8);
            nvgStrokeColor(vg, accentOnPage());
            nvgStrokeWidth(vg, 4);
            nvgStroke(vg);
        }
    }
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 16);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, ink());
    nvgText(vg, kLeft, kFooterCy, ui::fitText(vg, galleryName(galleryFocus_), kWidth - 200).c_str(), nullptr);
}

}  // namespace ltnx
