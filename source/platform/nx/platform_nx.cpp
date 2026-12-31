// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include <switch.h>

#include <sys/statvfs.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <cinttypes>
#include <cmath>
#include <map>
#include <mutex>
#include <cstdio>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/album_key.hpp"
#include "core/fs.hpp"
#include "core/game_launch.hpp"
#include "core/joycon.hpp"
#include "core/log.hpp"
#include "core/nacp.hpp"
#include "core/nro.hpp"
#include "core/sysmodules.hpp"
#include "core/watch.hpp"
#include "gfx/dk_gfx.hpp"
#include "platform/nx/app_size.hpp"
#include "platform/nx/shared_screen.hpp"
#include "platform/nx/install_nx.hpp"
#include "platform/nx/pads_nx.hpp"
#include "platform/nx/held_button.hpp"
#include "platform/nx/sound_nx.hpp"
#include "platform/nx/spare_memory.hpp"
#include "platform/nx/usb_nx.hpp"
#include "platform/platform.hpp"
#include "program_nca.hpp"

namespace {
#include "hbl_data.inc"
}

// libnx opens three connections to the SD card service. HeliumNX keeps what it has while a game starts, and the console
// has few of them (about 60 for everything), so one is enough: reads from two threads wait for each other.
extern "C" {
extern u32 __nx_fs_num_sessions;    // NOLINT(bugprone-reserved-identifier): the name libnx has for it
u32 __nx_fs_num_sessions = 1;       // NOLINT(bugprone-reserved-identifier)
}

namespace ltnx {
namespace {

const char* appletTypeName(AppletType t) {
    switch (t) {
        case AppletType_Application: return "Application";
        case AppletType_SystemApplication: return "SystemApplication";
        case AppletType_LibraryApplet: return "LibraryApplet";
        case AppletType_OverlayApplet: return "OverlayApplet";
        case AppletType_SystemApplet: return "SystemApplet";
        default: return "Unknown";
    }
}

static_assert(joycon::kA == HidNpadButton_A && joycon::kStickR == HidNpadButton_StickR && joycon::kMinus == HidNpadButton_Minus && joycon::kDown == HidNpadButton_Down && joycon::kLUp == HidNpadButton_StickLUp &&
              joycon::kRDown == HidNpadButton_StickRDown && joycon::kLeftSL == HidNpadButton_LeftSL && joycon::kRightSR == HidNpadButton_RightSR);

uint32_t mapButtons(u64 k) {
    uint32_t b = 0;
    if (k & HidNpadButton_A) b |= BtnA;
    if (k & HidNpadButton_B) b |= BtnB;
    if (k & HidNpadButton_X) b |= BtnX;
    if (k & HidNpadButton_Y) b |= BtnY;
    if (k & HidNpadButton_L) b |= BtnL;
    if (k & HidNpadButton_R) b |= BtnR;
    if (k & HidNpadButton_ZL) b |= BtnZL;
    if (k & HidNpadButton_ZR) b |= BtnZR;
    if (k & HidNpadButton_Plus) b |= BtnPlus;
    if (k & HidNpadButton_Minus) b |= BtnMinus;
    if (k & HidNpadButton_AnyUp) b |= BtnUp;  // d-pad or either stick
    if (k & HidNpadButton_AnyDown) b |= BtnDown;
    if (k & HidNpadButton_AnyLeft) b |= BtnLeft;
    if (k & HidNpadButton_AnyRight) b |= BtnRight;
    return b;
}

class NxPlatform final : public Platform {
public:
    bool init() override {
        Result rc = romfsInit();
        if (R_FAILED(rc)) {
            LOG("nx: romfsInit failed: 0x%x", rc);
            return false;
        }
        romfsOpen_ = true;
        // The clock has been read by now and runs on without the service. The console has only a few places
        // there: as the HOME menu, HeliumNX would keep one that a homebrew needs, which then ends with 2345-0038.
        timeExit();
        focus_ = appletGetFocusState();
        home_ = appletGetAppletType() == AppletType_SystemApplet;
        openScreen();
        if (home_) {
            Result rc2 = appletLoadAndApplyIdlePolicySettings();  // the sleep timers
            if (R_FAILED(rc2)) LOG("home: idle settings: 0x%x", rc2);
            if (R_FAILED(rc2 = appletRequestToGetForeground())) LOG("home: foreground: 0x%x", rc2);
            openHomeEvents();
        }
        gfx_ = std::make_unique<DkGfx>();
        return true;
    }

    // Where Switch Frame Tap is on, the shared screen is asked for first. Should
    // that ever keep the launcher from showing, the next start does without.
    void openScreen() {
        std::string text;
        const bool wanted = home_ && frameTapEnabled(sdRoot()) && !(fs::readFile("/config/HeliumNX/settings.json", text) && text.find("\"frameTap\": false") != std::string::npos);
        const bool failed = wanted && fs::exists(kScreenTry);
        if (failed) {
            LOG("screen: the last start did not show anything, so this one does without Frame Tap");
            fs::removeFile(kScreenTry);
        }
        frameTapReady_ = trying_ = wanted && !failed && fs::writeFileAtomic(kScreenTry, "1");
        openLauncherScreen(trying_);
        if (home_) LOG("screen: the system's shared screen is %s", trying_ ? "asked for" : "left alone");
    }

    void openServices() override {
        Result rc = 0;
        padConfigureInput(8, HidNpadStyleSet_NpadStandard);  // with 1, a second controller cannot connect (maybe issue 8)
        for (size_t i = 0; i < pads_.size(); ++i) padInitializeWithMask(&pads_[i].state, BITL(i < 8 ? i : size_t(HidNpadIdType_Handheld)));
        hidInitializeTouchScreen();
        settled_ = nowMs() + 300;
        if (R_SUCCEEDED(rc = nsInitialize())) nsOpen_ = true;
        else LOG("nx: nsInitialize failed: 0x%x (no games list)", rc);
        if (R_SUCCEEDED(rc = plInitialize(PlServiceType_User))) plOpen_ = true;
        else LOG("nx: plInitialize failed: 0x%x (no system font fallback)", rc);
        if (R_SUCCEEDED(rc = psmInitialize())) psmOpen_ = true;
        else LOG("nx: psmInitialize failed: 0x%x (no battery)", rc);
        if (home_) applyVibration();
        // The one for games refuses the HOME menu, which is not a game.
        if (home_) rc = accountInitialize(AccountServiceType_System);
        if (!home_ || R_FAILED(rc)) rc = accountInitialize(AccountServiceType_Application);
        if (R_SUCCEEDED(rc)) accOpen_ = true;
        else LOG("nx: accountInitialize failed: 0x%x (no user name)", rc);
    }

    void openSounds() override { sounds_.open(romfsPath(kSoundFile), home_); }
    void playSound(Sound s, int style, float gain) override { sounds_.play(soundClip(s, style), gain, nowMs()); }

    void setMusic(std::vector<Song> songs, bool shuffle) override { sounds_.setMusic(std::move(songs), shuffle); }
    void playMusic(bool on, float gain) override { sounds_.playMusic(on, gain); }
    void nextSong() override { sounds_.nextSong(); }
    std::string currentSong() const override { return sounds_.currentSong(); }

    void shutdown() override {
        sounds_.close();
        closeHomeEvents();
        if (gfx_) gfx_->copyTo(nullptr);
        shared_.close();
        frameTap_.close();
        gfx_.reset();  // NanoVG first: it reads the shared fonts
        // Services opened on first use (the status worker has stopped by now).
        console().close();
        if (tsOpen_) tsExit();
        if (nifmOpen_) nifmExit();
        if (lblOpen_) lblExit();
        if (audOpen_) audctlExit();
        if (setsysOpen_) setsysExit();
        if (splOpen_) splExit();
        if (pmOpen_) pmdmntExit();
        if (pmInfoOpen_) pminfoExit();
        pmInfoOpen_ = false;
        if (spsmOpen_) spsmExit();
        if (padsOpen_) hidsysExit();
        if (vibrationOpen_) hidsysExit();
        vibrationOpen_ = false;
        if (updOpen_) nssuExit();
        padsOpen_ = updOpen_ = false;
        if (pdmOpen_) pdmqryExit();
        pdmOpen_ = false;
        tsOpen_ = nifmOpen_ = lblOpen_ = audOpen_ = setsysOpen_ = splOpen_ = pmOpen_ = spsmOpen_ = false;
        if (plOpen_) plExit();
        plOpen_ = false;
        if (psmOpen_) psmExit();
        psmOpen_ = false;
        if (accOpen_) accountExit();
        accOpen_ = false;
        if (nsOpen_) nsExit();
        nsOpen_ = false;
        if (romfsOpen_) romfsExit();
        romfsOpen_ = false;
    }

    bool waitInput(Input& out, int timeoutMs) override {
        out = {};
        const u64 start = nowMs();
        for (;;) {
            gfx_->setTv(appletGetOperationMode() == AppletOperationMode_Console);
            sounds_.tick(nowMs(), !away_ && frameTapOn_ && frameTap_.seen(), inFront());
            if (home_) {
                noticeWake();
                ++round_;
                pumpHome();
                if (away_ && !event_.sleep && !event_.awake) {  // a game is on screen: only listen for the HOME and power buttons
                    waitsFor_ = "the SD card";
                    tellAlive();
                    waitsFor_ = "a signal";
                    waitForSystem();
                    continue;
                }
                if (away_) {
                    out = std::exchange(event_, {});
                    return true;
                }
                if (trying_) {  // the first picture is on the screen
                    trying_ = false;
                    fs::removeFile(kScreenTry);
                }
                shareScreen();
                if (event_.home || event_.sleep || event_.woke || event_.awake || event_.appEnded || event_.redraw) {
                    out = std::exchange(event_, {});
                    out.redraw = out.redraw || out.home || out.sleep || out.woke || out.appEnded;  // it was drawn already when it is awake
                    return true;
                }
                if (drawAgain()) {
                    out.resized = true;
                    return true;
                }
            } else if (!appletMainLoop()) {
                return false;
            }
            u64 pressed = 0, buttons = 0;
            const bool other = readPads(buttons, pressed);
            const u64 now = nowMs();
            const uint32_t all = mapButtons(buttons);
            if (other) ignored_ |= all;  // SL + SR, which made it a controller of its own
            // What was already held when HeliumNX started is not meant for it.
            ignored_ = now < settled_ ? ignored_ | all : ignored_ & all;
            out.down = mapButtons(pressed) & ~ignored_;
            out.cross = out.down && (pressed & (HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_Left | HidNpadButton_Right));

            // Held direction: repeat after 400 ms, then every 80 ms.
            const uint32_t dirs = BtnUp | BtnDown | BtnLeft | BtnRight;
            const uint32_t held = all & dirs & ~ignored_;
            if (out.down & dirs) {
                repeatAt_ = now + 400;
            } else if (held && now >= repeatAt_) {
                out.down |= held;
                repeatAt_ = now + 80;
            }

            // Touch: report the start, every move while down, and the lift.
            HidTouchScreenState ts {};
            bool touching = hidGetTouchScreenStates(&ts, 1) && ts.count > 0;
            if (!touching) oldTouch_ = false;
            else if (now < settled_) oldTouch_ = true;  // a hand was on the screen before HeliumNX was there
            if (oldTouch_) touching = false;
            if (touching) {
                float x = float(ts.touches[0].x), y = float(ts.touches[0].y);
                if (!touching_) out.touchBegan = true;
                if (!touching_ || x != tx_ || y != ty_) moved_ = true;
                tx_ = x;
                ty_ = y;
            } else if (touching_) {
                out.touchEnded = true;
                moved_ = true;
            }
            out.pinch = pinch(ts);
            touching_ = touching;
            out.touching = touching;
            out.tx = tx_;
            out.ty = ty_;
            bool touchEvent = moved_;
            moved_ = false;

            AppletFocusState f = appletGetFocusState();
            if (f != focus_) {
                focus_ = f;
                if (f == AppletFocusState_InFocus) out.redraw = true;
            }
            out.resized = gfx_->changing();
            if (out.down || out.redraw || out.resized || out.pinch || touchEvent || timeoutMs == 0) return true;
            if (timeoutMs > 0 && nowMs() - start >= u64(timeoutMs)) return true;
            // Nothing to do: sleep about one frame. No GPU work while idle.
            svcSleepThread(16'000'000);
        }
    }

    NVGcontext* nvg() const override { return gfx_ ? gfx_->nvg() : nullptr; }
    NVGcontext* beginFrame() override { return gfx_->beginFrame(); }
    void endFrame() override {
        gfx_->endFrame();
        copiedAt_ = nowMs();
        ++frames_;
    }
    void setFrameTap(bool on) override { frameTapOn_ = on && frameTapReady_; }
    bool frameTapReady() const override { return frameTapReady_; }

