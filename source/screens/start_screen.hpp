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
#include "core/looks.hpp"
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
        Look,           // open the picture and colour page for selected()
        CloseApp,       // the user confirmed: close the running game, selected()
        AddTiles,       // edit mode: open All apps to pick tiles
        Exit
    };

    // `looks` is read for the "New" flags; it must outlive the screen.
    StartScreen(Platform& p, IconCache& icons, const LookStore& looks) : p_(p), icons_(icons), looks_(looks) {}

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
    // The game or app that is open behind TilesNX (0: none): its tile can close it.
    void setRunning(std::string key) { running_ = std::move(key); }  // entry key of the open app, empty if none
    void setHome(bool home) { home_ = home; }  // TilesNX is the HOME menu: no Exit
    bool leaveModes(uint64_t now);  // closes a bar, Edit or the overview (the HOME button). False if none was open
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
    };
    struct GroupBox {
        std::string name;
        float x, w;
        int index;  // into layout_.groups
    };
    enum class BarItem { Resize, Unpin, Reset, Details, Look, LaunchOnce, Forwarder, Close, Done };

    void relayout();
    void refresh();  // relayout() keeping the selected tile

    // Edit mode (start_edit.cpp).
    void openEdit(uint64_t now);
    void closeEdit(uint64_t now);
    Action handleEdit(const Input& in, uint64_t now);
    void selectAt(TilePos pos, uint64_t now);
    void moveSelected(TilePos to, uint64_t now);
    bool dropAt(float x, float y, TilePos& to) const;
    int editHit(float x, float y) const;  // 1 remove, 2 resize, 3 add tiles, 4 group name, 0 none
    int groupNameAt(float x, float y) const;  // into groups_, or -1
    bool askGroupName(int group);  // true: it has another name now
    void nameNewGroup();           // after a move: asks when the tile started a group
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

    // All groups at once (start_zoom.cpp): right stick or a pinch.
    struct ZoomBox {
        int group;  // index into groups_
        Rect rect;  // on screen
    };
    void openZoom(uint64_t now);
    void closeZoom(uint64_t now);
    void layoutZoom();
    int zoomHit(float x, float y) const;
    void moveZoomed(int to);
    Action handleZoom(const Input& in, uint64_t now);
    void drawZoom(NVGcontext* vg, uint64_t now);
    void drawZoomTile(NVGcontext* vg, const Tile& t, float x, float y, float k);
    bool zoom_ = false;
    bool zoomHeld_ = false;  // a group was picked up
    StartLayout zoomBefore_;
    int zoomFocus_ = 0;  // index into zoomBoxes_
    float zoomScale_ = 0.36f;
    std::vector<ZoomBox> zoomBoxes_;
    ui::Tween zoomAnim_;

    // The first tile of the group before (-1) or after (1) the selected one.
    bool jumpGroup(int dir, uint64_t now);
    bool isRunning(const AppEntry& e) const { return !running_.empty() && entryKey(e) == running_; }
    std::string running_;
    bool home_ = false;
    bool closeArmed_ = false;  // Close asks for a second press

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
    const LookStore& looks_;
    std::vector<AppEntry> catalog_;
    StartLayout layout_;
    std::vector<Tile> tiles_;
    std::vector<GroupBox> groups_;
    float contentW_ = 0;
    int sel_ = 0;
    bool touched_ = false;    // the user did something: from then on the view is theirs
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

    std::string user_;
    float userX0_ = 0, userX1_ = 0;  // the name and picture in the header, as last drawn
    SystemInfo si_;
    bool loading_ = false;
    std::string status_;
    bool statusError_ = false;
};

}  // namespace ltnx
