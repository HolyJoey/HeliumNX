// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The console's own settings through libnx. Called from the main thread only.
// Commands libnx has no wrapper for (saved networks, setting the clock) are from switchbrew.org.
#include <switch.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <atomic>
#include <memory>
#include <thread>

#include "core/clock.hpp"
#include "core/log.hpp"
#include "core/net_test.hpp"
#include "core/time_sync.hpp"
#include "core/text.hpp"
#include "platform/nx/pads_nx.hpp"
#include "platform/platform.hpp"

namespace ltnx {
namespace {

// nn::nifm::detail::sf::NetworkProfileBasicInfo
struct ProfileInfo {
    u8 uuid[16];
    char name[0x40];
    u8 type, interface;
    u8 ssidLen;
    char ssid[0x20];
    u8 authentication, encryption;
};
static_assert(sizeof(ProfileInfo) == 0x75);

// What nsCalculateApplicationOccupiedSize fills in, once per storage.
struct OccupiedEntry {
    u8 storage;
    u8 pad[7];
    u64 app, patch, addOn;
};
static_assert(sizeof(OccupiedEntry) * 4 == sizeof(NsApplicationOccupiedSize));

constexpr u32 kTvCec = BIT(2), kTvBurnIn = BIT(3);
constexpr u32 kSleepMedia = BIT(0), kWakeOnPower = BIT(1);
constexpr u32 kNotifyDownloads = BIT(1), kNotifyNews = BIT(8);
constexpr u8 kProfileUser = 1, kProfileWifi = 1;
constexpr AudioOutputMode kSoundModes[] = {AudioOutputMode_PcmAuto, AudioOutputMode_Pcm2ch, AudioOutputMode_Pcm6ch, AudioOutputMode_Pcm1ch};

template <typename T>
bool fromHex(const std::string& s, T& out) {
    return ltnx::fromHex(s, &out, sizeof out);
}
template <size_t N>
std::string text(const char (&s)[N]) {
    return {s, strnlen(s, N)};
}
std::string address(const u8 (&a)[4]) {
    if (!a[0]) return {};
    char b[16];
    std::snprintf(b, sizeof b, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
    return b;
}
std::string address(u32 a) {
    u8 b[4];
    std::memcpy(b, &a, 4);
    return address(b);
}

// Open only while it is needed: the console has few places in its time service, and homebrew needs one (see NxPlatform::init).
struct TimeService {
    TimeService() : open(R_SUCCEEDED(timeInitialize())) {}
    ~TimeService() { if (open) timeExit(); }
    TimeService(const TimeService&) = delete;
    TimeService& operator=(const TimeService&) = delete;
    bool open;
};
// libnx opens the clock read-only for programs: changing it takes time:a.
struct ClockService {
    explicit ClockService(const char* name = "time:a") : open(R_SUCCEEDED(smGetService(&service, name))) { if (!open) LOG("console: %s not available", name); }
    ~ClockService() { if (open) serviceClose(&service); }
    ClockService(const ClockService&) = delete;
    ClockService& operator=(const ClockService&) = delete;
    Result part(u32 command, Service& out) { return serviceDispatch(&service, command, .out_num_objects = 1, .out_objects = &out); }
    Service service {};
    bool open;
};

class NxConsole final : public ConsoleSettings {
public:
    void leave() override { endScan(), test_.cancel(); }
    void rest() override { leave(), endAsk(), endJoin(); }
    void close() override {
        if (search_) btmsysStopAudioDeviceDiscovery();
        search_ = false;
        test_.stop();
        sync_.stop();
        moveStop_ = true;
        if (mover_.joinable()) mover_.join();
        endAsk();
        if (pctl_.open) pctlExit();
        if (pdm_.open) pdmqryExit();
        pctl_ = pdm_ = {};
        pinOk_ = false;
        if (pads_.open) hidsysExit();
        if (btm_.open) btmsysExit();
        if (aud_.open) audctlExit();
        if (ns_.open) nsExit();
        endScan();
        endJoin();
        if (nifm_.open) nifmExit();
        if (set_.open) setExit();
        if (setsys_.open) setsysExit();
        setsys_ = set_ = nifm_ = ns_ = aud_ = btm_ = pads_ = {};
    }

    bool get(ConsoleValue v, int& out) override {
        using V = ConsoleValue;
        Platform& p = platform();
        bool on = false;
        const auto give = [&](bool ok) {
            out = on;
            return ok;
        };
        switch (v) {
            case V::Wifi: return give(p.getWifi(on));
            case V::Bluetooth: return give(p.getBluetooth(on));
            case V::Nfc: return give(p.getNfc(on));
            case V::Vibration: return give(p.getVibration(on));
            case V::AutoBrightness: return give(p.getAutoBrightness(on));
            case V::Brightness: {
                float f = 0;
                if (!p.getBrightness(f)) return false;
                out = int(f * 20 + 0.5f);
                return true;
            }
            case V::VolumeSpeaker: return volume(AudioTarget_Speaker, out);
            case V::VolumeHeadphone: return volume(AudioTarget_Headphone, out);
            case V::VolumeTv: return volume(AudioTarget_Tv, out);
            case V::VolumeBluetooth: return hosversionAtLeast(13, 0, 0) && volume(AudioTarget_Bluetooth, out);
            case V::HeadphoneLimit: {
                AudioHeadphoneOutputLevelMode m {};
                if (!hosversionAtLeast(3, 0, 0) || !audio() || R_FAILED(audctlGetHeadphoneOutputLevelMode(&m))) return false;
                out = m == AudioHeadphoneOutputLevelMode_Normal;
                return true;
            }
            case V::TvSound: {
                AudioOutputMode m {};
                if (!audio() || R_FAILED(audctlGetOutputModeSetting(&m, AudioTarget_Tv))) return false;
                out = int(std::find(std::begin(kSoundModes), std::end(kSoundModes), m) - std::begin(kSoundModes));
                return true;
            }
            default: break;
        }
        if (!setsys()) return false;
        SetSysTvSettings tv {};
        SetSysSleepSettings sleep {};
        SetSysNotificationSettings notify {};
        switch (v) {
            case V::TvResolution: return R_SUCCEEDED(setsysGetTvSettings(&tv)) && (out = tv.tv_resolution, true);
            case V::TvRange: return R_SUCCEEDED(setsysGetTvSettings(&tv)) && (out = tv.rgb_range, true);
            case V::TvPower: return R_SUCCEEDED(setsysGetTvSettings(&tv)) && (out = (tv.flags & kTvCec) != 0, true);
            case V::TvBurnIn: return R_SUCCEEDED(setsysGetTvSettings(&tv)) && (out = (tv.flags & kTvBurnIn) != 0, true);
            case V::SleepHandheld: return R_SUCCEEDED(setsysGetSleepSettings(&sleep)) && (out = sleep.handheld_sleep_plan, true);
            case V::SleepDocked: return R_SUCCEEDED(setsysGetSleepSettings(&sleep)) && (out = sleep.console_sleep_plan, true);
            case V::SleepMedia: return R_SUCCEEDED(setsysGetSleepSettings(&sleep)) && (out = (sleep.flags & kSleepMedia) != 0, true);
            case V::WakeOnPower: return R_SUCCEEDED(setsysGetSleepSettings(&sleep)) && (out = (sleep.flags & kWakeOnPower) != 0, true);
            case V::NotifyDownloads: return R_SUCCEEDED(setsysGetNotificationSettings(&notify)) && (out = (notify.flags & kNotifyDownloads) != 0, true);
            case V::NotifyNews: return R_SUCCEEDED(setsysGetNotificationSettings(&notify)) && (out = (notify.flags & kNotifyNews) != 0, true);
            case V::SystemTheme: {
                ColorSetId c {};
                return R_SUCCEEDED(setsysGetColorSetId(&c)) && (out = int(c), true);
            }
            case V::AlbumOnSd: {
                SetSysPrimaryAlbumStorage a {};
                return R_SUCCEEDED(setsysGetPrimaryAlbumStorage(&a)) && (out = int(a), true);
            }
            case V::TouchStylus: {
                SetSysTouchScreenMode m {};
                if (!hosversionAtLeast(9, 0, 0) || R_FAILED(setsysGetTouchScreenMode(&m))) return false;
                out = m == SetSysTouchScreenMode_Stylus;
                return true;
            }
            case V::MuteOnUnplug: return give(R_SUCCEEDED(setsysGetSpeakerAutoMuteFlag(&on)));
            case V::SystemLock: return give(R_SUCCEEDED(setsysGetLockScreenFlag(&on)));
            case V::WiredProController: return give(hosversionAtLeast(3, 0, 0) && R_SUCCEEDED(setsysGetUsbFullKeyEnableFlag(&on)));
            case V::InternetClock: return give(R_SUCCEEDED(setsysIsUserSystemClockAutomaticCorrectionEnabled(&on)));
            case V::BatteryPercent: return give(R_SUCCEEDED(setsysGetBatteryPercentageFlag(&on)));
            case V::AutoUpdate: return give(R_SUCCEEDED(setsysGetAutoUpdateEnableFlag(&on)));
            default: return false;
        }
    }

    bool set(ConsoleValue v, int value) override {
        const Result rc = write(v, value);
        LOG("console: setting %d to %d: 0x%x", int(v), value, rc);
        return R_SUCCEEDED(rc);
    }

    // ---- internet ----

    bool network(NetworkDetails& n) override {
        if (!nifm()) return false;
        NifmInternetConnectionType type {};
        NifmInternetConnectionStatus status {};
        u32 strength = 0;
        n.connected = R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)) && status == NifmInternetConnectionStatus_Connected;
        if (!n.connected) return true;
        n.wired = type == NifmInternetConnectionType_Ethernet;
        n.bars = int(std::min<u32>(strength, 3));
        u32 ip = 0, mask = 0, gateway = 0, dns1 = 0, dns2 = 0;
        if (R_SUCCEEDED(nifmGetCurrentIpConfigInfo(&ip, &mask, &gateway, &dns1, &dns2)))
            n.ip = address(ip), n.mask = address(mask), n.gateway = address(gateway), n.dns1 = address(dns1), n.dns2 = address(dns2);
        NifmNetworkProfileData p {};
        if (R_SUCCEEDED(nifmGetCurrentNetworkProfile(&p))) {
            n.name = text(p.network_name);
            n.canEdit = p.unk_x50 == kProfileUser;
            n.autoDns = p.ip_setting_data.dns_setting.is_automatic != 0;
            n.mtu = p.ip_setting_data.mtu;
            std::memset(&p, 0, sizeof p);  // it holds the password
        }
        return true;
    }
    std::vector<SavedNetwork> savedNetworks() override {
        std::vector<SavedNetwork> out;
        if (!nifm()) return out;
        std::vector<ProfileInfo> list(32);
        const u8 type = kProfileUser;
        s32 total = 0;
        const Result rc = serviceDispatchInOut(nifmGetServiceSession_GeneralService(), 7, type, total,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{list.data(), list.size() * sizeof(ProfileInfo)}});
        if (R_FAILED(rc)) {
            if (!listFailed_) LOG("console: saved networks: 0x%x", rc);
            listFailed_ = true;
            return out;
        }
        for (s32 i = 0; i < std::min<s32>(total, s32(list.size())); ++i) {
            const ProfileInfo& p = list[size_t(i)];
            std::string name = text(p.name);
            if (name.empty()) name.assign(p.ssid, std::min<size_t>(p.ssidLen, sizeof p.ssid));
            if (p.interface == kProfileWifi) out.push_back({toHex(p.uuid, 16), name});
        }
        return out;
    }
    bool forgetNetwork(const std::string& id) override {
        Uuid uuid {};
        if (!nifm() || !fromHex(id, uuid)) return false;
        return ok("forget network", serviceDispatchIn(nifmGetServiceSession_GeneralService(), 10, uuid));
    }
    bool addNetwork(const std::string& name, const std::string& password, const FoundNetwork* found) override {
        if (!nifm() || name.empty() || name.size() > 32 || password.size() > 64) return false;
        NifmNetworkProfileData p {};
        std::snprintf(p.network_name, sizeof p.network_name, "%s", name.c_str());
        p.unk_x50 = kProfileUser;
        p.unk_x54 = kProfileWifi;
        p.unk_x58 = 1;  // join automatically
        p.unk_x59 = 1;  // no data limit
        NifmWirelessSettingData& w = p.wireless_setting_data;
        w.ssid_len = u8(name.size());
        std::memcpy(w.ssid, name.data(), name.size());
        w.unk_x24 = password.empty() ? 1 : 6;  // open, or WPA2 with a password
        w.unk_x28 = password.empty() ? 1 : 4;  // none, or AES
        if (found && found->authentication && found->encryption) w.unk_x24 = found->authentication, w.unk_x28 = found->encryption;
        w.passphrase[0] = u8(password.size());
        std::memcpy(w.passphrase + 1, password.data(), password.size());
        p.ip_setting_data.ip_address_setting.is_automatic = 1;
        p.ip_setting_data.dns_setting.is_automatic = 1;
        p.ip_setting_data.mtu = 1400;
        Uuid id {};
        const Result rc = nifmSetNetworkProfile(&p, &id);
        std::memset(&p, 0, sizeof p);
        return ok("add network", rc);
    }
    bool joinNetwork(const std::string& id) override {
        endJoin();
        Uuid uuid {};
        if (!nifm() || !fromHex(id, uuid) || !ok("join network", nifmCreateRequest(&join_, true))) return false;
        joinOpen_ = true;
        if (!ok("join network", serviceDispatchIn(&join_.s, 9, uuid)) || !ok("join network", nifmRequestSubmit(&join_))) {  // 9: SetNetworkProfileId
            endJoin();
            return false;
        }
        joinSince_ = armGetSystemTick();
        joining_ = true;
        return true;
    }
    Work joining() override {
        if (!joining_) return Work::None;
        const u64 ms = armTicksToNs(armGetSystemTick() - joinSince_) / 1'000'000;
        NifmRequestState state {};
        const Result rc = nifmGetRequestState(&join_, &state);
        if (R_SUCCEEDED(rc) && state == NifmRequestState_Available) {
            LOG("console: joined a network after %llu ms", static_cast<unsigned long long>(ms));
            joining_ = false;  // the request stays: the console keeps to this network until it sleeps
            return Work::Done;
        }
        const bool ended = R_FAILED(rc) || state == NifmRequestState_Invalid || state == NifmRequestState_Unknown1;
        if (ms < 1500 || (!ended && ms < 30000)) return Work::Busy;
        LOG("console: could not join a network: state %d, 0x%x, result 0x%x", int(state), rc, nifmGetResult(&join_));
        endJoin();
        return Work::Failed;
    }
    bool startScan() override {
        endScan();
        found_.clear();
        if (!nifm() || !ok("Wi-Fi search", serviceDispatch(nifmGetServiceSession_GeneralService(), 2, .out_num_objects = 1, .out_objects = &scan_))) return false;
        scanOpen_ = true;
        scanSince_ = armGetSystemTick();
        if (ok("Wi-Fi search", serviceDispatch(&scan_, 0))) return true;
        endScan();
        return false;
    }
    bool scanning() override {
        if (!scanOpen_) return false;
        const u64 ms = armTicksToNs(armGetSystemTick() - scanSince_) / 1'000'000;
        u8 busy = 0;
        if (ms < 500 || (ms < 15000 && R_SUCCEEDED(serviceDispatchOut(&scan_, 1, busy)) && (busy & 1))) return true;
        readScan();
        endScan();
        return false;
    }
    std::vector<FoundNetwork> foundNetworks() override { return found_; }
    bool setDns(const std::string& a, const std::string& b) override {
        return editProfile([&](NifmIpSettingData& ip) {
            ip.dns_setting = {};
            ip.dns_setting.is_automatic = a.empty();
            parse(a, ip.dns_setting.primary_dns_server);
            parse(b, ip.dns_setting.secondary_dns_server);
        });
    }
    bool setMtu(int mtu) override {
        return editProfile([&](NifmIpSettingData& ip) { ip.mtu = u16(mtu); });
    }