    // While somebody watches through Switch Frame Tap: what is on the screen
    // goes to the shared screen too, also when nothing moves.
    // Whoever has a place on the system's shared screen has to fill it: with nothing drawn there, the game's last
    // picture stayed over HeliumNX after the HOME button (issue 6). So each picture goes there too (see endFrame),
    // and for somebody who watches also in between.
    void shareScreen() {
        if (!frameTapReady_) return;
        const u64 now = nowMs();
        const bool watched = frameTapOn_ && frameTap_.watched(now);
        if (!frameTapOn_) frameTap_.close();
        if (!shared_.isOpen()) {
            if (sharedRefused_) return;
            if (!shared_.open()) {
                sharedRefused_ = true;
                return;
            }
            gfx_->copyTo(&shared_);
            event_.redraw = true;
        }
        // Right after waking up and after a game the system does not take pictures yet. The last one has to get there:
        // else the old one stays when nothing moves any more.
        if ((watched && now - copiedAt_ >= 30) || (gfx_->missed() && now - copiedAt_ >= 100)) {
            gfx_->copyAgain();
            copiedAt_ = now;
        }
    }
    float pixelScale() const override { return gfx_->scale(); }

    std::string romfsPath(const char* rel) const override { return std::string("romfs:/") + rel; }
    std::string sdRoot() const override { return "sdmc:"; }

    SystemInfo systemInfo() const override {
        SystemInfo si;
        AppletType t = appletGetAppletType();
        si.appletType = appletTypeName(t);
        si.appletMode = t != AppletType_Application && t != AppletType_SystemApplication && t != AppletType_SystemApplet;  // the last one: the HOME menu
        svcGetInfo(&si.memTotal, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
        svcGetInfo(&si.memUsed, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
        return si;
    }

    std::vector<FontBlob> systemFonts() const override {
        std::vector<FontBlob> out;
        if (!plOpen_) return out;
        static const struct { PlSharedFontType type; const char* name; } kFonts[] = {
            {PlSharedFontType_Standard, "sys-standard"},
            {PlSharedFontType_NintendoExt, "sys-nintendo"},
            {PlSharedFontType_KO, "sys-korean"},
            {PlSharedFontType_ChineseSimplified, "sys-zh-hans"},
            {PlSharedFontType_ExtChineseSimplified, "sys-zh-hans-ext"},
            {PlSharedFontType_ChineseTraditional, "sys-zh-hant"},
        };
        for (const auto& f : kFonts) {
            PlFontData d {};
            if (R_SUCCEEDED(plGetSharedFontByType(&d, f.type)) && d.address && d.size)
                out.push_back({f.name, d.address, d.size});
        }
        return out;
    }

    std::vector<GameInfo> listGameRecords() override {
        std::vector<GameInfo> out;
        if (!nsOpen_) return out;
        NsApplicationRecord records[64];
        for (s32 offset = 0;;) {
            s32 count = 0;
            Result rc = nsListApplicationRecord(records, 64, offset, &count);
            if (R_FAILED(rc)) {
                LOG("nx: nsListApplicationRecord failed: 0x%x", rc);
                break;
            }
            for (s32 i = 0; i < count; ++i) {
                GameInfo g;
                g.appId = records[i].application_id;
                g.lastUpdated = records[i].last_updated;
                out.push_back(g);
            }
            if (count < 64) break;
            offset += count;
        }
        return out;
    }

    bool loadGameControl(uint64_t appId, GameInfo& g, std::vector<uint8_t>& icon) override {
        icon.clear();
        if (!nsOpen_) return false;
        auto control = std::make_unique<NsApplicationControlData>();  // 0x24000 bytes
        u64 size = 0;
        Result rc = nsGetApplicationControlData(NsApplicationControlSource_Storage, appId, control.get(),
                                                sizeof(*control), &size);
        if (R_FAILED(rc) || size < sizeof(control->nacp)) {
            LOG("nx: no control data for %016" PRIX64 ": 0x%x", appId, rc);
            return false;
        }
        if (!normalizeNacpLanguages(reinterpret_cast<uint8_t*>(&control->nacp), sizeof(control->nacp)))
            LOG("nx: could not unpack the name of %016" PRIX64, appId);
        NacpLanguageEntry* lang = nullptr;
        if (R_SUCCEEDED(nacpGetLanguageEntry(&control->nacp, &lang)) && lang) {
            g.name = cleanString(lang->name, sizeof(lang->name));
            g.author = cleanString(lang->author, sizeof(lang->author));
        }
        g.version = cleanString(control->nacp.display_version, sizeof(control->nacp.display_version));
        size_t iconSize = size - sizeof(control->nacp);
        if (iconSize > 0 && iconSize <= sizeof(control->icon)) icon.assign(control->icon, control->icon + iconSize);
        return true;
    }

    std::string userName() override {
        AccountProfileBase base {};
        if (!loadProfile(base)) return {};
        return cleanString(base.nickname, sizeof(base.nickname));
    }
    std::string userId() override {
        AccountUid uid {};
        return currentUser(uid) ? uidText(uid) : std::string();
    }
    bool setUser(const std::string& id) override {
        AccountUid uid {};
        return accOpen_ && findUser(id, uid) && fs::writeFileAtomic(kUserFile, id);
    }


    int batteryPercent() override {
        u32 pct = 0;
        if (!psmOpen_ || R_FAILED(psmGetBatteryChargePercentage(&pct))) return -1;
        return int(pct);
    }
    bool charging() override {
        PsmChargerType charger {};
        return psmOpen_ && R_SUCCEEDED(psmGetChargerType(&charger)) && charger != PsmChargerType_Unconnected;
    }

    // ---- Status ( worker thread) ----

    SystemStatus readStatus() override {
        SystemStatus st;
        struct statvfs vfs {};
        if (statvfs("sdmc:/", &vfs) == 0 && vfs.f_blocks) {
            st.hasSd = true;
            st.sdTotal = uint64_t(vfs.f_blocks) * vfs.f_frsize;
            st.sdFree = uint64_t(vfs.f_bavail) * vfs.f_frsize;
        }
        if (openOnce(tsTried_, tsOpen_, "ts", [] { return tsInitialize(); })) {
            // 10.0.0+: sessions give a float; older firmware: the plain call.
            auto read = [&](TsLocation loc, u32 code, float& out) {
                TsSession session;
                if (hosversionAtLeast(10, 0, 0) && R_SUCCEEDED(tsOpenSession(&session, code))) {
                    float t = 0;
                    Result rc = tsSessionGetTemperature(&session, &t);
                    tsSessionClose(&session);
                    if (R_SUCCEEDED(rc)) {
                        out = t;
                        return true;
                    }
                }
                s32 t = 0;
                if (R_FAILED(tsGetTemperature(loc, &t))) return false;
                out = float(t);
                return true;
            };
            st.hasTemp = read(TsLocation_External, TsDeviceCode_LocationExternal, st.socC);
            st.hasPcbTemp = read(TsLocation_Internal, TsDeviceCode_LocationInternal, st.pcbC);
        }
        if (openNifm()) {
            NifmInternetConnectionType type {};
            NifmInternetConnectionStatus status {};
            u32 strength = 0;
            st.hasNet = true;
            if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status))) {
                st.connected = status == NifmInternetConnectionStatus_Connected;
                st.wired = type == NifmInternetConnectionType_Ethernet;
                st.wifiBars = int(std::min<u32>(strength, 3));
            }
            u32 ip = 0;
            if (R_SUCCEEDED(nifmGetCurrentIpAddress(&ip)) && ip) {
                char buf[16];
                std::snprintf(buf, sizeof buf, "%u.%u.%u.%u", ip & 0xff, (ip >> 8) & 0xff, (ip >> 16) & 0xff, ip >> 24);
                st.ip = buf;
            }
        }
        readGames(st);
        if (openOnce(padsTried_, padsOpen_, "hid:sys", [] { return hidsysInitialize(); })) {
            HidsysUniquePadId ids[16] {};
            s32 n = 0;
            if (R_SUCCEEDED(hidsysGetUniquePadIds(ids, 16, &n)))
                for (s32 i = 0; i < std::min(n, 16); ++i) {
                    HidsysUniquePadType type {};
                    if (R_FAILED(hidsysGetUniquePadType(ids[i], &type))) continue;
                    if (const char* name = padName(type)) st.pads.emplace_back(name);
                }
        }
        // Looked up once a minute: it asks the service that downloads them.
        if (statusRound_ % 12 == 0 && openOnce(updTried_, updOpen_, "ns:su", [] { return nssuInitialize(); })) {
            NsBackgroundNetworkUpdateState state {};
            consoleUpdate_ = R_SUCCEEDED(nssuGetBackgroundNetworkUpdateState(&state)) ? int(state) : -1;
        }
        st.consoleUpdate = consoleUpdate_;
        ++statusRound_;
        st.battery = batteryPercent();
        st.charging = charging();
        return st;
    }

    // The game card, and what is being downloaded. Status worker only.
    void readGames(SystemStatus& st) {
        if (!nsOpen_) return;
        bool in = false;
        if (R_SUCCEEDED(nsIsGameCardInserted(&in))) {
            st.card = in;
            u64 ids[8] {};
            s32 n = 0;
            if (in && R_SUCCEEDED(nsListApplicationIdOnGameCard(ids, 8, &n))) st.cardApps.assign(ids, ids + std::clamp<s32>(n, 0, 8));
        }
        // With nothing coming in, every 15 s will do.
        if (viewsRefused_ || (!downloading_ && statusRound_ % 3)) return;
        const auto games = listGameRecords();
        std::vector<NsApplicationView> views(32);
        u64 ids[32];
        for (size_t at = 0; at < games.size(); at += 32) {
            const s32 n = s32(std::min<size_t>(32, games.size() - at));
            for (s32 i = 0; i < n; ++i) ids[i] = games[at + size_t(i)].appId;
            if (const Result rc = nsGetApplicationView(views.data(), ids, n); R_FAILED(rc)) {
                LOG("nx: download list: 0x%x", rc);
                viewsRefused_ = true;
                break;
            }
            for (s32 i = 0; i < n; ++i) {
                static_assert(sizeof(NsApplicationView) == 0x50);
                uint8_t raw[0x50];
                std::memcpy(raw, &views[size_t(i)], sizeof raw);
                if (GameDownload d; parseDownload(raw, d)) st.downloads.push_back(d);
            }
        }
        downloading_ = !st.downloads.empty();
    }

    // ---- Quick settings ----

