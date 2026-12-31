// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The console settings pages, with a pretend console that remembers what it was asked.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <deque>

#include "core/joycon.hpp"
#include "core/clock.hpp"
#include "core/album_key.hpp"
#include "core/catalog.hpp"
#include "core/fs.hpp"
#include "core/http.hpp"
#include "core/time_sync.hpp"
#include "core/net_test.hpp"
#include "core/watch.hpp"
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
    int addedAs = -1;  // the authentication the search told
    bool addNetwork(const std::string& n, const std::string& p, const FoundNetwork* found) override { return added = n, password = p, addedAs = found ? found->authentication : 0, nets.push_back({"id-" + n, n}), !refuse; }
    std::string joined;
    Work join = Work::Busy;
    bool joinNetwork(const std::string& id) override { return joined = id, !refuse; }
    Work joining() override { return join; }
    bool scanBusy = false;
    std::vector<FoundNetwork> nearby;
    bool startScan() override { return !refuse && (scanBusy = true); }
    bool scanning() override { return scanBusy; }
    int left = 0, answers = 0;
    void leave() override { ++left, scanBusy = testBusy = false; }
    std::vector<FoundNetwork> foundNetworks() override { return nearby; }
    bool setDns(const std::string& a, const std::string& b) override { return dns1 = a, dns2 = b, true; }
    bool setMtu(int m) override { return mtu = m, true; }
    std::map<std::string, ProxySettings> proxies;  // by network; "": the one in use
    std::string proxyPassword;
    bool proxy(const std::string& id, ProxySettings& out) override { return out = proxies[id], true; }
    bool setProxy(const std::string& id, const std::string& h, int port) override { return proxies[id].address = h.empty() ? "" : h + ":" + std::to_string(port), true; }
    bool setProxyLogin(const std::string& id, const std::string& u, const std::string& w) override { return proxies[id].user = u, proxyPassword = w, !refuse; }
    int tests = 0;
    bool testBusy = false;
    int syncs = 0;
    void startTimeSync(bool) override { ++syncs; }
    bool timeKnown() override { return syncs > 0; }
    std::string timeSync(bool& busy) override { return busy = false, syncs ? "Done, the clock is right" : ""; }
    void startNetTest() override { ++tests, testBusy = true; }
    std::string netTest(bool& busy) override { return busy = testBusy, !tests ? "" : testBusy ? "Testing" : "Works"; }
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
    bool movable = true, pinRight = true;
    int pinAsked = 0;
    std::string did;  // the last thing that was done to a game
    Work move = Work::Busy, ask = Work::Busy;
    std::vector<SaveData> saveList {{"9", "Player", 5'000'000}};
    bool canMove(const std::string&, bool) override { return movable; }
    bool startMove(const std::string& id, bool toSd, std::string&) override { return did = "move " + id + (toSd ? " sd" : " console"), true; }
    Work moving(std::string&) override { return move; }
    bool isMoving() const override { return move == Work::Busy; }
    bool archiveGame(const std::string& id, std::string&) override { return did = "archive " + id, true; }
    bool deleteGame(const std::string& id, std::string& error) override { return did = "delete " + id, error = "No.", !refuse; }
    std::vector<SaveData> saves(const std::string&) override { return saveList; }
    bool deleteSave(const std::string& g, const std::string& id, std::string&) override { return did = "save " + g + " " + id, saveList.clear(), true; }
    bool askUpdate(const std::string& id, std::string&) override { return did = "update " + id, true; }
    Work updateAnswer(std::string& text) override { return ++answers, text = "Up to date", ask; }
    bool needsUpdate(const std::string& id) override { return id == "2"; }
    bool pauseDownload(const std::string& id, bool pause) override { return did = (pause ? "pause " : "go on ") + id, true; }
    bool userPlay(const std::string&, const std::string& game, uint64_t& minutes, uint64_t& last) override { return minutes = game == "2" ? 600 : 5, last = 0, game != "3"; }
    bool pinOn = false;
    bool checkPin() override { return ++pinAsked, !pinOn || pinRight; }
    std::vector<ConsoleUser> users() override { return {{"u", "Player"}}; }
    ConsoleFacts facts() override { return {"Switch", "SERIAL1", language, "2", zone, "1"}; }
    bool setConsoleName(const std::string&) override { return true; }
    std::vector<NamedId> languages() override { return {{"nl", "Nederlands"}, {"fr", "French"}}; }
    bool setLanguage(const std::string& id) override { return language = id, ++languageSet, true; }
    std::vector<NamedId> regions() override { return {{"2", "Europe"}}; }
    bool setRegion(const std::string&) override { return true; }
    std::vector<NamedId> keyboards() override { return {{"1", "English (US)"}, {"3", "English (UK)"}}; }
    bool setKeyboard(const std::string&) override { return true; }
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
    CHECK(value(p, "Saved networks") == "2" && find(p, "Home") < 0);
    press(p, "Saved networks");
    press(p, "Home");
    press(p, "Forget this network");
    CHECK(f.nets.size() == 2 && value(p, "Forget this network") == "Confirm");  // asks first
    p.back();
    press(p, "Phone");
    CHECK(p.listTitle() == "Phone");
    press(p, "Forget this network");
    CHECK(f.nets.size() == 2);  // another network: asks again
    p.disarm();
    press(p, "Forget this network");
    CHECK(f.nets.size() == 2);
    press(p, "Forget this network");
    CHECK(f.nets.size() == 1 && f.nets[0].id == "n1");
    CHECK(p.listTitle() == "Saved networks" && p.back() && value(p, "Saved networks") == "1");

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