    bool proxy(const std::string& network, ProxySettings& out) override {
        NifmNetworkProfileData p {};
        if (!readProfile(network, p)) return false;
        const NifmProxySetting& s = p.ip_setting_data.proxy_setting;
        if (s.enabled) out.address = text(s.server) + ":" + std::to_string(s.port);
        if (s.auto_auth_enabled) out.user = text(s.user);
        std::memset(&p, 0, sizeof p);  // it holds the passwords
        return true;
    }
    bool setProxyLogin(const std::string& network, const std::string& user, const std::string& password) override {
        if (user.size() > kProxyText || password.size() > kProxyText) return false;
        return editProfile([&](NifmIpSettingData& ip) {
            NifmProxySetting& p = ip.proxy_setting;
            p.auto_auth_enabled = !user.empty();
            std::memset(p.user, 0, sizeof p.user);
            std::memset(p.password, 0, sizeof p.password);
            std::memcpy(p.user, user.data(), user.size());
            if (!user.empty()) std::memcpy(p.password, password.data(), password.size());
        }, network);
    }
    bool setProxy(const std::string& network, const std::string& server, int port) override {
        return editProfile([&](NifmIpSettingData& ip) {
            NifmProxySetting& p = ip.proxy_setting;
            p.enabled = !server.empty();
            if (server.empty()) return;  // the old address stays, switched off
            p.port = u16(port);
            std::snprintf(p.server, sizeof p.server, "%s", server.c_str());
        }, network);
    }
    void startNetTest() override {
        test_.start([] { platform().setupWorkerThread(1); });
    }
    std::string netTest(bool& busy) override {
        std::string s = test_.text();
        busy = test_.busy();
        return s;
    }

