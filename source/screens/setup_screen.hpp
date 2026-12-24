// The first start: pick a style, then a key for the artwork (or skip that). The key page is also what
// Settings > Look opens: a code to scan, so the key can be pasted on a phone, or the console's keyboard.
#pragma once

#include <nanovg.h>

#include <cstdint>
#include <string>
#include <vector>

#include "core/phone_key.hpp"
#include "platform/platform.hpp"

namespace ltnx {

class SetupScreen {
public:
    enum class Action { None, Redraw, StyleChanged, KeySaved, Done };

    explicit SetupScreen(Platform& p) : p_(p) {}
    void openFirst(int style, bool hasKey);  // both steps, or only the style when there is a key already
    void openKey();                          // only the key
    void close() { phone_.stop(); }
    bool first() const { return first_; }
    int style() const { return style_; }

    Action handle(const Input& in);
    // Takes in the key a phone sent. ip: of the console, empty when offline.
    Action poll(const std::string& ip);
    void draw(NVGcontext* vg, uint64_t now);

private:
    void toKey();
    Action save(const std::string& key);
    void drawStyles(NVGcontext* vg);
    void drawKey(NVGcontext* vg);

    Platform& p_;
    PhoneKey phone_;
    bool first_ = false, hasKey_ = false, onKey_ = false, touch_ = false;
    int style_ = 0;
    std::string url_, note_;
    bool online_ = false;
    std::vector<uint8_t> code_;  // the QR code of url_
};

}  // namespace ltnx