void testGames() {
    Fake f;
    ConsolePages p(f);
    p.setNames({{"1", "First"}, {"2", "Second"}});
    p.open(ConsolePage::Storage);
    press(p, "Games and apps by size");
    press(p, "Second");
    CHECK(p.depth() == 2 && p.listTitle() == "Second");
    CHECK(value(p, "The app itself, on the SD card") == "3.0 GB");
    CHECK(find(p, "It needs an update to start") >= 0);
    CHECK(find(p, "Move it to the SD card") < 0);  // it is there
    press(p, "Move it to the console");
    CHECK(f.did.empty());  // asks first
    press(p, "Move it to the console");
    CHECK(f.did == "move 2 console");
    CHECK(find(p, "Delete it (keeps the save data)") < 0);  // nothing else while it moves
    CHECK(!p.tick(1));
    f.move = ConsoleSettings::Work::Done;
    CHECK(p.tick(2));
    std::string note;
    CHECK(p.takeNote(note) && note == "Moved." && !p.takeNote(note));
    CHECK(p.takeChanged() && !p.takeChanged());

    // Deleting has a page of its own, with "Keep it" first.
    f.did.clear();
    press(p, "Delete it (keeps the save data)");
    CHECK(p.depth() == 3 && f.did.empty());
    size_t first = 0;
    while (p.rows()[first].kind == ConsoleRow::Kind::Info) ++first;
    CHECK(p.rows()[first].key == "Keep it");
    press(p, "Keep it");
    CHECK(p.depth() == 2 && f.did.empty());
    press(p, "Save data: Player");
    CHECK(p.listTitle() == "Delete this save data?");
    press(p, "Delete it");
    CHECK(f.did == "save 2 9" && p.depth() == 2 && find(p, "Save data: Player") < 0);
    press(p, "Archive it (keeps the icon and the save data)");
    press(p, "Archive it");
    CHECK(f.did == "archive 2" && p.depth() == 2 && p.takeChanged());
    f.refuse = true;
    press(p, "Delete it (keeps the save data)");
    CHECK(press(p, "Delete it") == "No." && p.depth() == 2 && !p.takeChanged());
    f.refuse = false;
    // With parental controls on, only with the PIN.
    f.pinOn = true, f.pinRight = false, f.did.clear();
    press(p, "Delete it (keeps the save data)");
    press(p, "Delete it");
    CHECK(f.did.empty());
    f.pinRight = true;
    press(p, "Delete it");
    CHECK(f.did == "delete 2" && p.depth() == 1 && find(p, "Second") < 0 && find(p, "First") >= 0);

    // Straight to a game, as from its options. Updates and downloads.
    p.open(ConsolePage::Storage);
    p.openGame("1");
    CHECK(p.depth() == 1);
    press(p, "Look for an update");
    press(p, "Look for an update");
    CHECK(f.did == "update 1" && value(p, "Look for an update").starts_with("Asking"));
    f.answers = 0;
    p.follow();  // another screen is open: still busy, so asked again later
    CHECK(f.answers == 1);
    p.follow();
    CHECK(f.answers == 2);
    f.ask = ConsoleSettings::Work::Done;
    p.follow();
    p.follow();
    CHECK(f.answers == 3);  // told once
    f.ask = ConsoleSettings::Work::Busy;
    p.open(ConsolePage::Storage);
    p.openGame("1");
    press(p, "Look for an update");
    press(p, "Look for an update");
    f.ask = ConsoleSettings::Work::Done;
    CHECK(p.tick(3) && p.takeNote(note) && note == "Up to date");
    p.open(ConsolePage::Storage);
    p.setNames({{"0000000000000001", "First"}});
    p.setDownloads({{1, 43, 100, GameDownload::State::Running}});
    CHECK(value(p, "First") == "Downloading, 43%");
    press(p, "First");
    press(p, "Downloading, 43%");
    CHECK(f.did == "pause 0000000000000001");
    p.setDownloads({{1, 43, 100, GameDownload::State::Paused}});
    press(p, "Download paused at 43%");
    CHECK(f.did == "go on 0000000000000001");
    CHECK(p.back() && p.depth() == 0 && !p.back());
}

