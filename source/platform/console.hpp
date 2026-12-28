// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The console's own settings, as Settings shows them. nx/ asks the system, pc/ makes them up.
// Everything returns false (or an empty list) when the system does not offer it here: the row then hides.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/wifi_scan.hpp"

namespace ltnx {

// Settings that are one number. Switches are 0 or 1, the rest is an index into the
// choices in console_pages.cpp, or a step.
enum class ConsoleValue {
    Wifi, Bluetooth, Nfc, Vibration, AutoBrightness,
    Brightness,                               // 0-20
    TvResolution, TvRange, TvPower, TvBurnIn, // automatic/1080p/720p/480p, automatic/full/limited
    SystemTheme,                              // light, dark
    VolumeSpeaker, VolumeHeadphone, VolumeTv, VolumeBluetooth,  // 0-15
    TvSound,                                  // automatic, stereo, surround, mono
    MuteOnUnplug,
    SleepHandheld, SleepDocked, SleepMedia, WakeOnPower, SystemLock,
    WiredProController,
    InternetClock,
    BatteryPercent, AutoUpdate, NotifyDownloads, NotifyNews, AlbumOnSd, TouchStylus,
    HeadphoneLimit,
    Count
};

struct NetworkDetails {
    bool connected = false, wired = false;
    int bars = 0;  // 0-3
    std::string name, ip, mask, gateway, dns1, dns2;
    bool canEdit = false;  // a saved network whose DNS and MTU can be changed
    bool autoDns = true;
    int mtu = 0;
};
struct ProxySettings {
    std::string address;  // "server:port", empty when off
    std::string user;     // empty: no login. The password is never given back.
};
struct SavedNetwork {
    std::string id, name;
};
struct AudioDevice {
    std::string id, name;
    bool connected = false;
};
struct ConsolePad {
    std::string id, name;  // "Joy-Con (R)"
    std::string how;       // "Bluetooth", "attached", "USB"
};
struct StorageSpace {
    uint64_t free = 0, total = 0;  // total 0: unknown
};
struct AppSize {
    uint64_t console = 0, sd = 0;
};
struct SaveData {
    std::string id, whose;  // the user, or what kind it is
    uint64_t bytes = 0;
};
struct ConsoleUser {
    std::string id, name;
};
struct NamedId {
    std::string id, name;
};
struct ConsoleFacts {
    std::string name, serial, language, region, timeZone, keyboard;  // language, region and keyboard: ids from the lists
};

// Nintendo's own screens.
enum class SystemScreen { Controllers, ControllerUpdate, ButtonMapping, Network, NewUser, UserName, UserPicture, UserLink, UserPage, Agreement };

class ConsoleSettings {
public:
    virtual ~ConsoleSettings() = default;
    virtual void close() {}  // before the program ends
    virtual void leave() {}  // the page was left: a search or speed test nobody waits for stops
    virtual void rest() {}   // before sleep: no connection stays asked for

    virtual bool get(ConsoleValue v, int& out) = 0;
    virtual bool set(ConsoleValue v, int value) = 0;

    virtual bool network(NetworkDetails& out) = 0;
    virtual std::vector<SavedNetwork> savedNetworks() = 0;
    virtual bool forgetNetwork(const std::string& id) = 0;
    // Saves a network; the console joins it by itself. An empty password: an open network.
    // found: what the search said about it, null when its name was typed.
    virtual bool addNetwork(const std::string& name, const std::string& password, const FoundNetwork* found) = 0;
    // Goes to a saved network now, also from another one. In the background: joining() says how it went.
    virtual bool joinNetwork(const std::string& id) = 0;
    enum class Work { None, Busy, Done, Failed };
    virtual Work joining() = 0;  // Done and Failed are told once
    // Looks for networks nearby, in the background, for a few seconds.
    virtual bool startScan() = 0;
    virtual bool scanning() = 0;
    virtual std::vector<FoundNetwork> foundNetworks() = 0;  // of the last search
    // For the network in use. Empty addresses: automatic.
    virtual bool setDns(const std::string& first, const std::string& second) = 0;
    virtual bool setMtu(int mtu) = 0;
    // The proxy of a saved network; an empty ID: the network in use.
    static constexpr size_t kProxyText = 31;  // bytes in a user name or password
    virtual bool proxy(const std::string& network, ProxySettings& out) = 0;
    virtual bool setProxy(const std::string& network, const std::string& server, int port) = 0;  // an empty server: off
    virtual bool setProxyLogin(const std::string& network, const std::string& user, const std::string& password) = 0;  // an empty user: none
    virtual void startNetTest() = 0;
    virtual std::string netTest(bool& busy) = 0;  // what it says; empty when it never ran