    // ---- bluetooth ----

    bool hasBluetoothAudio() override { return btm(); }
    std::vector<AudioDevice> pairedAudio() override {
        if (!btm()) return {};
        BtmAudioDevice list[10] {}, connected[10] {};
        s32 n = 0, c = 0;
        if (R_FAILED(btmsysGetPairedAudioDevices(list, 10, &n))) return {};
        if (R_FAILED(btmsysGetConnectedAudioDevices(connected, 10, &c))) c = 0;
        return devices(list, n, connected, c);
    }
    std::vector<AudioDevice> foundAudio() override {
        BtmAudioDevice list[15] {};
        s32 n = 0;
        if (!btm() || R_FAILED(btmsysGetDiscoveredAudioDevice(list, 15, &n))) return {};
        return devices(list, n, nullptr, 0);
    }
    bool searchAudio(bool on) override {
        if (!btm()) return false;
        const bool done = ok("bluetooth search", on ? btmsysStartAudioDeviceDiscovery() : btmsysStopAudioDeviceDiscovery());
        search_ = on && done;
        return done;
    }
    bool connectAudio(const std::string& id, bool on) override {
        BtdrvAddress a {};
        if (!btm() || !fromHex(id, a)) return false;
        return ok("bluetooth connect", on ? btmsysConnectAudioDevice(a) : btmsysDisconnectAudioDevice(a));
    }
    bool removeAudio(const std::string& id) override {
        BtdrvAddress a {};
        return btm() && fromHex(id, a) && ok("bluetooth remove", btmsysRemoveAudioDevicePairing(a));
    }

    // ---- controllers ----

    std::vector<ConsolePad> pads() override {
        std::vector<ConsolePad> out;
        HidsysUniquePadId ids[16] {};
        s32 n = 0;
        if (!openPads() || R_FAILED(hidsysGetUniquePadIds(ids, 16, &n))) return out;
        for (s32 i = 0; i < std::min(n, 16); ++i) {
            HidsysUniquePadType type {};
            HidNpadInterfaceType how {};
            if (R_FAILED(hidsysGetUniquePadType(ids[i], &type))) continue;
            const char* name = padName(type);
            if (!name) continue;  // the built-in buttons
            if (R_FAILED(hidsysGetUniquePadInterface(ids[i], &how))) how = {};
            out.push_back({toHex(&ids[i], sizeof ids[i]), name,
                           how == HidNpadInterfaceType_Rail ? "attached" : how == HidNpadInterfaceType_USB ? "USB" : "Bluetooth"});
        }
        return out;
    }
    bool blinkPad(const std::string& id) override {
        HidsysUniquePadId pad {};
        if (!openPads() || !fromHex(id, pad)) return false;
        HidsysNotificationLedPattern p {};
        p.baseMiniCycleDuration = 8;  // 100 ms
        p.totalMiniCycles = 1;        // two of them: on, off
        p.totalFullCycles = 6;
        p.miniCycles[0] = {15, 0, 2, 0};
        p.miniCycles[1] = {0, 0, 2, 0};
        return R_SUCCEEDED(hidsysSetNotificationLedPattern(&p, pad));
    }

