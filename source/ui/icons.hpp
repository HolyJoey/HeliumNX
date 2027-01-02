// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Line icons, drawn from short SVG paths in a 24 x 24 box.
#pragma once

#include <nanovg.h>

namespace ltnx::ui {

enum class Symbol {
    Folder, Store, Save, Sd, Wifi, Gear, Grid, Search, Home, Controller, Usb, Bluetooth, Sun, Volume, Vibration, Moon,
    Motion, Nfc, Power, Cpu, Clock, Picture, Cross, Play, Pause, Next, Repeat, Forwarder, Pin, Unpin, Pencil, Eye, Back, Lock, Blur, User,
    Info, Thermometer, Tv, Restore, Module, Check, Plus, Exit, Download, Trophy, Stamp
};
// Centred on (cx, cy), `size` px square. stroke is in the 24 px box.
void drawSymbol(NVGcontext* vg, Symbol s, float cx, float cy, float size, NVGcolor color, float stroke = 1.7f);

}  // namespace ltnx::ui
