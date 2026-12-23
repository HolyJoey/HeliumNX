// The rows of the console's own settings: what each page shows and what a press does.
// No drawing here: settings_screen draws them.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "platform/console.hpp"

namespace ltnx {

enum class ConsolePage { Internet, Bluetooth, Controllers, Screen, Sound, Sleep, Storage, Users, Time, System };

struct ConsoleRow {
    enum class Kind { Info, Switch, Choice, Button, Bar };
    enum class Do {
        None, Value, Forget, AddNetwork, Dns, DnsAuto, Mtu, SearchAudio, ConnectAudio, PairAudio, RemoveAudio, Blink, Show, Games, SetClock,
        TimeAreas, TimeArea, TimeCity, ConsoleName, Languages, Language, Regions, Region, Serial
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
    explicit ConsolePages(ConsoleSettings& c) : c_(c) {}

    // Names for the games in the storage list, by ID (16 hex digits).
    void setNames(std::map<std::string, std::string> names) { names_ = std::move(names); }
    void open(ConsolePage page);
    void close();  // stops a Bluetooth search
    const std::vector<ConsoleRow>& rows() const { return rows_; }
    // A press on rows()[index]; dir -1 or 1 for Left and Right. Returns what to tell the user (may be empty).
    std::string press(size_t index, int dir);
    // B: out of a list inside a page. False if there was none.
    bool back();
    // A list inside a page ("Time zone"), empty when none is open.
    std::string listTitle() const;
    void disarm();
    // Call about every frame while the page is open. True if rows() changed.
    bool tick(uint64_t now);
    bool working() const { return page_ == ConsolePage::Storage && list_ == List::Games && nextGame_ < games_.size(); }

private:
    enum class List { None, Games, Areas, Cities, Languages, Regions };
    void rebuild();
    void openList(List l);
    void valueRow(ConsoleValue v);
    void showRow(const char* key, SystemScreen s, const std::string& user = {}, const char* value = "Open");
    void add(ConsoleRow r) { rows_.push_back(std::move(r)); }
    void internet();
    void bluetooth();
    void storage();
    void listRows();
    std::string change(const ConsoleRow& r, int dir);

    struct Game {
        std::string id, name;
        uint64_t console = 0, sd = 0;
        bool known = false;
    };
    ConsoleSettings& c_;
    ConsolePage page_ = ConsolePage::Internet;
    List list_ = List::None;
    std::string area_;
    std::vector<ConsoleRow> rows_;
    std::string armed_;  // the row waiting for a second press
    bool searching_ = false, serial_ = false;
    std::vector<Game> games_;
    std::map<std::string, std::string> names_;
    size_t nextGame_ = 0;
    uint64_t refreshAt_ = 0;
};

// "2026-12-23 21:30" to numbers; false if it is not a real date and time.
bool parseClock(const std::string& text, int out[5]);
// Is it an address such as 1.1.1.1? Gives the four numbers.
bool parseAddress(const std::string& text, uint8_t out[4]);
std::string sizeText(uint64_t bytes);

}  // namespace ltnx