    // ---- storage ----

    StorageSpace consoleSpace() override { return space(NcmStorageId_BuiltInUser); }
    StorageSpace sdSpace() override { return space(NcmStorageId_SdCard); }
    std::vector<NamedId> installedGames() override {
        std::vector<NamedId> out;
        for (const auto& g : platform().listGameRecords()) {
            char id[17];
            std::snprintf(id, sizeof id, "%016llX", static_cast<unsigned long long>(g.appId));
            out.push_back({id, {}});
        }
        return out;
    }
    bool appSize(const std::string& id, AppSize& out) override {
        NsApplicationOccupiedSize raw {};
        if (!ns() || R_FAILED(nsCalculateApplicationOccupiedSize(std::strtoull(id.c_str(), nullptr, 16), &raw))) return false;
        OccupiedEntry e[4];
        std::memcpy(e, &raw, sizeof e);
        for (const auto& s : e) {
            const u64 all = s.app + s.patch + s.addOn;
            if (s.storage == NcmStorageId_BuiltInUser) out.console += all;
            if (s.storage == NcmStorageId_SdCard) out.sd += all;
        }
        return true;
    }

    bool canMove(const std::string& id, bool toSd) override {
        bool can = false;
        return ns() && R_SUCCEEDED(nsIsApplicationEntityMovable(gameId(id), toSd ? NcmStorageId_SdCard : NcmStorageId_BuiltInUser, &can)) && can;
    }
    bool startMove(const std::string& id, bool toSd, std::string& error) override {
        const u64 game = gameId(id);
        AppSize size;
        const StorageSpace room = toSd ? sdSpace() : consoleSpace();
        if (!free(game, error)) return false;
        if (!appSize(id, size) || (toSd ? size.console : size.sd) + 100'000'000ULL > room.free) {
            error = toSd ? "There is not enough room on the SD card." : "There is not enough room on the console.";
            return false;
        }
        moveBusy_ = true, moveStop_ = moveTold_ = false, moveResult_ = 0;
        appletSetAutoSleepDisabled(true);
        mover_ = std::thread([this, game, toSd] {
            platform().setupWorkerThread(1);
            moveResult_ = move(game, toSd);
            LOG("console: move %016llX: 0x%x", static_cast<unsigned long long>(game), moveResult_.load());
            moveBusy_ = false;
        });
        return true;
    }
    Work moving(std::string& error) override {
        if (moveBusy_) return Work::Busy;
        if (moveTold_) return Work::None;
        moveTold_ = true;
        if (mover_.joinable()) mover_.join();
        appletSetAutoSleepDisabled(false);
        if (R_SUCCEEDED(moveResult_)) return Work::Done;
        error = "It was not moved" + code(moveResult_);
        return Work::Failed;
    }
    bool isMoving() const override { return moveBusy_; }
    bool archiveGame(const std::string& id, std::string& error) override {
        if (!free(gameId(id), error)) return false;
        return gone("archive", nsDeleteApplicationEntity(gameId(id)), error);
    }
    bool deleteGame(const std::string& id, std::string& error) override {
        if (!free(gameId(id), error)) return false;
        return gone("delete", nsDeleteApplicationCompletely(gameId(id)), error);
    }
    std::vector<SaveData> saves(const std::string& id) override {
        std::vector<SaveData> out;
        eachSave(gameId(id), [&](const FsSaveDataInfo& s) {
            std::string whose = s.save_data_type == FsSaveDataType_Device ? "everyone" : "a user";
            if (s.save_data_type == FsSaveDataType_Account)
                for (const auto& u : users())
                    if (u.id == toHex(&s.uid, sizeof s.uid)) whose = u.name;
            out.push_back({std::to_string(s.save_data_id), whose, s.size});
        });
        return out;
    }
    bool deleteSave(const std::string& id, const std::string& saveId, std::string& error) override {
        const u64 game = gameId(id), wanted = std::strtoull(saveId.c_str(), nullptr, 10);
        if (!free(game, error)) return false;
        bool found = false;
        eachSave(game, [&](const FsSaveDataInfo& s) { found = found || s.save_data_id == wanted; });  // only one that is this game's
        if (!found) {
            error = "It is not there any more.";
            return false;
        }
        return gone("delete save", nsDeleteSaveData(FsSaveDataSpaceId_User, wanted), error);
    }
    // The system wants a connection request first, as for its own menu.
    bool askUpdate(const std::string& id, std::string& error) override {
        endAsk();
        error = "The console has no internet connection.";
        NetworkDetails now;
        if (!ns() || !network(now) || !now.connected || R_FAILED(nifmCreateRequest(&askNet_, true))) return false;
        askOpen_ = true;
        nifmRequestSubmitAndWait(&askNet_);
        if (!nifmIsAnyInternetRequestAccepted(nifmGetClientId())) {
            endAsk();
            return false;
        }
        const Result rc = nsRequestUpdateApplication2(&ask_, gameId(id));
        if (R_FAILED(rc)) {
            endAsk();
            error = "The console did not ask" + code(rc);
            return false;
        }
        asking_ = true;
        return true;
    }
    Work updateAnswer(std::string& text) override {
        if (!asking_) return Work::None;
        if (R_FAILED(asyncResultWait(&ask_, 0))) return Work::Busy;
        const Result rc = asyncResultGet(&ask_);
        LOG("console: update asked: 0x%x", rc);
        endAsk();
        text = R_SUCCEEDED(rc) ? "Asked. If there is an update, the console downloads it now." : "There is no update, or Nintendo's servers said no" + code(rc);
        return R_SUCCEEDED(rc) ? Work::Done : Work::Failed;
    }
    bool needsUpdate(const std::string& id) override {
        if (!ns()) return false;
        const Result rc = nsCheckApplicationLaunchVersion(gameId(id));
        if (R_FAILED(rc)) LOG("console: launch version of %s: 0x%x", id.c_str(), rc);
        return R_FAILED(rc);
    }
    bool pauseDownload(const std::string& id, bool pause) override {
        return ns() && ok("download", pause ? nsCancelApplicationDownload(gameId(id)) : nsResumeApplicationDownload(gameId(id)));
    }

    // ---- users, names, time ----

    bool userPlay(const std::string& userId, const std::string& id, uint64_t& minutes, uint64_t& last) override {
        AccountUid user {};
        PdmPlayStatistics s {};
        if (!openOnce(pdm_, "pdm:qry", [] { return pdmqryInitialize(); }) || !fromHex(userId, user) ||
            R_FAILED(pdmqryQueryPlayStatisticsByApplicationIdAndUserAccountId(gameId(id), user, false, &s)) || !s.total_launches)
            return false;
        minutes = s.playtime / 60'000'000'000ULL, last = s.last_timestamp_user;
        return true;
    }
    bool checkPin() override {  // once per visit
        bool unlocked = false;
        if (pinOk_ || !restricted()) return true;
        if (R_SUCCEEDED(pctlIsRestrictionTemporaryUnlocked(&unlocked)) && unlocked) return true;
        const Result rc = pctlauthShowForConfiguration();
        LOG("console: PIN for the settings: 0x%x", rc);
        return pinOk_ = R_SUCCEEDED(rc);
    }