    bool getBrightness(float& v) override {
        return openOnce(lblTried_, lblOpen_, "lbl", [] { return lblInitialize(); }) &&
               R_SUCCEEDED(lblGetCurrentBrightnessSetting(&v));
    }
    bool setBrightness(float v) override {
        if (!openOnce(lblTried_, lblOpen_, "lbl", [] { return lblInitialize(); })) return false;
        bool autoOn = false;  // a manual level only sticks with auto-brightness off
        if (R_SUCCEEDED(lblIsAutoBrightnessControlEnabled(&autoOn)) && autoOn) lblDisableAutoBrightnessControl();
        return R_SUCCEEDED(lblSetCurrentBrightnessSetting(std::clamp(v, 0.0f, 1.0f)));
    }
    void saveBrightness() override {
        if (lblOpen_) lblSaveCurrentSetting();
    }
    bool getAutoBrightness(bool& on) override {
        bool sensor = false;  // Switch Lite has no light sensor: hide the toggle there
        return openOnce(lblTried_, lblOpen_, "lbl", [] { return lblInitialize(); }) &&
               R_SUCCEEDED(lblIsAmbientLightSensorAvailable(&sensor)) && sensor &&
               R_SUCCEEDED(lblIsAutoBrightnessControlEnabled(&on));
    }
    bool setAutoBrightness(bool on) override {
        if (!openOnce(lblTried_, lblOpen_, "lbl", [] { return lblInitialize(); })) return false;
        Result rc = on ? lblEnableAutoBrightnessControl() : lblDisableAutoBrightnessControl();
        if (R_SUCCEEDED(rc)) lblSaveCurrentSetting();
        return R_SUCCEEDED(rc);
    }
    bool getVolume(float& v) override {
        AudioTarget target {};
        s32 vol = 0, lo = 0, hi = 0;
        if (!openOnce(audTried_, audOpen_, "audctl", [] { return audctlInitialize(); }) ||
            R_FAILED(audctlGetActiveOutputTarget(&target)) || R_FAILED(audctlGetTargetVolume(&vol, target)) ||
            R_FAILED(audctlGetTargetVolumeMin(&lo)) || R_FAILED(audctlGetTargetVolumeMax(&hi)) || hi <= lo)
            return false;
        // Muted, the system keeps the last step (1 of 15 = 7%) and sets a flag.
        bool mute = false;
        audctlIsTargetMute(&mute, target);
        v = mute ? 0.0f : float(vol - lo) / float(hi - lo);
        return true;
    }
    bool setVolume(float v) override {
        AudioTarget target {};
        s32 lo = 0, hi = 0;
        if (!openOnce(audTried_, audOpen_, "audctl", [] { return audctlInitialize(); }) ||
            R_FAILED(audctlGetActiveOutputTarget(&target)) || R_FAILED(audctlGetTargetVolumeMin(&lo)) ||
            R_FAILED(audctlGetTargetVolumeMax(&hi)))
            return false;
        s32 vol = lo + s32(std::lround(std::clamp(v, 0.0f, 1.0f) * float(hi - lo)));
        if (R_FAILED(audctlSetTargetVolume(target, vol))) return false;
        bool mute = false;  // raising the slider must be heard; 0 leaves the flag alone
        if (vol > lo && R_SUCCEEDED(audctlIsTargetMute(&mute, target)) && mute) audctlSetTargetMute(target, false);
        return true;
    }
    bool getWifi(bool& on) override { return openNifm() && R_SUCCEEDED(nifmIsWirelessCommunicationEnabled(&on)); }
    bool setWifi(bool on) override {
        if (!openNifm()) return false;
        Result rc = nifmSetWirelessCommunicationEnabled(on);
        if (R_FAILED(rc)) LOG("nx: Wi-Fi switch refused: 0x%x", rc);
        return R_SUCCEEDED(rc);
    }
    // Sleep: an application asks with RequestToSleep (10.0.0+); a library applet
    // starts the sleep sequence itself (15.0.0+). See applet.h.
    bool canSleep() override {
        if (home_) return true;
        return appletGetAppletType() == AppletType_LibraryApplet ? hosversionAtLeast(15, 0, 0)
                                                                 : hosversionAtLeast(10, 0, 0);
    }
    bool sleep(std::string& error) override {
        Result rc = home_ || appletGetAppletType() == AppletType_LibraryApplet ? appletStartSleepSequence(true)
                                                                       : appletRequestToSleep();
        if (R_FAILED(rc)) error = "The system did not go to sleep (error 0x" + hex(rc) + ").";
        else if (home_) sleptAt_ = askedAt_ = nowMs(), sleptClock_ = std::time(nullptr), sleeps_ = 0, upMs_ = 0;
        return R_SUCCEEDED(rc);
    }
    bool canReboot() override { return true; }
    bool reboot(std::string& error) override {
        LOG("reboot requested");
        if (home_ && R_SUCCEEDED(appletStartRebootSequence())) return waitForEnd(error);
        log::close();  // nothing after this point reaches the SD card
        Result rc = 0;
        if (openOnce(spsmTried_, spsmOpen_, "spsm", [] { return spsmInitialize(); })) rc = spsmShutdown(true);
        if (!spsmOpen_ || R_FAILED(rc)) {
            if (R_SUCCEEDED(bpcInitialize())) {
                rc = bpcRebootSystem();
                bpcExit();
            }
        }
        log::open();
        error = "The system refused to reboot (error 0x" + hex(rc) + ").";
        LOG("reboot failed: 0x%x", rc);
        return false;  // only reached when both ways failed
    }

    // ---- Settings ----

