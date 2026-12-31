// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The one interface between HeliumNX and the system it runs on.
// nx/ implements it with libnx and deko3d, pc/ with GLFW and OpenGL.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "core/nsp.hpp"
#include "core/pc_link.hpp"
#include "core/music.hpp"
#include "core/sounds.hpp"
#include "platform/console.hpp"

struct NVGcontext;

namespace ltnx {

enum Button : uint32_t {
    BtnA = 1u << 0,
    BtnB = 1u << 1,
    BtnX = 1u << 2,
    BtnY = 1u << 3,
    BtnL = 1u << 4,
    BtnR = 1u << 5,
    BtnZL = 1u << 6,
    BtnZR = 1u << 7,
    BtnPlus = 1u << 8,
    BtnMinus = 1u << 9,
    BtnUp = 1u << 10,
    BtnDown = 1u << 11,
    BtnLeft = 1u << 12,
    BtnRight = 1u << 13,
};

struct Input {
    uint32_t down = 0;    // buttons pressed since the last call
    bool cross = false;   // one of them on the D-pad, not a stick
    bool redraw = false;  // the screen content was lost (focus regained, window exposed)
    bool resized = false;  // docked or undocked: draw again, sharper or not
    // Touch screen (or the mouse on PC), in 1280x720 coordinates.
    bool touching = false;   // a finger is down now
    bool touchBegan = false;
    bool touchEnded = false;  // lifted since the last call; tx/ty is where
    float tx = 0, ty = 0;
    // Only when HeliumNX is the HOME menu:
    bool home = false;       // the HOME button, while HeliumNX is on screen
    bool sleep = false;      // the console wants to sleep: call Platform::sleep() when the screen is ready
    bool woke = false;       // the screen can show something again. Maybe only for a moment: the console also wakes by itself
    bool awake = false;      // back from sleep for real
    bool appEnded = false;   // the open game or app closed
    bool appCrashed = false; // ... by an error
    bool appRefused = false; // ... before it ran: the system did not start it
    int pinch = 0;  // two fingers moved together (-1) or apart (1), once per pinch
};

// A game or update the console is downloading.
struct GameDownload {
    enum class State : uint8_t { Running, Paused, NoSpace, Failed };  // the system's numbers
    uint64_t appId = 0;
    uint64_t done = 0, total = 0;
    State state = State::Running;
    bool operator==(const GameDownload&) const = default;
};

// Slow-changing values for the status, read every few seconds on a
// worker thread. A `has` flag is false when the value could not be read.
struct SystemStatus {
    bool hasSd = false;
    uint64_t sdFree = 0, sdTotal = 0;
    bool hasTemp = false;
    float socC = 0;  // SoC
    bool hasPcbTemp = false;
    float pcbC = 0;  // board
    bool hasNet = false;
    bool connected = false;
    bool wired = false;
    int wifiBars = 0;  // 0-3
    std::string ip;    // empty when offline
    int battery = -1;
    bool charging = false;
    std::vector<std::string> pads;    // names of the controllers: "Joy-Con (L)"
    int card = -1;                    // a game card: 1 in, 0 out, -1 unknown
    std::vector<uint64_t> cardApps;   // the games on it
    std::vector<GameDownload> downloads;
    int consoleUpdate = -1;           // 0 none, 1 downloading, 2 ready, -1 unknown
    bool operator==(const SystemStatus&) const = default;
};

// Fixed facts for Settings > System. Empty strings are hidden.
struct SystemFacts {
    std::string firmware;    // "21.0.1"
    std::string atmosphere;  // "1.10.1"
    std::string storage;     // "emuMMC" or "sysMMC"
    int usb3 = -1;           // USB 3 for homebrew since this start: 1 on, 0 off, -1 unknown
};

struct SystemInfo {
    bool appletMode = false;   // opened as a library applet: little memory
    const char* appletType = "";
    uint64_t memTotal = 0;     // bytes available to this process
    uint64_t memUsed = 0;
};

constexpr const char* kStartArg = "--start=";  // HeliumNX was only opened to start this game: its ID, 16 digits

class Platform : public PcLinkHost {
public:

