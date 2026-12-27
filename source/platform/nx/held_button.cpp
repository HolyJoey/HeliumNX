// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "platform/nx/held_button.hpp"

#include <cstdlib>
#include <malloc.h>

#include "core/log.hpp"

namespace ltnx {

bool HeldButton::isHeld(u64 button) {
    PadState all;
    padInitializeAny(&all);
    padUpdate(&all);
    return (padGetButtons(&all) & button) != 0;
}

HeldButton::HeldButton(u64 button) {
    constexpr size_t kRoom = 0x1000;
    if (hosversionBefore(7, 0, 0)) return;
    Result rc = hiddbgInitialize();
    open_ = R_SUCCEEDED(rc);
    room_ = open_ ? memalign(0x1000, kRoom) : nullptr;
    if (room_) {
        rc = hiddbgAttachHdlsWorkBuffer(&session_, room_, kRoom);
        attached_ = R_SUCCEEDED(rc);
    }
    if (attached_) {
        HiddbgHdlsDeviceInfo info {};
        info.deviceType = HidDeviceType_FullKey3;
        info.npadInterfaceType = HidNpadInterfaceType_Bluetooth;
        rc = hiddbgAttachHdlsVirtualDevice(&handle_, &info);
        there_ = R_SUCCEEDED(rc);
    }
    if (there_) {
        HiddbgHdlsState state {};
        state.battery_level = 4;
        state.flags = 1;  // powered
        state.buttons = button;
        rc = hiddbgSetHdlsState(handle_, &state);
        for (int i = 0; i < 10 && R_SUCCEEDED(rc) && !held_; ++i) {
            svcSleepThread(10'000'000);
            held_ = isHeld(button);
        }
    }
    if (!held_) {
        LOG("album: the button could not be held: 0x%x", rc);
        release();
    }
}

void HeldButton::release() {
    if (there_) hiddbgDetachHdlsVirtualDevice(handle_);
    if (attached_) hiddbgReleaseHdlsWorkBuffer(session_);
    if (open_) hiddbgExit();
    std::free(room_);
    room_ = nullptr;
    open_ = attached_ = there_ = held_ = false;
}

}  // namespace ltnx