    SystemFacts systemFacts() override {
        SystemFacts f;
        if (openOnce(setsysTried_, setsysOpen_, "setsys", [] { return setsysInitialize(); })) {
            SetSysFirmwareVersion fw {};
            if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw))) {
                f.firmware = fw.display_version;
                f.firmware.resize(std::min(f.firmware.size(), f.firmware.find('|')));  // Atmosphere adds its own, which has a row already
            }
            u8 usb3 = 0;  // Atmosphere answers this one from its own settings
            u64 size = 0;
            if (R_SUCCEEDED(setsysGetSettingsItemValue("usb", "usb30_force_enabled", &usb3, sizeof usb3, &size)) && size == sizeof usb3)
                f.usb3 = usb3 ? 1 : 0;
        }
        // Exosphère's own config items (not in libnx): 65000 = API version,
        // 65007 = emuMMC type. From Atmosphère's sources; [verify] on console.
        if (openOnce(splTried_, splOpen_, "spl", [] { return splInitialize(); })) {
            u64 v = 0;
            if (R_SUCCEEDED(splGetConfig(SplConfigItem(65000), &v))) {
                char buf[24];
                std::snprintf(buf, sizeof buf, "%u.%u.%u", unsigned((v >> 56) & 0xff), unsigned((v >> 48) & 0xff),
                              unsigned((v >> 40) & 0xff));
                f.atmosphere = buf;
            }
            if (R_SUCCEEDED(splGetConfig(SplConfigItem(65007), &v))) f.storage = v ? "emuMMC" : "sysMMC";
        }
        return f;
    }

    bool isProgramRunning(uint64_t programId, bool& known) override {
        known = false;
        if (!openOnce(pmTried_, pmOpen_, "pmdmnt", [] { return pmdmntInitialize(); })) return false;
        u64 pid = 0;
        Result rc = pmdmntGetProcessId(&pid, programId);
        known = true;
        return R_SUCCEEDED(rc);
    }

    // ---- MTP ----
    std::unique_ptr<mtp::Pipe> openUsb(std::string& error) override { return openUsbPort(error); }
    void keepRunning(bool on) override {
        if (appletGetAppletType() != AppletType_Application) return;
        const Result rc = appletSetFocusHandlingMode(on ? AppletFocusHandlingMode_NoSuspend : AppletFocusHandlingMode_SuspendHomeSleep);
        if (R_FAILED(rc)) LOG("usb: keep running %d: 0x%x", int(on), rc);
    }
    void keepAwake(bool on) override {
        keepAwake_ = on;
        const Result rc = appletSetAutoSleepDisabled(on);
        if (R_FAILED(rc)) LOG("usb: stay awake %d: 0x%x", int(on), rc);
    }
    void openBundle(bool open) override {
        if (open == romfsOpen_) return;
        if (!open) {
            romfsExit();
            romfsOpen_ = false;
        } else if (const Result rc = romfsInit(); R_SUCCEEDED(rc)) {
            romfsOpen_ = true;
        } else {
            LOG("usb: romfsInit: 0x%x", rc);
        }
    }
    bool createBigFile(const std::string& realPath) override {
        const Result rc = fsdevCreateFile(realPath.c_str(), 0, FsCreateOption_BigFile);
        if (R_FAILED(rc)) LOG("usb: big file: 0x%x", rc);
        return R_SUCCEEDED(rc);
    }


    void setupWorkerThread(int worker) const override {
        const s32 core = worker == 0 ? 1 : 2;  // the main thread runs on core 0
        Result rc = svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core);
        if (R_FAILED(rc)) LOG("nx: worker %d stays on its core: 0x%x", worker, rc);
        svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2D);  // one step below the main thread
    }

    bool keyboard(const std::string& guide, const std::string& initial, size_t maxLen, std::string& out) override {
        SwkbdConfig kbd;
        Result rc = swkbdCreate(&kbd, 0);
        if (R_FAILED(rc)) {
            LOG("keyboard: could not open: 0x%x", rc);
            return false;
        }
        swkbdConfigMakePresetDefault(&kbd);
        swkbdConfigSetGuideText(&kbd, guide.c_str());
        swkbdConfigSetInitialText(&kbd, initial.c_str());
        swkbdConfigSetStringLenMax(&kbd, u32(maxLen));
        std::vector<char> buf(maxLen * 4 + 1);  // UTF-8: up to 4 bytes a character
        rc = swkbdShow(&kbd, buf.data(), buf.size());
        swkbdClose(&kbd);
        if (R_FAILED(rc)) return false;  // cancelled (or failed): nothing changes
        out = buf.data();
        return true;
    }

    bool launchNro(const std::string& sdPath, const std::string& args, std::string& error) override {
        if (!envHasNextLoad()) {
            error = "This homebrew loader cannot start other homebrew.";
            return false;
        }
        const std::string path = "sdmc:" + sdPath;
        // argv[0] is the NRO path; quoted when it has spaces, as hbmenu and sphaira do.
        std::string argv = path.find(' ') != std::string::npos ? "\"" + path + "\"" : path;
        if (!args.empty()) argv += " " + args;
        // hbloader's buffers: 512 bytes for the path, 2048 for argv, both with the NUL.
        if (path.size() >= 512 || argv.size() >= 2048) {
            error = "The path or arguments are too long.";
            return false;
        }
        Result rc = envSetNextLoad(path.c_str(), argv.c_str());
        if (R_FAILED(rc)) {
            error = "Could not set the next app (error 0x" + hex(rc) + ").";
            return false;
        }
        LOG("launch: nro %s argv [%s]", path.c_str(), argv.c_str());
        return true;
    }

    bool openSetsys() { return openOnce(setsysTried_, setsysOpen_, "setsys", [] { return setsysInitialize(); }); }

    bool getBluetooth(bool& on) override { return openSetsys() && R_SUCCEEDED(setsysGetBluetoothEnableFlag(&on)); }
    bool setBluetooth(bool on) override {
        const Result rc = openSetsys() ? setsysSetBluetoothEnableFlag(on) : MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
        LOG("nx: Bluetooth %s: 0x%x", on ? "on" : "off", rc);
        return R_SUCCEEDED(rc);
    }
    bool getNfc(bool& on) override { return openSetsys() && R_SUCCEEDED(setsysGetNfcEnableFlag(&on)); }
    bool setNfc(bool on) override { return openSetsys() && R_SUCCEEDED(setsysSetNfcEnableFlag(on)); }
    // There are two: the saved setting, and what the controllers do now (hid:sys 510 and 511, not in libnx).
    // Only the first changed: the other one stays until a restart, and the system can save it over the first.
    bool getVibration(bool& on) override {
        float saved = 0, now = 0;
        const bool known = openSetsys() && R_SUCCEEDED(setsysGetVibrationMasterVolume(&saved));
        const bool live = openVibration() && R_SUCCEEDED(serviceDispatchOut(hidsysGetServiceSession(), 511, now));
        on = (live ? now : saved) > 0;
        return known || live;
    }
    bool setVibration(bool on) override {
        const float v = on ? 1.0f : 0.0f;
        const Result none = MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
        const Result live = openVibration() ? serviceDispatchIn(hidsysGetServiceSession(), 510, v) : none;
        const Result saved = openSetsys() ? setsysSetVibrationMasterVolume(v) : none;
        LOG("nx: vibration %s: now 0x%x, saved 0x%x", on ? "on" : "off", live, saved);
        return R_SUCCEEDED(saved);
    }
    // After a boot the controllers vibrate until the HOME menu tells them what is saved.
    void applyVibration() {
        float saved = 1, now = 1;
        if (!openSetsys() || R_FAILED(setsysGetVibrationMasterVolume(&saved)) || !openVibration()) return;
        if (R_FAILED(serviceDispatchOut(hidsysGetServiceSession(), 511, now)) || now == saved) return;
        const Result rc = serviceDispatchIn(hidsysGetServiceSession(), 510, saved);
        LOG("nx: vibration was %.2f, saved is %.2f: 0x%x", double(now), double(saved), rc);
    }
    // Its own flag: the status worker opens the same service.
    bool openVibration() { return openOnce(vibrationTried_, vibrationOpen_, "hid:sys", [] { return hidsysInitialize(); }); }
    bool getStayAwake(bool& on) override {
        SetSysSleepSettings st {};
        if (!openSetsys() || R_FAILED(setsysGetSleepSettings(&st))) return false;
        on = st.handheld_sleep_plan == SetSysHandheldSleepPlan_Never && st.console_sleep_plan == SetSysConsoleSleepPlan_Never;
        return true;
    }
    bool setStayAwake(bool on, int& savedHandheld, int& savedConsole) override {
        SetSysSleepSettings st {};
        if (!openSetsys() || R_FAILED(setsysGetSleepSettings(&st))) return false;
        if (on) {
            savedHandheld = st.handheld_sleep_plan;
            savedConsole = st.console_sleep_plan;
            st.handheld_sleep_plan = SetSysHandheldSleepPlan_Never;
            st.console_sleep_plan = SetSysConsoleSleepPlan_Never;
        } else {  // back to what it was, or the system defaults (10 min, 1 hour)
            st.handheld_sleep_plan = savedHandheld >= 0 && savedHandheld < 5 ? savedHandheld : SetSysHandheldSleepPlan_10Min;
            st.console_sleep_plan = savedConsole >= 0 && savedConsole < 5 ? savedConsole : SetSysConsoleSleepPlan_1Hour;
        }
        return R_SUCCEEDED(setsysSetSleepSettings(&st));
    }
    // Every controller by itself, since one Joy-Con has its buttons turned. True: another kind of controller than before.
    bool readPads(u64& buttons, u64& pressed) {
        bool other = false;
        int left = -1, right = -1;  // one that is on its own, with its L or R held
        for (int i = 0; i < int(pads_.size()); ++i) {
            Pad& p = pads_[size_t(i)];
            padUpdate(&p.state);
            const u32 style = padGetStyleSet(&p.state), has = padGetAttributes(&p.state);
            u64 k = padGetButtons(&p.state);
            if (style != p.style) LOG("nx: controller %d is now %x", i + 1, style), other = true;
            p.style = style;
            if (i < 8 && (style & HidNpadStyleTag_NpadJoyDual)) {
                // SL + SR: this Joy-Con on its own, as on Nintendo's HOME menu.
                const bool l = (k & HidNpadButton_LeftSL) && (k & HidNpadButton_LeftSR), r = (k & HidNpadButton_RightSL) && (k & HidNpadButton_RightSR);
                if (l != r && !p.asked && !away_) {
                    const Result rc = hidSetNpadJoyAssignmentModeSingle(HidNpadIdType(i), l ? HidNpadJoyDeviceType_Left : HidNpadJoyDeviceType_Right);
                    LOG("nx: controller %d: the %s Joy-Con on its own: 0x%x", i + 1, l ? "left" : "right", rc);
                    p.asked = true, split_ = true, other = true;
                }
                if (!l && !r) p.asked = false;
            } else if (style & (HidNpadStyleTag_NpadJoyLeft | HidNpadStyleTag_NpadJoyRight)) {
                const bool l = style & HidNpadStyleTag_NpadJoyLeft;
                if (k & (l ? HidNpadButton_L : HidNpadButton_R)) (l ? left : right) = i;
                k = joycon::sideways(k, l);
            }
            if (i == 8 && split_ && !away_ && (has & HidNpadAttribute_IsLeftConnected) && (has & HidNpadAttribute_IsRightConnected)) {
                split_ = false;  // both are on the console: a pair again
                for (int n = 0; n < 8; ++n) hidSetNpadJoyAssignmentModeDual(HidNpadIdType(n));
            }
            pressed |= k & ~p.held;
            p.held = k;
            buttons |= k;
        }
        if (left >= 0 && right >= 0 && !away_) {  // L on the one and R on the other: a pair
            const auto a = HidNpadIdType(std::min(left, right)), b = HidNpadIdType(std::max(left, right));
            hidSetNpadJoyAssignmentModeDual(a), hidSetNpadJoyAssignmentModeDual(b);
            const Result rc = hidMergeSingleJoyAsDualJoy(a, b);
            LOG("nx: controllers %d and %d are a pair: 0x%x", int(a) + 1, int(b) + 1, rc);
            other = true;
        }
        return other;
    }
    bool canShowControllers() override { return true; }
    // Is a Joy-Con connected that is a controller on its own? Also tells the log what is connected.
    static bool loneJoyCon() {
        bool lone = false;
        std::string pads;
        for (int i = 0; i < 8; ++i) {
            const u32 style = hidGetNpadStyleSet(HidNpadIdType(HidNpadIdType_No1 + i));
            if (style) pads += " " + std::to_string(i + 1) + ":" + hex(style);
            lone = lone || (style & (HidNpadStyleTag_NpadJoyLeft | HidNpadStyleTag_NpadJoyRight));
        }
        LOG("nx: controllers now:%s", pads.c_str());
        return lone;
    }
    void showControllers() override {
        HidLaControllerSupportArg arg;
        hidLaCreateControllerSupportArg(&arg);
        arg.hdr.player_count_max = 8;  // as many as HeliumNX accepts
        // Lets go of all controllers first, as Nintendo's HOME menu does. Otherwise two Joy-Con that are one
        // controller stay that way, and cannot be used on their own.
        arg.hdr.enable_take_over_connection = 0;
        HidLaControllerSupportResultInfo info {};
        // As the HOME menu opens it. The one for games closes at once when the controllers are fine already.
        // One Joy-Con is held sideways there (SL + SR), as on Nintendo's HOME menu. HeliumNX itself wants it upright.
        // Its A then sits where B is, and pressed on "Change Grip/Order" that closes the screen. So with one the
        // screen opens without that menu (the last argument; not documented, seen on a console).
        const bool lone = loneJoyCon();
        HidNpadJoyHoldType before = HidNpadJoyHoldType_Vertical;
        const bool known = R_SUCCEEDED(hidGetNpadJoyHoldType(&before));
        hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);
        const u64 from = nowMs();
        const Result rc = hidLaShowControllerSupportForSystem(&info, &arg, !lone);
        if (known) hidSetNpadJoyHoldType(before);
        // 0x5d59 is also what closing it with B gives: only the time tells whether it closed by itself.
        LOG("nx: controller screen: 0x%x, %d players, open for %llu ms", rc, int(info.player_count), static_cast<unsigned long long>(nowMs() - from));
    }
    void freePictureMemory() override {
        if (const u64 freed = gfx_->trim()) LOG("memory: %" PRIu64 " MB of empty picture memory freed", freed >> 20);
    }
    bool canOpenAlbum() override { return true; }
    bool openAlbum(std::string& error, const std::function<void()>& dropPictures) override {
        std::string ini;
        fs::readFile("/atmosphere/config/override_config.ini", ini, 64 * 1024);
        const std::string name = albumButton(ini);
        static constexpr std::array<std::pair<std::string_view, u64>, 8> kButtons {{{"L", HidNpadButton_L}, {"R", HidNpadButton_R}, {"ZL", HidNpadButton_ZL}, {"ZR", HidNpadButton_ZR},
                                                                                    {"A", HidNpadButton_A}, {"B", HidNpadButton_B}, {"X", HidNpadButton_X}, {"Y", HidNpadButton_Y}}};
        const auto it = std::find_if(kButtons.begin(), kButtons.end(), [&](const auto& b) { return b.first == name; });
        const u64 button = it == kButtons.end() ? 0 : it->second;
        std::unique_ptr<HeldButton> hold;
        if (!name.empty() && !(button && HeldButton::isHeld(button))) {
            if (button) hold = std::make_unique<HeldButton>(button);
            if (!hold || !hold->held()) {  // else the homebrew menu would open
                error = "Hold " + name + " and open the album again.";
                return false;
            }
        }
        std::unique_ptr<SpareMemory> spare;
        if (appletGetAppletType() != AppletType_Application && !makeRoomForAlbum(spare, dropPictures)) {
            LOG("nx: album: not opened, %s", appletMemory().c_str());
            error = "Not enough memory for the album. Restart the Switch and try again.";
            return false;
        }
        // Written down before each step: when the console hangs, the log ends at the step that did it.
        LOG("nx: album: opens, button %s%s, %s", name.empty() ? "none" : name.c_str(), hold ? " held by HeliumNX" : "", appletMemory().c_str());
        log::keep();
        AppletHolder album {};
        LibAppletArgs args;
        const u8 what = home_ ? AlbumLaArg_ShowAllAlbumFilesForHomeMenu : AlbumLaArg_ShowAllAlbumFiles;
        Result rc = appletCreateLibraryApplet(&album, AppletId_LibraryAppletPhotoViewer, LibAppletMode_AllForeground);
        if (R_SUCCEEDED(rc)) {
            libappletArgsCreate(&args, 0x10000);
            libappletArgsSetPlayStartupSound(&args, home_);
            rc = libappletArgsPush(&args, &album);
            if (R_SUCCEEDED(rc)) rc = libappletPushInData(&album, &what, sizeof what);
            if (R_SUCCEEDED(rc)) rc = appletHolderStart(&album);
            if (R_SUCCEEDED(rc)) waitForAlbum(album, hold);
            appletHolderClose(&album);
        }
        spare.reset();
        LOG("nx: album: closed, 0x%x, %s", rc, appletMemory().c_str());
        if (R_FAILED(rc)) error = "Nintendo's album did not open.";
        return R_SUCCEEDED(rc);
    }
    bool canPowerOff() override { return canReboot(); }
    bool powerOff(std::string& error) override {
        LOG("power off requested");
        if (home_ && R_SUCCEEDED(appletStartShutdownSequence())) return waitForEnd(error);
        log::close();
        Result rc = MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
        if (openOnce(spsmTried_, spsmOpen_, "spsm", [] { return spsmInitialize(); })) rc = spsmShutdown(false);
        if (R_FAILED(rc) && R_SUCCEEDED(bpcInitialize())) {
            rc = bpcShutdownSystem();
            bpcExit();
        }
        log::open();
        error = "The system refused to power off (error 0x" + hex(rc) + ").";
        LOG("%s", error.c_str());
        return false;
    }

    ProcessShape processShape() const override {
        ProcessShape s;
        u64 mask = 0, aslrAddr = 0, aslrSize = 0, pid = 0;
        if (R_SUCCEEDED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0))) s.cores = (mask & 0x8) ? 4 : 3;
        if (R_SUCCEEDED(svcGetInfo(&aslrAddr, InfoType_AslrRegionAddress, CUR_PROCESS_HANDLE, 0)) &&
            R_SUCCEEDED(svcGetInfo(&aslrSize, InfoType_AslrRegionSize, CUR_PROCESS_HANDLE, 0))) {
            const u64 end = aslrAddr + aslrSize;
            s.addressSpace = end > (1ULL << 36) ? 39 : end > (1ULL << 32) ? 36 : 32;
        }
        if (R_SUCCEEDED(svcGetInfo(&pid, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0))) s.programId = pid;
        return s;
    }

    bool openPdm() {
        const std::lock_guard lock(pdmLock_);
        return openOnce(pdmTried_, pdmOpen_, "pdm:qry", [] { return pdmqryInitialize(); });
    }
    bool playStats(uint64_t appId, const std::string& user, uint64_t& minutes, uint64_t& lastPlayed) override {
        AccountUid uid {};
        if (!openPdm() || (!user.empty() && (!accOpen_ || !findUser(user, uid)))) return false;
        PdmPlayStatistics st {};
        Result rc = user.empty() ? pdmqryQueryPlayStatisticsByApplicationId(appId, false, &st)
                                 : pdmqryQueryPlayStatisticsByApplicationIdAndUserAccountId(appId, uid, false, &st);
        if (R_FAILED(rc)) return false;
        const bool played = st.playtime || st.total_launches;
        minutes = played ? st.playtime / 60'000'000'000ULL : 0;
        lastPlayed = played ? st.last_timestamp_user : 0;
        return true;
    }

    bool focusEvents(uint64_t programId, uint64_t since, std::vector<FocusEvent>& out) override {
        out.clear();
        if (!openPdm()) return false;
        s32 total = 0, first = 0, last = 0;
        Result rc = pdmqryGetAvailablePlayEventRange(&total, &first, &last);
        if (R_FAILED(rc)) {
            LOG("nx: play event range: 0x%x", rc);
            return false;
        }
        u64 slept = 0, asleepAt = 0;
        std::vector<PdmPlayEvent> buf(256);
        for (s32 at = std::max(first, last - 2000); at <= last;) {  // the newest 2000 entries
            s32 n = 0;
            rc = pdmqryQueryPlayEvent(at, buf.data(), s32(buf.size()), &n);
            if (R_FAILED(rc)) {
                LOG("nx: play events: 0x%x", rc);
                return false;
            }
            if (n <= 0) break;
            for (s32 i = 0; i < n; ++i) {
                const PdmPlayEvent& e = buf[size_t(i)];
                if (e.timestamp_user < since) continue;
                if (e.play_event_type == PdmPlayEventType_PowerStateChange) {
                    const u8 state = e.event_data.power_state_change.value;  // 2: goes to sleep, 3: awake (seen on 22.1.0)
                    if (state == 2) asleepAt = e.timestamp_user;
                    if (state == 3 && asleepAt) slept += e.timestamp_user - std::min(asleepAt, e.timestamp_user), asleepAt = 0;
                    if (state == 2 || state == 3) out.push_back({state == 2 ? FocusEvent::Type::Sleep : FocusEvent::Type::Wake, e.timestamp_user});
                }
                if (e.play_event_type != PdmPlayEventType_Applet) continue;
                const auto& a = e.event_data.applet;
                const u64 id = (u64(a.program_id[0]) << 32) | a.program_id[1];  // the words are swapped
                if (id != programId) continue;
                using T = FocusEvent::Type;
                const T type = a.event_type == PdmAppletEventType_Launch    ? T::Launch
                               : a.event_type == PdmAppletEventType_InFocus ? T::InFocus
                               : a.event_type == PdmAppletEventType_OutOfFocus || a.event_type == PdmAppletEventType_OutOfFocus4
                                   ? T::OutOfFocus
                                   : T::Exit;
                out.push_back({type, e.timestamp_user});
            }
            at += n;
        }
        if (slept) LOG("nx: %" PRIu64 " s of that asleep", slept);
        return true;
    }

    // As an applet (from the Album), every start hands the game a message, even an empty one. Games made with Carafe
    // take that for a shortcut to another game, and stop.
    bool needsDetour(uint64_t appId) override {
        FsStorage storage {};
        if (home_ || appletGetAppletType() != AppletType_LibraryApplet || !isForwarderId(appId) || R_FAILED(fsOpenDataStorageByProgramId(&storage, appId))) return false;
        if (R_FAILED(romfsMountFromStorage(storage, 0, "game"))) return false;
        const bool carafe = access("game:/carafe/argv", F_OK) == 0;
        romfsUnmount("game");
        return carafe;
    }

    bool forwarderTarget(GameInfo& g) override {
        const uint64_t appId = g.appId;
        // The system opens the forwarder's own files for us.
        FsStorage storage {};
        if (R_FAILED(fsOpenDataStorageByProgramId(&storage, appId))) return false;
        // Some forwarders have the ID of a game. Their files are tiny; those of a real game are not looked into.
        s64 size = 0;
        const bool big = R_FAILED(fsStorageGetSize(&storage, &size)) || size > 1024 * 1024;
        if (!isForwarderId(appId) && big) {
            fsStorageClose(&storage);
            return false;
        }
        if (R_FAILED(romfsMountFromStorage(storage, 0, "fwd"))) return false;  // it closed the storage
        const auto text = [](const char* path) {
            char buf[2048] {};
            if (FILE* f = std::fopen(path, "rb")) {
                if (std::fread(buf, 1, sizeof buf - 1, f) == 0) buf[0] = 0;
                std::fclose(f);
            }
            return std::string(buf);
        };
        g.nroPath = nroPathFromForwarder(text("fwd:/nextNroPath"));
        g.nroArgs = nroArgsFromForwarder(text("fwd:/nextArgv"));
        romfsUnmount("fwd");
        g.whole = big && size > 0 && g.nroPath.empty();
        return !g.nroPath.empty();
    }

    bool isHome() const override { return home_; }
    bool inBackground() const override { return away_; }
    // Issues 13 and 16: the console hangs right after a start, and nothing says where. The main loop goes round
    // every 250 ms behind a game; if it did not since the last look, the log gets what it waits for. Without
    // this line too, the SD card or the whole console hangs.
    void watchOver() override {
        const unsigned round = round_;
        if (round != seenRound_) {
            if (std::exchange(hangs_, false)) LOG("home: HeliumNX goes on");
            seenRound_ = round;
            return;
        }
        if (std::exchange(hangs_, true)) return;
        LOG("home: HeliumNX waits for the system: %s", waitsFor_.load());
        log::keep();
    }
    bool inFront() const override { return !away_ && (home_ || focus_ == AppletFocusState_InFocus); }

    bool resumeApp(std::string& error) override {
        const Result rc = appOpen_ ? appletApplicationRequestForApplicationToGetForeground(&app_) : MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
        if (home_) LOG("home: back into the game: 0x%x", rc);
        if (R_SUCCEEDED(rc)) away_ = true, forwardAt_ = 0;
        else error = "It could not be opened again (error 0x" + hex(rc) + ").";
        return R_SUCCEEDED(rc);
    }

    bool pausedPicture(std::vector<uint8_t>& rgba) override {
        if (!home_ || !appOpen_) return false;
        rgba.resize(size_t(1280) * 720 * 4);
        bool there = false;
        const Result rc = appletGetLastApplicationCaptureImageEx(rgba.data(), rgba.size(), &there);
        if (R_FAILED(rc) || !there) {
            LOG("home: no picture of the game: 0x%x", rc);
            return false;
        }
        for (size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
        return true;
    }

    bool startHosted(std::string& error) override {
        if (!fs::publishLaunchOverride(relaunchId_, relaunchCores_, relaunchAs_)) {
            error = "Could not put the launch files in place.";
            return false;
        }
        if (FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc")) fsFsCommit(sd);
        hosted_ = true;
        if (launchGame(relaunchId_, error)) return true;
        hosted_ = false;
        fs::removeLaunchOverride(relaunchId_);
        return false;
    }

    bool setHomeMenu(bool on, std::string& error) override {
        if (!on) return fs::removeHomeMenu(error);
        using namespace sphaira::owo;
        bool ok = false;
        const std::vector<u8> nsp = BuildExefsNsp(kHomeProgram, {kHblMain, sizeof kHblMain}, {kHomeNpdm, sizeof kHomeNpdm}, Cores::Three, AddressSpace::Bit39, ok);
        if (!ok || nsp.empty()) {
            error = "Could not build the HOME menu program.";
            return false;
        }
        if (!fs::exists(kOwnNro)) {  // the loader opens it from there
            error = "Not turned on: first move HeliumNX.nro to /switch/HeliumNX/ on the SD card.";
            return false;
        }
        ok = fs::installHomeMenu({reinterpret_cast<const char*>(nsp.data()), nsp.size()}, error);
        if (FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc")) fsFsCommit(sd);
        return ok;
    }

    std::unique_ptr<nsp::Sink> openInstall(bool toSd, std::function<bool(uint64_t)> inUse, std::string& error) override {
        return openInstallSink(toSd, std::move(inUse), error);
    }
    uint64_t runningApp() override {
        if (home_) return appOpen_ ? appId_ : 0;
        if (!openOnce(pmTried_, pmOpen_, "pmdmnt", [] { return pmdmntInitialize(); }) ||
            !openOnce(pmInfoTried_, pmInfoOpen_, "pminfo", [] { return pminfoInitialize(); }))
            return 0;
        u64 pid = 0, id = 0;
        if (R_FAILED(pmdmntGetApplicationProcessId(&pid)) || R_FAILED(pminfoGetProgramId(&id, pid))) return 0;
        return id == processShape().programId ? 0 : id;
    }
    bool closeApp(uint64_t appId, std::string& error) override {
        if (!appId || runningApp() != appId) {
            error = "It is not open any more.";
            return false;
        }
        if (home_) {
            appletApplicationTerminateAllLibraryApplets(&app_);
            Result r = appletApplicationRequestExit(&app_);  // it may save first
            if (R_FAILED(r) || R_FAILED(eventWait(&app_.StateChangedEvent, 8'000'000'000ULL))) r = appletApplicationTerminate(&app_);
            LOG("home: closing %016" PRIX64 ": 0x%x", appId, r);
            if (R_FAILED(r)) {
                error = "The system did not close it (error 0x" + hex(r) + ").";
                return false;
            }
            endApp();
            event_ = {};  // the user asked for it
            event_.appEnded = event_.redraw = true;
            return true;
        }
        Result rc = pmshellInitialize();
        if (R_SUCCEEDED(rc)) {
            rc = pmshellTerminateProgram(appId);
            pmshellExit();
        }
        LOG("nx: closing %016" PRIX64 ": 0x%x", appId, rc);
        if (R_FAILED(rc)) error = "The system did not close it (error 0x" + hex(rc) + ").";
        return R_SUCCEEDED(rc);
    }

    HostUse hostUse(uint64_t gameId) override {
        bool installed = false;
        if (R_SUCCEEDED(lrInitialize())) {
            for (const NcmStorageId storage : {NcmStorageId_SdCard, NcmStorageId_BuiltInUser}) {
                LrLocationResolver r {};
                if (R_FAILED(lrOpenLocationResolver(storage, &r))) continue;
                char path[FS_MAX_PATH] {};
                installed = R_SUCCEEDED(lrLrResolveProgramPath(&r, gameId, path)) && path[0];
                serviceClose(&r.s);
                if (installed) break;
            }
            lrExit();
        }
        const int account = installed ? startupAccount(gameId) : -1;
        return account < 0 ? HostUse::None : account ? HostUse::AsksUser : HostUse::Ready;
    }
    bool asksUser(uint64_t appId) override { return startupAccount(appId) != 0; }
    // What its own information says about picking a user at the start; 0: it does not ask, -1: not known.
    int startupAccount(uint64_t appId) const {
        if (!nsOpen_) return -1;
        auto control = std::make_unique<NsApplicationControlData>();
        u64 size = 0;
        if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, appId, control.get(), sizeof(*control), &size)) ||
            size < sizeof(control->nacp))
            return -1;
        return control->nacp.startup_user_account;
    }

    std::string relaunchBlocker() const override {
        const AppletType t = appletGetAppletType();
        if (home_) return {};
        if (t != AppletType_Application && t != AppletType_SystemApplication)
            return "Opened as an applet. Open HeliumNX over a game or from a forwarder to use these.";
        if (!processShape().programId) return "The system did not say which app HeliumNX runs in.";
        return {};
    }

    bool relaunchNro(uint64_t hostId, const std::string& sdPath, const std::string& args, int cores, int addressSpace, std::string& error) override {
        if (std::string why = relaunchBlocker(); !why.empty()) {
            error = why;
            return false;
        }
        return stageNro(hostId, sdPath, args, cores, addressSpace, error);
    }

    bool stageNro(uint64_t hostId, const std::string& sdPath, const std::string& args, int cores, int addressSpace, std::string& error) {
        const u64 programId = hostId;
        const std::string path = "sdmc:" + sdPath;
        std::string argv = path.find(' ') != std::string::npos ? "\"" + path + "\"" : path;
        if (!args.empty()) argv += " " + args;
        if (path.size() >= 512 || argv.size() >= 2048 || argv.find('\n') != std::string::npos) {
            error = "The path or arguments are too long.";
            return false;
        }
        using namespace sphaira::owo;
        const AddressSpace as = addressSpace == 32 ? AddressSpace::Bit32 : addressSpace == 36 ? AddressSpace::Bit36 : AddressSpace::Bit39;
        bool ok = false;
        const std::vector<u8> nsp = BuildExefsNsp(programId, {kHblMain, sizeof kHblMain}, {kHblNpdm, sizeof kHblNpdm},
                                                  cores == 4 ? Cores::Four : Cores::Three, as, ok);
        if (!ok || nsp.empty()) {
            error = "Could not build the launch program.";
            return false;
        }
        // Read by hbl: what to start, its arguments, and what to do when it closes.
        // Then HeliumNX again, in the same process; leaving that goes to the HOME menu.
        // As the HOME menu, HeliumNX is still there when the app ends.
        const std::string cfg = path + "\n" + argv + "\n" + (home_ ? "" : kOwnNro) + "\n";
        if (!fs::stageLaunchOverride(programId, cores, addressSpace, {reinterpret_cast<const char*>(nsp.data()), nsp.size()}, cfg, error)) return false;
        relaunchId_ = programId, relaunchCores_ = cores, relaunchAs_ = addressSpace;
        LOG("launch: start %016" PRIX64 " with %d cores, %d-bit (%zu byte exefs.nsp), nro %s argv [%s]", programId, cores,
            addressSpace, nsp.size(), path.c_str(), argv.c_str());
        return true;
    }

    bool launchDetour(uint64_t hostId, uint64_t appId, std::string& error) override {
        const std::string own = std::string(kOwnNro).substr(5);  // without "sdmc:"
        char arg[32];
        std::snprintf(arg, sizeof arg, "%s%016" PRIX64, kStartArg, appId);
        gameArgs_.clear();
        if (!fs::exists(own)) {
            error = "HeliumNX is not at " + own + ".";
            return false;
        }
        if (!stageNro(hostId, own, arg, 3, 39, error)) return false;
        if (!fs::publishLaunchOverride(hostId, 3, 39)) {
            error = "Could not write the launch files to the SD card.";
            return false;
        }
        if (FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc")) fsFsCommit(sd);
        if (launchGame(hostId, error)) return true;
        fs::removeLaunchOverride(hostId);
        return false;
    }

    void startOver(uint64_t appId) override {
        if (home_ || appletGetAppletType() != AppletType_Application) return;
        if (FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc")) fsFsCommit(sd);
        const Result rc = appletRequestLaunchApplication(appId == processShape().programId ? 0 : appId, nullptr);
        LOG("launch: %016" PRIX64 " from here: 0x%x", appId, rc);
        log::keep();
        const uint64_t until = nowMs() + 15000;
        while (R_SUCCEEDED(rc) && nowMs() < until) {
            if (!appletMainLoop()) {  // the system wants HeliumNX to end
                log::close();
                svcExitProcess();
            }
            svcSleepThread(50'000'000);
        }
    }

    // The last step before the program ends, as in sphaira: with the exit locked,
    // ask for the restart, then let go and wait for the system to end us.
    void finishRelaunch() override {
        if (!fs::publishLaunchOverride(relaunchId_, relaunchCores_, relaunchAs_)) return;
        if (FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc")) fsFsCommit(sd);
        appletLockExit();
        if (R_FAILED(appletRequestLaunchApplication(relaunchId_ == processShape().programId ? 0 : relaunchId_, nullptr))) {
            fs::removeLaunchOverride(relaunchId_);
            appletUnlockExit();
            return;  // back to the homebrew loader, as after a normal exit
        }
        appletUnlockExit();
        for (int i = 0; i < 50; ++i) svcSleepThread(100'000'000);
        svcExitProcess();
    }

    std::string gameBlocker(uint64_t appId, int cores, int addressSpace) override {
        if (!home_) return "Only when HeliumNX is the HOME menu: see Settings, Launcher.";
        if (!fs::canPlaceGameSettings(appId)) return "This game has a mod with its own settings. HeliumNX leaves that alone.";
        if (isForwarderId(appId)) return "This app brings its own settings.";
        GameShape shape;
        if (!loadGameShape(appId, shape)) return "Start it once with its normal settings: HeliumNX then knows what it uses.";
        return gameShapeProblem(shape, cores, addressSpace);
    }

    bool prepareGame(uint64_t appId, const std::string& args, int cores, int addressSpace, std::string& error) override {
        if (cores || addressSpace) {
            error = gameBlocker(appId, cores, addressSpace);
            if (!error.empty()) return false;
            GameShape shape;
            std::string npdm;
            if (!loadGameShape(appId, shape) || !buildGameNpdm({reinterpret_cast<const char*>(kHblNpdm), sizeof kHblNpdm}, shape, cores, addressSpace, npdm)) {
                error = "Could not make the settings for this game.";
                return false;
            }
            if (!fs::placeGameSettings(appId, npdm, error)) return false;
            if (FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc")) fsFsCommit(sd);
            customId_ = appId;
            LOG("launch: %016" PRIX64 " with %d cores, %d-bit (0: its own)", appId, cores, addressSpace);
        }
        gameArgs_ = args;
        return true;
    }

    bool askGame(uint64_t appId, AppSize& out) override {
        if (!nsOpen_) return false;
        const uint64_t from = nowMs();
        const bool known = readAppSize(appId, out);
        const uint64_t between = nowMs();
        if (home_) {
            auto control = std::make_unique<NsApplicationControlData>();
            u64 size = 0;
            nsGetApplicationControlData(NsApplicationControlSource_Storage, appId, control.get(), sizeof(*control), &size);
        }
        if (nowMs() - from > 500) LOG("launch: the console took %d ms for the size, %d ms for the name", int(between - from), int(nowMs() - between));
        return known;
    }
    bool launchGame(uint64_t appId, std::string& error) override {
        const std::string args = std::exchange(gameArgs_, {});
        if (home_) {
            if (openApp(appId, args, error)) return true;
            dropCustom();
            return false;
        }
        AppletStorage param {};
        const bool with = !args.empty() && makeStorage(param, args);
        sounds_.rest();  // the game takes the place of HeliumNX
        Result rc = appletRequestLaunchApplication(appId, with ? &param : nullptr);
        if (R_FAILED(rc)) {
            error = "The system refused to start it (error 0x" + hex(rc) + ").";
            LOG("launch: game %016" PRIX64 " failed: 0x%x", appId, rc);
            return false;
        }
        LOG("launch: game %016" PRIX64 " requested", appId);
        return true;
    }

    uint64_t nowMs() const override { return armTicksToNs(armGetSystemTick()) / 1'000'000; }

private:
    // Opens a service the first time something needs it. Thread-safe.
    template <typename F>
    bool openOnce(bool& tried, bool& open, const char* name, F init) {
        const std::lock_guard<std::mutex> lock(lockOf(tried));
        if (!tried) {
            tried = true;
            Result rc = init();
            open = R_SUCCEEDED(rc);
            if (!open) LOG("nx: %s not available: 0x%x", name, rc);
        }
        return open;
    }
    // nifm as admin, so Wi-Fi can be switched; plain user access otherwise.
    bool openNifm() {
        const std::lock_guard<std::mutex> lock(lockOf(nifmTried_));
        if (!nifmTried_) {
            nifmTried_ = true;
            Result rc = nifmInitialize(NifmServiceType_Admin);
            if (R_FAILED(rc)) rc = nifmInitialize(NifmServiceType_User);
            nifmOpen_ = R_SUCCEEDED(rc);
            if (!nifmOpen_) LOG("nx: nifm not available: 0x%x", rc);
        }
        return nifmOpen_;
    }
    // Each its own: one that hangs does not stop the others (issue 30).
    std::mutex& lockOf(const bool& service) {
        const std::lock_guard<std::mutex> lock(serviceMutex_);
        return serviceLocks_[&service];
    }
    std::mutex serviceMutex_;
    std::map<const bool*, std::mutex> serviceLocks_;
    bool tsTried_ = false, tsOpen_ = false, nifmTried_ = false, nifmOpen_ = false;
    bool lblTried_ = false, lblOpen_ = false, audTried_ = false, audOpen_ = false;
    bool setsysTried_ = false, setsysOpen_ = false, splTried_ = false, splOpen_ = false;
    bool pmTried_ = false, pmOpen_ = false, spsmTried_ = false, spsmOpen_ = false;
    std::mutex pdmLock_;
    bool pdmTried_ = false, pdmOpen_ = false;
    bool pmInfoTried_ = false, pmInfoOpen_ = false;

    bool vibrationTried_ = false, vibrationOpen_ = false;
    bool padsTried_ = false, padsOpen_ = false, updTried_ = false, updOpen_ = false;
    bool viewsRefused_ = false, downloading_ = false;  // status worker only, as the next two
    int statusRound_ = 0, consoleUpdate_ = -1;

    static constexpr const char* kOwnNro = "sdmc:/switch/HeliumNX/HeliumNX.nro";
    static constexpr u64 kHomeProgram = 0x0100000000001000ULL;

    // ---- HOME menu ----
    bool home_ = false;
    Handle messageEvent_ = INVALID_HANDLE;
    Event channelEvent_ {};
    bool homeEvents_ = false, timedOut_ = false;
    u64 sleptAt_ = 0;  // 0: not waiting to wake up; the last look, once sleep() was asked
    u64 askedAt_ = 0;  // when sleep() was asked; 0: the log has said that it does not sleep
    std::time_t sleptClock_ = 0;
    int sleeps_ = 0;                // how often noticeWake() saw that it slept, until the system says that it is awake
    u64 upMs_ = 0;                  // and how long it was up in between
    u64 settled_ = 0;  // buttons and touches count from here on
    uint32_t ignored_ = 0;
    bool oldTouch_ = false;
    int missed_ = 0, quick_ = 0;  // messages that came without their signal, waits that ended at once
    std::atomic<unsigned> round_ {0};  // of the main loop, for watchOver()
    std::atomic<const char*> waitsFor_ {""};
    unsigned seenRound_ = 0;  // status worker only, as the next one
    bool hangs_ = false;
    std::atomic<bool> away_ {false};  // a game is on screen (also read by the status worker)
    AppletApplication app_ {};        // the open game, when appOpen_
    bool appOpen_ = false;
    bool keepAwake_ = false;  // a PC is connected
    u64 appId_ = 0;
    Input event_;  // for the next waitInput()
    std::string gameArgs_;     // for the next launchGame()
    u64 customId_ = 0;         // this game's settings file is in place (fs::placeGameSettings)
    bool hosted_ = false;      // a homebrew runs in the open game's place
    bool seen_ = false;        // the open game has a process
    bool looked_ = false;      // lookAtApp() is done for the open game
    u64 lookAt_ = 0;           // when it looks again
    u64 aliveAt_ = 0;          // when the log gets a sign of life, 0: not waiting for it

    static bool makeStorage(AppletStorage& st, const std::string& data) {
        Result rc = appletCreateStorage(&st, s64(data.size()));
        if (R_SUCCEEDED(rc) && R_FAILED(rc = appletStorageWrite(&st, 0, data.data(), data.size()))) appletStorageClose(&st);
        if (R_FAILED(rc)) LOG("launch: arguments for the game: 0x%x", rc);
        return R_SUCCEEDED(rc);
    }
    void dropCustom() {
        if (!customId_) return;
        if (fs::removeGameSettings(customId_)) {
            if (FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc")) fsFsCommit(sd);
        }
        customId_ = 0;
    }
    // Once the open game has its process: the settings file has done its work and goes away again.
    // After a normal start, HeliumNX notes what the game uses by itself instead. [verify] on console.
    void lookAtApp() {
        const u64 now = nowMs();
        if (looked_ || now < lookAt_) return;
        lookAt_ = now + 250;
        u64 pid = 0;
        // Issues 13 and 16: the console hangs in the first seconds of a game, while HeliumNX wrote to the SD card.
        // Nintendo's HOME menu does nothing then. So this waits, unless the game's own file has to go away again.
        constexpr u64 kQuiet = 10'000;
        if (!openOnce(pmTried_, pmOpen_, "pmdmnt", [] { return pmdmntInitialize(); }) || R_FAILED(pmdmntGetApplicationProcessId(&pid)) || !pid) return;
        if (!std::exchange(seen_, true) && !customId_) {
            lookAt_ = now + kQuiet;
            return;
        }
        struct { NcmProgramLocation loc; u64 status[2]; } out {};
        Handle process = INVALID_HANDLE;
        // Atmosphere's own: AtmosphereGetProcessInfo.
        const Result rc = serviceDispatchInOut(pmdmntGetServiceSession(), 65000, pid, out, .out_handle_attrs = {SfOutHandleAttr_HipcCopy}, .out_handles = &process);
        looked_ = true;
        if (R_FAILED(rc)) {
            LOG("home: the open game's process: 0x%x", rc);
            return dropCustom();
        }
        u64 cores = 0, space = 0, alias = 0, resource = 0;
        const bool read = R_SUCCEEDED(svcGetInfo(&cores, InfoType_CoreMask, process, 0)) && R_SUCCEEDED(svcGetInfo(&space, InfoType_AslrRegionSize, process, 0)) &&
                          R_SUCCEEDED(svcGetInfo(&alias, InfoType_AliasRegionSize, process, 0)) && R_SUCCEEDED(svcGetInfo(&resource, InfoType_SystemResourceSizeTotal, process, 0));
        svcCloseHandle(process);
        GameShape shape {appId_, cores & 8 ? 4 : 3, space > (1ULL << 36) ? 39 : space > (1ULL << 32) ? 36 : 32, alias == 0, resource};
        LOG("home: %016" PRIX64 " runs with %d cores, %d-bit, system resource 0x%" PRIx64 "%s", appId_, shape.cores, shape.addressSpace, resource,
            customId_ ? " (changed)" : "");
        if (const std::string mods = gameMods(sdRoot(), appId_); !mods.empty()) LOG("home: changed on the SD card: %s", mods.c_str());
        if (customId_) dropCustom();
        else if (read && !hosted_ && !isForwarderId(appId_) && out.loc.program_id == appId_) saveGameShape(shape);
        log::keep();  // some have to switch the console off from here (issue 13)
    }

    // A sign of life while a game loads: without this line, HeliumNX or the whole system hangs (issue 13).
    void tellAlive() {
        if (!aliveAt_ || nowMs() < aliveAt_) return;
        aliveAt_ = 0;
        u64 total = 0, used = 0;
        const bool known = R_SUCCEEDED(svcGetSystemInfo(&total, 0, INVALID_HANDLE, 1)) && R_SUCCEEDED(svcGetSystemInfo(&used, 1, INVALID_HANDLE, 1));
        LOG("home: still running 12 s after the start, game process %s, %" PRIu64 " of %" PRIu64 " MB free", seen_ ? "seen" : "not seen", known ? (total - used) >> 20 : 0,
            total >> 20);
        log::keep();
    }
    // With too little memory the album hangs before it shows anything (issue 34).
    bool makeRoomForAlbum(std::unique_ptr<SpareMemory>& spare, const std::function<void()>& dropPictures) {
        constexpr u64 kNeeded = 324 * 0x100000;  // seen on 22.1.0 and 23.0.1
        const auto enough = [] {
            u64 total = 0, used = 0;
            return !appletMemory(total, used) || total - used >= kNeeded;
        };
        for (const bool drop : {false, true}) {
            spare.reset();
            if (drop) dropPictures();
            const u64 freed = gfx_->trim();
            LOG("memory: %" PRIu64 " MB of empty picture memory freed%s", freed >> 20, drop ? ", without pictures" : "");
            spare = std::make_unique<SpareMemory>();
            if (enough()) return true;
        }
        spare.reset();
        logHeap();
        return false;
    }
    // The album is in front. HOME and the power button close it: the system leaves that to its HOME menu.
    void waitForAlbum(AppletHolder& album, std::unique_ptr<HeldButton>& hold) {
        const u64 from = nowMs();
        LOG("nx: album: started");
        log::keep();
        bool looked = false;
        while (!appletHolderCheckFinished(&album)) {
            svcSleepThread(50'000'000);
            if (hold && nowMs() - from > 500) {
                hold.reset();
                LOG("nx: album: button let go");
                log::keep();
            }
            if (!looked && nowMs() - from > 5000) {
                looked = true;
                LOG("nx: album: open for 5 s, %s", appletMemory().c_str());
                log::keep();
            }
            if (!home_) continue;
            pumpHome();
            if (event_.home || event_.sleep) {
                hold.reset();
                LOG("nx: album: asked to close by %s", event_.home ? "HOME" : "sleep");
                appletHolderRequestExitOrTerminate(&album, 5'000'000'000);
                break;
            }
        }
        appletHolderJoin(&album);
        LOG("nx: album: ended after %llu ms, reason %d", static_cast<unsigned long long>(nowMs() - from), int(appletHolderGetExitReason(&album)));
    }
    // What Nintendo's screens and the HOME menu share: "120 of 507 MB free".
    static bool appletMemory(u64& total, u64& used) {
        return R_SUCCEEDED(svcGetSystemInfo(&total, 0, INVALID_HANDLE, 1)) && R_SUCCEEDED(svcGetSystemInfo(&used, 1, INVALID_HANDLE, 1));
    }
    static std::string appletMemory() {
        u64 total = 0, used = 0;
        if (!appletMemory(total, used)) return "memory not known";
        return std::to_string((total - used) >> 20) + " of " + std::to_string(total >> 20) + " MB free";
    }
    // A game is on screen: sleep until the system has something to say, instead
    // of asking it all the time. If its signals turn out not to work here, ask
    // as before. [verify] on console.
    void waitForSystem() {
        constexpr u64 kAsk = 30'000'000, kLong = 250'000'000;
        timedOut_ = false;
        if (missed_ == 3) LOG("home: no signals from the system, asks it instead"), ++missed_;
        if (missed_ > 2 || !homeEvents_) return svcSleepThread(kAsk);
        std::array<Waiter, 3> on {waiterForHandle(messageEvent_), waiterForHandle(channelEvent_.revent), waiterForHandle(app_.StateChangedEvent.revent)};
        s32 which = -1;
        const u64 from = nowMs();
        const Result rc = waitObjects(&which, on.data(), appOpen_ ? 3 : 2, seen_ || !appOpen_ ? kLong : kAsk * 4);
        timedOut_ = R_VALUE(rc) == KERNELRESULT(TimedOut);
        // One that stays signalled must not keep a core busy.
        quick_ = !timedOut_ && nowMs() - from < 5 ? quick_ + 1 : 0;
        if (quick_ > 4) svcSleepThread(kAsk);
    }
    void openHomeEvents() {
        Result rc = serviceDispatch(appletGetServiceSession_CommonStateGetter(), 0, .out_handle_attrs = {SfOutHandleAttr_HipcCopy}, .out_handles = &messageEvent_);
        if (R_SUCCEEDED(rc)) rc = appletGetPopFromGeneralChannelEvent(&channelEvent_);
        homeEvents_ = R_SUCCEEDED(rc);
        if (!homeEvents_) LOG("home: signals: 0x%x", rc);
    }
    void closeHomeEvents() {
        homeEvents_ = false;
        if (messageEvent_ != INVALID_HANDLE) svcCloseHandle(messageEvent_);
        messageEvent_ = INVALID_HANDLE;
        eventClose(&channelEvent_);
    }

    // What the system tells its HOME menu: message numbers from switchbrew.org
    // (Applet Manager services). [verify] on console.
    void pumpHome() {
        u32 msg = 0;
        waitsFor_ = "messages";
        while (R_SUCCEEDED(appletGetMessage(&msg))) {
            if (timedOut_) ++missed_;
            switch (msg) {
                case 1: case 2: break;                            // foreground, background: a late one could mislead
                case 6: break;                                    // ApplicationExited: seen below
                case 20: onHomeButton("20"); break;                   // HOME, short
                case 22: case 27: case 28: askSleep(); break;     // power button, heat, battery
                case 29:                                          // the sleep timer: not while a PC is connected
                    if (!keepAwake_ || away_) askSleep();
                    break;
                case 26:                                          // FinishedSleepSequence
                    LOG("home: awake, %s in front, battery %d%%, slept %d times, %" PRIu64 " ms up in between", away_ ? "the game" : "HeliumNX", batteryPercent(),
                        sleeps_, upMs_);
                    if (!sleeps_) event_.woke = !away_;
                    event_.awake = true;
                    sleptAt_ = 0;
                    break;
                case 50: case 34: takeRequestedApp(); break;      // a game asked for another one
                default: appletProcessMessage(msg); break;        // dock, performance, focus
            }
        }
        AppletStorage st {};
        waitsFor_ = "the HOME button";
        while (R_SUCCEEDED(appletPopFromGeneralChannel(&st))) {
            struct { u32 magic, version, message, reserved; } m {};
            const Result rc = appletStorageRead(&st, 0, &m, sizeof m);
            appletStorageClose(&st);
            if (timedOut_) ++missed_;
            if (R_FAILED(rc) || m.magic != 0x534D4153) continue;  // "SAMS"
            switch (m.message) {
                case 2: onHomeButton("SAMS 2"); break;
                case 3: askSleep(); break;
                case 5: log::close(); appletStartShutdownSequence(); break;  // from the power menu
                case 6: log::close(); appletStartRebootSequence(); break;
                default: LOG("home: system message %u", m.message); break;
            }
        }
        timedOut_ = false;
        waitsFor_ = "the end of the game";
        if (appOpen_ && appletApplicationCheckFinished(&app_)) endApp();
        waitsFor_ = "the process of the game";
        if (appOpen_) lookAtApp();
    }
    // After sleep(): everything stands still while the console sleeps. A gap means that it is awake again,
    // which the system only says once it is done with waking up. It can also be up for a moment in the night,
    // with a dark screen: that is not said at all.
    void noticeWake() {
        if (!sleptAt_) return;
        const u64 now = nowMs();
        const std::time_t clock = std::time(nullptr);
        if (now - sleptAt_ > 1000 || clock - sleptClock_ > 2) {
            if (sleeps_++ == 0) event_.woke = !away_;
        } else if (sleeps_) {
            upMs_ += now - sleptAt_;
        } else if (askedAt_ && now - askedAt_ > 60'000) {
            LOG("home: not asleep a minute after it was asked, battery %d%%", batteryPercent());
            askedAt_ = 0;
        }
        sleptAt_ = now, sleptClock_ = clock;
    }
    // HeliumNX first lets go of what must not stay on in sleep. On screen it also shows its lock screen, which is
    // then what the console wakes up with.
    void askSleep() {
        LOG("home: asked to sleep, %s in front, battery %d%%", away_ ? "the game" : "HeliumNX", batteryPercent());
        event_.sleep = true;
    }
    // HeliumNX is on screen again.
    void comeForward() {
        const Result rc = appletRequestToGetForeground();
        LOG("home: to the front: 0x%x, focus %d", rc, int(appletGetFocusState()));
        if (away_.exchange(false)) event_.redraw = true;
        aliveAt_ = 0;
        forwardAt_ = nowMs();
        again_ = 0;
        frames_ = 0;
    }
    // A console kept showing the game's last picture after the HOME button (issue 6). HeliumNX only draws when
    // something changes: draw a few times more, in case the first picture came before the system was ready for it.
    bool drawAgain() {
        static constexpr std::array<u64, 5> kAfter {60, 150, 350, 800, 1500};
        if (!forwardAt_ || nowMs() - forwardAt_ < kAfter[again_]) return false;
        if (++again_ == kAfter.size()) {
            LOG("home: in front for %" PRIu64 " ms: focus %d, %u pictures drawn", nowMs() - forwardAt_, int(appletGetFocusState()), frames_);
            forwardAt_ = 0;
        }
        if (again_ == 2 || !forwardAt_) log::keep();  // not at once: coming back must not wait for the card
        return true;
    }
    void onHomeButton(const char* message) {
        LOG("home: HOME button (message %s), %s in front", message, away_ ? "the game is" : "HeliumNX is");
        if (away_) comeForward();  // the game stays open behind
        else event_.home = true;
    }
    void endApp() {
        appletApplicationJoin(&app_);
        const auto why = appletApplicationGetExitReason(&app_);
        LOG("home: %016" PRIX64 " closed, reason %d", appId_, int(why));
        event_.appCrashed = why == AppletApplicationExitReason_Unexpected;
        event_.appRefused = !seen_ && why != AppletApplicationExitReason_Normal;  // it never had a process
        if (event_.appRefused) LOG("home: the system did not start %016" PRIX64, appId_);
        event_.appEnded = true;
        appletApplicationClose(&app_);
        app_ = {};
        appOpen_ = hosted_ = false;
        dropCustom();
        endFastLoading();
        comeForward();
        event_.redraw = true;
    }
    // An app can ask for a fast processor while it loads, and then the graphics are as slow as they go. Some homebrew
    // closes without undoing that, and HeliumNX crawls until the console sleeps (issue 32).
    static void endFastLoading() {
        u32 speed = 0;
        if (R_FAILED(appletGetCurrentPerformanceConfiguration(&speed)) || speed < 0x92220009 || speed > 0x9222000C) return;
        const Result normal = appletSetCpuBoostMode(ApmCpuBoostMode_Normal), cancel = appletCancelCpuBoostMode();
        LOG("home: the app left fast loading on (0x%x): off 0x%x, 0x%x", speed, normal, cancel);
    }
    void takeRequestedApp() {
        AppletApplication next {};
        const Result rc = appletPopLaunchRequestedApplication(&next);
        if (R_FAILED(rc)) return;
        if (appOpen_) {  // it asked to be replaced
            if (!appletApplicationCheckFinished(&app_)) {
                appletApplicationRequestExit(&app_);
                if (R_FAILED(eventWait(&app_.StateChangedEvent, 8'000'000'000ULL))) appletApplicationTerminate(&app_);
            }
            endApp();
        }
        u64 id = 0;
        appletApplicationGetApplicationId(&next, &id);
        std::string error;
        if (!runApp(next, id, error)) LOG("home: requested app: %s", error.c_str());
    }
    // Takes over `a`.
    bool runApp(AppletApplication& a, u64 id, std::string& error) {
        Result rc = appletUnlockForeground();
        if (R_SUCCEEDED(rc)) rc = appletApplicationStart(&a);
        if (R_SUCCEEDED(rc)) rc = appletApplicationRequestForApplicationToGetForeground(&a);
        LOG("home: start %016" PRIX64 ": 0x%x", id, rc);
        if (R_FAILED(rc)) {
            error = "The system refused to start it (error 0x" + hex(rc) + ").";
            appletApplicationTerminate(&a);
            appletApplicationClose(&a);
            comeForward();
            return false;
        }
        app_ = a, appId_ = id, appOpen_ = true;
        forwardAt_ = 0;
        seen_ = looked_ = false, lookAt_ = nowMs() + 250, aliveAt_ = nowMs() + 12'000;
        away_ = true;
        event_ = {};
        return true;
    }
    // What the system has in use for its own programs, before another one starts: the freezes of issues 13 and 16
    // may come from a limit that is full. [verify] on console.
    void logSystemRoom() {
        if (!openOnce(pmTried_, pmOpen_, "pmdmnt", [] { return pmdmntInitialize(); })) return;
        struct Use { s64 now = 0, most = 0; };
        const auto ask = [](u32 resource) {
            const struct { u32 group, resource; } in {0, resource};  // 0: the system's own group
            Use out;
            // Atmosphere's own: AtmosphereGetCurrentLimitInfo.
            if (R_FAILED(serviceDispatchInOut(pmdmntGetServiceSession(), 65001, in, out))) out = {};
            return out;
        };
        const Use memory = ask(LimitableResource_Memory), threads = ask(LimitableResource_Threads), events = ask(LimitableResource_Events),
                  sessions = ask(LimitableResource_Sessions);
        bool known = false;
        const bool emuiibo = isProgramRunning(kEmuiibo, known);
        LOG("system: %" PRId64 " of %" PRId64 " MB, %" PRId64 " of %" PRId64 " threads, %" PRId64 " of %" PRId64 " events, %" PRId64 " of %" PRId64 " sessions%s",
            memory.now >> 20, memory.most >> 20, threads.now, threads.most, events.now, events.most, sessions.now, sessions.most, emuiibo ? ", emuiibo runs" : "");
    }
    bool openApp(u64 id, const std::string& args, std::string& error) {
        if (appOpen_) {
            error = "Something else is still open.";
            return false;
        }
        auto control = std::make_unique<NsApplicationControlData>();
        u64 size = 0;
        Result rc = nsGetApplicationControlData(NsApplicationControlSource_Storage, id, control.get(), sizeof(*control), &size);
        if (R_FAILED(rc) || size < sizeof(control->nacp)) {
            error = "The system does not know this game (error 0x" + hex(rc) + ").";
            return false;
        }
        LOG("home: opening %016" PRIX64 ", user account %d", id, int(control->nacp.startup_user_account));
        logSystemRoom();
        if (!parentsAllow(control->nacp, error)) return false;
        AccountUid uid {};
        if (control->nacp.startup_user_account && !pickUser(uid, id, control->nacp.startup_user_account == 2)) {
            error = "No user was picked.";
            return false;
        }
        makeSaves(id, control->nacp, uid);
        nsTouchApplication(id);
        AppletApplication a {};
        if (R_FAILED(rc = appletCreateApplication(&a, id))) {
            error = "The system refused to start it (error 0x" + hex(rc) + ").";
            LOG("home: create %016" PRIX64 ": 0x%x", id, rc);
            return false;
        }
        if (accountUidIsValid(&uid)) {  // the game reads it as the user who was picked
            struct { u32 magic; u8 selected, pad[3]; AccountUid uid; u8 rest[0x70]; } arg {0xC79497CA, 1, {}, uid, {}};
            static_assert(sizeof arg == 0x88);
            AppletStorage st {};
            if (R_SUCCEEDED(rc = appletCreateStorage(&st, sizeof arg))) {
                rc = appletStorageWrite(&st, 0, &arg, sizeof arg);
                if (R_SUCCEEDED(rc)) rc = appletApplicationPushLaunchParameter(&a, AppletLaunchParameterKind_PreselectedUser, &st);
                appletStorageClose(&st);
            }
            if (R_FAILED(rc)) LOG("home: user for the game: 0x%x", rc);
        }
        if (!args.empty()) {  // what a game reads with TryPopLaunchParameter
            AppletStorage st {};
            if (makeStorage(st, args)) {
                rc = appletApplicationPushLaunchParameter(&a, AppletLaunchParameterKind_UserChannel, &st);
                LOG("home: arguments for the game: 0x%x", rc);
                appletStorageClose(&st);
            }
        }
        return runApp(a, id, error);
    }
    // Parental controls: as the HOME menu, HeliumNX has to ask for the PIN itself, on Nintendo's
    // screen. When the settings cannot be read, it asks too.
    static bool parentsAllow(const NacpStruct& n, std::string& error) {
        bool on = true, unlocked = false;
        PctlRestrictionSettings s {};
        if (const Result rc = pctlInitialize(); R_SUCCEEDED(rc)) {
            if (R_FAILED(pctlIsRestrictionEnabled(&on))) on = true;
            if (R_FAILED(pctlIsRestrictionTemporaryUnlocked(&unlocked))) unlocked = false;
            if (R_FAILED(pctlGetCurrentSettings(&s))) s = {};
            pctlExit();
        } else {
            LOG("home: parental controls: 0x%x", rc);
            on = false;  // the service is not there: neither is the PIN screen
        }
        static_assert(sizeof n.rating_age == 0x20);
        if (!on || unlocked || !needsPin(s.rating_age, reinterpret_cast<const signed char*>(n.rating_age), 0x20)) return true;
        LOG("home: asking for the parental controls PIN");
        const Result rc = pctlauthShow(true);
        LOG("home: parental controls PIN: 0x%x", rc);
        if (R_FAILED(rc)) error = "Parental controls: the PIN is needed for this game.";
        return R_SUCCEEDED(rc);
    }
    // The user picked in HeliumNX, or the only one. Else the console's own picker, also for games
    // that need a Nintendo account: it knows who has one.
    static bool pickUser(AccountUid& uid, u64 id, bool online) {
        if (!online && pickedUser(uid)) return true;
        s32 count = 0;
        AccountUid all[ACC_USER_LIST_SIZE] {};
        if (!online && R_SUCCEEDED(accountListAllUsers(all, ACC_USER_LIST_SIZE, &count)) && count == 1) {
            uid = all[0];
            return true;
        }
        PselUserSelectionSettings s {};
        s.is_network_service_account_required = online;
        LOG("home: the console asks which user, %d on it", int(count));
        const Result rc = pselShowUserSelectorForLauncher(&uid, &s, id);
        LOG("home: user picker: 0x%x", rc);
        if (R_FAILED(rc) || !accountUidIsValid(&uid)) return false;
        if (!online) fs::writeFileAtomic(kUserFile, uidText(uid));  // it does not ask again
        return true;
    }
    // The HOME menu makes a game's save data before its first start. Existing saves are never touched.
    static void makeSaves(u64 id, const NacpStruct& n, const AccountUid& uid) {
        const auto make = [&](FsSaveDataType type, FsSaveDataSpaceId space, const AccountUid& user, u64 owner, u64 size, u64 journal) {
            if (!size) return;
            FsSaveDataAttribute attr {};
            attr.application_id = id, attr.uid = user, attr.save_data_type = type;
            FsFileSystem there {};
            if (R_SUCCEEDED(fsOpenSaveDataFileSystem(&there, space, &attr))) {
                fsFsClose(&there);
                return;
            }
            FsSaveDataCreationInfo info {};
            info.save_data_size = s64(size), info.journal_size = s64(journal), info.available_size = 0x4000;
            info.owner_id = owner, info.save_data_space_id = u8(space);
            FsSaveDataMetaInfo meta {};
            if (type != FsSaveDataType_Bcat) meta.size = 0x40060, meta.type = FsSaveDataMetaType_Thumbnail;
            const Result rc = fsCreateSaveDataFileSystem(&attr, &info, &meta);
            LOG("home: new save data (type %d) for %016" PRIX64 ": 0x%x", int(type), id, rc);
        };
        const u64 owner = n.save_data_owner_id;
        if (accountUidIsValid(&uid))
            make(FsSaveDataType_Account, FsSaveDataSpaceId_User, uid, owner, n.user_account_save_data_size, n.user_account_save_data_journal_size);
        make(FsSaveDataType_Device, FsSaveDataSpaceId_User, {}, owner, n.device_save_data_size, n.device_save_data_journal_size);
        make(FsSaveDataType_Temporary, FsSaveDataSpaceId_Temporary, {}, owner, n.temporary_storage_size, 0);
        make(FsSaveDataType_Cache, FsSaveDataSpaceId_User, {}, owner, n.cache_storage_size, n.cache_storage_journal_size);
        make(FsSaveDataType_Bcat, FsSaveDataSpaceId_User, {}, 0x010000000000000CULL, n.bcat_delivery_cache_storage_size, 0x200000);
    }
    // Restart or power off was accepted: nothing left to do but wait.
    static bool waitForEnd(std::string& error) {
        svcSleepThread(15'000'000'000LL);
        error = "The system did not do it.";
        return false;
    }

    // The distance between two fingers, against where it was when the second came down.
    int pinch(const HidTouchScreenState& ts) {
        if (ts.count < 2) {
            pinchStart_ = 0;
            return 0;
        }
        const float d = std::hypot(float(ts.touches[0].x) - float(ts.touches[1].x), float(ts.touches[0].y) - float(ts.touches[1].y));
        if (pinchStart_ == 0) pinchStart_ = std::max(d, 1.0f);
        if (pinchStart_ < 0) return 0;  // this pinch was reported
        const int way = d < pinchStart_ * 0.7f ? -1 : d > pinchStart_ * 1.4f ? 1 : 0;
        if (way) pinchStart_ = -1;
        return way;
    }
    float pinchStart_ = 0;

    struct Pad {
        PadState state {};
        u32 style = 0;
        u64 held = 0;     // as HeliumNX takes them
        bool asked = false;  // SL + SR are still held
    };
    std::array<Pad, 9> pads_ {};  // players 1 to 8, and the console itself
    bool split_ = false;          // a Joy-Con became a controller of its own here
    AppletFocusState focus_ = AppletFocusState_InFocus;
    std::unique_ptr<DkGfx> gfx_;
    SharedScreen shared_;
    static constexpr const char* kScreenTry = "/config/HeliumNX/screen-try";
    bool trying_ = false;
    FrameTap frameTap_;
    SoundPlayer sounds_;
    u64 forwardAt_ = 0;  // when it came to the front, until drawAgain() is done
    size_t again_ = 0;
    unsigned frames_ = 0;  // drawn since then
    bool frameTapReady_ = false, frameTapOn_ = false, sharedRefused_ = false;
    u64 copiedAt_ = 0;
    bool romfsOpen_ = false;
    bool nsOpen_ = false;
    bool plOpen_ = false;
    bool psmOpen_ = false;
    bool accOpen_ = false;
    u64 relaunchId_ = 0;
    int relaunchCores_ = 3, relaunchAs_ = 39;

    // Who plays: the one picked in HeliumNX. Before that: whom it was opened for, the last one
    // who played, or the first user (after a restart the console knows neither).
    static constexpr const char* kUserFile = "/config/HeliumNX/user.txt";
    static std::string uidText(const AccountUid& u) {  // as in ConsoleSettings::users()
        std::string s;
        char b[3];
        for (size_t i = 0; i < sizeof u; ++i) {
            std::snprintf(b, sizeof b, "%02x", reinterpret_cast<const u8*>(&u)[i]);
            s += b;
        }
        return s;
    }
    static bool findUser(const std::string& id, AccountUid& uid) {  // false: not on this console (any more)
        AccountUid all[ACC_USER_LIST_SIZE] {};
        s32 n = 0;
        if (R_FAILED(accountListAllUsers(all, ACC_USER_LIST_SIZE, &n))) return false;
        for (s32 i = 0; i < std::min<s32>(n, ACC_USER_LIST_SIZE); ++i)
            if (uidText(all[i]) == id) {
                uid = all[i];
                return true;
            }
        return false;
    }
    static bool pickedUser(AccountUid& uid) {
        std::string id;
        return fs::readFile(kUserFile, id, 64) && findUser(id, uid);
    }
    bool currentUser(AccountUid& uid) const {
        if (!accOpen_) return false;
        if (pickedUser(uid)) return true;
        if (R_SUCCEEDED(accountGetPreselectedUser(&uid)) && accountUidIsValid(&uid)) return true;
        if (R_SUCCEEDED(accountGetLastOpenedUser(&uid)) && accountUidIsValid(&uid)) return true;
        AccountUid all[ACC_USER_LIST_SIZE] {};
        s32 n = 0;
        if (R_FAILED(accountListAllUsers(all, ACC_USER_LIST_SIZE, &n)) || n < 1) return false;
        uid = all[0];
        return true;
    }
    bool loadProfile(AccountProfileBase& base) const {
        AccountUid uid {};
        AccountProfile profile;
        if (!currentUser(uid) || R_FAILED(accountGetProfile(&profile, uid))) return false;
        const bool ok = R_SUCCEEDED(accountProfileGet(&profile, nullptr, &base));
        accountProfileClose(&profile);
        return ok;
    }
    u64 repeatAt_ = 0;
    bool touching_ = false, moved_ = false;
    float tx_ = 0, ty_ = 0;

    static std::string hex(Result rc) {
        char b[16];
        std::snprintf(b, sizeof b, "%X", rc);
        return b;
    }
};

}  // namespace

Platform& platform() {
    static NxPlatform p;
    return p;
}

}  // namespace ltnx
