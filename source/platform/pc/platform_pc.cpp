// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Desktop stand-in for the Switch, so layout work needs no SD card swaps.
// Keys: arrows = d-pad, Enter = A, Backspace = B, X/Y, Q/E = L/R, Esc or + = Plus.
#include <GLFW/glfw3.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <set>
#include <thread>
#include <ctime>
#include <string>
#include <iterator>
#include <fstream>
#include <filesystem>

#include "gfx/gl_gfx.hpp"
#include "core/fs.hpp"
#include "core/game_launch.hpp"
#include "core/log.hpp"
#include "platform/pc/install_pc.hpp"
#include "platform/platform.hpp"

#ifndef LTNX_PC_ROMFS
#error "LTNX_PC_ROMFS must point at the romfs folder"
#endif
#ifndef LTNX_PC_SD
#error "LTNX_PC_SD must point at the fake SD card folder"
#endif

namespace ltnx {
extern std::set<uint64_t> g_deletedGames;  // console_pc.cpp
namespace {

uint32_t mapKey(int key) {
    switch (key) {
        case GLFW_KEY_ENTER: case GLFW_KEY_KP_ENTER: case GLFW_KEY_A: return BtnA;
        case GLFW_KEY_BACKSPACE: case GLFW_KEY_B: return BtnB;
        case GLFW_KEY_X: return BtnX;
        case GLFW_KEY_Y: return BtnY;
        case GLFW_KEY_Q: return BtnL;
        case GLFW_KEY_E: return BtnR;
        case GLFW_KEY_1: return BtnZL;
        case GLFW_KEY_3: return BtnZR;
        case GLFW_KEY_ESCAPE: case GLFW_KEY_KP_ADD: case GLFW_KEY_EQUAL: return BtnPlus;
        case GLFW_KEY_MINUS: case GLFW_KEY_KP_SUBTRACT: return BtnMinus;
        case GLFW_KEY_UP: return BtnUp;
        case GLFW_KEY_DOWN: return BtnDown;
        case GLFW_KEY_LEFT: return BtnLeft;
        case GLFW_KEY_RIGHT: return BtnRight;
        default: return 0;
    }
}

class PcPlatform final : public Platform {
public:
    bool init() override {
        if (!gfx_.init()) return false;
        glfwSetWindowUserPointer(gfx_.window(), this);
        glfwSetKeyCallback(gfx_.window(), [](GLFWwindow* w, int key, int, int action, int) {
            auto* self = static_cast<PcPlatform*>(glfwGetWindowUserPointer(w));
            if (action == GLFW_PRESS || action == GLFW_REPEAT) self->pending_.down |= mapKey(key);
        });
        glfwSetMouseButtonCallback(gfx_.window(), [](GLFWwindow* w, int button, int action, int) {
            auto* self = static_cast<PcPlatform*>(glfwGetWindowUserPointer(w));
            if (button != GLFW_MOUSE_BUTTON_LEFT) return;
            self->mouseDown_ = action == GLFW_PRESS;
            if (self->mouseDown_) self->pending_.touchBegan = true;
            else self->pending_.touchEnded = true;
            self->updateCursor();
        });
        glfwSetCursorPosCallback(gfx_.window(), [](GLFWwindow* w, double, double) {
            static_cast<PcPlatform*>(glfwGetWindowUserPointer(w))->updateCursor();
        });
        glfwSetWindowRefreshCallback(gfx_.window(), [](GLFWwindow* w) {
            static_cast<PcPlatform*>(glfwGetWindowUserPointer(w))->pending_.redraw = true;
        });
        return true;
    }

    void shutdown() override { gfx_.shutdown(); }

