// The Start screen: groups of tiles scrolling sideways, as in the mockup,
// and the Tile options bar (X): resize, unpin, reset, details, launch once.
#pragma once

#include <map>
#include <memory>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "core/layout.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "ui/anim.hpp"

namespace ltnx {

class StartScreen {
public:
    enum class Action {
        None,
        Redraw,
        Launch,           // selected()
        LaunchForwarder,  // selected(), through its forwarder
        LaunchOnce,       // open the one-time launch options for selected()
        Details,          // open the details page for selected()
        AllApps,
        LayoutChanged,  // resized or unpinned: save layout()
        ResetLayout,    // the user confirmed Reset: replace with the default
        Charms,         // R: open the charms
        Lock,           // the user's name was tapped: show the lock screen
        AddTiles,       // edit mode: open All apps to pick tiles
        Exit
    };

    StartScreen(Platform& p, IconCache& icons) : p_(p), icons_(icons) {}

    // Rebuilds the tiles. Keeps the selection if its tile still exists.
    void setData(const StartLayout& layout, const std::vector<AppEntry>& catalog);
    const StartLayout& layout() const { return layout_; }
    void setHeader(std::string user, const SystemInfo& si);
    void setLoading(bool loading) { loading_ = loading; }
    void setStatus(std::string text, bool error);
    void setSystemStatus(const SystemStatus& st) { sys_ = st; }
    // Live faces of app tiles, by entry key: big and small line ("12 h played", "Last played yesterday").
    void setAppFaces(std::unordered_map<std::string, std::pair<std::string, std::string>> faces) { appFaces_ = std::move(faces); }
    // Play time and opens by tile key, for the sorted orders.
    void setUsage(std::map<std::string, TileUsage> usage);
    void setSettings(const AppSettings& s);
    // Live tiles: advances the slide every 3.5 s. True if something must be redrawn.
    bool update(uint64_t now);
    // Milliseconds until update() has something to do (for the main loop's sleep).
    int nextWakeMs(uint64_t now) const;
    // The tile press, played by the main loop before a launch: 1 = at rest.
    void setPressScale(float s) { pressScale_ = s; }

    void restore(const UiState& s);
    UiState state() const;
    // Selects the tile of this entry, if it has one.
    void select(const AppEntry& e);

    Action handle(const Input& in, uint64_t now);
    // True while the screen needs frames without input: scrolling, or a finger held down.
    bool animating(uint64_t now) const;
    void draw(NVGcontext* vg, uint64_t now, int battery);

    const AppEntry* selected() const;
    size_t tileCount() const { return tiles_.size(); }

private:
    struct Tile {
        std::string key;
        TileSize size;
        int entry;   // index into catalog_
        int group;   // index into layout_.groups
        int index;   // index into that group's tiles
        Rect rect;   // strip coordinates (x before scrolling, y on screen)
        NVGcolor color;
    };
    struct GroupBox {
        std::string name;
        float x, w;
        int index;  // into layout_.groups
    };
    enum class BarItem { Resize, Unpin, Reset, Details, LaunchOnce, Forwarder, Done };

    void relayout();
    void refresh();  // relayout() keeping the selected tile

    // Edit mode (start_edit.cpp).
    void openEdit(uint64_t now);
    void closeEdit(uint64_t now);
    Action handleEdit(const Input& in, uint64_t now);
    void selectAt(TilePos pos, uint64_t now);
    void moveSelected(TilePos to, uint64_t now);
    bool dropAt(float x, float y, TilePos& to) const;
    int editHit(float x, float y) const;  // 1 remove, 2 resize, 3 add tiles, 0 none
    void drawEditHeader(NVGcontext* vg);
    void drawEditOverlay(NVGcontext* vg, uint64_t now);
    void drawEditFooter(NVGcontext* vg);
    bool edit_ = false;
    bool held_ = false;       // a tile was picked up with A
    StartLayout heldLayout_;  // to cancel
    TilePos heldFrom_;
    int editPress_ = 0;  // editHit() where the finger went down
    float dragX_ = 0, dragY_ = 0;
    Rect addRect_ {0, 0, 0, 0};  // the "Add tiles" box, strip coordinates
    std::map<std::string, TileUsage> usage_;

    void scrollTo(float target, uint64_t now, bool animate);
    void ensureVisible(int index, uint64_t now);
    float maxScroll() const;
    int hitTest(float x, float y) const;
    void drawTile(NVGcontext* vg, const Tile& t, float x, uint64_t now);
    bool liveFace(const AppEntry& e, std::string& big, std::string& small) const;
    bool isLive(const Tile& t) const;
    void drawHeader(NVGcontext* vg, int battery);
    void drawBar(NVGcontext* vg);
    void drawBarContent(NVGcontext* vg);

    std::vector<BarItem> barItems() const;
    int barHit(float x, float y) const;
    Action runBarItem(BarItem item, uint64_t now);
    Action handleBar(const Input& in, uint64_t now);
    void openBar();

    Platform& p_;
    IconCache& icons_;
    std::vector<AppEntry> catalog_;
    StartLayout layout_;
    std::vector<Tile> tiles_;
    std::vector<GroupBox> groups_;
    float contentW_ = 0;
    int sel_ = 0;
    std::string pendingKey_;  // selection and scroll to restore once the tiles exist
    float pendingScroll_ = 0;

    float scroll_ = 0;
    ui::Tween scrollAnim_;
    bool touchActive_ = false, dragging_ = false, longPressed_ = false;
    float touchX0_ = 0, touchY0_ = 0, scroll0_ = 0;
    uint64_t touchStart_ = 0;
    int pressed_ = -1;  // tile under the finger when it went down

    bool bar_ = false;
    int barFocus_ = 0;
    bool resetArmed_ = false;  // Reset asks for a second press
    ui::Tween barAnim_;        // the bar slides up when it opens

    // Live tiles and motion.
    struct LiveState {
        ui::Tween slide;  // 0 = front face, 1 = live face
        bool back = false;
    };
    std::unordered_map<std::string, LiveState> live_;
    SystemStatus sys_;
    std::unordered_map<std::string, std::pair<std::string, std::string>> appFaces_;
    AppSettings settings_;
    uint64_t lastTick_ = 0;
    int tick_ = 0;
    float pressScale_ = 1;
    uint64_t lastNow_ = 0;
    struct HintHit {
        float x0, x1;
        uint32_t button;
    };
    std::vector<HintHit> hints_;  // footer hints, as last drawn
    uint32_t footerTap_ = 0;      // the hint a finger is on

    std::string user_;
    float userX0_ = 0, userX1_ = 0;  // the name and picture in the header, as last drawn
    SystemInfo si_;
    bool loading_ = false;
    std::string status_;
    bool statusError_ = false;
};

}  // namespace ltnx