    std::vector<ConsoleUser> users() override {
        std::vector<ConsoleUser> out;
        AccountUid ids[ACC_USER_LIST_SIZE] {};
        s32 n = 0;
        if (R_FAILED(accountListAllUsers(ids, ACC_USER_LIST_SIZE, &n))) return out;
        for (s32 i = 0; i < std::min<s32>(n, ACC_USER_LIST_SIZE); ++i) {
            AccountProfile profile;
            AccountProfileBase base {};
            if (R_FAILED(accountGetProfile(&profile, ids[i]))) continue;
            if (R_SUCCEEDED(accountProfileGet(&profile, nullptr, &base))) out.push_back({toHex(&ids[i], sizeof ids[i]), text(base.nickname)});
            accountProfileClose(&profile);
        }
        return out;
    }
    ConsoleFacts facts() override {
        ConsoleFacts f;
        TimeLocationName zone {};
        const TimeService time;  // for the lines below
        if (R_SUCCEEDED(timeGetDeviceLocationName(&zone))) f.timeZone = text(zone.name);
        if (setsys()) {
            SetSysDeviceNickName name {};
            SetSysSerialNumber serial {};
            if (R_SUCCEEDED(setsysGetDeviceNickname(&name))) f.name = text(name.nickname);
            if (R_SUCCEEDED(setsysGetSerialNumber(&serial))) f.serial = text(serial.number);
            SetKeyboardLayout keys {};
            if (R_SUCCEEDED(setsysGetKeyboardLayout(&keys))) f.keyboard = std::to_string(int(keys));
        }
        u64 code = 0;
        SetRegion region {};
        if (openSet()) {
            if (R_SUCCEEDED(setGetSystemLanguage(&code))) f.language = codeText(code);
            if (R_SUCCEEDED(setGetRegionCode(&region))) f.region = std::to_string(int(region));
        }
        return f;
    }
    bool setConsoleName(const std::string& name) override {
        SetSysDeviceNickName n {};
        if (!setsys() || name.size() >= sizeof n.nickname) return false;
        std::memcpy(n.nickname, name.data(), name.size());
        return ok("console name", setsysSetDeviceNickname(&n));
    }
    std::vector<NamedId> languages() override {
        static const struct { const char *code, *name; } kNames[] = {
            {"ja", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E"}, {"en-US", "English (US)"}, {"en-GB", "English (UK)"}, {"fr", "Fran\xC3\xA7" "ais"},
            {"fr-CA", "Fran\xC3\xA7" "ais (Canada)"}, {"de", "Deutsch"}, {"it", "Italiano"}, {"es", "Espa\xC3\xB1ol"},
            {"es-419", "Espa\xC3\xB1ol (Latinoam\xC3\xA9rica)"}, {"pt", "Portugu\xC3\xAAs"}, {"pt-BR", "Portugu\xC3\xAAs (Brasil)"}, {"nl", "Nederlands"},
            {"ru", "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9"}, {"ko", "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4"},
            {"zh-Hans", "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87"}, {"zh-Hant", "\xE7\xB9\x81\xE9\xAB\x94\xE4\xB8\xAD\xE6\x96\x87"},
            {"zh-CN", "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87"}, {"zh-TW", "\xE7\xB9\x81\xE9\xAB\x94\xE4\xB8\xAD\xE6\x96\x87"}};
        std::vector<NamedId> out;
        u64 codes[32] {};
        s32 n = 0;
        if (!openSet() || R_FAILED(setGetAvailableLanguageCodes(&n, codes, 32))) return out;
        for (s32 i = 0; i < std::min(n, 32); ++i) {
            const std::string code = codeText(codes[i]);
            const auto* it = std::find_if(std::begin(kNames), std::end(kNames), [&](const auto& k) { return code == k.code; });
            out.push_back({code, it != std::end(kNames) ? it->name : code});
        }
        return out;
    }
    bool setLanguage(const std::string& id) override {
        u64 code = 0;
        if (id.empty() || id.size() > sizeof code || !setsys()) return false;
        std::memcpy(&code, id.data(), id.size());
        return ok("language", setsysSetLanguageCode(code));
    }
    std::vector<NamedId> regions() override {
        return {{"0", "Japan"}, {"1", "The Americas"}, {"2", "Europe"}, {"3", "Australia and New Zealand"}, {"4", "Hong Kong, Taiwan and Korea"}, {"5", "China"}};
    }
    bool setRegion(const std::string& id) override { return setsys() && ok("region", setsysSetRegionCode(SetRegion(std::atoi(id.c_str())))); }

    std::vector<NamedId> keyboards() override {  // in the order of SetKeyboardLayout
        static constexpr const char* kNames[] = {"Japanese", "English (US)", "English (US International)", "English (UK)", "French", "French (Canada)", "Spanish",
                                                 "Spanish (Latin America)", "German", "Italian", "Portuguese", "Russian", "Korean", "Chinese (Simplified)", "Chinese (Traditional)"};
        std::vector<NamedId> out;
        for (const char* n : kNames) out.push_back({std::to_string(out.size()), n});
        return out;
    }
    bool setKeyboard(const std::string& id) override { return setsys() && ok("keyboard", setsysSetKeyboardLayout(SetKeyboardLayout(std::atoi(id.c_str())))); }

    std::vector<std::string> timeZones() override {
        if (!zones_.empty()) return zones_;
        s32 total = 0;
        const TimeService time;  // for the lines below
        if (R_FAILED(timeGetTotalLocationNameCount(&total)) || total <= 0 || total > 2000) return {};
        std::vector<TimeLocationName> part(100);
        for (s32 at = 0; at < total;) {
            s32 got = 0;
            if (R_FAILED(timeLoadLocationNameList(at, part.data(), s32(part.size()), &got)) || got <= 0) break;
            for (s32 i = 0; i < std::min<s32>(got, s32(part.size())); ++i) zones_.push_back(text(part[size_t(i)].name));
            at += got;
        }
        std::sort(zones_.begin(), zones_.end());
        return zones_;
    }
    bool setTimeZone(const std::string& name) override {
        TimeLocationName n {};
        if (name.size() >= sizeof n.name) return false;
        std::memcpy(n.name, name.data(), name.size());
        Service zone;
        ClockService clock;
        if (!clock.open || !ok("time zone service", clock.part(3, zone))) return false;  // GetTimeZoneService
        const Result rc = serviceDispatchIn(&zone, 1, n);                            // SetDeviceLocationName
        serviceClose(&zone);
        rereadClock();
        return ok("time zone", rc);
    }
    bool setClock(int year, int month, int day, int hour, int minute) override {
        TimeCalendarTime c {};
        c.year = u16(year), c.month = u8(month), c.day = u8(day), c.hour = u8(hour), c.minute = u8(minute);
        u64 when = 0;
        s32 n = 0;
        const TimeService time;  // for the lines below
        if (!ok("local time", timeToPosixTimeWithMyRule(&c, &when, 1, &n)) || n < 1) return false;
        return setLocalClock(when);
    }
    void startTimeSync(bool onlyFarOff) override {
        const bool leave = onlyFarOff && restricted();
        sync_.start([] { platform().setupWorkerThread(1); }, [onlyFarOff, leave](uint64_t when) {
            const auto off = [when](long long most) { return std::llabs(static_cast<long long>(std::time(nullptr)) - static_cast<long long>(when)) > most; };
            // Less than a day may be a time zone that was never picked: then the hour on the screen is right.
            if (onlyFarOff && (leave || !off(86'400))) return true;
            // With "Set the clock over the internet" on, Nintendo's internet clock goes before the console's own. It can be
            // years off when their servers are blocked, so it is set too. If it refuses, that setting is turned off.
            if (!setPart("time:s", 1, "internet clock", when)) {  // GetStandardNetworkSystemClock
                ClockService clock;
                const u8 no = 0;
                if (!clock.open || !ok("internet clock off", serviceDispatchIn(&clock.service, 101, no))) return false;
            }
            return setLocalClock(when) && !off(60);
        });
    }
    bool timeKnown() override { return sync_.known(); }
    std::string timeSync(bool& busy) override {
        std::string s = sync_.text();
        busy = sync_.busy();
        return s;
    }

    // ---- Nintendo's screens ----

    bool has(SystemScreen s) override {
        switch (s) {
            case SystemScreen::ControllerUpdate: return hosversionAtLeast(3, 0, 0);
            case SystemScreen::ButtonMapping: return hosversionAtLeast(11, 0, 0);
            case SystemScreen::UserLink: return hosversionAtLeast(6, 0, 0);
            default: return true;
        }
    }
    bool show(SystemScreen s, const std::string& userId, std::string& error) override {
        AccountUid user {};
        const bool forUser = s == SystemScreen::UserName || s == SystemScreen::UserPicture || s == SystemScreen::UserLink || s == SystemScreen::UserPage;
        if (forUser && !fromHex(userId, user)) return false;
        Result rc = 0;
        switch (s) {
            case SystemScreen::Controllers: platform().showControllers(); return true;
            case SystemScreen::ControllerUpdate: {
                HidLaControllerFirmwareUpdateArg arg;
                hidLaCreateControllerFirmwareUpdateArg(&arg);
                rc = hidLaShowControllerFirmwareUpdateForSystem(&arg, HidLaControllerSupportCaller_System);
                break;
            }
            case SystemScreen::ButtonMapping: {
                HidLaControllerKeyRemappingArg arg;
                hidLaCreateControllerKeyRemappingArg(&arg);
                rc = hidLaShowControllerKeyRemappingForSystem(&arg, HidLaControllerSupportCaller_System);
                break;
            }
            case SystemScreen::Network: return chooseNetwork(error);
            case SystemScreen::NewUser: rc = pselShowUserCreator(); break;
            case SystemScreen::UserName: rc = pselShowUserNicknameEditor(user); break;
            case SystemScreen::UserPicture: rc = pselShowUserIconEditor(user); break;
            case SystemScreen::UserLink: rc = pselShowNintendoAccountNnidLinker(user); break;
            case SystemScreen::UserPage: rc = friendsLaShowMyProfile(user); break;
            case SystemScreen::Agreement: {
                SetRegion region {};
                if (openSet()) setGetRegionCode(&region);
                rc = errorEulaShow(region);
                break;
            }
        }
        LOG("console: system screen %d: 0x%x", int(s), rc);
        // Closed without a change also comes back as an error: only libnx's own ones mean it did not run.
        if (R_FAILED(rc) && R_MODULE(rc) == Module_Libnx) {
            error = "Nintendo's screen did not open.";
            return false;
        }
        return true;
    }
    bool keyboard(const std::string& guide, const std::string& initial, size_t maxLen, std::string& out) override {
        return platform().keyboard(guide, initial, maxLen, out);
    }

private:
    bool restricted() {  // parental controls are on
        bool on = false;
        return openOnce(pctl_, "pctl", [] { return pctlInitialize(); }) && R_SUCCEEDED(pctlIsRestrictionEnabled(&on)) && on;
    }
    // The clock that is shown follows the console's own one, and refuses to be set itself (0x7bc74).
    static bool setLocalClock(u64 when) {
        const bool done = setPart("time:a", 4, "clock", when);  // GetStandardLocalSystemClock
        rereadClock();  // else the sites' certificates keep failing until a restart
        return done;
    }
    static bool setPart(const char* service, u32 command, const char* what, u64 when) {
        Service part;
        ClockService clock(service);
        if (!clock.open || !ok(what, clock.part(command, part))) return false;
        const Result rc = serviceDispatchIn(&part, 1, when);  // SetCurrentTime
        serviceClose(&part);
        return ok(what, rc);
    }
    struct Opened {
        bool tried = false, open = false;
    };
    template <typename F>
    static bool openOnce(Opened& o, const char* name, F init) {
        if (!o.tried) {
            o.tried = true;
            const Result rc = init();
            o.open = R_SUCCEEDED(rc);
            if (!o.open) LOG("console: %s not available: 0x%x", name, rc);
        }
        return o.open;
    }
    static bool ok(const char* what, Result rc) {
        LOG("console: %s: 0x%x", what, rc);
        return R_SUCCEEDED(rc);
    }
    static u64 gameId(const std::string& id) { return std::strtoull(id.c_str(), nullptr, 16); }
    static std::string code(Result rc) {
        char b[24];
        std::snprintf(b, sizeof b, " (error 0x%X).", rc);
        return b;
    }
    static bool gone(const char* what, Result rc, std::string& error) {
        if (R_FAILED(rc)) error = "The console refused it" + code(rc);
        return ok(what, rc);
    }
    // Nothing may happen to a game that is open, or that HeliumNX itself runs in.
    bool free(u64 game, std::string& error) {
        if (!ns()) error = "The console did not answer.";
        else if (moveBusy_) error = "A game is being moved. Wait until it is done.";
        else if (platform().runningApp() == game) error = "Close it first.";
        else if (platform().processShape().programId == game) error = "HeliumNX runs in this game now. Open HeliumNX over another one first.";
        else return true;
        return false;
    }
    // On a connection of its own: other questions to the system would wait for it otherwise. It ends
    // when the game takes no space any more where it was, in case the system only started the move.
    Result move(u64 game, bool toSd) {
        Service apps;
        Result rc = nsGetApplicationManagerInterface(&apps);
        if (R_FAILED(rc)) return rc;
        const struct { u8 storage; u8 pad[7]; u64 id; } in {u8(toSd ? NcmStorageId_SdCard : NcmStorageId_BuiltInUser), {}, game};
        rc = serviceDispatchIn(&apps, 9, in);  // MoveApplicationEntity
        serviceClose(&apps);
        AppSize size;
        for (int still = 0; R_SUCCEEDED(rc) && !moveStop_; svcSleepThread(1'000'000'000)) {
            const u64 before = size.console + size.sd;
            size = {};
            if (!appSize(toHexId(game), size) || !(toSd ? size.console : size.sd)) break;
            still = before == size.console + size.sd ? still + 1 : 0;
            if (still > 600) return MAKERESULT(Module_Libnx, LibnxError_Timeout);  // nothing happens for ten minutes
        }
        return rc;
    }
    static std::string toHexId(u64 id) {
        char b[17];
        std::snprintf(b, sizeof b, "%016llX", static_cast<unsigned long long>(id));
        return b;
    }
    template <typename F>
    static void eachSave(u64 game, F f) {
        FsSaveDataInfoReader reader;
        if (const Result rc = fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User); R_FAILED(rc)) {
            LOG("console: save data: 0x%x", rc);
            return;
        }
        std::vector<FsSaveDataInfo> part(32);
        for (s64 n = 0; R_SUCCEEDED(fsSaveDataInfoReaderRead(&reader, part.data(), part.size(), &n)) && n > 0;)
            for (s64 i = 0; i < n; ++i)
                if (const auto& s = part[size_t(i)]; s.application_id == game && (s.save_data_type == FsSaveDataType_Account || s.save_data_type == FsSaveDataType_Device)) f(s);
        fsSaveDataInfoReaderClose(&reader);
    }
    void endJoin() {
        if (joinOpen_) nifmRequestCancel(&join_), nifmRequestClose(&join_);
        joinOpen_ = joining_ = false;
    }
    void endScan() {
        if (scanOpen_) serviceClose(&scan_);
        scanOpen_ = false;
    }
    void readScan() {
        constexpr size_t kMax = 64;
        std::vector<u8> list(kMax * kScanEntrySize);
        s32 total = 0;
        Service* s = nifmGetServiceSession_GeneralService();
        Result rc = MAKERESULT(Module_Libnx, LibnxError_NotFound);
        if (hosversionAtLeast(19, 0, 0)) {
            const u32 version = 1;  // of the entries
            rc = serviceDispatchInOut(s, 47, version, total,
                .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{list.data(), list.size()}});
        }
        if (R_FAILED(rc))
            rc = serviceDispatchOut(s, hosversionAtLeast(4, 0, 0) ? 35 : 11, total,
                .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{list.data(), list.size()}});
        if (R_SUCCEEDED(rc)) found_ = parseWifiScan(list.data(), size_t(std::clamp<s32>(total, 0, s32(kMax))));
        LOG("console: Wi-Fi search: 0x%x, %d entries, %zu networks", rc, int(total), found_.size());  // not their names
    }
    void endAsk() {
        if (asking_) asyncResultClose(&ask_);
        if (askOpen_) nifmRequestClose(&askNet_);
        asking_ = askOpen_ = false;
    }

    bool setsys() { return openOnce(setsys_, "set:sys", [] { return setsysInitialize(); }); }
    bool openSet() { return openOnce(set_, "set", [] { return setInitialize(); }); }
    bool nifm() { return openOnce(nifm_, "nifm", [] { return nifmInitialize(NifmServiceType_Admin); }); }
    bool ns() { return openOnce(ns_, "ns", [] { return nsInitialize(); }); }
    bool audio() { return openOnce(aud_, "audctl", [] { return audctlInitialize(); }); }
    bool btm() { return hosversionAtLeast(13, 0, 0) && openOnce(btm_, "btm:sys", [] { return btmsysInitialize(); }); }
    bool openPads() { return openOnce(pads_, "hid:sys", [] { return hidsysInitialize(); }); }

    // The volume of one output; muted counts as 0, as in Quick settings.
    bool volume(AudioTarget t, int& out) {
        s32 v = 0;
        bool mute = false;
        if (!audio() || R_FAILED(audctlGetTargetVolume(&v, t))) return false;
        audctlIsTargetMute(&mute, t);
        out = mute ? 0 : v;
        return true;
    }
    Result setVolume(AudioTarget t, int v) {
        Result rc = audctlSetTargetVolume(t, v);
        bool mute = false;
        if (R_SUCCEEDED(rc) && v > 0 && R_SUCCEEDED(audctlIsTargetMute(&mute, t)) && mute) rc = audctlSetTargetMute(t, false);
        return rc;
    }

    Result write(ConsoleValue v, int value) {
        using V = ConsoleValue;
        constexpr Result kFailed = MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
        Platform& p = platform();
        const bool on = value != 0;
        const auto done = [](bool good) { return good ? Result(0) : kFailed; };
        switch (v) {
            case V::Wifi: return done(p.setWifi(on));
            case V::Bluetooth: return done(p.setBluetooth(on));
            case V::Nfc: return done(p.setNfc(on));
            case V::Vibration: return done(p.setVibration(on));
            case V::AutoBrightness: return done(p.setAutoBrightness(on));
            case V::Brightness:
                if (!p.setBrightness(float(value) / 20)) return kFailed;
                p.saveBrightness();
                return 0;
            case V::VolumeSpeaker: return audio() ? setVolume(AudioTarget_Speaker, value) : kFailed;
            case V::VolumeHeadphone: return audio() ? setVolume(AudioTarget_Headphone, value) : kFailed;
            case V::VolumeTv: return audio() ? setVolume(AudioTarget_Tv, value) : kFailed;
            case V::VolumeBluetooth: return audio() ? setVolume(AudioTarget_Bluetooth, value) : kFailed;
            case V::HeadphoneLimit:
                return audio() ? audctlSetHeadphoneOutputLevelMode(on ? AudioHeadphoneOutputLevelMode_Normal : AudioHeadphoneOutputLevelMode_HighPower) : kFailed;
            case V::TvSound: return audio() && value >= 0 && value < 4 ? audctlSetOutputModeSetting(AudioTarget_Tv, kSoundModes[value]) : kFailed;
            default: break;
        }
        if (!setsys()) return kFailed;
        const auto flag = [on](u32& flags, u32 bit) { flags = on ? flags | bit : flags & ~bit; };
        switch (v) {
            case V::TvResolution:
            case V::TvRange:
            case V::TvPower:
            case V::TvBurnIn: {
                SetSysTvSettings tv {};
                if (const Result rc = setsysGetTvSettings(&tv); R_FAILED(rc)) return rc;
                if (v == V::TvResolution) tv.tv_resolution = value;
                if (v == V::TvRange) tv.rgb_range = value;
                if (v == V::TvPower) flag(tv.flags, kTvCec);
                if (v == V::TvBurnIn) flag(tv.flags, kTvBurnIn);
                return setsysSetTvSettings(&tv);
            }
            case V::SleepHandheld:
            case V::SleepDocked:
            case V::SleepMedia:
            case V::WakeOnPower: {
                SetSysSleepSettings s {};
                if (const Result rc = setsysGetSleepSettings(&s); R_FAILED(rc)) return rc;
                if (v == V::SleepHandheld) s.handheld_sleep_plan = value;
                if (v == V::SleepDocked) s.console_sleep_plan = value;
                if (v == V::SleepMedia) flag(s.flags, kSleepMedia);
                if (v == V::WakeOnPower) flag(s.flags, kWakeOnPower);
                return setsysSetSleepSettings(&s);
            }
            case V::NotifyDownloads:
            case V::NotifyNews: {
                SetSysNotificationSettings n {};
                if (const Result rc = setsysGetNotificationSettings(&n); R_FAILED(rc)) return rc;
                flag(n.flags, v == V::NotifyNews ? kNotifyNews : kNotifyDownloads);
                return setsysSetNotificationSettings(&n);
            }
            case V::SystemTheme: return setsysSetColorSetId(on ? ColorSetId_Dark : ColorSetId_Light);
            case V::AlbumOnSd: return setsysSetPrimaryAlbumStorage(on ? SetSysPrimaryAlbumStorage_SdCard : SetSysPrimaryAlbumStorage_Nand);
            case V::TouchStylus: return setsysSetTouchScreenMode(on ? SetSysTouchScreenMode_Stylus : SetSysTouchScreenMode_Standard);
            case V::MuteOnUnplug: return setsysSetSpeakerAutoMuteFlag(on);
            case V::SystemLock: return setsysSetLockScreenFlag(on);
            case V::WiredProController: {
                const Result rc = setsysSetUsbFullKeyEnableFlag(on);
                if (R_SUCCEEDED(rc) && openPads()) hidsysEnableUsbFullKeyController(on);  // now, not after a restart
                return rc;
            }
            case V::InternetClock: {  // through the clock itself, so it corrects the time at once
                const u8 flagByte = on;
                ClockService clock;
                return clock.open ? serviceDispatchIn(&clock.service, 101, flagByte) : setsysSetUserSystemClockAutomaticCorrectionEnabled(on);
            }
            case V::BatteryPercent: return setsysSetBatteryPercentageFlag(on);
            case V::AutoUpdate: return setsysSetAutoUpdateEnableFlag(on);
            default: return kFailed;
        }
    }

    static void parse(const std::string& s, NifmIpV4Address& out) {
        unsigned n[4] {};
        if (std::sscanf(s.c_str(), "%3u.%3u.%3u.%3u", &n[0], &n[1], &n[2], &n[3]) != 4) return;
        for (int i = 0; i < 4; ++i) out.addr[i] = u8(n[i]);
    }
    // A saved network by its ID; an empty ID: the one in use.
    bool readProfile(const std::string& id, NifmNetworkProfileData& p) {
        if (!nifm()) return false;
        if (id.empty()) return R_SUCCEEDED(nifmGetCurrentNetworkProfile(&p)) && p.unk_x50 == kProfileUser;
        Uuid uuid {};
        return fromHex(id, uuid) && ok("read network", nifmGetNetworkProfile(uuid, &p)) && p.unk_x50 == kProfileUser;
    }
    template <typename F>
    bool editProfile(F edit, const std::string& network = {}) {
        NifmNetworkProfileData p {};
        if (!readProfile(network, p)) return false;
        const NifmWirelessSettingData& w = p.wireless_setting_data;
        if (!network.empty() && w.unk_x24 != 1 && !w.passphrase[0]) {  // saving it would lose the Wi-Fi password
            LOG("console: change network: the system did not give its password, nothing changed");
            return false;
        }
        edit(p.ip_setting_data);
        Uuid id {};
        const Result rc = nifmSetNetworkProfile(&p, &id);
        std::memset(&p, 0, sizeof p);  // it holds the password
        return ok("change network", rc);
    }
    // Asks for a connection; without one the system offers its network screen.
    bool chooseNetwork(std::string& error) {
        NifmRequest r;
        if (!nifm() || !ok("network request", nifmCreateRequest(&r, true))) {
            error = "Nintendo's screen did not open.";
            return false;
        }
        nifmRequestSubmit(&r);
        for (int i = 0; i < 40; ++i) {  // at most 10 s
            NifmRequestState state {};
            if (R_FAILED(nifmGetRequestState(&r, &state)) || state == NifmRequestState_Available || state == NifmRequestState_Unknown1 ||
                state == NifmRequestState_Invalid)
                break;
            eventWait(&r.event_request_state, 250'000'000ULL);
        }
        const Result rc = nifmLaHandleNetworkRequestResult(&r);
        LOG("console: network screen: 0x%x", rc);
        nifmRequestCancel(&r);
        nifmRequestClose(&r);
        NetworkDetails n;
        if (network(n) && !n.connected) error = "Still not connected.";
        return error.empty();
    }
    static std::vector<AudioDevice> devices(const BtmAudioDevice* list, s32 n, const BtmAudioDevice* connected, s32 c) {
        std::vector<AudioDevice> out;
        for (s32 i = 0; i < n; ++i) {
            const bool on = std::any_of(connected, connected + c, [&](const BtmAudioDevice& d) { return !std::memcmp(&d.addr, &list[i].addr, sizeof d.addr); });
            out.push_back({toHex(&list[i].addr, sizeof list[i].addr), text(list[i].name), on});
        }
        return out;
    }
    StorageSpace space(NcmStorageId id) {
        s64 total = 0, free = 0;
        if (!ns() || R_FAILED(nsGetTotalSpaceSize(id, &total)) || R_FAILED(nsGetFreeSpaceSize(id, &free)) || total <= 0) return {};
        return {u64(std::max<s64>(free, 0)), u64(total)};
    }
    static std::string codeText(u64 code) {
        char c[9] {};
        std::memcpy(c, &code, 8);
        return c;
    }

    NetTest test_;
    TimeSync sync_;
    std::thread mover_;
    std::atomic<bool> moveBusy_ {false}, moveStop_ {false};
    std::atomic<Result> moveResult_ {0};
    bool moveTold_ = true, pinOk_ = false, asking_ = false, askOpen_ = false;
    AsyncResult ask_ {};
    NifmRequest askNet_ {};
    NifmRequest join_ {};
    bool joinOpen_ = false, joining_ = false;
    u64 joinSince_ = 0;
    Service scan_ {};  // the search for Wi-Fi networks
    bool scanOpen_ = false;
    u64 scanSince_ = 0;
    std::vector<FoundNetwork> found_;
    Opened pctl_, pdm_;
    Opened setsys_, set_, nifm_, ns_, aud_, btm_, pads_;
    std::vector<std::string> zones_;
    bool search_ = false, listFailed_ = false;
};

}  // namespace

ConsoleSettings& console() {
    static NxConsole c;
    return c;
}

}  // namespace ltnx