    bool waitInput(Input& out, int timeoutMs) override {
        // LTNX_SCRIPT="right right down minus": one key every 300 ms, for testing.
        if (scriptPos_ < 0 && !scriptDone_ && nowMs() >= scriptAt_) scriptDone_ = true, std::fprintf(stderr, "PC: script done\n");
        if (const char* script = std::getenv("LTNX_SCRIPT"); script && scriptPos_ >= 0) {
            if (nowMs() >= scriptAt_) {
                std::string all = script;
                size_t end = all.find(' ', size_t(scriptPos_));
                std::string word = all.substr(size_t(scriptPos_), end == std::string::npos ? std::string::npos : end - size_t(scriptPos_));
                scriptPos_ = end == std::string::npos ? -1 : int(end + 1);
                static const char* ms = std::getenv("LTNX_SCRIPT_MS");
                scriptAt_ = nowMs() + (ms ? std::strtoull(ms, nullptr, 10) : 300);
                timeoutMs = 0;  // the key is there now
                static const struct { const char* name; uint32_t btn; } kNames[] = {
                    {"up", BtnUp}, {"down", BtnDown}, {"left", BtnLeft}, {"right", BtnRight}, {"a", BtnA},
                    {"b", BtnB}, {"x", BtnX}, {"y", BtnY}, {"minus", BtnMinus}, {"plus", BtnPlus}, {"l", BtnL}, {"r", BtnR},
                    {"zl", BtnZL}, {"zr", BtnZR}};
                for (const auto& k : kNames)
                    if (word == k.name) pending_.down |= k.btn;
                float px, py;  // "press:x,y" puts a finger down, "release" lifts it
                if (word == "home") pending_.home = true;
                if (word == "woke") pending_.woke = pending_.awake = true;
                if (word == "nap") pending_.woke = true;  // up for a moment, by itself
                if (word == "sleep") pending_.sleep = true;
                // What the system would report: a controller gone, a game card, a low battery, a download, the SD card.
                if (word == "padoff") padsOn_ = false;
                if (word == "cardin") card_ = 1;
                if (word == "cardout") card_ = 0;
                if (word == "lowbattery") battery_ = 14;
                if (word == "charger") charging_ = !charging_;
                if (word == "volup") volume_ = std::min(1.0f, volume_ + 1 / 15.0f);
                if (word == "download") download_ = 1;
                if (word == "downloaded") download_ = 0;
                if (word == "noroom") download_ = 2;
                if (word == "sdout") sdIn_ = false;
                if (word == "consoleupdate") consoleUpdate_ = 2;
                if (word == "end" && open_) open_ = 0, pending_.appEnded = true;
                if (word == "crash" && open_) open_ = 0, pending_.appEnded = pending_.appCrashed = true;
                if (word == "refused" && open_) open_ = 0, pending_.appEnded = pending_.appRefused = true;
                if (word == "pinch") pending_.pinch = -1;
                if (word == "spread") pending_.pinch = 1;
                if (std::sscanf(word.c_str(), "press:%f,%f", &px, &py) == 2) {
                    lastTx_ = px, lastTy_ = py, mouseDown_ = true;
                    pending_.touchBegan = true;
                } else if (std::sscanf(word.c_str(), "move:%f,%f", &px, &py) == 2) {
                    lastTx_ = px, lastTy_ = py;
                } else if (word == "release") {
                    mouseDown_ = false;
                    pending_.touchEnded = true;
                }
            } else if (timeoutMs < 0 || uint64_t(timeoutMs) > scriptAt_ - nowMs()) {
                timeoutMs = int(scriptAt_ - nowMs());
            }
        }
        if (timeoutMs < 0) glfwWaitEvents();
        else if (timeoutMs == 0) glfwPollEvents();
        else glfwWaitEventsTimeout(timeoutMs / 1000.0);
        // LTNX_HOME: as the HOME menu. A started game "runs" for a second, then
        // "home" (the HOME button) is pressed for you; script word "end" closes it.
        if (away_ && nowMs() > awayUntil_) away_ = false, pending_.redraw = true;
        out = pending_;
        out.touching = mouseDown_;
        out.tx = lastTx_;
        out.ty = lastTy_;
        pending_ = {};
        return !glfwWindowShouldClose(gfx_.window());
    }

