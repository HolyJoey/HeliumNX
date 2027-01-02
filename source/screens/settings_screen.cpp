// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/settings_screen.hpp"
#include "core/i18n.hpp"

#include <nanovg.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "core/backup.hpp"
#include "core/clock.hpp"
#include "core/log.hpp"
#include "core/sounds.hpp"
#include "ui/anim.hpp"
#include "ui/chrome.hpp"
#include "ui/styles.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

#ifndef LTNX_VERSION
#define LTNX_VERSION "dev"
#endif

namespace ltnx {
namespace {

constexpr float kNavX = 40, kNavW = 280, kNavRight = 344;  // the sections; what is right of kNavRight is the page
constexpr float kLeft = 368, kRight = theme::kRight, kWidth = kRight - kLeft;
constexpr float kTabsTop = 90, kTabH = 36, kTabGap = 14;  // the gap: before the console's settings
constexpr float kListTop = 132, kListBottom = 720 - 66;
constexpr float kModRowH = 74, kInfoRowH = 60, kRowGap = 8;
constexpr float kStyleW = ui::kStyleW, kStyleH = ui::kStyleH, kStyleGap = 16, kStylesH = kStyleH + 52;
constexpr const char* kNoPicture = "Get one from your phone, or pick one of your screenshots below. Or put it in /config/HeliumNX/backgrounds.";
constexpr const char* kBlurNote = "You see it on the home screen. Games without artwork get a plain colour when blur is off.";
constexpr const char* kViewOnly = "View only. Turn sysmodules on or off with your overlay.";

ui::Symbol tabSymbol(SettingsScreen::Tab t) {
    using T = SettingsScreen::Tab;
    switch (t) {
        case T::Look: return ui::Symbol::Picture;
        case T::Launcher: return ui::Symbol::Home;
        case T::Updates: return ui::Symbol::Repeat;
        case T::Backup: return ui::Symbol::Restore;
        case T::Sysmodules: return ui::Symbol::Module;
        case T::Internet: return ui::Symbol::Wifi;
        case T::Bluetooth: return ui::Symbol::Bluetooth;
        case T::Controllers: return ui::Symbol::Controller;
        case T::Screen: return ui::Symbol::Tv;
        case T::Sound: return ui::Symbol::Volume;
        case T::Sleep: return ui::Symbol::Moon;
        case T::Storage: return ui::Symbol::Sd;
        case T::Users: return ui::Symbol::User;
        case T::Time: return ui::Symbol::Clock;
        case T::System: return ui::Symbol::Info;
    }
    return ui::Symbol::Gear;
}

const char* tabName(SettingsScreen::Tab t) {
    switch (t) {
        case SettingsScreen::Tab::Look: return tr("Look");
        case SettingsScreen::Tab::Sysmodules: return tr("Sysmodules");
        case SettingsScreen::Tab::System: return tr("System");
        case SettingsScreen::Tab::Launcher: return tr("Launcher");
        case SettingsScreen::Tab::Internet: return tr("Internet");
        case SettingsScreen::Tab::Bluetooth: return "Bluetooth";
        case SettingsScreen::Tab::Controllers: return tr("Controllers");
        case SettingsScreen::Tab::Screen: return tr("Screen and TV");
        case SettingsScreen::Tab::Sound: return tr("Sound");
        case SettingsScreen::Tab::Sleep: return tr("Sleep");
        case SettingsScreen::Tab::Storage: return tr("Storage");
        case SettingsScreen::Tab::Users: return tr("Users");
        case SettingsScreen::Tab::Time: return tr("Date and time");
        case SettingsScreen::Tab::Updates: return tr("Updates");
        case SettingsScreen::Tab::Backup: return tr("Backup");
    }
    return "";
}
const char* tabIntro(SettingsScreen::Tab t) {
    switch (t) {
        case SettingsScreen::Tab::Look: return tr("The style of the home screen, and what is behind it.");
        case SettingsScreen::Tab::Sysmodules:
            return tr("Start at boot when boot2.flag is present in /atmosphere/contents/<title id>/flags.");
        case SettingsScreen::Tab::System: return tr("This console, and the versions on it.");
        case SettingsScreen::Tab::Launcher: return tr("How HeliumNX behaves and starts apps.");
        case SettingsScreen::Tab::Internet: return tr("Wi-Fi, saved networks and connection details.");
        case SettingsScreen::Tab::Bluetooth: return tr("Headphones and speakers. Controllers have their own page.");
        case SettingsScreen::Tab::Controllers: return tr("Pairing, button mapping and updates open Nintendo's own screens.");
        case SettingsScreen::Tab::Screen: return tr("The console's screen, and the picture on a TV.");
        case SettingsScreen::Tab::Sound: return tr("Every output keeps its own volume.");
        case SettingsScreen::Tab::Sleep: return tr("When the console goes to sleep by itself.");
        case SettingsScreen::Tab::Storage: return tr("Space, downloads, updates and save data. Pick a game to move, archive or delete it.");
        case SettingsScreen::Tab::Users: return tr("Pick a person, or add one.");
        case SettingsScreen::Tab::Time: return tr("The console's clock, and how HeliumNX shows time, date and temperature.");
        case SettingsScreen::Tab::Updates: return tr("New versions of HeliumNX, and of your homebrew in the HB App Store.");
        case SettingsScreen::Tab::Backup: return tr("Your home screen, settings and launch options, kept in /config/HeliumNX/backups on the SD card.");
    }
    return "";
}

float tabY(int i) { return kTabsTop + float(i) * kTabH + (i >= SettingsScreen::kOwnTabs ? kTabGap : 0); }

bool consolePage(SettingsScreen::Tab t, ConsolePage& out) {
    if (int(t) < SettingsScreen::kOwnTabs) return false;
    out = ConsolePage(int(t) - SettingsScreen::kOwnTabs);  // the same order
    return true;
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
    frameTapThere_ = frameTapEnabled(p_.sdRoot());
    readUsb3();
    readPictures();
    running_.clear();
    for (const auto& m : mods_) {
        bool known = false;
        bool running = p_.isProgramRunning(m.id, known);
        running_.push_back(known ? (running ? 1 : 0) : -1);
    }
    selectTab(tab);
}

void SettingsScreen::openGame(uint64_t id) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llX", static_cast<unsigned long long>(id));
    pages_.openGame(text);
    inContent_ = true;
    focusBefore_ = {0};
    scroll_ = 0;
    focus_ = firstFocus();
}

void SettingsScreen::openMusic() {
    const auto all = rows();
    const auto it = std::find_if(all.begin(), all.end(), [](const Row& r) { return r.id == RowId::Music; });
    if (it == all.end()) return;
    inContent_ = true;
    focus_ = int(it - all.begin());
    showFocus();
}

void SettingsScreen::readUsb3() {
    hasUsb3_ = fs::exists("/atmosphere");
    if (!fs::readUsb3(usb3On_)) usb3On_ = facts_.usb3 == 1;  // no line: as it is now (hekate can turn it on too)
    if (facts_.usb3 >= 0) usb3Waits_ = usb3On_ != (facts_.usb3 == 1);
}

void SettingsScreen::selectTab(Tab t) {
    tab_ = t;
    gallery_ = Gallery::None;
    notesOpen_ = false;
    inContent_ = onStyles_ = false;
    focus_ = scroll_ = 0;
    focusBefore_.clear();
    ConsolePage page {};
    if (consolePage(t, page)) pages_.open(page);
    else pages_.close();
    armedBackup_ = -1;
    armedHome_ = armedRestart_ = armedUsb3_ = false;
    note_.clear();
}

std::vector<SettingsScreen::Row> SettingsScreen::systemRows() const {
    std::vector<Row> r;
    char buf[128];
    if (!facts_.firmware.empty()) r.push_back({tr("System version"), facts_.firmware});
    if (!facts_.atmosphere.empty()) r.push_back({"Atmosph\xC3\xA8re", facts_.atmosphere});
    if (!facts_.storage.empty()) r.push_back({tr("Running from"), facts_.storage});
    if (sys_.hasSd) {
        std::snprintf(buf, sizeof buf, tr("%.0f GB free of %.0f GB"), double(sys_.sdFree) / 1e9, double(sys_.sdTotal) / 1e9);
        r.push_back({tr("SD card"), buf});
    }
    if (sys_.hasNet) r.push_back({tr("IP address"), sys_.ip.empty() ? tr("Not connected") : sys_.ip});
    if (sys_.battery >= 0) {
        std::snprintf(buf, sizeof buf, "%d%%%s", sys_.battery, sys_.charging ? tr(", charging") : "");
        r.push_back({tr("Battery"), buf});
    }
    if (sys_.hasTemp) {
        std::string t = "SoC " + temperatureText(sys_.socC, settings_);
        if (sys_.hasPcbTemp) t += ", board " + temperatureText(sys_.pcbC, settings_);
        r.push_back({tr("Temperature"), t});
    }
    std::snprintf(buf, sizeof buf, "%s, %llu MB", p_.isHome() ? tr("HOME menu") : si_.appletMode ? tr("Applet mode") : tr("Full memory"),
                  static_cast<unsigned long long>(si_.memTotal >> 20));
    r.push_back({tr("Memory"), buf});
    r.push_back({"HeliumNX", LTNX_VERSION});
    return r;
}

SettingsScreen::Row SettingsScreen::switchRow(std::string key, RowId id, bool on) {
    return {std::move(key), on ? tr("On") : tr("Off"), id, RowKind::Switch, on};
}

std::vector<SettingsScreen::Row> SettingsScreen::rows() const {
    std::vector<Row> r;
    addConsoleRows(r);
    if (!pages_.listTitle().empty()) return r;  // a list fills the page
    if (tab_ == Tab::Look) {
        addLookRows(r);
    } else if (tab_ == Tab::System) {
        if (hasUsb3_) {
            Row usb = switchRow(tr("USB 3 for homebrew"), RowId::Usb3, usb3On_);
            if (usb3Waits_) usb.value += tr(" after a restart");
            if (armedUsb3_) usb.value = tr("Confirm");
            r.push_back(std::move(usb));
            if (usb3Waits_ && p_.canReboot())
                r.push_back({tr("Restart the console now"), armedRestart_ ? tr("Confirm restart") : tr("Restart"), RowId::RestartNow, RowKind::Button});
        }
        for (auto& row : systemRows()) r.push_back(std::move(row));
    } else if (tab_ == Tab::Sleep) {
        const auto after = [](int m) { return m == 0 ? std::string(tr("Never")) : m == 1 ? tr("1 minute") : std::to_string(m) + tr(" minutes"); };
        r.push_back({tr("Dim HeliumNX when not used"), after(settings_.dimAfter), RowId::DimAfter, RowKind::Choice});
        r.push_back({tr("Lock HeliumNX when not used"), after(settings_.lockAfter), RowId::LockAfter, RowKind::Choice});
        r.push_back({tr("Then sleep, on the lock screen"), after(settings_.sleepAfter), RowId::SleepAfter, RowKind::Choice});
        if (p_.isHome()) {
            Row wifi = switchRow(tr("Turn Wi-Fi off in sleep"), RowId::WifiRests, settings_.wifiRests);
            if (settings_.wifiRests) wifi.value += tr(", not while charging");
            r.push_back(std::move(wifi));
        }
    } else if (tab_ == Tab::Storage) {
        Row usb = switchRow(tr("MTP: the SD card on a PC over USB"), RowId::UsbPc, usbOn_);
        usb.value = usbText_;
        r.push_back(std::move(usb));
    } else if (tab_ == Tab::Time) {
        const std::time_t now = std::time(nullptr);
        std::tm tm {};
        localtime_r(&now, &tm);
        r.push_back({tr("24-hour or 12-hour clock"), settings_.clock12 ? tr("12-hour") : tr("24-hour"), RowId::Clock12, RowKind::Choice});
        r.push_back(switchRow(tr("Show seconds"), RowId::ClockSeconds, settings_.clockSeconds));
        r.push_back({tr("Date"), dateText(tm, settings_), RowId::MonthFirst, RowKind::Choice});
        r.push_back({tr("Temperature"), settings_.fahrenheit ? tr("Fahrenheit") : tr("Celsius"), RowId::Fahrenheit, RowKind::Choice});
    } else if (tab_ == Tab::Launcher) {
        r.push_back(switchRow(tr("Motion"), RowId::Motion, settings_.motion));
        if (settings_.motion) r.push_back({tr("Starting a game"), tr(launchStyles()[size_t(settings_.launchStyle)]), RowId::LaunchStyle, RowKind::Choice});
        r.push_back(switchRow(tr("Sound effects"), RowId::Sounds, settings_.sounds));
        if (settings_.sounds) r.push_back({tr("Sound style"), tr(soundStyles()[size_t(settings_.soundStyle)]), RowId::SoundStyle, RowKind::Choice});
        if (settings_.sounds) r.push_back({tr("Volume of the sound effects"), std::to_string(settings_.soundVolume) + "%", RowId::SoundVolume, RowKind::Choice});
        r.push_back({tr("Music"), tr(musicModes()[size_t(settings_.music)]), RowId::Music, RowKind::Choice});
        if (settings_.music == kMusicOne) r.push_back({tr("Song"), songs_.empty() ? tr("None") : songs_[songAt()], RowId::MusicSong, RowKind::Choice});
        else if (settings_.music != kMusicOff) r.push_back({tr("Order of the songs"), settings_.musicShuffle ? tr("Shuffle") : tr("One after another"), RowId::MusicOrder, RowKind::Choice});
        if (settings_.music != kMusicOff) r.push_back({tr("Volume of the music"), std::to_string(settings_.musicVolume) + "%", RowId::MusicVolume, RowKind::Choice});
        r.push_back({tr("Your own music"), tr("From your phone"), RowId::MusicPhone, RowKind::Button});
        r.push_back(switchRow(p_.isHome() ? tr("Lock screen after a restart or sleep") : tr("Lock screen after a restart of the console"), RowId::LockScreen, settings_.lockScreen));
        if (!tabs_.empty()) {
            const bool there = std::find(tabs_.begin(), tabs_.end(), settings_.startTab) != tabs_.end();
            r.push_back({tr("Opens with, after a restart"), tr(there ? settings_.startTab : tabs_.front()), RowId::StartTab, RowKind::Choice});
        }
        r.push_back(switchRow(tr("Show hidden apps in All apps"), RowId::ShowHidden, settings_.showHidden));
        std::string host = tr("Automatic");
        if (settings_.hostGame) {
            const auto it = std::find_if(hostGames_.begin(), hostGames_.end(), [&](const auto& g) { return g.first == settings_.hostGame; });
            host = it != hostGames_.end() ? it->second : tr("A game that cannot be used now: automatic");
        }
        Row home = switchRow(tr("HeliumNX as the HOME menu (always on)"), RowId::HomeMenu, homeMenuOn_);
        if (armedHome_) home.value = tr("Confirm");
        r.push_back(std::move(home));
        if (p_.isHome()) r.push_back(switchRow(tr("Show HeliumNX in Switch Frame Tap"), RowId::FrameTap, settings_.frameTap && frameTapThere_));
        r.push_back({tr("Start 4-core and 39-bit apps in"), host, RowId::HostGame, RowKind::Choice});
        r.push_back({tr("Report a problem"), tr("Show the code"), RowId::Report, RowKind::Button});
        r.push_back({tr("Welcome tour"), tr("Show"), RowId::Tour, RowKind::Button});
        r.push_back({tr("Opened as"), si_.appletType});
        r.push_back({tr("Home screen"), layoutInfo_});
    } else if (tab_ == Tab::Updates) {
        if (updates_.relaunch) r.push_back({tr("The new HeliumNX is ready"), tr("Start it"), RowId::Relaunch, RowKind::Button});
        else if (!updates_.busy.empty()) r.push_back({"HeliumNX " + updates_.launcher, updates_.busy});
        else if (!updates_.launcher.empty()) r.push_back({"HeliumNX " + updates_.launcher + tr(" is available"), tr("Update"), RowId::Update, RowKind::Button});
        else r.push_back({"HeliumNX " LTNX_VERSION, tr("No newer version")});
        if (!updates_.notes.empty()) r.push_back({tr("What's new in ") + updates_.notesOf, tr("Read"), RowId::WhatsNew, RowKind::Button});
        r.push_back({tr("Look for updates now"), updates_.status, RowId::LookNow, RowKind::Button});
        r.push_back(switchRow(tr("Look once a day"), RowId::UpdateDaily, settings_.updates));
        const size_t n = updates_.apps.size();
        r.push_back({"Homebrew", n == 0 ? tr("No updates known") : n == 1 ? tr("1 app has an update") : std::to_string(n) + tr(" apps have an update")});
        for (size_t i = 0; i < n; ++i) {
            const auto& a = updates_.apps[i];
            r.push_back({a.name + " " + a.from, !a.busy.empty() ? a.busy : (a.store ? tr("HB App Store has ") : tr("Update to ")) + a.to, RowId::AppUpdate, RowKind::Button, false, int(i)});
        }
    } else if (tab_ == Tab::Backup) {
        r.push_back({tr("Back up now"), "", RowId::BackupNow, RowKind::Button});
        for (size_t i = 0; i < backups_.size(); ++i)
            r.push_back({backupTitle(backups_[i]), int(i) == armedBackup_ ? tr("Confirm restore") : tr("Restore"), RowId::Restore,
                         RowKind::Button, false, int(i)});
        if (backups_.empty()) r.push_back({tr("No backups yet"), ""});
    }
    return r;
}

void SettingsScreen::readPictures() { pictures_ = ui::listBackgroundPictures(p_.sdRoot()); }

void SettingsScreen::addLookRows(std::vector<Row>& r) const {
    auto nameOf = [](const std::vector<std::string>& list, int i) { return list[size_t(std::clamp(i, 0, int(list.size()) - 1))]; };
    const bool own = settings_.backdrop == kBackPicture, artwork = settings_.backdrop < kBackPicture;
    r.push_back({tr("Background"), own ? tr("My own picture") : artwork ? tr("Artwork of the game") : tr("Plain colour"), RowId::Backdrop, RowKind::Choice});
    if (artwork) r.push_back({tr("Blur"), tr(nameOf(backdrops(), settings_.backdrop)), RowId::Blur, RowKind::Choice});
    if (own) {
        r.push_back({tr("Picture"), pictures_.empty() ? tr("None yet") : settings_.picture, RowId::Picture, RowKind::Button});
        r.push_back({tr("Get a picture from your phone"), tr("Show the code"), RowId::PhonePicture, RowKind::Button});
        r.push_back(switchRow(tr("Blur"), RowId::PictureBlur, settings_.pictureBlur));
    }
    if (settings_.backdrop == kBackPlain)
        r.push_back({tr("Colour"), settings_.background, RowId::Colour, RowKind::Button});
    if (settings_.backdrop != kBackPlain) r.push_back({tr("Darkness"), tr(nameOf(dims(), settings_.dim)), RowId::Dim, RowKind::Choice});
    r.push_back({tr("Screenshots"), tr("To your phone, or as background"), RowId::Shots, RowKind::Button});
    r.push_back({tr("Lock screen background"), tr(nameOf(lockBacks(), settings_.lockBack)), RowId::LockBack, RowKind::Choice});
    if (settings_.lockBack == kLockPicture) {
        r.push_back({tr("Lock screen picture"), pictures_.empty() ? tr("None yet") : settings_.lockPicture, RowId::LockPicture, RowKind::Button});
        r.push_back({tr("Get one for the lock screen from your phone"), tr("Show the code"), RowId::LockPhone, RowKind::Button});
    }
    if (settings_.lockBack != kLockSame || artwork) r.push_back(switchRow(tr("Blur the lock screen"), RowId::LockBlur, settings_.lockBlur));
    r.push_back({tr("Order of the apps"), tr(nameOf(tileOrders(), settings_.tileOrder)), RowId::Order, RowKind::Choice});
    r.push_back(switchRow(tr("Put new apps on the home screen"), RowId::AddNew, settings_.addNew));
    Row art = switchRow(tr("Get artwork from SteamGridDB"), RowId::Art, settings_.art);
    if (settings_.art && !artStatus_.empty()) art.value = artStatus_;
    r.push_back(std::move(art));
    r.push_back({tr("Your SteamGridDB key"), artNeedsKey_ ? tr("Type it in") : tr("Change"), RowId::ArtKey, RowKind::Button});  // never shown itself
    if (settings_.art && !artNeedsKey_) r.push_back({tr("Get all artwork again"), tr("Start"), RowId::ArtAgain, RowKind::Button});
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

ui::Rect SettingsScreen::stylesArea() { return {kLeft - 14, kListTop - 14, kWidth + 28, kStylesH + 8}; }

float SettingsScreen::listTop() const { return kListTop + (tab_ == Tab::Look ? kStylesH : 0); }

int SettingsScreen::maxScroll() const {
    const bool modules = tab_ == Tab::Sysmodules;
    const int count = modules ? int(mods_.size()) : int(rows().size());
    return std::max(0, count - int((kListBottom - listTop()) / (modules ? kModRowH : kInfoRowH)));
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
    if (!consolePage(tab_, page)) return follow(), false;
    if (touchActive_ || !pages_.tick(now)) return false;
    pages_.takeNote(note_);
    focus_ = std::clamp(focus_, 0, std::max(0, itemCount() - 1));
    scroll_ = std::min(scroll_, maxScroll());
    return true;
}

int SettingsScreen::itemCount() const {
    if (tab_ == Tab::Sysmodules) return int(mods_.size());
    return int(rows().size());
}

int SettingsScreen::firstFocus() const {  // the first row that does something
    if (tab_ == Tab::Sysmodules) return 0;
    const auto r = rows();
    const auto it = std::find_if(r.begin(), r.end(), canPress);
    return it == r.end() ? 0 : int(it - r.begin());
}

int SettingsScreen::rowOfFocus() const {
    return focus_ < itemCount() ? focus_ : -1;
}

void SettingsScreen::showFocus() {
    const bool modules = tab_ == Tab::Sysmodules;
    const int row = modules ? focus_ : rowOfFocus();
    if (row < 0) return;
    const int visible = int((kListBottom - listTop()) / (modules ? kModRowH : kInfoRowH));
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
namespace {
// The next step. No way round: from quiet to loud at once would be a surprise.
int louder(int percent, int dir) {
    const auto& all = soundVolumes();
    const auto at = int(std::find(all.begin(), all.end(), percent) - all.begin());
    return all[size_t(std::clamp(at + dir, 0, int(all.size()) - 1))];
}
}  // namespace

size_t SettingsScreen::songAt() const {
    const auto it = std::find(songs_.begin(), songs_.end(), settings_.musicSong);
    return it != songs_.end() ? size_t(it - songs_.begin()) : 0;
}

SettingsScreen::Action SettingsScreen::change(const Row& row, int dir) {
    const Action action = press(row, dir);
    if (row.kind == RowKind::Switch) {
        const auto now = rows();
        const auto it = std::find_if(now.begin(), now.end(), [&](const Row& r) { return r.id == row.id && r.arg == row.arg && r.key == row.key; });
        if (it != now.end() && it->on != row.on) flip_ = it->on ? 1 : 0;
    }
    return action;
}

SettingsScreen::Action SettingsScreen::press(const Row& row, int dir) {
    note_.clear();
    if (row.id != RowId::Restore) armedBackup_ = -1;
    if (row.id != RowId::HomeMenu) armedHome_ = false;
    if (row.id != RowId::RestartNow) armedRestart_ = false;
    if (row.id != RowId::Usb3) armedUsb3_ = false;
    auto step = [dir](int i, size_t n) { return (i + dir + int(n)) % int(n); };
    switch (row.id) {
        case RowId::Info: return Action::Redraw;
        case RowId::Console: {
            const int before = pages_.depth(), at = focus_;
            note_ = pages_.press(size_t(row.arg), dir);
            if (const int now = pages_.depth(); now > before) {
                focusBefore_.push_back(at);
                scroll_ = 0;
                focus_ = firstFocus();
            } else if (now < before) {  // picked something: back where the list was opened
                focus_ = now < int(focusBefore_.size()) ? focusBefore_[size_t(now)] : 0;
                focusBefore_.resize(std::min(focusBefore_.size(), size_t(now)));
                scroll_ = 0;
            }
            focus_ = std::clamp(focus_, 0, std::max(0, itemCount() - 1));
            scroll_ = std::min(scroll_, maxScroll());
            showFocus();
            return Action::Redraw;
        }
        case RowId::WifiRests: settings_.wifiRests = !settings_.wifiRests; break;
        case RowId::Motion: settings_.motion = !settings_.motion; break;
        case RowId::LaunchStyle: settings_.launchStyle = step(settings_.launchStyle, launchStyles().size()); break;
        case RowId::Sounds: settings_.sounds = !settings_.sounds; break;
        case RowId::SoundStyle: settings_.soundStyle = step(settings_.soundStyle, soundStyles().size()); break;
        case RowId::SoundVolume: settings_.soundVolume = louder(settings_.soundVolume, dir); break;
        case RowId::MusicVolume: settings_.musicVolume = louder(settings_.musicVolume, dir); break;
        case RowId::Music:
            settings_.music = step(settings_.music, musicModes().size());
            if (settings_.music == kMusicMine && !ownCount_) note_ = tr("No songs yet. Put MP3s in /config/HeliumNX/music, or send them from your phone.");
            break;
        case RowId::MusicSong:
            if (songs_.empty()) return Action::Redraw;
            settings_.musicSong = songs_[size_t(step(int(songAt()), songs_.size()))];
            break;
        case RowId::MusicOrder: settings_.musicShuffle = !settings_.musicShuffle; break;
        case RowId::MusicPhone: return Action::PhoneMusic;
        case RowId::Backdrop: {
            const int kind = settings_.backdrop < kBackPicture ? 0 : settings_.backdrop == kBackPicture ? 1 : 2;
            if (kind == 0) blurBefore_ = settings_.backdrop;
            const int to = step(kind, 3);
            settings_.backdrop = to == 0 ? blurBefore_ : to == 1 ? kBackPicture : kBackPlain;
            if (to == 1) ownPicture(settings_.picture);
            break;
        }
        case RowId::LockBack:
            settings_.lockBack = step(settings_.lockBack, lockBacks().size());
            if (settings_.lockBack == kLockPicture) ownPicture(settings_.lockPicture);
            break;
        case RowId::LockBlur: settings_.lockBlur = !settings_.lockBlur; break;
        case RowId::LockPhone: return Action::PhoneLock;
        case RowId::LockPicture:
            if (pictures_.empty()) note_ = tr(kNoPicture);
            openGallery(Gallery::LockPicture);
            return Action::Redraw;
        case RowId::Dim: settings_.dim = step(settings_.dim, dims().size()); break;
        case RowId::Order: settings_.tileOrder = step(settings_.tileOrder, tileOrders().size()); break;
        case RowId::AddNew: settings_.addNew = !settings_.addNew; break;
        case RowId::Art: settings_.art = !settings_.art; break;
        case RowId::ArtAgain: note_ = tr("Getting it. The old pictures stay until the new ones are there."); return Action::ArtAgain;
        case RowId::ArtKey: return Action::ArtKey;
        case RowId::Blur: settings_.backdrop = step(settings_.backdrop, kBackPicture), note_ = tr(kBlurNote); break;
        case RowId::PictureBlur: settings_.pictureBlur = !settings_.pictureBlur, note_ = tr(kBlurNote); break;
        case RowId::PhonePicture: return Action::Phone;
        case RowId::Shots: return Action::Shots;
        case RowId::Report: return Action::Report;
        case RowId::Tour: return Action::Tour;
        case RowId::Picture:
            if (pictures_.empty()) note_ = tr(kNoPicture);
            openGallery(Gallery::Picture);
            return Action::Redraw;
        case RowId::Colour: openGallery(Gallery::Colour); return Action::Redraw;
        case RowId::LockScreen: settings_.lockScreen = !settings_.lockScreen; break;
        case RowId::StartTab: {
            const auto it = std::find(tabs_.begin(), tabs_.end(), settings_.startTab);
            settings_.startTab = tabs_[size_t(step(it == tabs_.end() ? 0 : int(it - tabs_.begin()), tabs_.size()))];
            break;
        }
        case RowId::ShowHidden: settings_.showHidden = !settings_.showHidden; break;
        case RowId::FrameTap:
            if (!frameTapThere_) {
                note_ = tr("Switch Frame Tap is not on this console, or is turned off. This follows it by itself.");
                break;
            }
            settings_.frameTap = !settings_.frameTap;
            if (settings_.frameTap) note_ = p_.frameTapReady() ? tr("Turn on \"Stream the HOME menu\" in Frame Tap too.") : tr("Works after a restart of the console.");
            break;
        case RowId::Clock12: settings_.clock12 = !settings_.clock12; break;
        case RowId::ClockSeconds: settings_.clockSeconds = !settings_.clockSeconds; break;
        case RowId::MonthFirst: settings_.monthFirst = !settings_.monthFirst; break;
        case RowId::Fahrenheit: settings_.fahrenheit = !settings_.fahrenheit; break;
        case RowId::HostGame:
            if (hostGames_.empty()) note_ = tr("No installed game can be used for it.");
            stepHostGame(dir);
            break;
        case RowId::HomeMenu: {
            if (!homeMenuOn_ && !armedHome_) {  // turning it off needs no second thought
                armedHome_ = true;
                note_ = tr("Press A again to confirm. Your HOME menu now is kept, so you can always go back.");
                return Action::Redraw;
            }
            armedHome_ = false;
            const bool on = !homeMenuOn_;
            std::string error;
            if (!p_.setHomeMenu(on, error)) {
                note_ = failed_ = error;
                LOG("settings: HOME menu not turned %s: %s", on ? "on" : "off", error.c_str());
            }
            else note_ = on ? tr("Done. Restart the console to use it.") : tr("Done. Your old HOME menu is back after a restart.");
            homeMenuOn_ = fs::isHomeMenuOn();
            return Action::Redraw;
        }
        case RowId::Usb3: {
            if (!usb3On_ && !armedUsb3_) {  // turning it off needs no second thought
                armedUsb3_ = true;
                note_ = tr("Can disturb Wi-Fi, Bluetooth and Mission Control. Press A again to turn it on.");
                return Action::Redraw;
            }
            armedUsb3_ = false;
            std::string error;
            if (!fs::setUsb3(!usb3On_, error)) {
                note_ = error;
                return Action::Redraw;
            }
            usb3Waits_ = true;  // the console did not say how it is now: a restart is always right
            readUsb3();
            note_ = !usb3Waits_ ? tr("Back to how it is now. No restart needed.")
                    : usb3On_   ? tr("Restart the console to use it. Trouble with Wi-Fi or controllers? Turn it off again.")
                                : tr("Restart the console to turn it off.");
            if (usb3Waits_) {  // the restart button below it too
                ++focus_;
                showFocus();
                --focus_;
            }
            showFocus();
            return Action::Redraw;
        }
        case RowId::UsbPc: return Action::UsbPc;
        case RowId::DimAfter:
        case RowId::LockAfter:
        case RowId::SleepAfter: {
            int& to = row.id == RowId::DimAfter ? settings_.dimAfter : row.id == RowId::LockAfter ? settings_.lockAfter : settings_.sleepAfter;
            const auto& all = idleMinutes();
            const auto it = std::find(all.begin(), all.end(), to);
            to = all[size_t(step(it == all.end() ? 0 : int(it - all.begin()), all.size()))];
            note_ = tr("Never in a game. With a PC connected it only dims.");
            break;
        }
        case RowId::UpdateDaily: settings_.updates = !settings_.updates; break;
        case RowId::LookNow: return Action::LookForUpdates;
        case RowId::Update: return Action::Update;
        case RowId::Relaunch: return Action::Relaunch;
        case RowId::WhatsNew:
            notesOpen_ = true;
            notesY_ = 0;
            return Action::Redraw;
        case RowId::AppUpdate: updateIndex_ = size_t(row.arg); return Action::UpdateApp;
        case RowId::RestartNow:
            armedRestart_ = !armedRestart_;
            if (armedRestart_) note_ = tr("Save your game first if one is open.");
            else p_.reboot(note_);  // returns only if it failed
            return Action::Redraw;
        case RowId::BackupNow:
            note_ = makeBackup(std::time(nullptr)).empty() ? tr("Could not write the backup.") : tr("Backed up.");
            backups_ = listBackups(p_.sdRoot());
            return Action::Redraw;
        case RowId::Restore:
            if (armedBackup_ != row.arg) {
                armedBackup_ = row.arg;
                note_ = tr("This replaces your home screen and settings. What you have now is backed up first.");
                return Action::Redraw;
            }
            armedBackup_ = -1;
            if (!restoreBackup(backups_[size_t(row.arg)], std::time(nullptr))) {
                note_ = tr("Could not restore it.");
                backups_ = listBackups(p_.sdRoot());
                return Action::Redraw;
            }
            return Action::Restored;
    }
    return Action::SettingsChanged;
}

SettingsScreen::Action SettingsScreen::handle(const Input& in, uint64_t) {
    if (in.down & BtnPlus) return Action::Back;  // it opened with that button too
    if (gallery_ != Gallery::None) return handleGallery(in);
    if (notesOpen_) return handleNotes(in);

    if (in.touchBegan) {
        touchActive_ = true;
        dragged_ = false;
        touchY0_ = in.ty;
        scroll0_ = scroll_;
    }
    if (touchActive_ && touchY0_ >= listTop()) {  // dragging the rows scrolls them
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
        if (tab_ == Tab::Look && y >= kListTop && y < kListTop + kStylesH && x >= kLeft) {
            const int i = int((x - kLeft) / (kStyleW + kStyleGap));
            if (i >= int(homeStyles().size())) return Action::Redraw;
            inContent_ = onStyles_ = true;
            settings_.style = i;
            return Action::SettingsChanged;
        }
        if (x < kNavRight) {
            for (int i = 0; i < kTabCount; ++i)
                if (y >= tabY(i) && y < tabY(i) + kTabH) selectTab(Tab(i));
            return Action::Redraw;
        }
        if (x >= kLeft && y >= listTop() && y < kListBottom) {
            if (tab_ == Tab::Sysmodules) {
                int i = scroll_ + int((y - kListTop) / kModRowH);
                if (i < int(mods_.size())) {
                    inContent_ = true;
                    focus_ = i;
                    note_ = tr(kViewOnly);
                }
                return Action::Redraw;
            }
            const auto r = rows();
            const int i = scroll_ + int((y - listTop()) / kInfoRowH);
            if (i >= int(r.size()) || !canPress(r[size_t(i)])) return Action::Redraw;
            inContent_ = true;
            onStyles_ = false;
            focus_ = i;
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
            onStyles_ = tab_ == Tab::Look;
            focus_ = firstFocus();
            showFocus();
            return Action::Redraw;
        }
        return in.redraw ? Action::Redraw : Action::None;
    }
    if (onStyles_) {
        const int n = int(homeStyles().size());
        if ((in.down & BtnB) || ((in.down & BtnLeft) && settings_.style == 0)) {
            inContent_ = onStyles_ = false;
            return Action::Redraw;
        }
        if (in.down & (BtnLeft | BtnRight)) {
            settings_.style = std::clamp(settings_.style + ((in.down & BtnRight) ? 1 : -1), 0, n - 1);
            return Action::SettingsChanged;
        }
        if (in.down & BtnDown) {
            onStyles_ = false;
            focus_ = 0;
            showFocus();
            return Action::Redraw;
        }
        return in.redraw ? Action::Redraw : Action::None;
    }
    if (tab_ == Tab::Look && focus_ == 0 && (in.down & BtnUp)) {
        onStyles_ = true;
        return Action::Redraw;
    }
    const auto r = rows();
    const int at = tab_ == Tab::Sysmodules ? -1 : rowOfFocus();
    const bool choice = at >= 0 && r[size_t(at)].kind == RowKind::Choice;
    if ((in.down & BtnB) || ((in.down & BtnLeft) && !choice)) {
        if (leaveList()) return Action::Redraw;
        pages_.disarm();
        inContent_ = false;
        armedBackup_ = -1;
        armedHome_ = armedRestart_ = armedUsb3_ = false;
        note_.clear();
        return Action::Redraw;
    }
    if (at >= 0 && ((in.down & BtnA) || (choice && (in.down & (BtnLeft | BtnRight))))) return change(r[size_t(at)], (in.down & BtnLeft) ? -1 : 1);
    if ((in.down & BtnA) && tab_ == Tab::Sysmodules) {
        note_ = tr(kViewOnly);
        return Action::Redraw;
    }
    if (in.down & (BtnUp | BtnDown)) {
        const int step = (in.down & BtnDown) ? 1 : -1;
        pages_.disarm();
        focus_ = std::clamp(focus_ + step, 0, std::max(0, itemCount() - 1));
        armedBackup_ = -1;
        armedHome_ = armedRestart_ = armedUsb3_ = false;
        showFocus();
        note_.clear();
        return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

void SettingsScreen::draw(NVGcontext* vg, uint64_t now) {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    ui::drawTitle(vg, tr("Settings"), theme::kMargin);
    for (int i = 0; i < kTabCount; ++i) {
        const float y = tabY(i);
        if (i == kOwnTabs) ui::fillRound(vg, kNavX + 16, y - kTabGap / 2 - 1, kNavW - 32, 1, 0, theme::white(0.25f));  // from here: the console's own
        const bool open = int(tab_) == i;
        if (open) ui::fillRound(vg, kNavX, y, kNavW, kTabH, 12, theme::white());
        const NVGcolor ink = open ? theme::ink() : theme::white();
        ui::drawSymbol(vg, tabSymbol(Tab(i)), kNavX + 28, y + kTabH / 2, 21, ink);
        ui::text(vg, kNavX + 54, y + kTabH / 2, tabName(Tab(i)), 18, theme::kSemiBold, ink, NVG_ALIGN_LEFT, kNavW - 95);
        if (Tab(i) == Tab::Updates) {  // how many there are
            const size_t n = updates_.apps.size() + (updates_.launcher.empty() ? 0 : 1);
            if (n) ui::text(vg, kNavX + kNavW - 18, y + kTabH / 2, std::to_string(n), 16, theme::kBold, ink, NVG_ALIGN_RIGHT);
        }
        if (open && !inContent_) ui::focusRing(vg, kNavX, y, kNavW, kTabH, 12);
    }

    const ui::EnterScope enter(vg, 90);
    if (notesOpen_) {
        drawNotes(vg);
        ui::drawHintLeft(vg, theme::kMargin, "B", tr("Back"));
        return;
    }
    const std::string list = pages_.listTitle();
    ui::text(vg, kLeft, ui::kTitleCy, list.empty() ? tabName(tab_) : list, 30, theme::kBold, theme::white(), NVG_ALIGN_LEFT, kWidth);
    const bool ownPictures = gallery_ == Gallery::Picture || gallery_ == Gallery::LockPicture;
    ui::text(vg, kLeft, ui::kTitleCy + 36, ownPictures ? tr("Your own pictures go in /config/HeliumNX/backgrounds on the SD card.") : list.empty() ? tabIntro(tab_) : pages_.listIntro(), 17, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, kWidth);
    std::string note = note_;
    if (gallery_ != Gallery::None) {
        drawGallery(vg);
        note = galleryName(galleryFocus_);
    } else {
        if (tab_ == Tab::Look) drawStyles(vg);
        nvgSave(vg);
        nvgScissor(vg, kNavRight, listTop() - 8, 1280 - kNavRight, kListBottom - listTop() + 8);
        if (tab_ == Tab::Sysmodules) drawModules(vg);
        else drawRows(vg);
        nvgRestore(vg);
    }

    ui::drawHintLeft(vg, theme::kMargin, "B", tr("Back"));
    float right = kRight;
    if (gallery_ != Gallery::None) {
        right = ui::drawHint(vg, right, "A", tr("Use this"));
    } else if (inContent_ && !onStyles_ && tab_ != Tab::Sysmodules && rowOfFocus() >= 0 && canPress(rows()[size_t(rowOfFocus())])) {
        right = ui::drawHint(vg, right, "A", rows()[size_t(rowOfFocus())].kind == RowKind::Button ? tr("Select") : tr("Change"));
    }
    if (!note.empty()) ui::drawFooterNote(vg, kLeft, note, note == failed_, right - kLeft);
}

void SettingsScreen::drawStyles(NVGcontext* vg) {
    for (int i = 0; i < int(homeStyles().size()); ++i) {
        const bool on = settings_.style == i;
        ui::drawStyleCard(vg, i, kLeft + float(i) * (kStyleW + kStyleGap), kListTop, 1, on, on && onStyles_);
    }
}

void SettingsScreen::drawModules(NVGcontext* vg) {
    if (mods_.empty()) ui::text(vg, kLeft, kListTop + 24, tr("No sysmodules with a flags folder or toolbox.json."), 18, theme::kMedium, theme::muted());
    for (int i = scroll_; i < int(mods_.size()); ++i) {
        const float y = kListTop + float(i - scroll_) * kModRowH, h = kModRowH - kRowGap, cy = y + h / 2;
        if (y >= kListBottom) break;
        const Sysmodule& m = mods_[size_t(i)];
        ui::fillRound(vg, kLeft, y, kWidth, h, 14, theme::card());
        ui::text(vg, kLeft + 22, cy - 11, m.name, 18, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, kWidth - 420);
        const int run = running_[size_t(i)];
        ui::text(vg, kLeft + 22, cy + 13, run < 0 ? "" : run ? tr("Running now") : tr("Not running"), 15, theme::kMedium, theme::muted());
        ui::text(vg, kRight - 180, cy, m.idText, 15, theme::kMedium, theme::muted(), NVG_ALIGN_RIGHT);
        ui::text(vg, kRight - 88, cy, m.bootFlag ? tr("At boot") : tr("Off"), 16, theme::kMedium, theme::white(), NVG_ALIGN_RIGHT);
        nvgSave(vg);
        nvgGlobalAlpha(vg, 0.5f);  // greyed: view only
        ui::drawSwitch(vg, kRight - 20, cy, m.bootFlag);
        nvgRestore(vg);
        if (inContent_ && focus_ == i) ui::focusRing(vg, kLeft, y, kWidth, h, 14);
    }
}

void SettingsScreen::drawRows(NVGcontext* vg) {
    const auto r = rows();
    const int focused = inContent_ && !onStyles_ ? rowOfFocus() : -1;
    arrows_.clear();
    if (r.empty()) ui::text(vg, kLeft, kListTop + 24, tr("The console does not let HeliumNX change these."), 18, theme::kMedium, theme::muted());
    for (size_t i = size_t(scroll_); i < r.size(); ++i) {
        const float y = listTop() + float(int(i) - scroll_) * kInfoRowH, h = kInfoRowH - kRowGap, cy = y + h / 2;
        if (y >= kListBottom) break;
        const Row& row = r[i];
        ui::fillRound(vg, kLeft, y, kWidth, h, 14, theme::card());
        const float key = ui::text(vg, kLeft + 22, cy, row.key, 18, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, kWidth * 0.62f);
        const float right = kRight - 22, room = kWidth - key - 80;
        if (row.kind == RowKind::Switch) {
            ui::drawSwitch(vg, right, cy, row.on);
            if (row.value != "On" && row.value != "Off" && row.value != tr("On") && row.value != tr("Off"))  // the switch says that itself
                ui::text(vg, right - 70, cy, row.value, 16, theme::kMedium, theme::muted(), NVG_ALIGN_RIGHT, room - 70);
        } else if (row.kind == RowKind::Choice) {
            arrows_[int(i)] = (ui::drawChoice(vg, right, cy, row.value, room) + right) / 2;
        } else {
            const bool button = row.kind == RowKind::Button;
            ui::text(vg, right, cy, row.value, 17, button ? theme::kSemiBold : theme::kMedium, button ? theme::white() : theme::muted(), NVG_ALIGN_RIGHT, room);
        }
        if (row.kind == RowKind::Bar) {  // how full it is, along the bottom of the row
            ui::fillRound(vg, kLeft + 22, y + h - 9, kWidth - 44, 5, 2.5f, theme::white(0.2f));
            const float w = (kWidth - 44) * std::clamp(row.used, 0.0f, 1.0f);
            if (w > 4) ui::fillRound(vg, kLeft + 22, y + h - 9, w, 5, 2.5f, row.used > 0.9f ? theme::danger() : theme::white());
        }
        if (int(i) == focused) ui::focusRing(vg, kLeft, y, kWidth, h, 14);
    }
}

// ---- what is new ----

void SettingsScreen::setUpdates(Updates u) {
    const bool here = tab_ == Tab::Updates && inContent_;
    const auto before = here ? rows() : std::vector<Row>();
    updates_ = std::move(u);
    if (updates_.notes.empty()) notesOpen_ = false;
    if (!here || focus_ >= int(before.size())) return;
    // A row may have come or gone above the focused one: stay on that.
    const Row& was = before[size_t(focus_)];
    const auto now = rows();
    const auto it = std::find_if(now.begin(), now.end(), [&](const Row& r) { return r.id == was.id && r.arg == was.arg && canPress(r); });
    if (it != now.end()) focus_ = int(it - now.begin());
    focus_ = std::clamp(focus_, 0, std::max(0, int(now.size()) - 1));
    scroll_ = std::min(scroll_, maxScroll());
    if (!touchActive_) showFocus();
}

SettingsScreen::Action SettingsScreen::handleNotes(const Input& in) {
    if (in.touchBegan) {
        touchActive_ = true;
        dragged_ = false;
        touchY0_ = in.ty;
        notesY0_ = notesY_;
    }
    if (touchActive_) {
        const float dy = touchY0_ - in.ty;
        if (dy > 14 || dy < -14) dragged_ = true;
        if (dragged_) notesY_ = std::clamp(notesY0_ + dy, 0.0f, notesEnd_);
        if (in.touchEnded) {
            touchActive_ = false;
            if (!dragged_ && in.tx < kNavRight) notesOpen_ = false;  // the sections: back to the page
        }
        return Action::Redraw;
    }
    if (in.down & BtnB) {
        notesOpen_ = false;
        return Action::Redraw;
    }
    if (in.down & (BtnUp | BtnDown)) {
        notesY_ = std::clamp(notesY_ + ((in.down & BtnDown) ? 72.0f : -72.0f), 0.0f, notesEnd_);
        return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

void SettingsScreen::drawNotes(NVGcontext* vg) {
    ui::text(vg, kLeft, ui::kTitleCy, tr("What's new in ") + updates_.notesOf, 30, theme::kBold, theme::white(), NVG_ALIGN_LEFT, kWidth);
    const float top = ui::kTitleCy + 34, height = kListBottom - top;
    nvgSave(vg);
    nvgScissor(vg, kLeft, top, kWidth + 20, height);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    float y = top + 8 - notesY_;
    std::string_view rest = updates_.notes;
    while (!rest.empty()) {
        const size_t end = std::min(rest.find('\n'), rest.size());
        std::string_view line = rest.substr(0, end);
        rest.remove_prefix(std::min(end + 1, rest.size()));
        const bool heading = line.starts_with("# "), point = line.starts_with("- ");
        if (heading || point) line.remove_prefix(2);
        const float indent = point ? 24.0f : 0.0f;
        nvgFontFace(vg, heading ? theme::kBold : theme::kMedium);
        nvgFontSize(vg, heading ? 22 : 19);
        nvgTextLineHeight(vg, 1.3f);
        nvgFillColor(vg, theme::white());
        std::array<float, 4> box {};
        nvgTextBoxBounds(vg, kLeft + indent, y, kWidth - indent, line.data(), line.data() + line.size(), box.data());
        if (box[3] > top && y < kListBottom) {
            nvgTextBox(vg, kLeft + indent, y, kWidth - indent, line.data(), line.data() + line.size());
            if (point) ui::fillRound(vg, kLeft + 6, y + 10, 6, 6, 3, theme::white());
        }
        y = box[3] + (heading ? 12 : 14);
    }
    nvgRestore(vg);
    const float all = y + notesY_ - top;
    notesEnd_ = std::max(0.0f, all - height);
    if (notesEnd_ > 0) {  // where in the text this is
        const float bar = height * height / all;
        ui::fillRound(vg, kRight + 14, top + (height - bar) * std::min(1.0f, notesY_ / notesEnd_), 4, bar, 2, theme::white(0.4f));
    }
}

// ---- gallery ----

namespace {
constexpr int kCols = 4, kGalleryRows = 4;
constexpr float kCellW = 202, kCellH = 114, kCellGap = 16;  // 4 across = kWidth
}  // namespace

int SettingsScreen::galleryCount() const { return int(gallery_ == Gallery::Colour ? backgroundColours().size() : pictures_.size()); }

std::string SettingsScreen::galleryName(int i) const { return gallery_ == Gallery::Colour ? backgroundColours()[size_t(i)] : pictures_[size_t(i)]; }

void SettingsScreen::ownPicture(std::string& name) {
    if (pictures_.empty()) note_ = tr(kNoPicture);
    else if (std::find(pictures_.begin(), pictures_.end(), name) == pictures_.end()) name = pictures_.front();
}

void SettingsScreen::openGallery(Gallery g) {
    const auto& all = g == Gallery::Colour ? backgroundColours() : pictures_;
    if (all.empty()) return;
    gallery_ = g;
    dragged_ = false;
    const auto it = std::find(all.begin(), all.end(), picked(g));
    galleryFocus_ = it != all.end() ? int(it - all.begin()) : 0;
    galleryRow_ = std::max(0, galleryFocus_ / kCols - kGalleryRows + 1);
    thumbsPending_ = true;
}

void SettingsScreen::closeGallery(NVGcontext* vg) {
    pages_.close();
    gallery_ = Gallery::None;
    notesOpen_ = false;
    for (const auto& [name, image] : thumbs_)
        if (image) nvgDeleteImage(vg, image);
    thumbs_.clear();
}

void SettingsScreen::pickFromGallery() {
    picked(gallery_) = galleryName(galleryFocus_);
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
        if (in.tx < kNavRight) gallery_ = Gallery::None;  // the sections: back to the page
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
    bool room = true;  // one picture per frame
    thumbsPending_ = false;
    for (int i = galleryRow_ * kCols; i < std::min(count, (galleryRow_ + kGalleryRows) * kCols); ++i) {
        const float x = kLeft + float(i % kCols) * (kCellW + kCellGap);
        const int row = i / kCols;
        const float y = kListTop + float(row - galleryRow_) * (kCellH + kCellGap);
        bool current;
        if (gallery_ == Gallery::Colour) {
            uint8_t r = 0, g = 0, b = 0;
            const std::string& hex = backgroundColours()[size_t(i)];
            parseHexColour(hex, r, g, b);
            ui::fillRound(vg, x, y, kCellW, kCellH, 0, nvgRGB(r, g, b));
            current = hex == settings_.background;
        } else {
            const std::string& name = pictures_[size_t(i)];
            auto it = thumbs_.find(name);
            if (it == thumbs_.end() && room) {
                room = false;
                it = thumbs_.emplace(name, ui::loadBackgroundThumb(vg, name)).first;
            }
            if (it == thumbs_.end()) thumbsPending_ = true;
            ui::fillRound(vg, x, y, kCellW, kCellH, 0, theme::card());
            if (it != thumbs_.end() && it->second) ui::fillImage(vg, it->second, x, y, kCellW, kCellH, 0);
            if (it != thumbs_.end() && !it->second)
                ui::text(vg, x + kCellW / 2, y + kCellH / 2, tr("Cannot read this file"), 15, theme::kMedium, theme::muted(), NVG_ALIGN_CENTER);
            current = name == picked(gallery_);
        }
        if (current) {
            ui::fillRound(vg, x + kCellW - 34, y + 8, 26, 26, 13, theme::white());
            ui::drawSymbol(vg, ui::Symbol::Check, x + kCellW - 21, y + 21, 17, theme::ink(), 2.6f);
        }
        if (i == galleryFocus_) ui::focusRing(vg, x, y, kCellW, kCellH, 2);
    }
}

}  // namespace ltnx
