// The console settings pages, with a pretend console that remembers what it was asked.
#include <cstdio>
#include <map>
#include <deque>

#include "screens/console_pages.hpp"

using namespace ltnx;

static int g_failed = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #x); \
            ++g_failed; \
        } \
    } while (0)

namespace {

struct Fake final : ConsoleSettings {
    std::map<ConsoleValue, int> values;
    bool refuse = false, online = true, search = false;
    std::vector<SavedNetwork> nets {{"n1", "Home"}, {"n2", "Phone"}};
    std::string added, password, dns1, dns2, zone = "Europe/Amsterdam", language = "nl", clock;
    int mtu = 1400, sizesAsked = 0, languageSet = 0;
    std::deque<std::string> typed;  // answers for the keyboard; empty: cancelled

    bool get(ConsoleValue v, int& out) override {
        const auto it = values.find(v);
        if (it == values.end()) return false;
        out = it->second;
        return true;
    }
    bool set(ConsoleValue v, int value) override {
        if (refuse) return false;
        values[v] = value;
        return true;
    }
    bool network(NetworkDetails& n) override {
        n.connected = online, n.canEdit = true, n.autoDns = dns1.empty(), n.dns1 = dns1.empty() ? "10.0.0.1" : dns1, n.mtu = mtu, n.name = "Home", n.ip = "10.0.0.2";
        return true;
    }
    std::vector<SavedNetwork> savedNetworks() override { return nets; }
    bool forgetNetwork(const std::string& id) override { return std::erase_if(nets, [&](const auto& n) { return n.id == id; }) > 0; }
    bool addNetwork(const std::string& n, const std::string& p) override { return added = n, password = p, true; }
    bool setDns(const std::string& a, const std::string& b) override { return dns1 = a, dns2 = b, true; }
    bool setMtu(int m) override { return mtu = m, true; }
    bool hasBluetoothAudio() override { return true; }
    std::vector<AudioDevice> pairedAudio() override { return {{"a", "Headphones", false}}; }
    std::vector<AudioDevice> foundAudio() override { return {{"a", "Headphones", false}, {"b", "Speaker", false}}; }
    bool searchAudio(bool on) override { return search = on, true; }
    bool connectAudio(const std::string&, bool) override { return true; }
    bool removeAudio(const std::string&) override { return true; }
    std::vector<ConsolePad> pads() override { return {}; }
    bool blinkPad(const std::string&) override { return true; }
    StorageSpace consoleSpace() override { return {25, 100}; }
    StorageSpace sdSpace() override { return {}; }
    std::vector<NamedId> installedGames() override { return {{"1", ""}, {"2", ""}, {"3", ""}}; }
    bool appSize(const std::string& id, AppSize& s) override {
        ++sizesAsked;
        if (id == "1") s.console = 1'000'000;
        if (id == "2") s.sd = 3'000'000'000ULL;
        return id != "3";
    }
    std::vector<ConsoleUser> users() override { return {{"u", "Player"}}; }
    ConsoleFacts facts() override { return {"Switch", "SERIAL1", language, "2", zone}; }
    bool setConsoleName(const std::string&) override { return true; }
    std::vector<NamedId> languages() override { return {{"nl", "Nederlands"}, {"fr", "French"}}; }
    bool setLanguage(const std::string& id) override { return language = id, ++languageSet, true; }
    std::vector<NamedId> regions() override { return {{"2", "Europe"}}; }
    bool setRegion(const std::string&) override { return true; }
    std::vector<std::string> timeZones() override { return {"Asia/Tokyo", "Europe/Amsterdam", "Europe/London", "UTC"}; }
    bool setTimeZone(const std::string& n) override { return zone = n, true; }
    bool setClock(int y, int mo, int d, int h, int mi) override {
        char b[32];
        std::snprintf(b, sizeof b, "%d-%d-%d %d:%d", y, mo, d, h, mi);
        return clock = b, true;
    }
    bool has(SystemScreen) override { return true; }
    bool show(SystemScreen, const std::string&, std::string&) override { return true; }
    bool keyboard(const std::string&, const std::string&, size_t, std::string& out) override {
        if (typed.empty()) return false;
        out = typed.front();
        typed.pop_front();
        return true;
    }
};

int find(const ConsolePages& p, const std::string& key) {
    for (size_t i = 0; i < p.rows().size(); ++i)
        if (p.rows()[i].key == key) return int(i);
    return -1;
}
std::string press(ConsolePages& p, const std::string& key, int dir = 1) {
    const int i = find(p, key);
    if (i < 0) return "no row " + key;
    return p.press(size_t(i), dir);
}
std::string value(const ConsolePages& p, const std::string& key) {
    const int i = find(p, key);
    return i < 0 ? "no row" : p.rows()[size_t(i)].value;
}

void testValues() {
    Fake f;
    f.values = {{ConsoleValue::VolumeSpeaker, 14}, {ConsoleValue::TvSound, 0}, {ConsoleValue::MuteOnUnplug, 0}};
    ConsolePages p(f);
    p.open(ConsolePage::Sound);
    CHECK(p.rows().size() == 3);  // what the console does not offer is not there
    press(p, "Speaker volume");
    press(p, "Speaker volume");
    CHECK(f.values[ConsoleValue::VolumeSpeaker] == 15);  // stops at the top
    press(p, "TV sound", -1);
    CHECK(value(p, "TV sound") == "Mono");  // choices go round
    press(p, "TV sound", 1);
    CHECK(value(p, "TV sound") == "Automatic");
    press(p, "Mute when headphones are unplugged");
    CHECK(value(p, "Mute when headphones are unplugged") == "On");
    f.refuse = true;
    CHECK(!press(p, "TV sound").empty());
    CHECK(value(p, "TV sound") == "Automatic");
    f.values[ConsoleValue::TvSound] = 9;  // a value we do not know
    f.refuse = false;
    p.open(ConsolePage::Sound);
    press(p, "TV sound");
    CHECK(f.values[ConsoleValue::TvSound] == 0);
}

void testInternet() {
    Fake f;
    ConsolePages p(f);
    p.open(ConsolePage::Internet);
    press(p, "Saved: Home");
    CHECK(f.nets.size() == 2);  // asks first
    CHECK(value(p, "Saved: Home") == "Press again");
    press(p, "Saved: Phone");
    CHECK(f.nets.size() == 2);  // another row: asks again
    p.disarm();
    press(p, "Saved: Phone");
    CHECK(f.nets.size() == 2);
    press(p, "Saved: Phone");
    CHECK(f.nets.size() == 1 && f.nets[0].id == "n1");

    f.typed = {"Cafe", "short"};
    press(p, "Add a network by name");
    CHECK(f.added.empty());
    f.typed = {"Cafe", "longenough"};
    press(p, "Add a network by name");
    CHECK(f.added == "Cafe" && f.password == "longenough");
    f.typed = {"Open one", ""};
    press(p, "Add a network by name");
    CHECK(f.added == "Open one" && f.password.empty());
    f.added.clear();
    f.typed = {"Cafe"};  // cancelled at the password: not saved as an open network
    press(p, "Add a network by name");
    CHECK(f.added.empty());

    f.typed = {"1.1.1.300", ""};
    press(p, "DNS");
    CHECK(f.dns1.empty());
    f.typed = {"1.1.1.1", "8.8.8.8"};
    press(p, "DNS");
    CHECK(f.dns1 == "1.1.1.1" && f.dns2 == "8.8.8.8");
    press(p, "Back to automatic DNS");
    CHECK(f.dns1.empty() && find(p, "Back to automatic DNS") < 0);
    f.typed = {"99"};
    press(p, "MTU");
    CHECK(f.mtu == 1400);
    f.typed = {"1500"};
    press(p, "MTU");
    CHECK(f.mtu == 1500);
    CHECK(find(p, "Choose a network") < 0);
    f.online = false;
    CHECK(!p.tick(1));
    CHECK(p.tick(5000));  // it notices by itself
    CHECK(find(p, "Choose a network") >= 0 && find(p, "DNS") < 0);
}

void testBluetooth() {
    Fake f;
    f.values = {{ConsoleValue::Bluetooth, 1}};
    ConsolePages p(f);
    p.open(ConsolePage::Bluetooth);
    CHECK(find(p, "Speaker") < 0);
    press(p, "Find headphones or speakers");
    CHECK(f.search && find(p, "Speaker") >= 0);
    int same = 0;
    for (const auto& r : p.rows()) same += r.key == "Headphones";
    CHECK(same == 1);  // paired ones are not listed twice
    p.close();
    CHECK(!f.search);  // leaving the page ends the search
    f.values[ConsoleValue::Bluetooth] = 0;
    p.open(ConsolePage::Bluetooth);
    CHECK(p.rows().size() == 1);
}

void testLists() {
    Fake f;
    ConsolePages p(f);
    p.setNames({{"1", "Small"}, {"2", "Big"}});
    p.open(ConsolePage::Storage);
    CHECK(value(p, "Console").find("free of") != std::string::npos && find(p, "SD card") < 0);
    CHECK(p.rows()[0].used == 0.75f);
    press(p, "Games and apps by size");
    CHECK(p.working());
    for (int i = 0; i < 10; ++i) p.tick(uint64_t(i));
    CHECK(!p.working() && f.sizesAsked == 3);
    CHECK(p.rows()[0].key == "Big" && p.rows()[0].value == "SD card, 3.0 GB");
    CHECK(p.rows()[1].key == "Small" && p.rows()[2].key == "3");
    CHECK(p.back() && !p.back());

    p.open(ConsolePage::Time);
    press(p, "Time zone");
    CHECK(p.rows().size() == 3);  // Asia, Europe, Other
    press(p, "Europe");
    CHECK(p.rows().size() == 2);
    CHECK(p.back() && p.listTitle() == "Time zone");
    press(p, "Other");
    CHECK(p.rows().size() == 1);
    press(p, "UTC");
    CHECK(f.zone == "UTC" && p.listTitle().empty());

    p.open(ConsolePage::System);
    CHECK(value(p, "Serial number") == "Show");
    press(p, "Serial number");
    CHECK(value(p, "Serial number") == "SERIAL1");
    press(p, "Language");
    press(p, "French");
    CHECK(f.languageSet == 0);
    press(p, "French");
    CHECK(f.language == "fr" && f.languageSet == 1);
}

void testClock() {
    Fake f;
    f.values = {{ConsoleValue::InternetClock, 1}};
    ConsolePages p(f);
    p.open(ConsolePage::Time);
    CHECK(find(p, "Date and time") < 0);  // the internet sets it
    press(p, "Set the clock over the internet");
    f.typed = {"2026-02-29 10:00"};
    press(p, "Date and time");
    CHECK(f.clock.empty());
    f.typed = {"2028-02-29 23:59"};
    press(p, "Date and time");
    CHECK(f.clock == "2028-2-29 23:59");
    int n[5];
    CHECK(!parseClock("2026-12-31 24:00", n) && !parseClock("2026-12-31 10:00x", n) && !parseClock("", n) && !parseClock("2026-13-01 10:00", n));
    uint8_t a[4];
    CHECK(parseAddress("192.168.1.1", a) && a[0] == 192 && a[3] == 1);
    CHECK(!parseAddress("0.0.0.0", a) && !parseAddress("1.2.3", a) && !parseAddress("1.2.3.4.5", a) && !parseAddress("-1.2.3.4", a));
}

}  // namespace

int main() {
    testValues();
    testInternet();
    testBluetooth();
    testLists();
    testClock();
    if (g_failed) return std::fprintf(stderr, "%d checks failed\n", g_failed), 1;
    std::puts("console settings: all checks passed");
    return 0;
}