    NVGcontext* nvg() const override { return gfx_.nvg(); }
    NVGcontext* beginFrame() override { return gfx_.beginFrame(); }
    void endFrame() override { gfx_.endFrame(); }
    float pixelScale() const override { return gfx_.scale(); }

    std::string romfsPath(const char* rel) const override { return std::string(LTNX_PC_ROMFS "/") + rel; }

    std::string sdRoot() const override {
        const char* env = std::getenv("LTNX_SD");
        std::string root = env && *env ? env : LTNX_PC_SD;
        mkdir(root.c_str(), 0777);  // the fake card itself; everything inside goes through fs::
        return root;
    }

    SystemInfo systemInfo() const override {
        SystemInfo si;
        si.appletType = "PC";
        si.appletMode = std::getenv("LTNX_APPLET") != nullptr;  // to preview the applet label
        long pages = 0, resident = 0;
        if (FILE* f = std::fopen("/proc/self/statm", "r")) {
            if (std::fscanf(f, "%ld %ld", &pages, &resident) != 2) resident = 0;
            std::fclose(f);
        }
        si.memUsed = uint64_t(resident) * uint64_t(sysconf(_SC_PAGESIZE));
        return si;
    }

    std::vector<FontBlob> systemFonts() const override { return {}; }

    // Fake games. The forwarder named "NX-Shell" merges with that homebrew if the
    // fake SD card has it (link build/pc/sdcard/switch to a real card's /switch).
    std::vector<GameInfo> listGameRecords() override {
        std::vector<GameInfo> out;
        for (const auto& g : fakeGames()) {
            if (g_deletedGames.contains(g.appId)) continue;
            GameInfo info;
            info.appId = g.appId, info.lastUpdated = 1;
            out.push_back(std::move(info));
        }
        return out;
    }

    bool loadGameControl(uint64_t appId, GameInfo& info, std::vector<uint8_t>& icon) override {
        icon.clear();
        for (const auto& g : fakeGames())
            if (g.appId == appId) {
                info = g;
                if (const char* list = std::getenv("LTNX_GAMES")) {  // <ID>.jpg beside the list
                    char name[32];
                    std::snprintf(name, sizeof name, "%016llX.jpg", static_cast<unsigned long long>(appId));
                    std::ifstream f(std::filesystem::path(list).parent_path() / name, std::ios::binary);
                    icon.assign(std::istreambuf_iterator<char>(f), {});
                }
                return true;
            }
        return false;
    }

