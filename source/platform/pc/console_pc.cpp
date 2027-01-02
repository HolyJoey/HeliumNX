// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Made-up console settings for the PC build. LTNX_NO_SYSTEM: the console offers nothing.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <fstream>

#include "core/log.hpp"
#include "core/net_test.hpp"
#include "core/time_sync.hpp"
#include "platform/platform.hpp"

namespace ltnx {
std::set<uint64_t> g_deletedGames;  // left out of the made-up games from now on
namespace {

class PcConsole final : public ConsoleSettings {
public:
    PcConsole() {
        values_.fill(1);
        at(ConsoleValue::TvResolution) = at(ConsoleValue::TvRange) = at(ConsoleValue::TvSound) = 0;
        at(ConsoleValue::SleepHandheld) = 3;
        at(ConsoleValue::SleepDocked) = 0;
        at(ConsoleValue::SleepMedia) = at(ConsoleValue::TouchStylus) = 0;
        at(ConsoleValue::VolumeSpeaker) = 7, at(ConsoleValue::VolumeHeadphone) = 5, at(ConsoleValue::VolumeTv) = 15;
        at(ConsoleValue::VolumeBluetooth) = 6;
        if (const char* lang = std::getenv("LTNX_LANG"); lang && *lang) facts_.language = lang;
    }
    bool get(ConsoleValue v, int& out) override {
        if (none()) return false;
        bool on = false;
        float f = 0;
        if (v == ConsoleValue::Wifi) return platform().getWifi(on) && (out = on, true);
        if (v == ConsoleValue::Bluetooth) return platform().getBluetooth(on) && (out = on, true);
        if (v == ConsoleValue::Brightness) return platform().getBrightness(f) && (out = int(std::lround(f * 20)), true);
        out = at(v);
        return true;
    }
    bool set(ConsoleValue v, int value) override {
        if (none()) return false;
        LOG("PC: console value %d = %d", int(v), value);
        if (v == ConsoleValue::Wifi) return platform().setWifi(value != 0);
        if (v == ConsoleValue::Bluetooth) return platform().setBluetooth(value != 0);
        if (v == ConsoleValue::Brightness) return platform().setBrightness(float(value) / 20);
        at(v) = value;
        return true;
    }
    bool network(NetworkDetails& n) override {
        if (none()) return false;
        bool wifi = false;
        platform().getWifi(wifi);
        n.connected = wifi;
        if (!wifi) return true;
        n.bars = 3, n.name = "Home network", n.ip = "192.168.1.42", n.mask = "255.255.255.0", n.gateway = "192.168.1.1";
        n.autoDns = dns1_.empty();
        n.dns1 = n.autoDns ? "192.168.1.1" : dns1_, n.dns2 = dns2_;
        n.canEdit = true, n.mtu = mtu_;
        return true;
    }
    std::vector<SavedNetwork> savedNetworks() override { return none() ? std::vector<SavedNetwork> {} : networks_; }
    bool forgetNetwork(const std::string& id) override { return std::erase_if(networks_, [&](const auto& n) { return n.id == id; }) > 0; }
    bool addNetwork(const std::string& name, const std::string&, const FoundNetwork*) override {
        networks_.push_back({name, name});
        return true;
    }
    bool joinNetwork(const std::string& id) override {
        LOG("PC: join %s", id.c_str());
        joinUntil_ = platform().nowMs() + 2000;
        return true;
    }
    Work joining() override {
        if (!joinUntil_) return Work::None;
        if (platform().nowMs() < joinUntil_) return Work::Busy;
        joinUntil_ = 0;
        return Work::Done;
    }
    bool startScan() override {
        scanUntil_ = platform().nowMs() + 1500;
        return !none();
    }
    void leave() override {
        if (scanning()) LOG("PC: Wi-Fi search stopped");
        scanUntil_ = 0;
        test_.cancel();
    }
    bool scanning() override { return platform().nowMs() < scanUntil_; }
    std::vector<FoundNetwork> foundNetworks() override {
        std::vector<FoundNetwork> l {{"Home", 3}, {"Upstairs", 2}, {"Library guests", 1, true}, {"Office", 1, false, false}};
        if (!networks_.empty()) l[0].name = networks_[0].name;
        return l;
    }
    bool setDns(const std::string& a, const std::string& b) override {
        dns1_ = a, dns2_ = b;
        return true;
    }
    bool setMtu(int mtu) override {
        mtu_ = mtu;
        return true;
    }
    bool proxy(const std::string& network, ProxySettings& out) override {
        out = proxies_[network.empty() ? "n1" : network];  // n1: the network in use
        return true;
    }
    bool setProxy(const std::string& network, const std::string& server, int port) override {
        proxies_[network.empty() ? "n1" : network].address = server.empty() ? "" : server + ":" + std::to_string(port);
        return true;
    }
    bool setProxyLogin(const std::string& network, const std::string& user, const std::string&) override {
        proxies_[network.empty() ? "n1" : network].user = user;
        return true;
    }
    void startNetTest() override { test_.start({}); }
    std::string netTest(bool& busy) override {
        std::string s = test_.text();
        busy = test_.busy();
        return s;
    }
    bool hasBluetoothAudio() override { return !none(); }
    std::vector<AudioDevice> pairedAudio() override { return paired_; }
    std::vector<AudioDevice> foundAudio() override { return {{"b", "Kitchen speaker", false}, {"c", "Travel earbuds", false}}; }
    bool searchAudio(bool on) override {
        LOG("PC: bluetooth search %s", on ? "on" : "off");
        return true;
    }
    bool connectAudio(const std::string& id, bool on) override {
        for (auto& d : paired_)
            if (d.id == id) return d.connected = on, true;
        for (auto d : foundAudio())
            if (d.id == id) return d.connected = true, paired_.push_back(d), true;
        return false;
    }
    bool removeAudio(const std::string& id) override { return std::erase_if(paired_, [&](const auto& d) { return d.id == id; }) > 0; }
    std::vector<ConsolePad> pads() override {
        if (none()) return {};
        return {{"1", "Joy-Con (L)", "attached"}, {"2", "Joy-Con (R)", "attached"}, {"3", "Pro Controller", "Bluetooth"}};
    }
    bool blinkPad(const std::string& id) override { return id != "1"; }
    StorageSpace consoleSpace() override { return none() ? StorageSpace {} : StorageSpace {9'300'000'000ULL, 26'800'000'000ULL}; }
    StorageSpace sdSpace() override { return none() ? StorageSpace {} : StorageSpace {211'000'000'000ULL, 512'000'000'000ULL}; }
    std::vector<NamedId> installedGames() override {
        if (const char* list = std::getenv("LTNX_GAMES")) {  // the same games as on the home screen
            std::vector<NamedId> out;
            std::ifstream f(list);
            for (std::string line; std::getline(f, line);) {
                const size_t a = line.find('|');
                if (a != std::string::npos) out.push_back({line.substr(0, a), line.substr(a + 1, line.find('|', a + 1) - a - 1)});
            }
            if (!out.empty()) return out;
        }
        return {{"0100000000010000", "Example Game"}, {"01000000000A0000", "Another Game"}, {"01000000000B0000", "Third Game"}, {"01000000000C0000", "Card Game"}};
    }
    bool appSize(const std::string& id, AppSize& s) override {
        if (id == "0100000000010000") s = {5'700'000'000ULL, 0};
        else if (id == "01000000000A0000") s = {300'000'000ULL, 13'400'000'000ULL};
        else if (id == "01000000000B0000") s = {0, 820'000'000ULL};
        else if (const char* list = std::getenv("LTNX_GAMES")) {  // the fifth field
            std::ifstream f(list);
            for (std::string line; std::getline(f, line);)
                if (line.starts_with(id) && std::count(line.begin(), line.end(), '|') == 4) return s.sd = uint64_t(std::atof(line.c_str() + line.rfind('|') + 1) * 1e9), s.sd > 0;
            return false;
        }
        else return false;
        return true;
    }
    // Moves take three seconds. Deleted games are only gone from this list.
    bool canMove(const std::string&, bool) override { return !none(); }
    bool startMove(const std::string& id, bool toSd, std::string&) override {
        LOG("PC: moving %s to the %s", id.c_str(), toSd ? "SD card" : "console");
        moveUntil_ = platform().nowMs() + 3000;
        return true;
    }
    Work moving(std::string&) override {
        if (!moveUntil_) return Work::None;
        if (isMoving()) return Work::Busy;
        moveUntil_ = 0;
        return Work::Done;
    }
    bool isMoving() const override { return moveUntil_ && platform().nowMs() < moveUntil_; }
    bool archiveGame(const std::string& id, std::string&) override {
        LOG("PC: archive %s", id.c_str());
        return true;
    }
    bool deleteGame(const std::string& id, std::string&) override {
        LOG("PC: delete %s", id.c_str());
        g_deletedGames.insert(std::strtoull(id.c_str(), nullptr, 16));
        return true;
    }
    std::vector<SaveData> saves(const std::string&) override { return none() ? std::vector<SaveData> {} : saves_; }
    bool deleteSave(const std::string&, const std::string& id, std::string&) override { return std::erase_if(saves_, [&](const auto& s) { return s.id == id; }) > 0; }
    bool askUpdate(const std::string& id, std::string&) override {
        LOG("PC: ask for an update of %s", id.c_str());
        askUntil_ = platform().nowMs() + 1500;
        return true;
    }
    Work updateAnswer(std::string& text) override {
        if (platform().nowMs() < askUntil_) return Work::Busy;
        text = "It is up to date.";
        return Work::Done;
    }
    bool needsUpdate(const std::string&) override { return false; }
    bool pauseDownload(const std::string&, bool) override { return true; }
    bool userPlay(const std::string& user, const std::string& game, uint64_t& minutes, uint64_t& last) override {
        const auto n = std::strtoull(game.c_str(), nullptr, 16) >> 13;
        if (none() || (n + user.back()) % 3 == 0) return false;
        minutes = n * 7919 % 4000, last = uint64_t(std::time(nullptr)) - n * 31 % 30 * 86400;
        return true;
    }
    bool checkPin() override { return true; }
    std::vector<ConsoleUser> users() override { return none() ? std::vector<ConsoleUser> {} : std::vector<ConsoleUser> {{"u1", "Player"}, {"u2", "Guest"}}; }
    ConsoleFacts facts() override { return none() ? ConsoleFacts {} : facts_; }
    bool setConsoleName(const std::string& n) override { return facts_.name = n, true; }
    std::vector<NamedId> languages() override { return {{"en-GB", "English (UK)"}, {"en-US", "English (US)"}, {"nl", "Nederlands"}, {"fr", "Fran\xC3\xA7" "ais"}, {"ru", "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9"}}; }
    bool setLanguage(const std::string& id) override { return facts_.language = id, true; }
    std::vector<NamedId> regions() override { return {{"0", "Japan"}, {"1", "The Americas"}, {"2", "Europe"}, {"3", "Australia and New Zealand"}}; }
    bool setRegion(const std::string& id) override { return facts_.region = id, true; }
    std::vector<NamedId> keyboards() override { return {{"1", "English (US)"}, {"2", "English (US International)"}, {"3", "English (UK)"}}; }
    bool setKeyboard(const std::string& id) override { return facts_.keyboard = id, true; }
    std::vector<std::string> timeZones() override {
        return {"Africa/Cairo", "America/New_York", "America/Sao_Paulo", "Asia/Tokyo", "Europe/Amsterdam", "Europe/London", "Europe/Paris", "UTC"};
    }
    bool setTimeZone(const std::string& n) override { return facts_.timeZone = n, true; }
    bool setClock(int y, int mo, int d, int h, int mi) override {
        LOG("PC: clock %04d-%02d-%02d %02d:%02d", y, mo, d, h, mi);
        return true;
    }
    void startTimeSync(bool) override {
        sync_.start({}, [](uint64_t when) {
            LOG("PC: clock to %llu", static_cast<unsigned long long>(when));
            return true;
        });
    }
    bool timeKnown() override { return sync_.known(); }
    std::string timeSync(bool& busy) override {
        std::string s = sync_.text();
        busy = sync_.busy();
        return s;
    }
    bool has(SystemScreen) override { return !none(); }
    bool show(SystemScreen s, const std::string& user, std::string& error) override {
        LOG("PC: would open system screen %d for '%s'", int(s), user.c_str());
        error = "PC build: Nintendo's screen opens here on the console.";
        return false;
    }
    bool keyboard(const std::string& guide, const std::string& initial, size_t maxLen, std::string& out) override {
        return platform().keyboard(guide, initial, maxLen, out);
    }

private:
    uint64_t scanUntil_ = 0, joinUntil_ = 0;
    static bool none() { return std::getenv("LTNX_NO_SYSTEM") != nullptr; }
    int& at(ConsoleValue v) { return values_[size_t(v)]; }
    std::array<int, size_t(ConsoleValue::Count)> values_ {};
    std::vector<SavedNetwork> networks_ {{"n1", "Home network"}, {"n2", "Phone hotspot"}};
    std::vector<AudioDevice> paired_ {{"a", "Living room headphones", false}};
    std::string dns1_, dns2_;
    int mtu_ = 1400;
    std::map<std::string, ProxySettings> proxies_;  // by network
    NetTest test_;
    TimeSync sync_;
    std::vector<SaveData> saves_ {{"s1", "Player", 24'000'000ULL}, {"s2", "Guest", 1'300'000ULL}};
    uint64_t moveUntil_ = 0, askUntil_ = 0;
    ConsoleFacts facts_ {"My Switch", "XAW00000000000", "en-GB", "2", "Europe/Amsterdam", "2"};
};

}  // namespace

ConsoleSettings& console() {
    static PcConsole c;
    return c;
}

}  // namespace ltnx