void testFolder() {
    const std::vector<std::string> all = {"Hollow-Knight-nx", "gta5", "bo3", "tico", "HeliumNX", "luigismansion3"};
    CHECK(folderNamedAfter("Hollow Knight", all) == "Hollow-Knight-nx");
    CHECK(folderNamedAfter("Grand Theft Auto V", all) == "gta5" && folderNamedAfter("Grand Theft Auto V", {"gta5", "GTAV_nx"}) == "GTAV_nx");
    CHECK(folderNamedAfter("Grand Theft Auto IV", all).empty() && folderNamedAfter("Black Ops III", all).empty());  // bo3: too short to be sure
    CHECK(folderNamedAfter("Luigi's Mansion 3", all) == "luigismansion3" && folderNamedAfter("Helium", all) == "HeliumNX");
    CHECK(folderNamedAfter("", all).empty() && folderNamedAfter("\xE9\x85\x92", all).empty() && folderNamedAfter("Hollow", all).empty());

    char tmp[] = "/tmp/ltnx-folder-XXXXXX";
    const std::string root = mkdtemp(tmp), before = fs::root();
    fs::setRoot(root);
    for (const char* d : {"/switch", "/switch/bo3", "/switch/bo3/data", "/GTAV", "/atmosphere", "/atmosphere/contents", "/atmosphere/contents/1", "/atmosphere/contents/1/romfs", "/atmosphere/contents/2"}) mkdir((root + d).c_str(), 0755);
    const auto put = [&](const char* path, size_t size) {
        FILE* out = std::fopen((root + path).c_str(), "wb");
        CHECK(out && std::fwrite(std::string(size, 'x').data(), 1, size, out) == size);
        if (out) std::fclose(out);
    };
    put("/switch/bo3/bo3.nro", 1000), put("/switch/bo3/data/big", 3'000'000), put("/GTAV/a.rpf", 2'000'000), put("/atmosphere/contents/1/romfs/b.rpf", 7'000'000);
    {
        Fake f;
        ConsolePages p(f);
        const auto wait = [&] {
            for (int i = 0; i < 500 && p.looking(); ++i) p.tick(0), usleep(5000);
            CHECK(!p.looking());
        };
        p.setNames({{"1", "Grand Theft Auto V"}, {"2", "Black Ops III"}, {"3", "Nothing Like It"}});
        p.setFolders({{"2", "/switch/bo3"}});
        p.open(ConsolePage::Storage);
        p.openGame("1");
        CHECK(value(p, "Files outside the app").starts_with("Looking"));
        wait();
        CHECK(value(p, "Folder with its name: /GTAV") == "2 MB" && value(p, "Its files or mods in /atmosphere/contents") == "7 MB" && find(p, "Files outside the app") < 0);
        press(p, "Delete it (keeps the save data)");
        CHECK(find(p, "/GTAV stays on the SD card.") >= 0 && find(p, "/atmosphere/contents/1 stays on the SD card.") >= 0);
        p.open(ConsolePage::Storage);
        p.openGame("1");
        p.openGame("2");  // while the first still looks
        wait();
        CHECK(value(p, "Its folder: /switch/bo3") == "3 MB" && find(p, "Folder with its name: /GTAV") < 0 && find(p, "Its files or mods in /atmosphere/contents") < 0);
        p.openGame("3");
        CHECK(find(p, "Its folder: /switch/bo3") < 0);
        wait();
        for (const auto& r : p.rows()) CHECK(r.key.find("older") == std::string::npos && r.key.find("outside") == std::string::npos);
        p.openGame("2");  // closed, and gone, in the middle of it
        p.close();
    }
    fs::setRoot(before);
    CHECK(std::system(("rm -r '" + root + "'").c_str()) == 0);
}