    bool forwarderTarget(GameInfo& g) override {  // a forwarder with another name than its app
        if (g.appId == 0x0500000000000002ULL && std::getenv("LTNX_TARGET")) g.nroPath = std::getenv("LTNX_TARGET");
        g.whole = g.appId == 0x0500000000000002ULL && std::getenv("LTNX_WHOLE");
        return !g.nroPath.empty();
    }
    // LTNX_RUNNING=<id>: this game is open behind HeliumNX.
    std::unique_ptr<nsp::Sink> openInstall(bool, std::function<bool(uint64_t)>, std::string&) override {
        const char* dir = std::getenv("LTNX_INSTALL");  // where the parts of a package go
        return std::make_unique<FolderSink>(dir ? dir : "/tmp/heliumnx-install");
    }
    uint64_t runningApp() override {
        if (isHome()) return open_;
        const char* id = std::getenv("LTNX_RUNNING");
        return id && !closed_ ? std::strtoull(id, nullptr, 16) : 0;
    }
    bool closeApp(uint64_t appId, std::string&) override {
        LOG("PC: closing %016llX", static_cast<unsigned long long>(appId));
        closed_ = true;
        if (open_) open_ = 0, pending_.appEnded = true;
        return true;
    }
    // LTNX_PAUSED=<file of 1280x720 RGBA>: the picture of the open game.
    bool pausedPicture(std::vector<uint8_t>& rgba) override {
        const char* file = std::getenv("LTNX_PAUSED");
        std::ifstream f(file ? file : "", std::ios::binary);
        rgba.assign(std::istreambuf_iterator<char>(f), {});
        return !rgba.empty();
    }
    bool isHome() const override { return std::getenv("LTNX_HOME") != nullptr; }
    bool inBackground() const override { return away_; }
    bool resumeApp(std::string&) override {
        LOG("PC: back to %016llX", static_cast<unsigned long long>(open_));
        away_ = true, awayUntil_ = nowMs() + 1000;
        return true;
    }
    bool startHosted(std::string& error) override {
        if (!fs::publishLaunchOverride(relaunchId_, relaunchCores_, relaunchAs_)) {
            error = "Could not put the launch files in place.";
            return false;
        }
        return launchGame(relaunchId_, error);
    }
    bool setHomeMenu(bool on, std::string& error) override { return on ? fs::installHomeMenu("PC placeholder", error) : fs::removeHomeMenu(error); }
    std::atomic<bool> away_ {false};
    std::string user_ = "u1";
    uint64_t open_ = 0, awayUntil_ = 0;
    std::array<std::atomic<uint64_t>, 1021> wasOpen_ {};  // when, by application id; asked on another thread
    bool closed_ = false;
    std::string userName() override {
        for (const auto& u : console().users())
            if (u.id == user_) return u.name;
        return "Player";
    }
    std::string userId() override { return user_; }
    bool setUser(const std::string& id) override {
        LOG("PC: user %s", id.c_str());
        user_ = id;
        return true;
    }
    int batteryPercent() override { return battery_; }
    bool charging() override { return charging_; }
    std::atomic<bool> charging_ {false};
    std::atomic<int> battery_ {74}, card_ {0}, download_ {0}, consoleUpdate_ {0};  // read by the status worker
    std::atomic<bool> padsOn_ {true}, sdIn_ {true};
    void setupWorkerThread(int) const override {}

    // MTP: a port no PC is ever on. LTNX_USB=fail: in use by another app; =pc: one that asks nothing.
    std::unique_ptr<mtp::Pipe> openUsb(std::string& error) override {
        struct NoPc final : mtp::Pipe {
            std::atomic<bool> stopped {false};
            bool quietPc = false;
            bool ready(int ms) override {
                if (quietPc) return !stopped;
                for (int i = 0; i < ms / 10 && !stopped; ++i) usleep(10000);
                return false;
            }
            mtp::Io read(uint8_t*, size_t, size_t& got, int) override {
                while (quietPc && !stopped) usleep(10000);
                return got = 0, mtp::Io::Gone;
            }
            mtp::Io write(const uint8_t*, size_t, int) override { return mtp::Io::Gone; }
            size_t packetSize() const override { return 512; }
            void stop() override { stopped = true; }
        };
        const char* e = std::getenv("LTNX_USB");
        if (e && !std::strcmp(e, "fail")) {
            error = "Another app is using USB (12E8C)";
            return nullptr;
        }
        auto pipe = std::make_unique<NoPc>();
        pipe->quietPc = e && !std::strcmp(e, "pc");
        return pipe;
    }
    void keepRunning(bool) override {}
    void keepAwake(bool) override {}
    uint64_t minuteMs() const override {
        const char* ms = std::getenv("LTNX_MINUTE_MS");
        return ms ? std::strtoull(ms, nullptr, 10) : Platform::minuteMs();
    }
    void openBundle(bool) override {}
    bool createBigFile(const std::string&) override { return false; }

