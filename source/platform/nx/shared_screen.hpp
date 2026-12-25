// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The picture memory that the Switch shares between its own menus (vi's shared
// buffer: slots of 1280x720). Programs that show Nintendo's HOME menu somewhere
// else, such as Switch Frame Tap, read it there. Only for the HOME menu.
#pragma once

#include <switch.h>

namespace ltnx {

// Opens the screen the launcher draws on; once, before the graphics. askShared:
// first ask the system for a place on the shared screen.
void openLauncherScreen(bool askShared);

// Memory of another program for the GPU, by its number.
Result loadSharedMemory(NvMap* map, u32 id);

class SharedScreen {
public:
    static constexpr u32 kSlots = 16;

    bool open();  // false: nothing changed, and the reason is in the log
    void close();
    bool isOpen() const { return open_; }

    u32 memoryId() const { return memoryId_; }
    u32 size() const { return u32(size_); }
    u32 slots() const { return slots_; }
    u32 offset(u32 slot) const { return offsets_[slot]; }

    bool acquire(u32& slot);  // one to draw in now. false: none is free
    bool present(u32 slot, NvFence drawn);
    void cancel(u32 slot);

private:
    bool fits(u32 id, u64 size) const;
    bool openLayer(const char* which);
    bool makeLayer();
    void dropLayer();
    void closeLayer();
    bool openMemory();
    bool makeBuffer();
    void dropBuffer();
    void forget();
    void* own_ = nullptr;
    bool ownBuffer_ = false;
    bool open_ = false, registered_ = false;
    bool bound_ = false, lowConnected_ = false, made_ = false, attached_ = false;  // steps of makeLayer
    u64 low_ = 0;
    u32 refused_ = 0;
    u64 buffer_ = 0, layer_ = 0, size_ = 0;
    u32 memoryId_ = 0, slots_ = 0;
    u32 offsets_[kSlots] {};
};

// Whether somebody watches this console through Switch Frame Tap, with its
// "Stream the HOME menu" on. Asks at most once a second.
class FrameTap {
public:
    bool watched(u64 nowMs);
    void close();

private:
    bool ask();
    Service srv_ {};
    u64 nextAt_ = 0, seenAt_ = 0;
    bool seen_ = false, saidOff_ = false;
};

}  // namespace ltnx
