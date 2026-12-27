// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Holds a button for the user, on a controller that is not there. Only for the moment Nintendo's album starts:
// Atmosphère looks then whether R is held. (SwitchU does it the same way.)
#pragma once

#include <switch.h>

namespace ltnx {

class HeldButton {
public:
    explicit HeldButton(u64 button);  // waits until the system sees it, a tenth of a second at most
    ~HeldButton() { release(); }
    HeldButton(const HeldButton&) = delete;
    HeldButton& operator=(const HeldButton&) = delete;
    void release();
    bool held() const { return held_; }

    static bool isHeld(u64 button);  // on any controller, also a real one

private:
    HiddbgHdlsSessionId session_ {};
    HiddbgHdlsHandle handle_ {};
    void* room_ = nullptr;
    bool open_ = false, attached_ = false, there_ = false, held_ = false;
};

}  // namespace ltnx