    // Fake system values, so every control can be tried on PC.
    // LTNX_NO_SYSTEM=1 makes every control report "not available" instead.
    static bool noSystem() { return std::getenv("LTNX_NO_SYSTEM") != nullptr; }
    SystemStatus readStatus() override {
        SystemStatus st;
        if (noSystem()) return st;
        struct statvfs vfs {};
        if (statvfs(sdRoot().c_str(), &vfs) == 0) {
            st.hasSd = true;
            st.sdTotal = uint64_t(vfs.f_blocks) * vfs.f_frsize;
            st.sdFree = uint64_t(vfs.f_bavail) * vfs.f_frsize;
            if (std::getenv("LTNX_GAMES")) st.sdFree = 211000000000ULL;  // as in the made-up storage page
        }
        st.hasTemp = st.hasPcbTemp = true;
        st.socC = 43.0f + float((nowMs() / 3500) % 3);
        st.pcbC = 38.0f;
        st.hasNet = true;
        st.connected = wifi_;
        st.wifiBars = 3;
        if (const char* ip = std::getenv("LTNX_IP")) st.ip = ip;  // to try the phone page
        else if (wifi_) st.ip = "192.168.1.42";
        st.battery = battery_;
        st.charging = charging_;
        st.hasSd = st.hasSd && sdIn_;
        if (padsOn_) st.pads = {"Joy-Con (L)", "Joy-Con (R)", "Pro Controller"};
        else st.pads = {"Joy-Con (L)", "Joy-Con (R)"};
        st.card = card_;
        st.consoleUpdate = consoleUpdate_;
        const auto& games = fakeGames();
        if (card_ && games.size() > 1) st.cardApps = {games[1].appId};
        if (download_ && !games.empty())
            st.downloads = {{games[0].appId, 2'600'000'000ULL, 6'000'000'000ULL, download_ == 2 ? GameDownload::State::NoSpace : GameDownload::State::Running}};
        return st;
    }
    bool getBrightness(float& v) override { return !noSystem() && (v = brightness_, true); }
    bool setBrightness(float v) override { brightness_ = v; autoBrightness_ = false; return !noSystem(); }
    void saveBrightness() override { LOG("PC: brightness saved"); }
    bool getAutoBrightness(bool& on) override { return !noSystem() && (on = autoBrightness_, true); }
    bool setAutoBrightness(bool on) override { autoBrightness_ = on; return !noSystem(); }
    bool getVolume(float& v) override { return !noSystem() && (v = volume_, true); }
    bool setVolume(float v) override { volume_ = v; return !noSystem(); }
    bool getWifi(bool& on) override { slow("LTNX_SLOW_WIFI"); return !noSystem() && (on = wifi_, true); }
    bool setWifi(bool on) override { LOG("PC: Wi-Fi %s", on ? "on" : "off"); wifi_ = on; return !noSystem(); }
    bool canSleep() override { return !noSystem(); }
    bool sleep(std::string&) override { LOG("PC: would sleep"); return true; }
    bool canReboot() override { return !noSystem(); }
    bool reboot(std::string& error) override {
        LOG("PC: would reboot");
        error = "PC: no reboot.";
        return false;
    }
    SystemFacts systemFacts() override {
        if (noSystem()) return {};
        return {"21.0.1", "1.10.1", "emuMMC", 0};
    }
    bool isProgramRunning(uint64_t programId, bool& known) override {
        known = !noSystem();
        return known && ((programId & 1) || (programId == 0x0100000000000352 && std::getenv("LTNX_EMUIIBO")));
    }

    // LTNX_KEYBOARD="first|second" answers the next calls (for tests; "<cancel>"
    // cancels). Otherwise a zenity box when available.
    bool keyboard(const std::string& guide, const std::string& initial, size_t maxLen, std::string& out) override {
        if (const char* answers = std::getenv("LTNX_KEYBOARD")) {
            std::string all = answers;
            size_t start = 0;
            for (int i = 0; i < keyboardCalls_; ++i) {
                start = all.find('|', start);
                if (start == std::string::npos) return false;
                ++start;
            }
            ++keyboardCalls_;
            std::string a = all.substr(start, all.find('|', start) - start);
            if (a == "<cancel>") return false;
            out = a.substr(0, maxLen);
            LOG("pc keyboard: \"%s\" -> \"%s\"", guide.c_str(), out.c_str());
            return true;
        }
        auto quote = [](const std::string& s) {
            std::string q = "'";
            for (char c : s) q += c == '\'' ? std::string("'\\''") : std::string(1, c);
            return q + "'";
        };
        std::string cmd = "zenity --entry --title=HeliumNX --text=" + quote(guide) + " --entry-text=" + quote(initial) + " 2>/dev/null";
        FILE* f = popen(cmd.c_str(), "r");
        if (!f) return false;
        std::string text;
        char buf[512];
        while (size_t n = std::fread(buf, 1, sizeof buf, f)) text.append(buf, n);
        if (pclose(f) != 0) return false;
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
        out = text.substr(0, maxLen);
        return true;
    }