    // Opens the display and NanoVG. Returns false if that failed.
    virtual bool init() = 0;
    // The rest, after init(): buttons, and the system's services. Something can be on screen by then.
    virtual void openServices() {}
    // Closes everything init() opened. Safe to call after a failed init().
    virtual void shutdown() = 0;

    // Waits for input for up to timeoutMs (0 = just poll, -1 = until something happens).
    // Returns false when the system or the window asks the app to close.
    virtual bool waitInput(Input& out, int timeoutMs) = 0;

    // NanoVG context, valid between init() and shutdown(). Fonts are loaded on it.
    virtual NVGcontext* nvg() const = 0;
    // Every frame is drawn between these two, at 1280x720 logical pixels.
    virtual NVGcontext* beginFrame() = 0;
    virtual float pixelScale() const { return 1; }  // pixels per unit: 1.5 on a TV
    virtual void endFrame() = 0;

    // Real path of a file bundled with the app (romfs on Switch).
    virtual std::string romfsPath(const char* rel) const = 0;
    // Prefix that turns an SD card path such as "/config/x" into a real path.
    virtual std::string sdRoot() const = 0;

    virtual SystemInfo systemInfo() const = 0;

    // The console's own fonts (Japanese, Chinese, Korean, Nintendo symbols), used
    // as fallbacks for characters Open Sans lacks. The memory stays valid until shutdown().
    struct FontBlob {
        const char* name;
        const void* data;
        size_t size;
    };
    virtual std::vector<FontBlob> systemFonts() const = 0;

    // Installed games, including HOME Menu forwarders: IDs and lastUpdated only,
    // most recent first. Empty if the service is missing.
    virtual std::vector<GameInfo> listGameRecords() = 0;
    // Name, author, version and the JPEG icon of one game. Slow (~15 ms): the
    // library calls it only for games it has not cached. Thread-safe.
    virtual bool loadGameControl(uint64_t appId, GameInfo& info, std::vector<uint8_t>& iconJpeg) = 0;
    // The homebrew a HOME Menu forwarder opens ("/switch/..."), from the forwarder
    // itself, and what it passes on; or that it is a whole app. False if it does not say, or is no forwarder.
    // Slow, thread-safe.
    virtual bool forwarderTarget(GameInfo& g) = 0;
    // This installed game does not start from where HeliumNX runs now, only with a detour: HeliumNX opens
    // in it, or in another one, for a moment (kStartArg), and starts it from there with startOver().
    virtual bool needsDetour(uint64_t /*appId*/) { return false; }
    virtual bool launchDetour(uint64_t /*hostId*/, uint64_t /*appId*/, std::string& /*error*/) { return false; }
    virtual void startOver(uint64_t /*appId*/) {}  // returns only if the system refused
    // NSP Installer: a place for one package on the SD card or in the console's memory. Called on a worker
    // thread. inUse: may this game not be touched now?
    virtual std::unique_ptr<nsp::Sink> openInstall(bool toSd, std::function<bool(uint64_t)> inUse, std::string& error) = 0;
    // The game or app that is open behind HeliumNX, 0 if none (always 0 when HeliumNX
    // itself runs in its place, as from CardsNX).
    virtual uint64_t runningApp() = 0;
    // Closes it. Anything it did not save is lost.
    virtual bool closeApp(uint64_t appId, std::string& error) = 0;
    // ---- HeliumNX as the console's HOME menu ----
    // Does it run as that now? Then it never exits, and games open over it.
    virtual bool isHome() const = 0;
    // A game is on screen in front of it: do nothing in the background.
    virtual bool inBackground() const = 0;
    virtual void watchOver() {}  // from another thread while a game is on screen: says in the log if the main loop hangs
    // Back to the open game or app.
    virtual bool resumeApp(std::string& error) = 0;
    // The last picture of that game: 1280x720 RGBA. False if there is none.
    virtual bool pausedPicture(std::vector<uint8_t>& rgba) = 0;
    // Starts the homebrew relaunchNro() prepared, over HeliumNX.
    virtual bool startHosted(std::string& error) = 0;
    // Installs HeliumNX in the HOME menu's place, or puts back what was there
    // (fs::installHomeMenu). Works from the next start of the console.
    virtual bool setHomeMenu(bool on, std::string& error) = 0;
    // As the HOME menu: visible in Switch Frame Tap while somebody watches.
    virtual void setFrameTap(bool) {}
    virtual bool frameTapReady() const { return false; }  // false: only from the next start of the console