void testMore() {
    Fake f;
    f.values = {{ConsoleValue::Wifi, 1}, {ConsoleValue::Bluetooth, 0}, {ConsoleValue::Nfc, 1}, {ConsoleValue::HeadphoneLimit, 1}};
    ConsolePages p(f);
    p.open(ConsolePage::Internet);
    CHECK(value(p, "Airplane mode") == "Off");
    press(p, "Airplane mode");
    CHECK(f.values[ConsoleValue::Wifi] == 1);  // asks first
    press(p, "Airplane mode");
    CHECK(!f.values[ConsoleValue::Wifi] && !f.values[ConsoleValue::Nfc] && value(p, "Airplane mode") == "On");
    press(p, "Airplane mode");
    CHECK(f.values[ConsoleValue::Wifi] && f.values[ConsoleValue::Nfc] && !f.values[ConsoleValue::Bluetooth]);  // only what was on
    CHECK(value(p, "Connection test") == "Start");
    press(p, "Connection test");
    CHECK(value(p, "Connection test") == "Testing");
    f.testBusy = false;
    CHECK(p.tick(1) && value(p, "Connection test") == "Works");
    // Networks nearby.
    f.values[ConsoleValue::Wifi] = 1;
    p.open(ConsolePage::Internet);
    CHECK(value(p, "Networks nearby") == "Search");
    f.refuse = true;
    CHECK(!press(p, "Networks nearby").empty() && value(p, "Networks nearby") == "Search");
    f.refuse = false;
    press(p, "Networks nearby");
    CHECK(value(p, "Networks nearby").starts_with("Searching") && !p.tick(2));
    f.nearby = {{"Home", 3, false, true, 6, 4}, {"Phone", 2, false, true, 6, 4}, {"Shop", 2, false, true, 7, 5}, {"Cafe", 1, true, true, 1, 1}, {"Work", 0, false, false, 3, 4}};
    f.scanBusy = false;
    CHECK(p.tick(3) && value(p, "Networks nearby") == "Search again");
    CHECK(value(p, "  Home") == "Connected" && value(p, "  Phone") == "Good signal, saved" && value(p, "  Shop") == "Good signal, password");
    CHECK(value(p, "  Cafe") == "Weak signal, no password" && value(p, "  Work") == "Very weak signal, not for the Switch");
    f.added.clear();
    for (const char* no : {"  Home", "  Work"}) CHECK(!press(p, no).empty() && f.added.empty());
    f.typed = {};
    CHECK(press(p, "  Shop").empty() && f.added.empty());  // cancelled
    f.typed = {"short"};
    CHECK(!press(p, "  Shop").empty() && f.added.empty());
    f.typed = {"long enough"};
    CHECK(press(p, "  Shop").starts_with("Connecting") && f.added == "Shop" && f.password == "long enough" && f.addedAs == 7 && f.joined == "id-Shop");
    CHECK(value(p, "  Shop").starts_with("Connecting") && !p.tick(3));
    f.added.clear();
    CHECK(!press(p, "  Cafe").empty() && f.added.empty());  // one at a time
    f.join = ConsoleSettings::Work::Failed;
    CHECK(p.tick(3) && p.note().starts_with("Shop did not work") && value(p, "  Shop") == "Good signal, saved");
    f.join = ConsoleSettings::Work::Busy;
    press(p, "  Cafe");
    CHECK(f.added == "Cafe" && f.password.empty() && f.addedAs == 1);
    f.join = ConsoleSettings::Work::Done;
    CHECK(p.tick(3) && p.note() == "Connected to Cafe.");
    f.added.clear();
    CHECK(press(p, "  Phone").starts_with("Connecting") && f.added.empty() && f.joined == "n2");  // saved before
    p.tick(3);
    f.nets = {{"n1", "Home"}, {"n2", "Phone"}};
    f.nearby.clear();
    press(p, "Networks nearby");
    f.left = 0;
    p.close();  // left while it searches
    CHECK(f.left == 1 && !f.scanBusy);
    p.open(ConsolePage::Internet);
    CHECK(!p.tick(4) && value(p, "Networks nearby") == "Search");
    f.values[ConsoleValue::Wifi] = 0;
    p.open(ConsolePage::Internet);
    CHECK(value(p, "Networks nearby") == "no row");
    f.scanBusy = false;
    {
        std::vector<uint8_t> raw(6 * kScanEntrySize);
        auto entry = [&](size_t i, const std::string& name, uint8_t bars, uint8_t auth, uint8_t can) {
            uint8_t* e = raw.data() + i * kScanEntrySize;
            e[0] = uint8_t(name.size());
            std::copy(name.begin(), name.end(), e + 1);
            e[44] = bars, e[48] = auth, e[49] = 4, e[51] = can;
        };
        entry(0, "Far", 1, 6, 1), entry(1, "Near", 2, 6, 1), entry(2, "Near", 3, 6, 1), entry(3, std::string(4, '\0'), 3, 6, 1), entry(4, std::string(32, 'x'), 9, 1, 0);
        raw[5 * kScanEntrySize] = 200;  // not a length
        const auto l = parseWifiScan(raw.data(), 6);
        CHECK(l.size() == 3 && l[0].name == "Near" && l[0].bars == 3 && !l[0].open && l[0].authentication == 6 && l[0].encryption == 4);
        CHECK(l[1].name == "Far" && l[2].name == std::string(32, 'x') && l[2].bars == 3 && l[2].open && !l[2].usable);
        CHECK(parseWifiScan(nullptr, 0).empty());
    }
    f.values.erase(ConsoleValue::Wifi);
    p.open(ConsolePage::Internet);
    f.typed = {"10.0.0.7:8080"};
    press(p, "Proxy");
    CHECK(f.proxies[""].address == "10.0.0.7:8080" && value(p, "Proxy") == "10.0.0.7:8080");
    for (const char* bad : {"10.0.0.7", ":80", "a:0", "a:70000", "a b:80"}) {
        f.typed = {bad};
        CHECK(!press(p, "Proxy").empty() && f.proxies[""].address == "10.0.0.7:8080");
    }
    f.typed = {""};
    press(p, "Proxy");
    CHECK(f.proxies[""].address.empty() && value(p, "Proxy") == "Off");
    CHECK(value(p, "Proxy login") == "Set the proxy first" && press(p, "Proxy login").starts_with("Set the proxy above"));

    // A saved network has its own page, also without a connection.
    f.online = false;
    p.open(ConsolePage::Internet);
    CHECK(find(p, "Proxy") < 0);
    press(p, "Saved networks");
    press(p, "Phone");
    CHECK(p.listTitle() == "Phone" && p.depth() == 2 && value(p, "Proxy login") == "Set the proxy first");
    f.typed = {"proxy.home:3128"};
    press(p, "Proxy");
    CHECK(f.proxies["n2"].address == "proxy.home:3128" && f.proxies[""].address.empty() && value(p, "Proxy login") == "None");
    f.typed = {"joe", "secret"};
    CHECK(press(p, "Proxy login").starts_with("Saved") && f.proxyPassword == "secret" && value(p, "Proxy login") == "joe");
    f.typed = {std::string(32, 'x'), "other"};
    CHECK(press(p, "Proxy login").starts_with("The console takes") && f.proxies["n2"].user == "joe" && f.proxyPassword == "secret");
    f.typed = {""};
    press(p, "Proxy login");
    CHECK(f.proxies["n2"].user.empty() && f.proxyPassword.empty() && value(p, "Proxy login") == "None");
    p.back(), p.back();
    f.online = true;

    f.pinOn = true, f.pinRight = false;
    p.open(ConsolePage::Sound);
    press(p, "Limit the headphone volume");
    CHECK(f.values[ConsoleValue::HeadphoneLimit] == 1);
    p.open(ConsolePage::Users);
    CHECK(find(p, "Parental controls") < 0);  // no page for them: that is up to the console
    // One row per person; the rest is on that person's own page.
    CHECK(value(p, "Player") == "Open" && find(p, "Play activity") < 0);
    press(p, "Player");
    CHECK(p.listTitle() == "Player");
    press(p, "Play activity");
    CHECK(p.depth() == 2 && p.listTitle() == "Play activity: Player" && p.rows().size() == 2 && p.rows()[0].value == "10 h");
    CHECK(p.back() && p.listTitle() == "Player" && p.back() && p.listTitle().empty() && !p.back());
    p.open(ConsolePage::System);
    CHECK(value(p, "USB keyboard") == "English (US)");
}