    bool launchNro(const std::string& sdPath, const std::string& args, std::string&) override {
        std::fprintf(stderr, "PC: would launch %s %s\n", sdPath.c_str(), args.c_str());
        return true;
    }

    bool getBluetooth(bool& on) override { return fakeGet(bluetooth_, on); }
    bool setBluetooth(bool on) override { return fakeSet(bluetooth_, on, "Bluetooth"); }
    bool getNfc(bool& on) override { return fakeGet(nfc_, on); }
    bool setNfc(bool on) override { return fakeSet(nfc_, on, "NFC"); }
    bool getVibration(bool& on) override { return fakeGet(vibration_, on); }
    bool setVibration(bool on) override { return fakeSet(vibration_, on, "vibration"); }
    bool getStayAwake(bool& on) override { return fakeGet(stayAwake_, on); }
    bool setStayAwake(bool on, int& savedHandheld, int& savedConsole) override {
        if (on) savedHandheld = 2, savedConsole = 1;
        return fakeSet(stayAwake_, on, "stay awake");
    }
    bool canShowControllers() override { return !std::getenv("LTNX_NO_SYSTEM"); }
    void showControllers() override { LOG("PC: would show the controller screen"); }
    bool canOpenAlbum() override { return true; }
    bool openAlbum(std::string&, const std::function<void()>& dropPictures) override {
        dropPictures();
        LOG("PC: would open Nintendo's album");
        return true;
    }
    bool canPowerOff() override { return !std::getenv("LTNX_NO_SYSTEM"); }
    bool powerOff(std::string& error) override {
        error = "PC build: would power off.";
        LOG("PC: would power off");
        return false;
    }

    ProcessShape processShape() const override {
        ProcessShape s;
        s.programId = 0x0100B00B51230000ULL;
        if (const char* c = std::getenv("LTNX_SHAPE")) {  // "4,39": pretend to run in such a process
            s.cores = std::atoi(c) == 4 ? 4 : 3;
            if (const char* comma = std::strchr(c, ',')) s.addressSpace = std::atoi(comma + 1);
        }
        return s;
    }
    bool playStats(uint64_t appId, const std::string& user, uint64_t& minutes, uint64_t& lastPlayed) override {
        if (const char* ms = std::getenv("LTNX_SLOW_TIMES")) usleep(useconds_t(std::strtoul(ms, nullptr, 10) * 1000));  // as a console that just started
        if (std::getenv("LTNX_NO_SYSTEM") || std::getenv("LTNX_GAMES")) return false;
        minutes = (appId >> 16) % 3000;  // made-up numbers for the preview
        if (user == "u2" && (appId >> 16) % 3) return minutes = lastPlayed = 0, true;
        if (!user.empty()) minutes = (appId >> 16) % 3 ? minutes : user == "u2" ? minutes / 3 : minutes - minutes / 3;
        lastPlayed = uint64_t(std::time(nullptr)) - (appId >> 16) % 9 * 86400 - 3600;
        if (const uint64_t at = wasOpen_[appId % wasOpen_.size()]) lastPlayed = at;  // the system does not know that a homebrew ran in it
        return true;
    }
    bool focusEvents(uint64_t, uint64_t, std::vector<FocusEvent>&) override { return !std::getenv("LTNX_NO_SYSTEM"); }
    HostUse hostUse(uint64_t gameId) override {  // LTNX_ASKS_USER: every game does
        return std::getenv("LTNX_ASKS_USER") || gameId == 0x0100000000010000ULL ? HostUse::AsksUser : HostUse::Ready;
    }
    bool asksUser(uint64_t appId) override { return hostUse(appId) == HostUse::AsksUser; }
    std::string relaunchBlocker() const override {
        if (std::getenv("LTNX_NO_RELAUNCH")) return "Opened as an applet: open HeliumNX from a game or forwarder.";
        return {};
    }
    bool relaunchNro(uint64_t hostId, const std::string& sdPath, const std::string& args, int cores, int addressSpace, std::string& error) override {
        // The program itself needs the console; place a marker so the flow can be checked.
        if (!fs::stageLaunchOverride(hostId, cores, addressSpace, "PC placeholder", "sdmc:" + sdPath + "\n" + args + "\nhome\n", error))
            return false;
        relaunchId_ = hostId, relaunchCores_ = cores, relaunchAs_ = addressSpace;
        std::fprintf(stderr, "PC: would relaunch in %016llX with %d cores, %d-bit: %s %s\n", static_cast<unsigned long long>(hostId), cores, addressSpace,
                     sdPath.c_str(), args.c_str());
        return true;
    }
    void finishRelaunch() override {
        std::fprintf(stderr, "PC: override %s\n", fs::publishLaunchOverride(relaunchId_, relaunchCores_, relaunchAs_) ? "in place" : "FAILED");
        std::exit(0);
    }
    uint64_t relaunchId_ = 0;
    int relaunchCores_ = 3, relaunchAs_ = 39;

