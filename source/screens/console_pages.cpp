#include "screens/console_pages.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <set>

namespace ltnx {
namespace {

using Kind = ConsoleRow::Kind;
using Do = ConsoleRow::Do;
using V = ConsoleValue;

struct ValueInfo {
    V v;
    const char* name;
    std::vector<const char*> choices;  // empty: a switch, or steps
    int steps = 0;                     // > 0: 0..steps
    const char* note = "";             // told after a change
};

constexpr const char* kTvNote = "Saved. If the TV does not change, dock the console again or restart it.";
constexpr const char* kRestartNote = "Saved. Restart the console to see it everywhere.";

const ValueInfo& info(V v) {
    static const std::vector<ValueInfo> all = {
        {V::Wifi, "Wi-Fi", {}},
        {V::Bluetooth, "Bluetooth", {}},
        {V::Nfc, "NFC (amiibo)", {}},
        {V::Vibration, "Vibration", {}},
        {V::AutoBrightness, "Automatic brightness", {}},
        {V::Brightness, "Brightness", {}, 20},
        {V::TvResolution, "TV resolution", {"Automatic", "1080p", "720p", "480p"}, 0, kTvNote},
        {V::TvRange, "TV colour range (RGB)", {"Automatic", "Full", "Limited"}, 0, kTvNote},
        {V::TvPower, "Turn the TV on and off with the console", {}},
        {V::TvBurnIn, "Reduce screen burn-in", {}},
        {V::SystemTheme, "Colours of Nintendo's own screens", {"Light", "Dark"}, 0, kRestartNote},
        {V::VolumeSpeaker, "Speaker volume", {}, 15},
        {V::VolumeHeadphone, "Headphone volume", {}, 15},
        {V::VolumeTv, "TV volume", {}, 15},
        {V::VolumeBluetooth, "Bluetooth volume", {}, 15},
        {V::TvSound, "TV sound", {"Automatic", "Stereo", "Surround", "Mono"}},
        {V::MuteOnUnplug, "Mute when headphones are unplugged", {}},
        {V::SleepHandheld, "Sleep on the console's screen", {"1 minute", "3 minutes", "5 minutes", "10 minutes", "30 minutes", "Never"}},
        {V::SleepDocked, "Sleep on the TV", {"1 hour", "2 hours", "3 hours", "6 hours", "12 hours", "Never"}},
        {V::SleepMedia, "Sleep during videos and music too", {}},
        {V::WakeOnPower, "Wake when the charger is connected", {}},
        {V::SystemLock, "Nintendo's lock screen after sleep", {}},
        {V::WiredProController, "Pro Controller over USB", {}},
        {V::InternetClock, "Set the clock over the internet", {}},
        {V::BatteryPercent, "Battery percentage in Nintendo's menus", {}},
        {V::AutoUpdate, "Update games automatically", {}},
        {V::NotifyDownloads, "Tell when a download is done", {}},
        {V::NotifyNews, "News messages", {}},
        {V::AlbumOnSd, "Keep screenshots and videos on", {"Console", "SD card"}},
        {V::TouchStylus, "Touch screen", {"Finger", "Stylus"}},
    };
    const auto it = std::find_if(all.begin(), all.end(), [v](const ValueInfo& i) { return i.v == v; });
    return it != all.end() ? *it : all.front();
}

std::string areaOf(const std::string& zone) {
    const size_t slash = zone.find('/');
    return slash == std::string::npos ? "Other" : zone.substr(0, slash);
}
std::string readable(std::string zone) {
    std::replace(zone.begin(), zone.end(), '_', ' ');
    return zone;
}
std::string nameOf(const std::vector<NamedId>& list, const std::string& id) {
    for (const auto& i : list)
        if (i.id == id) return i.name;
    return id;
}
std::string armKey(const ConsoleRow& r) { return std::to_string(int(r.act)) + ":" + r.id; }

}  // namespace

std::string sizeText(uint64_t bytes) {
    char b[32];
    if (bytes >= 1'000'000'000ULL) std::snprintf(b, sizeof b, "%.1f GB", double(bytes) / 1e9);
    else if (bytes >= 1'000'000ULL) std::snprintf(b, sizeof b, "%.0f MB", double(bytes) / 1e6);
    else std::snprintf(b, sizeof b, "%.0f KB", double(bytes) / 1e3);
    return b;
}

bool parseClock(const std::string& text, int out[5]) {
    int end = 0;
    if (std::sscanf(text.c_str(), "%4d-%2d-%2d %2d:%2d%n", &out[0], &out[1], &out[2], &out[3], &out[4], &end) != 5 || size_t(end) != text.size()) return false;
    if (out[0] < 2000 || out[0] > 2060 || out[1] < 1 || out[1] > 12 || out[3] < 0 || out[3] > 23 || out[4] < 0 || out[4] > 59) return false;
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (out[0] % 4 == 0 && out[0] % 100 != 0) || out[0] % 400 == 0;
    return out[2] >= 1 && out[2] <= days[out[1] - 1] + (out[1] == 2 && leap ? 1 : 0);
}

bool parseAddress(const std::string& text, uint8_t out[4]) {
    unsigned n[4];
    int end = 0;
    if (std::sscanf(text.c_str(), "%3u.%3u.%3u.%3u%n", &n[0], &n[1], &n[2], &n[3], &end) != 4 || size_t(end) != text.size()) return false;
    for (int i = 0; i < 4; ++i) {
        if (n[i] > 255) return false;
        out[i] = uint8_t(n[i]);
    }
    return n[0] != 0;
}

void ConsolePages::open(ConsolePage page) {
    close();
    page_ = page;
    rebuild();
}

void ConsolePages::close() {
    if (searching_) c_.searchAudio(false);
    searching_ = serial_ = false;
    list_ = List::None;
    armed_.clear();
    games_.clear();
    nextGame_ = 0;
    refreshAt_ = 0;
}

void ConsolePages::disarm() {
    if (armed_.empty()) return;
    armed_.clear();
    rebuild();
}

std::string ConsolePages::listTitle() const {
    switch (list_) {
        case List::Games: return "Games and apps by size";
        case List::Areas: return "Time zone";
        case List::Cities: return "Time zone: " + readable(area_);
        case List::Languages: return "Language";
        case List::Regions: return "Region";
        case List::None: break;
    }
    return {};
}

bool ConsolePages::back() {
    if (list_ == List::None) return false;
    list_ = list_ == List::Cities ? List::Areas : List::None;
    armed_.clear();
    rebuild();
    return true;
}

void ConsolePages::openList(List l) {
    list_ = l;
    if (l != List::Games || !games_.empty()) return;
    for (auto& g : c_.installedGames()) {
        const auto it = names_.find(g.id);
        games_.push_back({g.id, it != names_.end() ? it->second : g.name});
    }
    nextGame_ = 0;
}

void ConsolePages::valueRow(V v) {
    int now = 0;
    if (!c_.get(v, now)) return;
    const ValueInfo& i = info(v);
    ConsoleRow r;
    r.key = i.name;
    r.act = Do::Value;
    r.arg = int(v);
    if (i.steps) {
        r.kind = Kind::Choice;
        r.value = v == V::Brightness ? std::to_string(now * 100 / i.steps) + "%" : now ? std::to_string(now) + " of " + std::to_string(i.steps) : "Off";
    } else if (i.choices.empty()) {
        r.kind = Kind::Switch;
        r.on = now != 0;
        r.value = r.on ? "On" : "Off";
    } else {
        r.kind = Kind::Choice;
        r.value = now >= 0 && now < int(i.choices.size()) ? i.choices[size_t(now)] : "Something else";
    }
    add(std::move(r));
}

void ConsolePages::showRow(const char* key, SystemScreen s, const std::string& user, const char* value) {
    if (c_.has(s)) add({key, value, Kind::Button, false, 0, Do::Show, int(s), user});
}

void ConsolePages::internet() {
    valueRow(V::Wifi);
    NetworkDetails n;
    if (c_.network(n)) {
        static const char* const kSignal[] = {"very weak", "weak", "good", "strong"};
        std::string how = "Not connected";
        if (n.connected) how = n.wired ? "Cable" : (n.name.empty() ? std::string("Wi-Fi") : n.name) + ", " + kSignal[std::clamp(n.bars, 0, 3)] + " signal";
        add({"Connection", how});
        // Nintendo's screen only comes up for a console that has no connection.
        if (!n.connected) showRow("Choose a network", SystemScreen::Network, {}, "Nintendo's screen");
        add({"Add a network by name", "Type it", Kind::Button, false, 0, Do::AddNetwork});
        if (n.connected) {
            add({"IP address", n.ip});
            if (!n.mask.empty()) add({"Subnet mask", n.mask});
            if (!n.gateway.empty()) add({"Gateway", n.gateway});
            const std::string dns = n.dns2.empty() ? n.dns1 : n.dns1 + ", " + n.dns2;
            if (n.canEdit) {
                add({"DNS", n.autoDns ? "Automatic: " + dns : dns, Kind::Button, false, 0, Do::Dns});
                if (!n.autoDns) add({"Back to automatic DNS", "Set", Kind::Button, false, 0, Do::DnsAuto});
                add({"MTU", std::to_string(n.mtu), Kind::Button, false, 0, Do::Mtu});
            } else if (!dns.empty()) {
                add({"DNS", dns});
            }
        }
    }
    for (const auto& s : c_.savedNetworks()) add({"Saved: " + s.name, "Forget", Kind::Button, false, 0, Do::Forget, 0, s.id, true});
}

void ConsolePages::bluetooth() {
    valueRow(V::Bluetooth);
    int on = 1;
    if ((c_.get(V::Bluetooth, on) && !on) || !c_.hasBluetoothAudio()) return;
    const auto paired = c_.pairedAudio();
    for (const auto& d : paired) add({d.name, d.connected ? "Connected: disconnect" : "Connect", Kind::Button, false, 0, Do::ConnectAudio, d.connected, d.id});
    add({searching_ ? "Searching for headphones and speakers..." : "Find headphones or speakers", searching_ ? "Stop" : "Search", Kind::Button, false, 0,
         Do::SearchAudio});
    if (searching_)
        for (const auto& d : c_.foundAudio())
            if (std::none_of(paired.begin(), paired.end(), [&](const AudioDevice& p) { return p.id == d.id; }))
                add({d.name.empty() ? "Device without a name" : d.name, "Pair", Kind::Button, false, 0, Do::PairAudio, 0, d.id});
    for (const auto& d : paired) add({"Remove " + d.name, "Remove", Kind::Button, false, 0, Do::RemoveAudio, 0, d.id, true});
}

void ConsolePages::storage() {
    auto bar = [this](const char* name, const StorageSpace& s) {
        if (!s.total) return;
        const uint64_t used = s.total - std::min(s.free, s.total);
        add({name, sizeText(s.free) + " free of " + sizeText(s.total), Kind::Bar, false, float(double(used) / double(s.total))});
    };
    bar("Console", c_.consoleSpace());
    bar("SD card", c_.sdSpace());
    add({"Games and apps by size", "Show", Kind::Button, false, 0, Do::Games});
    valueRow(V::AlbumOnSd);
}

void ConsolePages::listRows() {
    if (list_ == List::Games) {
        std::vector<const Game*> order;
        order.reserve(games_.size());
        for (const auto& g : games_) order.push_back(&g);
        std::stable_sort(order.begin(), order.end(), [](const Game* a, const Game* b) { return a->console + a->sd > b->console + b->sd; });
        for (const Game* g : order) {
            std::string where = g->known ? g->console && g->sd ? "console and SD card, " : g->console ? "console, " : g->sd ? "SD card, " : "" : "";
            where += !g->known ? "..." : g->console + g->sd ? sizeText(g->console + g->sd) : "Not on this console";
            add({g->name.empty() ? g->id : g->name, where});
        }
        if (games_.empty()) add({"No games found", ""});
    } else if (list_ == List::Areas || list_ == List::Cities) {
        const std::string now = c_.facts().timeZone;
        std::set<std::string> seen;
        for (const auto& z : c_.timeZones()) {
            const std::string area = areaOf(z);
            if (list_ == List::Areas) {
                if (seen.insert(area).second) add({readable(area), area == areaOf(now) ? "Now" : "", Kind::Button, false, 0, Do::TimeArea, 0, area});
            } else if (area == area_) {
                add({readable(area == "Other" ? z : z.substr(area.size() + 1)), z == now ? "Now" : "", Kind::Button, false, 0, Do::TimeCity, 0, z});
            }
        }
    } else {
        const bool lang = list_ == List::Languages;
        const ConsoleFacts f = c_.facts();
        for (const auto& l : lang ? c_.languages() : c_.regions()) {
            const bool now = l.id == (lang ? f.language : f.region);
            add({l.name, now ? "Now" : "Use", Kind::Button, false, 0, lang ? Do::Language : Do::Region, 0, l.id, !now});
        }
    }
}

void ConsolePages::rebuild() {
    rows_.clear();
    if (list_ != List::None) {
        listRows();
    } else {
        switch (page_) {
            case ConsolePage::Internet: internet(); break;
            case ConsolePage::Bluetooth: bluetooth(); break;
            case ConsolePage::Controllers:
                showRow("Pair, change order or grip", SystemScreen::Controllers);
                showRow("Change the buttons", SystemScreen::ButtonMapping);
                showRow("Update controllers", SystemScreen::ControllerUpdate);
                valueRow(V::Vibration);
                valueRow(V::WiredProController);
                valueRow(V::Nfc);
                for (const auto& p : c_.pads()) add({p.name + ", " + p.how, "Blink its light", Kind::Button, false, 0, Do::Blink, 0, p.id});
                break;
            case ConsolePage::Screen:
                for (V v : {V::Brightness, V::AutoBrightness, V::TouchStylus, V::SystemTheme, V::TvResolution, V::TvRange, V::TvPower, V::TvBurnIn}) valueRow(v);
                break;
            case ConsolePage::Sound:
                for (V v : {V::VolumeSpeaker, V::VolumeHeadphone, V::VolumeBluetooth, V::VolumeTv, V::TvSound, V::MuteOnUnplug}) valueRow(v);
                break;
            case ConsolePage::Sleep:
                for (V v : {V::SleepHandheld, V::SleepDocked, V::SleepMedia, V::WakeOnPower, V::SystemLock}) valueRow(v);
                break;
            case ConsolePage::Storage: storage(); break;
            case ConsolePage::Users:
                for (const auto& u : c_.users()) {
                    showRow((u.name + ": name").c_str(), SystemScreen::UserName, u.id, "Change");
                    showRow((u.name + ": picture").c_str(), SystemScreen::UserPicture, u.id, "Change");
                    showRow((u.name + ": Nintendo Account").c_str(), SystemScreen::UserLink, u.id, "Link");
                }
                showRow("New user", SystemScreen::NewUser, {}, "Add");
                break;
            case ConsolePage::Time: {
                valueRow(V::InternetClock);
                int automatic = 0;
                const bool known = c_.get(V::InternetClock, automatic);
                if (known && !automatic) add({"Date and time", "Set", Kind::Button, false, 0, Do::SetClock});
                const std::string zone = c_.facts().timeZone;
                if (!zone.empty()) add({"Time zone", readable(zone), Kind::Button, false, 0, Do::TimeAreas});
                break;
            }
            case ConsolePage::System: {
                const ConsoleFacts f = c_.facts();
                if (!f.name.empty()) add({"Console name", f.name, Kind::Button, false, 0, Do::ConsoleName});
                if (!f.language.empty()) add({"Language", nameOf(c_.languages(), f.language), Kind::Button, false, 0, Do::Languages});
                if (!f.region.empty()) add({"Region", nameOf(c_.regions(), f.region), Kind::Button, false, 0, Do::Regions});
                for (V v : {V::AutoUpdate, V::NotifyDownloads, V::NotifyNews, V::BatteryPercent}) valueRow(v);
                if (!f.serial.empty()) add({"Serial number", serial_ ? f.serial : "Show", Kind::Button, false, 0, Do::Serial});
                break;
            }
        }
    }
    for (auto& r : rows_)
        if (r.confirm && armKey(r) == armed_) r.value = "Press again";
}

std::string ConsolePages::press(size_t index, int dir) {
    if (index >= rows_.size()) return {};
    const ConsoleRow r = rows_[index];  // rebuild() replaces them
    if (r.confirm && armed_ != armKey(r)) {
        armed_ = armKey(r);
        rebuild();
        switch (r.act) {
            case Do::Forget: return "The console forgets this network and its password.";
            case Do::Language: return "The whole console changes to this language after a restart.";
            case Do::Region: return "Some games and the eShop look at the region. It changes after a restart.";
            default: return "It has to be paired again to use it.";
        }
    }
    armed_.clear();
    std::string note = change(r, dir);
    rebuild();
    return note;
}

std::string ConsolePages::change(const ConsoleRow& r, int dir) {
    constexpr const char* kRefused = "The console refused this change.";
    std::string text;
    switch (r.act) {
        case Do::None: return {};
        case Do::Value: {
            const V v = V(r.arg);
            const ValueInfo& i = info(v);
            int now = 0;
            if (!c_.get(v, now)) return kRefused;
            int to = now ? 0 : 1;
            if (i.steps) to = std::clamp(now + dir, 0, i.steps);
            else if (const int n = int(i.choices.size())) to = now < 0 || now >= n ? 0 : (now + dir + n) % n;
            if (to == now) return {};
            return c_.set(v, to) ? i.note : kRefused;
        }
        case Do::Forget: return c_.forgetNetwork(r.id) ? "Forgotten." : kRefused;
        case Do::AddNetwork: {
            std::string password;
            if (!c_.keyboard("Name of the Wi-Fi network", "", 32, text) || text.empty()) return {};
            if (!c_.keyboard("Password (leave empty if it has none)", "", 63, password)) return {};
            if (!password.empty() && password.size() < 8) return "A Wi-Fi password has at least 8 characters.";
            return c_.addNetwork(text, password) ? "Saved. The console joins it by itself when it is near." : kRefused;
        }
        case Do::Dns: {
            NetworkDetails n;
            c_.network(n);
            std::string second;
            uint8_t a[4];
            if (!c_.keyboard("First DNS address, like 1.1.1.1", n.dns1, 15, text)) return {};
            if (!parseAddress(text, a)) return "That is not an address like 1.1.1.1.";
            if (!c_.keyboard("Second DNS address (may be empty)", n.dns2, 15, second)) return {};
            if (!second.empty() && !parseAddress(second, a)) return "That is not an address like 1.1.1.1.";
            return c_.setDns(text, second) ? "Saved. Turn Wi-Fi off and on to use it." : kRefused;
        }
        case Do::DnsAuto: return c_.setDns("", "") ? "Saved. Turn Wi-Fi off and on to use it." : kRefused;
        case Do::Mtu: {
            if (!c_.keyboard("MTU, 576 to 1500", r.value, 4, text)) return {};
            const int mtu = std::atoi(text.c_str());
            if (mtu < 576 || mtu > 1500) return "The MTU has to be between 576 and 1500.";
            return c_.setMtu(mtu) ? "Saved. Turn Wi-Fi off and on to use it." : kRefused;
        }
        case Do::SearchAudio:
            if (!c_.searchAudio(!searching_)) return kRefused;
            searching_ = !searching_;
            return searching_ ? "Put the headphones or speaker in pairing mode." : "";
        case Do::ConnectAudio: return c_.connectAudio(r.id, !r.arg) ? (r.arg ? "Disconnected." : "Connecting...") : kRefused;
        case Do::PairAudio:
            c_.searchAudio(false);
            searching_ = false;
            return c_.connectAudio(r.id, true) ? "Pairing..." : kRefused;
        case Do::RemoveAudio: return c_.removeAudio(r.id) ? "Removed." : kRefused;
        case Do::Blink: return c_.blinkPad(r.id) ? "Its HOME button light blinks. A left Joy-Con has none." : "This controller has no light to blink.";
        case Do::Show: return c_.show(SystemScreen(r.arg), r.id, text) ? "" : text;
        case Do::Games: openList(List::Games); return {};
        case Do::SetClock: {
            const std::time_t t = std::time(nullptr);
            std::tm tm {};
            localtime_r(&t, &tm);
            char now[32];
            std::strftime(now, sizeof now, "%Y-%m-%d %H:%M", &tm);
            int n[5];
            if (!c_.keyboard("Date and time: year-month-day hour:minute", now, 16, text)) return {};
            if (!parseClock(text, n)) return "Write it like 2026-12-31 18:30.";
            return c_.setClock(n[0], n[1], n[2], n[3], n[4]) ? "The clock is set." : kRefused;
        }
        case Do::TimeAreas: openList(List::Areas); return {};
        case Do::TimeArea:
            area_ = r.id;
            openList(List::Cities);
            return {};
        case Do::TimeCity:
            if (!c_.setTimeZone(r.id)) return kRefused;
            list_ = List::None;
            return "Saved. Open HolyLauncher again if its clock still shows the old time.";
        case Do::ConsoleName:
            if (!c_.keyboard("Name of this console", r.value, 20, text) || text.empty()) return {};
            return c_.setConsoleName(text) ? "" : kRefused;
        case Do::Languages: openList(List::Languages); return {};
        case Do::Regions: openList(List::Regions); return {};
        case Do::Language:
        case Do::Region:
            list_ = List::None;
            if (!r.confirm) return {};  // the one in use
            return (r.act == Do::Language ? c_.setLanguage(r.id) : c_.setRegion(r.id)) ? "Saved. It changes after a restart." : kRefused;
        case Do::Serial: serial_ = !serial_; return {};
    }
    return {};
}

bool ConsolePages::tick(uint64_t now) {
    if (working()) {  // one game a frame: the page stays smooth
        Game& g = games_[nextGame_++];
        AppSize s;
        g.known = true;
        if (c_.appSize(g.id, s)) g.console = s.console, g.sd = s.sd;
        if (nextGame_ % 8 && nextGame_ < games_.size()) return false;
        rebuild();
        return true;
    }
    // Things that change by themselves: the connection, devices, controllers.
    if (list_ != List::None || page_ == ConsolePage::Storage || page_ == ConsolePage::Time || now < refreshAt_) return false;
    const bool first = refreshAt_ == 0;
    refreshAt_ = now + 1500;
    if (first) return false;
    const auto before = rows_;
    rebuild();
    return !std::equal(before.begin(), before.end(), rows_.begin(), rows_.end(),
                       [](const ConsoleRow& a, const ConsoleRow& b) { return a.key == b.key && a.value == b.value; });
}

}  // namespace ltnx