std::vector<Notice::Kind> kinds(const std::vector<Notice>& n) {
    std::vector<Notice::Kind> k;
    for (const auto& x : n) k.push_back(x.kind);
    return k;
}

void testWatch() {
    using K = Notice::Kind;
    using V = std::vector<K>;
    Watcher w;
    const auto name = [](uint64_t id) { return id == 7 ? std::string("Seven") : std::string(); };
    SystemStatus s;
    s.hasSd = true, s.battery = 60, s.pads = {"Pro Controller", "Joy-Con (L)"}, s.card = 0, s.consoleUpdate = 0;
    CHECK(w.look(s, 0, name).empty());
    s.battery = 15;
    CHECK(kinds(w.look(s, 1, name)) == V {K::Battery});
    s.battery = 14;
    CHECK(w.look(s, 2, name).empty());  // told once
    s.battery = 5;
    CHECK(kinds(w.look(s, 3, name)) == V {K::Battery});
    s.charging = true;
    CHECK(w.look(s, 4, name).empty());
    s.charging = false;
    CHECK(kinds(w.look(s, 5, name)) == V {K::Battery});  // unplugged again

    s.pads = {"Joy-Con (L)"};
    CHECK(w.look(s, 1000, name).empty() && w.tick(2000).empty() && w.wakeMs(2000) == 5000);
    s.pads = {"Joy-Con (L)", "Pro Controller"};
    CHECK(w.look(s, 3000, name).empty() && w.tick(60000).empty());  // back in time
    s.pads = {"Joy-Con (L)"};
    w.look(s, 70000, name);
    const auto gone = w.tick(76000);
    CHECK(kinds(gone) == V {K::PadGone} && gone[0].title == "Pro Controller is disconnected" && w.tick(90000).empty() && w.wakeMs(90000) == -1);
    s.pads = {"Joy-Con (L)", "Pro Controller"};
    w.look(s, 91000, name);
    w.settle(92000);  // asleep: they all go, and come back when they are used
    s.pads = {};
    w.look(s, 93000, name);
    CHECK(w.tick(111000).empty());
    w.look(s, 113000, name);
    CHECK(w.tick(200000).empty());

    s.card = 1, s.cardApps = {7};
    const auto in = w.look(s, 200001, name);
    CHECK(kinds(in) == V {K::CardIn} && in[0].title == "Seven" && w.cardChanged() && !w.cardChanged());
    s.card = 0, s.cardApps.clear();
    CHECK(kinds(w.look(s, 200002, name)) == V {K::CardOut});

    s.downloads = {{7, 1, 10, GameDownload::State::Running}, {8, 1, 10, GameDownload::State::Running}};
    CHECK(w.look(s, 200003, name).empty());
    s.downloads[1].state = GameDownload::State::NoSpace;
    CHECK(kinds(w.look(s, 200004, name)) == V {K::DownloadFailed});
    s.downloads = {{8, 1, 10, GameDownload::State::NoSpace}};
    const auto done = w.look(s, 200005, name);
    CHECK(kinds(done) == V {K::Downloaded} && done[0].title == "Seven");

    s.consoleUpdate = 2;
    CHECK(kinds(w.look(s, 200006, name)) == V {K::ConsoleUpdate} && w.look(s, 200007, name).empty());
    s.hasSd = false;
    CHECK(kinds(w.look(s, 200008, name)) == V {K::SdOut} && w.look(s, 200009, name).empty());

    uint8_t view[0x50] = {};
    GameDownload d;
    CHECK(!parseDownload(view, d));  // a game with nothing to download
    view[0] = 7, view[0x10] = 43, view[0x18] = 100;
    CHECK(parseDownload(view, d) && d.appId == 7 && downloadText(d) == "Downloading, 43%");
    view[0x24] = 1;
    CHECK(parseDownload(view, d) && downloadText(d) == "Download paused at 43%");
    view[0x24] = 4;
    CHECK(!parseDownload(view, d));
    view[0x24] = 0, view[0x10] = 100;
    CHECK(!parseDownload(view, d));

    CHECK(albumButton("") == "R" && albumButton("; program_id_0=010000000000100D\n; override_key_0=!L\n") == "R");
    CHECK(albumButton("[hbl_config]\r\nprogram_id_0 = 010000000000100D\r\noverride_key_0 = !L\r\n") == "L");
    CHECK(albumButton("[hbl_config]\noverride_key=!zr") == "ZR" && albumButton("[default_config]\noverride_key=!L\n") == "R");
    CHECK(albumButton("[hbl_config]\noverride_key_0=R\n").empty());  // the homebrew menu needs the button
    CHECK(albumButton("[hbl_config]\nprogram_id=0100000000001013\n").empty());  // another applet gives it
    CHECK(albumButton("[hbl_config]\nprogram_id_0=0100000000001013\nprogram_id_3=010000000000100d\noverride_key_3=!X") == "X");

    const signed char none[3] = {-1, -1, -1}, teen[3] = {-1, 12, 13};
    CHECK(needsPin(18, none, 3) && !needsPin(13, teen, 3) && needsPin(12, teen, 3));
    CHECK(netTestText(true, 120, 4'250'000, 1000) == "Works: 34 Mbit/s, answers in 120 ms");
    CHECK(netTestText(false, 0, 0, 900) == "No answer from the internet");
    CHECK(netTestText(true, 80, 0, 0) == "Works: answers in 80 ms");
    {
        NetTest net;
        net.start({});
        while (net.text().starts_with("Testing")) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        CHECK(net.text() == "No answer from the internet");
        ++clockJumps();
        CHECK(net.text().empty());  // the clock was set since
        net.start({});
        net.cancel();
        while (net.busy()) net.text(), std::this_thread::sleep_for(std::chrono::milliseconds(5));
        CHECK(net.text().empty());  // left before it was done: no result, and it can start again
        constexpr uint64_t mark = 0x0123456789ABCDEF, seconds = 1'798'383'118 + 2'208'988'800;
        const NtpPacket question = ntpQuestion(mark);
        CHECK(question[0] == 0x23 && question[40] == 0x01 && question[47] == 0xEF);
        NtpPacket answer {};
        answer[0] = 0x24, answer[1] = 3;
        for (size_t i = 0; i < 8; ++i) answer[24 + i] = question[40 + i];
        for (size_t i = 0; i < 4; ++i) answer[40 + i] = uint8_t(seconds >> (24 - 8 * i));
        CHECK(ntpTime(answer, 48, mark) == 1'798'383'118);
        CHECK(ntpTime(answer, 47, mark) == 0 && ntpTime(answer, 48, mark + 1) == 0);  // too short, not for us
        NtpPacket bad = answer;
        bad[1] = 0;
        CHECK(ntpTime(bad, 48, mark) == 0);  // "leave me alone"
        bad = answer, bad[0] = 0xE4;
        CHECK(ntpTime(bad, 48, mark) == 0);  // its own clock is not right
        bad = answer, bad[0] = 0x23;
        CHECK(ntpTime(bad, 48, mark) == 0);  // our own question back
        bad = answer, bad[40] = bad[41] = bad[42] = 0, bad[43] = 1;
        CHECK(ntpTime(bad, 48, mark) == 2'085'978'497);  // the count started again in February 2036
    }
    CHECK(http::noAnswerText(false, 1768260397, "No answer from the internet") == "No answer from the internet");
    const std::string wrongDate = http::noAnswerText(true, 1768260397, "No answer from the internet");  // a clock 11 months behind
    CHECK(wrongDate.find("2026-01-1") != std::string::npos && wrongDate.find("Date and time") != std::string::npos);
}

}  // namespace

// One Joy-Con sideways: what is on top is up, and no button does two things.
static void testJoyCon() {
    using namespace ltnx::joycon;
    CHECK(sideways(kLRight, true) == kLUp && sideways(kLDown, true) == kLRight && sideways(kDown, true) == kA && sideways(kLeft, true) == kB && sideways(kRight, true) == kX && sideways(kUp, true) == kY);
    CHECK(sideways(kRLeft, false) == kLUp && sideways(kRUp, false) == kLRight && sideways(kX, false) == kA && sideways(kA, false) == kB && sideways(kY, false) == kX && sideways(kB, false) == kY);
    CHECK(sideways(kLeftSL | kLeftSR, true) == (kL | kR) && sideways(kRightSL | kRightSR, false) == (kL | kR) && sideways(kMinus, true) == kPlus && sideways(kPlus, false) == kPlus);
    for (const bool left : {true, false}) {
        uint64_t seen = 0;
        for (int n = 0; n < 28; ++n) {
            const uint64_t to = sideways(bit(n), left);
            CHECK(!(seen & to));
            seen |= to;
        }
        CHECK(seen == (kA | kB | kX | kY | kL | kR | kZL | kZR | kPlus | kMinus | kLLeft | kLUp | kLRight | kLDown));
    }
}

int main() {
    testJoyCon();
    testGames();
    testFolder();
    testMore();
    testWatch();
    testValues();
    testInternet();
    testBluetooth();
    testLists();
    testClock();
    if (g_failed) return std::fprintf(stderr, "%d checks failed\n", g_failed), 1;
    std::puts("console settings: all checks passed");
    return 0;
}