    bool fakeGet(bool v, bool& out) const {
        if (std::getenv("LTNX_NO_SYSTEM")) return false;
        out = v;
        return true;
    }
    bool fakeSet(bool& v, bool on, const char* what) {
        if (std::getenv("LTNX_NO_SYSTEM")) return false;
        v = on;
        LOG("PC: %s %s", what, on ? "on" : "off");
        return true;
    }
    bool bluetooth_ = true, nfc_ = true, vibration_ = true, stayAwake_ = false;

    // A 36-bit game, unless its ID ends in 2000: that one is 32-bit.
    static GameShape shapeOf(uint64_t appId) { return {appId, 3, (appId & 0xFFFF) == 0x2000 ? 32 : 36, false, 0}; }
    std::string gameBlocker(uint64_t appId, int cores, int addressSpace) override {
        if (!isHome()) return "Only when HeliumNX is the HOME menu: see Settings, Launcher.";
        if (!fs::canPlaceGameSettings(appId)) return "This game has a mod with its own settings. HeliumNX leaves that alone.";
        saveGameShape(shapeOf(appId));
        return gameShapeProblem(shapeOf(appId), cores, addressSpace);
    }
    bool prepareGame(uint64_t appId, const std::string& args, int cores, int addressSpace, std::string& error) override {
        error = cores || addressSpace ? gameBlocker(appId, cores, addressSpace) : std::string();
        LOG("PC: %016llX gets %d cores, %d-bit, arguments [%s]", static_cast<unsigned long long>(appId), cores, addressSpace, args.c_str());
        return error.empty();
    }

    // Milliseconds that the console takes to answer, to try out a slow one.
    static void slow(const char* name) {
        if (const char* ms = std::getenv(name)) std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(ms)));
    }
    bool askGame(uint64_t appId, AppSize& out) override {
        slow("LTNX_SLOW_GAMES");
        char id[17];
        std::snprintf(id, sizeof id, "%016llX", static_cast<unsigned long long>(appId));
        return console().appSize(id, out);
    }
    bool launchGame(uint64_t appId, std::string& error) override {
        if (isHome()) {
            LOG("PC: home starts %016llX", static_cast<unsigned long long>(appId));
            open_ = appId;
            wasOpen_[appId % wasOpen_.size()] = uint64_t(std::time(nullptr));
            pending_ = {};
            away_ = true, awayUntil_ = nowMs() + 1000;
            return true;
        }
        error = "PC build: games cannot start here.";
        std::fprintf(stderr, "PC: would launch game %016llx\n", static_cast<unsigned long long>(appId));
        return false;
    }