    virtual bool hasBluetoothAudio() = 0;
    virtual std::vector<AudioDevice> pairedAudio() = 0;
    virtual std::vector<AudioDevice> foundAudio() = 0;  // while searching
    virtual bool searchAudio(bool on) = 0;
    virtual bool connectAudio(const std::string& id, bool on) = 0;  // pairs a found one
    virtual bool removeAudio(const std::string& id) = 0;

    virtual std::vector<ConsolePad> pads() = 0;
    virtual bool blinkPad(const std::string& id) = 0;

    virtual StorageSpace consoleSpace() = 0;
    virtual StorageSpace sdSpace() = 0;
    virtual std::vector<NamedId> installedGames() = 0;             // names may be empty
    virtual bool appSize(const std::string& id, AppSize& out) = 0;  // slow: a few ms

    // One at a time, in the background; the console stays awake for it.
    virtual bool canMove(const std::string& id, bool toSd) = 0;
    virtual bool startMove(const std::string& id, bool toSd, std::string& error) = 0;
    virtual Work moving(std::string& error) = 0;  // Done and Failed are told once
    virtual bool isMoving() const = 0;
    // Archive: the game goes, its icon and save data stay. Delete: only the save data stays.
    virtual bool archiveGame(const std::string& id, std::string& error) = 0;
    virtual bool deleteGame(const std::string& id, std::string& error) = 0;
    virtual std::vector<SaveData> saves(const std::string& gameId) = 0;
    virtual bool deleteSave(const std::string& gameId, const std::string& saveId, std::string& error) = 0;
    // Asks Nintendo's servers for an update of the game; the console downloads it by itself.
    virtual bool askUpdate(const std::string& id, std::string& error) = 0;
    virtual Work updateAnswer(std::string& text) = 0;  // Done and Failed are told once
    virtual bool needsUpdate(const std::string& id) = 0;  // before the console starts it
    virtual bool pauseDownload(const std::string& id, bool pause) = 0;

    virtual std::vector<ConsoleUser> users() = 0;
    // How long one user played one game. False: never.
    virtual bool userPlay(const std::string& userId, const std::string& gameId, uint64_t& minutes, uint64_t& last) = 0;

    // HeliumNX has no parental controls of its own. When they are on in the console, it does not go around them:
    // the PIN is asked on Nintendo's own screen.
    virtual bool checkPin() = 0;  // true: not needed, or it was right

    virtual ConsoleFacts facts() = 0;
    virtual bool setConsoleName(const std::string& name) = 0;
    virtual std::vector<NamedId> languages() = 0;
    virtual bool setLanguage(const std::string& id) = 0;
    virtual std::vector<NamedId> regions() = 0;
    virtual bool setRegion(const std::string& id) = 0;
    virtual std::vector<NamedId> keyboards() = 0;
    virtual bool setKeyboard(const std::string& id) = 0;
    virtual std::vector<std::string> timeZones() = 0;  // "Europe/Amsterdam"
    virtual bool setTimeZone(const std::string& name) = 0;
    virtual bool setClock(int year, int month, int day, int hour, int minute) = 0;  // local time
    // Sets the clock from a time server, not Nintendo's. onlyFarOff: not when it is less than a day off, or with
    // parental controls on.
    virtual void startTimeSync(bool onlyFarOff) = 0;
    virtual bool timeKnown() = 0;  // a time server answered
    virtual std::string timeSync(bool& busy) = 0;  // what it says; empty when it never ran

    virtual bool has(SystemScreen s) = 0;
    // Opens it and returns when it closes. False with an error if it did not open.
    virtual bool show(SystemScreen s, const std::string& userId, std::string& error) = 0;

    virtual bool keyboard(const std::string& guide, const std::string& initial, size_t maxLen, std::string& out) = 0;
};

}  // namespace ltnx