    // The system keyboard. Returns false if cancelled. `guide` is the grey hint.
    virtual bool keyboard(const std::string& guide, const std::string& initial, size_t maxLen, std::string& out) = 0;

    // Arranges for an NRO to start once HeliumNX exits. On success the
    // caller must leave the main loop and exit cleanly. sdPath is "/switch/...".
    virtual bool launchNro(const std::string& sdPath, const std::string& args, std::string& error) = 0;
    // The process HeliumNX runs in. cores: 3 or 4; addressSpace: 32, 36 or 39 (bits).
    struct ProcessShape {
        int cores = 3;
        int addressSpace = 39;
        uint64_t programId = 0;
    };
    virtual ProcessShape processShape() const = 0;
    // Play time (minutes) and when it was last played (Unix time) of a game,
    // from the system's records. False if unknown.
    // user: the id of one user, or empty for everyone together. Called on worker threads.
    virtual bool playStats(uint64_t appId, const std::string& user, uint64_t& minutes, uint64_t& lastPlayed) = 0;
    // What the system logged about this program since a Unix time, oldest first. False if it cannot be read.
    virtual bool focusEvents(uint64_t programId, uint64_t since, std::vector<FocusEvent>& out) = 0;
    // Can this game be started as the host of a homebrew? None: not installed on the
    // console or SD card (archived, game card). AsksUser: it opens with the user picker.
    enum class HostUse { None, AsksUser, Ready };
    virtual HostUse hostUse(uint64_t gameId) = 0;
    // Does this game or forwarder ask who plays? Then the system counts for that user. True also when it is not known.
    virtual bool asksUser(uint64_t appId) = 0;
    // Why a relaunch with other CPU cores or address space cannot work here;
    // empty when it can.
    virtual std::string relaunchBlocker() const = 0;
    // Other address space (and 4th core) launch, as sphaira does it in a game's
    // place: puts hbl with patched settings over hostId (this app or another game,
    // see fs::canHostLaunch) as a one-start
    // exefs.nsp (fs::placeLaunchOverride). On success the caller cleans up and
    // calls finishRelaunch(). hbl removes the override before it starts the NRO.
    virtual bool relaunchNro(uint64_t hostId, const std::string& sdPath, const std::string& args, int cores, int addressSpace, std::string& error) = 0;
    // Starts that host and ends this process. Returns only if the system refused;
    // the override is then gone again.
    virtual void finishRelaunch() = 0;
    // An installed game with other settings than its own (0). Why that cannot work here; empty when it can.
    virtual std::string gameBlocker(uint64_t appId, int cores, int addressSpace) = 0;
    // For the next launchGame() of this game: its launch parameter, cores and address space.
    virtual bool prepareGame(uint64_t appId, const std::string& args, int cores, int addressSpace, std::string& error) = 0;
    // How much room a game takes; false: not known. Also tries what launchGame() needs. From a worker: it can
    // take minutes when the internet does not answer.
    virtual bool askGame(uint64_t appId, AppSize& out) = 0;
    // Asks the system to start a game. On success the system closes HeliumNX:
    // keep calling waitInput() until it returns false.
    virtual bool launchGame(uint64_t appId, std::string& error) = 0;
    virtual uint64_t nowMs() const = 0;
    // Sound effects. openSounds: after the first picture, it loads next to everything else.
    virtual void openSounds() {}
    virtual void playSound(Sound, int /*style*/, float /*gain*/) {}
    // Background music: what to play, and whether it is to be heard now. The songs play one after the other.
    virtual void setMusic(std::vector<Song>, bool /*shuffle*/) {}
    virtual void playMusic(bool /*on*/, float /*gain*/) {}
    virtual void nextSong() {}
    virtual std::string currentSong() const { return {}; }
    virtual uint64_t minuteMs() const { return 60000; }  // shorter in tests of the idle timers
    virtual bool inFront() const { return true; }        // on screen, not behind a game or the HOME menu