    // Not heard here: LTNX_SOUNDS=1 writes down which one it would be.
    void playSound(Sound s, int style, float gain) override {
        static const bool say = std::getenv("LTNX_SOUNDS") != nullptr;
        if (say) std::fprintf(stderr, "PC: sound %s %s %.2f\n", soundStyles()[size_t(style)].c_str(), soundName(s), double(gain));
    }

    void nextSong() override { ++song_; }
    std::string currentSong() const override { return songs_.empty() ? std::string() : songs_[song_ % songs_.size()].name; }
    void setMusic(std::vector<Song> songs, bool shuffle) override {
        songs_ = songs;
        if (!std::getenv("LTNX_SOUNDS")) return;
        std::fprintf(stderr, "PC: music, %zu songs%s", songs.size(), shuffle ? ", shuffled" : "");
        for (const Song& s : songs) std::fprintf(stderr, " [%s]", s.name.c_str());
        std::fprintf(stderr, "\n");
    }
    void playMusic(bool on, float gain) override {
        if (std::exchange(music_, on) != on && std::getenv("LTNX_SOUNDS")) std::fprintf(stderr, "PC: music %s %.2f\n", on ? "on" : "off", double(gain));
    }

    uint64_t nowMs() const override {
        using namespace std::chrono;
        return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }

private:
    bool music_ = false;
    std::vector<Song> songs_;
    size_t song_ = 0;
    // Window pixels to the 1280x720 view (letterboxed like GlGfx).
    void updateCursor() {
        double x = 0, y = 0;
        int ww = 0, wh = 0;
        glfwGetCursorPos(gfx_.window(), &x, &y);
        glfwGetWindowSize(gfx_.window(), &ww, &wh);
        float scale = std::min(float(ww) / 1280.0f, float(wh) / 720.0f);
        if (scale <= 0) return;
        pending_.tx = float(x - (ww - 1280.0 * scale) / 2) / scale;
        pending_.ty = float(y - (wh - 720.0 * scale) / 2) / scale;
        lastTx_ = pending_.tx;
        lastTy_ = pending_.ty;
    }
    float lastTx_ = 0, lastTy_ = 0;
    float brightness_ = 0.6f, volume_ = 0.45f;
    bool wifi_ = true, autoBrightness_ = true;
    int scriptPos_ = 0;
    bool scriptDone_ = false;
    int keyboardCalls_ = 0;
    uint64_t scriptAt_ = 0;

    static const std::vector<GameInfo>& fakeGames() {
        // LTNX_GAMES=<file>: "ID|name|author|version|GB on the SD" per line, for pictures with real names.
        static const std::vector<GameInfo> listed = [] {
            std::vector<GameInfo> out;
            const char* list = std::getenv("LTNX_GAMES");
            std::ifstream f(list ? list : "");
            for (std::string line; std::getline(f, line);) {
                const size_t a = line.find('|'), b = line.find('|', a + 1);
                if (b == std::string::npos) continue;
                const size_t c = std::min(line.find('|', b + 1), line.size()), d = std::min(line.find('|', c + 1), line.size());
                out.push_back({std::strtoull(line.c_str(), nullptr, 16), 1, line.substr(a + 1, b - a - 1), line.substr(b + 1, c - b - 1),
                               c < line.size() ? line.substr(c + 1, d - c - 1) : "1.0.0", {}});
            }
            return out;
        }();
        if (!listed.empty()) return listed;
        static const std::vector<GameInfo> games = {
            {0x0100000000010000, 1, "Example Game", "Example Studio", "1.2.0", {}},
            {0x01000000000A0000, 1, "Another Game", "Someone", "1.0.0", {}},
            {0x01000000000B0000, 1, "Third Game", "Someone", "2.0.1", {}},
            {0x0500000000000001, 1, "NX-Shell", "joel16", "4.0.1", {}},
            {0x0500000000000002, 1, "Unmatched Forwarder", "", "1.0", {}},
        };
        return games;
    }

    GlGfx gfx_;
    Input pending_;
    bool mouseDown_ = false;
};

}  // namespace

Platform& platform() {
    static PcPlatform p;
    return p;
}

}  // namespace ltnx
