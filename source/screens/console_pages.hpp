// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The rows of the console's own settings: what each page shows and what a press does.
// No drawing here: settings_screen draws them.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "core/fs.hpp"
#include "core/side_task.hpp"
#include "platform/console.hpp"
#include "platform/platform.hpp"

namespace ltnx {

enum class ConsolePage { Internet, Bluetooth, Controllers, Screen, Sound, Sleep, Storage, Users, Time, System };

struct ConsoleRow {
    enum class Kind { Info, Switch, Choice, Button, Bar };
    enum class Do {
        None, Value, Forget, AddNetwork, FindNetworks, JoinNetwork, Dns, DnsAuto, Mtu, SearchAudio, ConnectAudio, PairAudio, RemoveAudio, Blink, Show, Games, SetClock, SyncClock,
        TimeAreas, TimeArea, TimeCity, ConsoleName, Languages, Language, Regions, Region, Serial,
        Airplane, NetTest, Proxy, ProxyLogin, Network, Keyboards, Keyboard, Person, PlayTimes, SavedNetworks,
        Game, AskUpdate, PauseDownload, Move, Sure, Archive, Delete, DeleteSave, Keep
    };
    std::string key, value;
    Kind kind = Kind::Info;
    bool on = false;
    float used = 0;  // Bar: 0-1
    Do act = Do::None;
    int arg = 0;         // Value: the ConsoleValue; Show: the SystemScreen
    std::string id = {};      // of the network, device, user...
    bool confirm = false;     // asks for a second press
};

class ConsolePages {
public:
    // onStart runs first on the thread that looks how large a folder is.
    explicit ConsolePages(ConsoleSettings& c, std::function<void()> onStart = {}) : c_(c), onStart_(std::move(onStart)) {}
    ~ConsolePages() { stop_ = true; }  // the look ends before folderTask_ does
    ConsolePages(const ConsolePages&) = delete;
    ConsolePages& operator=(const ConsolePages&) = delete;

    // Names for the games in the storage list, by ID (16 hex digits).
    void setNames(std::map<std::string, std::string> names) { names_ = std::move(names); }
    // The folders of the homebrew they open, by ID too.
    void setFolders(std::map<std::string, std::string> folders) { folders_ = std::move(folders); }
    void open(ConsolePage page);
    void close();  // stops a Bluetooth search
    void rest();   // before sleep: that too, and what the console was asked for
    const std::vector<ConsoleRow>& rows() const { return rows_; }
    // A press on rows()[index]; dir -1 or 1 for Left and Right. Returns what to tell the user (may be empty).
    std::string press(size_t index, int dir);
    // B: out of a list inside a page. False if there was none.
    bool back();
    // A list inside a page ("Time zone"), empty when none is open.
    std::string listTitle() const;
    std::string listIntro() const;  // the line under its title
    int depth() const { return int(lists_.size()); }  // 0: the page itself, 2: a list opened from a list
    // Straight to one game (16 hex digits), on the Storage page.
    void openGame(const std::string& id);
    void setDownloads(std::vector<GameDownload> downloads);
    // A game was moved or deleted: the list of apps has to be read again. True once.
    bool takeChanged() { return std::exchange(changed_, false); }
    // Something that went on in the background has ended: what to tell. True once.
    bool takeNote(std::string& note);
    void disarm();
    // Call about every frame while the page is open. True if rows() changed.
    bool tick(uint64_t now);
    void follow();  // instead of tick, while no page is open
    const std::string& note() const { return note_; }
    bool working() const { return page_ == ConsolePage::Storage && list() == List::Games && nextGame_ < games_.size(); }
    bool looking() const { return lookWaits_ || looks_; }  // how large the folder of a game is

private:
    enum class List { None, Games, Areas, Cities, Languages, Regions, Keyboards, Person, PlayTimes, SavedNetworks, Network, Game, Sure };
    List list() const { return lists_.empty() ? List::None : lists_.back(); }
    void rebuild();
    void openList(List l);
    void valueRow(ConsoleValue v);
    void showRow(const char* key, SystemScreen s, const std::string& user = {}, const char* value = "Open");
    void add(ConsoleRow r) { rows_.push_back(std::move(r)); }
    void internet();
    void proxyRows(const std::string& network);
    std::string nameOfNetwork() const;
    void bluetooth();
    void storage();
    void listRows();
    void users();
    void personRows();
    std::string nameOfUser() const;
    void gameRows();
    void lookForFolder();
    bool pollFolder();
    void sureRows();
    void playRows();
    void loadGames();
    std::string nameOfGame(const std::string& id) const;
    std::string remove(const ConsoleRow& r);
    std::string airplane(bool on);
    const GameDownload* downloadOf(const std::string& id) const;
    std::string change(const ConsoleRow& r, int dir);

    struct Game {
        std::string id, name;
        uint64_t console = 0, sd = 0;
        bool known = false;
    };
    // What an app keeps outside itself, as ports do.
    struct Folder {
        std::string game, path;  // path empty: none found
        bool named = false;      // only found by its name
        fs::FolderFacts facts;
        std::string added;       // Atmosphere's folder for this app: its mods, or all files of a port. Empty: none
        fs::FolderFacts addedFacts;
        bool any() const { return !path.empty() || !added.empty(); }
    };
    bool hasFolder() const { return folder_.game == game_ && folder_.any(); }
    ConsoleSettings& c_;
    std::function<void()> onStart_;
    ConsolePage page_ = ConsolePage::Internet;
    std::vector<List> lists_;  // the open list is the last one
    std::string area_;
    std::string game_;      // List::Game
    ConsoleRow sure_;       // List::Sure: what is about to happen
    std::string network_;   // List::Network
    std::string user_;  // List::Person and PlayTimes
    std::vector<GameDownload> downloads_;
    std::string note_;
    bool changed_ = false, moving_ = false, asking_ = false;
    bool testing_ = false, syncing_ = false;
    bool planeWifi_ = true, planeBluetooth_ = true, planeNfc_ = true;  // what airplane mode turned off
    std::vector<ConsoleRow> rows_;
    std::string armed_;  // the row waiting for a second press
    bool searching_ = false, serial_ = false;
    std::string joinSaved(const std::string& name);
    std::string joining_;  // the network it goes to now
    bool scanning_ = false, scanned_ = false;  // for Wi-Fi networks
    std::vector<Game> games_;
    std::map<std::string, std::string> names_;
    size_t nextGame_ = 0;
    uint64_t refreshAt_ = 0;

    std::map<std::string, std::string> folders_;
    Folder folder_;
    bool lookWaits_ = false, looks_ = false;
    std::atomic<bool> stop_ {false};
    std::mutex folderMutex_;
    Folder foundFolder_;  // by the thread
    SideTask folderTask_;  // last: its thread uses the others
};

// "2026-12-23 21:30" to numbers; false if it is not a real date and time.
bool parseClock(const std::string& text, int out[5]);
// Is it an address such as 1.1.1.1? Gives the four numbers.
bool parseAddress(const std::string& text, uint8_t out[4]);
std::string sizeText(uint64_t bytes);

}  // namespace ltnx