    // Called by a worker thread when it starts: moves it off the main thread's
    // CPU core (Switch cores 1 and 2) at a lower priority, so input never waits.
    virtual void setupWorkerThread(int worker) const = 0;
    void setupUsbThread(int worker) override { setupWorkerThread(worker); }

    // Header: the user's nickname, battery level (-1 unknown).
    virtual std::string userName() = 0;
    // Who plays: games start as this user. An id from ConsoleSettings::users().
    virtual std::string userId() = 0;
    virtual bool setUser(const std::string& id) = 0;
    virtual int batteryPercent() = 0;
    virtual bool charging() = 0;

    // Status. Called from the status worker thread only.
    virtual SystemStatus readStatus() = 0;

    // Quick settings. Each get returns false when the control is not available
    // here: the control then hides. Values are 0..1.
    virtual bool getBrightness(float& v) = 0;
    virtual bool setBrightness(float v) = 0;
    virtual void saveBrightness() = 0;  // keeps the level; call once a slider is let go
    virtual bool getAutoBrightness(bool& on) = 0;
    virtual bool setAutoBrightness(bool on) = 0;
    virtual bool getVolume(float& v) = 0;
    virtual bool setVolume(float v) = 0;
    virtual bool getWifi(bool& on) = 0;
    virtual bool setWifi(bool on) = 0;
    virtual bool canSleep() = 0;
    virtual bool sleep(std::string& error) = 0;
    // More quick settings. get*() returns false when the system does not offer it here.
    virtual bool getBluetooth(bool& on) = 0;
    virtual bool setBluetooth(bool on) = 0;
    virtual bool getNfc(bool& on) = 0;
    virtual bool setNfc(bool on) = 0;
    virtual bool getVibration(bool& on) = 0;
    virtual bool setVibration(bool on) = 0;
    // Stay awake: both sleep timers set to Never. Turning it on stores the
    // old plans in savedHandheld/savedConsole; turning it off puts them back.
    virtual bool getStayAwake(bool& on) = 0;
    virtual bool setStayAwake(bool on, int& savedHandheld, int& savedConsole) = 0;
    virtual bool canShowControllers() = 0;
    virtual void showControllers() = 0;  // the system's controller screen (pair, change grip)
    // Gives memory back that was for pictures and has none in it now. Not between beginFrame() and endFrame().
    virtual void freePictureMemory() {}
    // Nintendo's album, which also plays videos. False: `error` says why not. It needs a lot of memory:
    // dropPictures is called when there is too little.
    virtual bool canOpenAlbum() { return false; }
    virtual bool openAlbum(std::string& /*error*/, const std::function<void()>& /*dropPictures*/) { return false; }
    virtual bool canPowerOff() = 0;
    virtual bool powerOff(std::string& error) = 0;  // returns only if it failed
    virtual bool canReboot() = 0;
    virtual bool reboot(std::string& error) = 0;

    // Settings > System and Sysmodules.
    virtual SystemFacts systemFacts() = 0;
    // True/false if the process is running; false also when unknown (then `known` is false).
    virtual bool isProgramRunning(uint64_t programId, bool& known) = 0;
};

Platform& platform();
// The console's own settings.
ConsoleSettings& console();

}  // namespace ltnx
