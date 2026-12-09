#pragma once
// The tool session of the map tools (tool_session 2142:000a, docs/spec/ui.md 16.1-16.3): window k + 30 at (16, 16)
// with absolute hit boxes, the map view as a second table (event 0xA0, held poll mode so a drag reports while the
// button is down), the footprint outline on the map, the mode buttons 0x3E8 / 0x3E9 (mode byte DS:0x1002 + k), the
// green button marks of 1822:1362, the price field and the refusal messages. Esc / a right click ends the session
// (WindowManager). The tools themselves (track_tools.cpp, later station and building tools) derive from
// MapToolWindow and get the cell under the mouse as a *screen cell* (x, ys): the map cell at level L is (x, ys + 2L)
// (transport.md 3.8.2).
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "ghost.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/sim/commands/demolish.hpp"
#include "oa4/sim/commands/execute.hpp"

namespace oa4::app::tools {

inline constexpr render::Point kToolWindowAt{16, 16};
// Better menus (#114): a window shifted beside the open left menu keeps this gap to it, and the map view keeps at least
// this much width right of it; otherwise the window stays at the original position.
inline constexpr std::int32_t kMenuGap = 4;
inline constexpr std::int32_t kMinMapWidth = 160;

// Where better menus put a tool window of `width` x `height` (>= kToolWindowAt.x, never left of it): the x right of
// the menu (`menu_right`, canvas x of its right edge), or kToolWindowAt.x when it does not fit on the screen with
// kMinMapWidth of the map view (`view`) left right of it. Pure, for the layout test.
[[nodiscard]] std::int32_t better_menus_x(std::int32_t menu_right, std::int32_t width, std::int32_t height,
                                          render::Size screen, const render::Rect& view) noexcept;
// Size of A4.FMT window `id` (0 x 0 when the file is missing or has no such window).
[[nodiscard]] render::Size fmt_window_size(WindowContext& ctx, std::uint32_t id);
// The top-left corner of a window of `size` that opens at kToolWindowAt in the original (#143): the same with better
// menus off, else beside the left menu when it fits (better_menus_x). Windows keep their layout relative to it.
[[nodiscard]] render::Point window_origin(WindowContext& ctx, render::Size size);
inline constexpr std::uint16_t kMapEvent = 0xA0;
inline constexpr std::uint16_t kBuildButton = 0x3E8;   // 1000: VERLEGEN / BAUEN / EINRICHTEN
inline constexpr std::uint16_t kRemoveButton = 0x3E9;  // 1001: ENTFERNEN
inline constexpr int kToolCount = 28;                  // 0..26 of the original, 27 the remake's demolish tool (#81)
// #198 (Modern): the level keys of the map tools (poll codes of the plain letters; free in the original).
inline constexpr int kDeepestLevel = 15;  // the EBENE window's rows: levels 0 (L-3) .. 15 (L12)

// A screen cell of the tool cursor (the map cell at level L is (x, ys + 2L)).
struct ScreenCell {
    std::int32_t x = 0;
    std::int32_t ys = 0;
    friend bool operator==(const ScreenCell&, const ScreenCell&) = default;
};

// Neighbour of a screen cell in direction d (transport.md 3.2, 1e54:0466; a step of two rows keeps the row parity, so
// the same tables hold on every level plane).
[[nodiscard]] ScreenCell step(ScreenCell c, int d, int n = 1) noexcept;

// The straight line of a drag (454e:2120, transport.md 3.8.2 "Direction and end cell"): the direction d is the screen
// sector of `target` seen from `start` (1e54:070a; `axis_only` = road, road bridge, tunnel: 1, 3, 5, 7 only), the end
// the first cell start + k d (k >= 0) after which the distance max + min / 2 to `target` stops shrinking. So k can be 0
// with d >= 0 (a vertical drag of an axis-only tool: the original builds the start cell alone, the tunnel refuses).
// `nearest` (Modern, #232): instead the cell of any allowed direction nearest to `target`, k >= 1, so vertical drags of
// the axis-only tools work. start = target: d = -1, k = 0.
struct DragLine {
    int dir = -1;
    int steps = 0;
};
[[nodiscard]] DragLine drag_line(ScreenCell start, ScreenCell target, bool axis_only, bool nearest = false) noexcept;
// 1e54:070a: the sector of `target` seen from `start` (-1 for the same cell).
[[nodiscard]] int drag_sector(ScreenCell start, ScreenCell target, bool axis_only) noexcept;

// `a` without the part `cut` covers: up to four rectangles (above, below, left, right of the cut), none empty.
[[nodiscard]] std::vector<render::Rect> subtract_rect(const render::Rect& a, const render::Rect& cut);

// The map view in canvas pixels (the magnified view, or the viewport's redraw rectangle); empty off the map screen.
[[nodiscard]] render::Rect map_view_rect(WindowContext& ctx);
// The map cell under canvas point `p` on the flat plane of `level` (nullopt outside the map view).
[[nodiscard]] std::optional<render::Point> map_cell_at(WindowContext& ctx, render::Point p, std::int32_t level);
// Canvas pixels of map cells' diamonds flat at `level` (`fill`: the inside, else the edges), magnified like the view,
// clipped to `clip`, sorted and unique.
[[nodiscard]] std::vector<render::Point> map_cell_pixels(WindowContext& ctx, std::span<const render::Point> cells,
                                                         std::int32_t level, bool fill, render::Rect clip);

// The mode byte DS:0x1002 + k of every tool (0 build / place, 1 remove); kept for the whole run like the original's
// DGROUP byte.
[[nodiscard]] std::uint8_t& tool_mode(int k) noexcept;

class MapToolWindow : public GameWindow {
public:
    explicit MapToolWindow(const WindowEntry& entry) noexcept;

    Step open(WindowContext& ctx) final;
    Step on_event(WindowContext& ctx, std::uint16_t code) final;
    // #210 (Modern): Alt + wheel steps the level like the Q / E keys; returns the level afterwards.
    std::optional<int> on_level_wheel(WindowContext& ctx, int dir) final;
    // #400 (Modern): Shift + wheel steps the tool's build height (step_build_height); nothing while a button is down.
    std::optional<int> on_build_height(WindowContext& ctx, int dir) final;
    void on_poll(WindowContext& ctx) final;
    void close(WindowContext& ctx) override;
    [[nodiscard]] bool report_on_press() const noexcept override { return false; }  // held: map tools (16.1 step 4)
    // #114: a window shifted beside the menu leaves it clickable.
    [[nodiscard]] bool passes_menu_clicks() const noexcept override { return dx_ > 0; }
    // #187 (Modern split views): the tool works in the view under the mouse; when that changes, the outline and the
    // ghost of the old view go and the next poll draws the cursor cell in the new one.
    [[nodiscard]] bool follows_pick_view() const noexcept override { return true; }
    void on_pick_view_changed(WindowContext& ctx) override;
    // #245: the right panel keeps working during a map tool (ui.md 16.1 step 5).
    [[nodiscard]] bool passes_panel_events() const noexcept override { return true; }
    void panel_event(WindowContext& ctx, std::uint16_t code) final;

    [[nodiscard]] int tool() const noexcept { return tool_; }
    // The tool's mode byte, or - in a tool that allows it - a held Ctrl (Modern, #120).
    [[nodiscard]] bool remove_mode() const noexcept { return tool_mode(tool_) == 1 || remove_held_; }

protected:
    // Draws the tool window at origin() (16 + dx, 16): A4.FMT window k + 30; the remake's own tools build theirs.
    virtual ui::DrawnWindow draw_window(WindowContext& ctx) { return draw_fmt(ctx, window_id_, origin()); }
    // #114: true for a window whose absolute coordinates all follow dx(); only those may open beside the menu.
    [[nodiscard]] virtual bool placeable() const noexcept { return false; }
    // Size of the window before it is drawn (the A4.FMT window's; the remake's own windows override); 0 x 0 unknown.
    [[nodiscard]] virtual render::Size window_size(WindowContext& ctx) const;
    // The window's top-left corner and its shift against kToolWindowAt (0 unless opened beside the menu).
    [[nodiscard]] render::Point origin() const noexcept { return {kToolWindowAt.x + dx_, kToolWindowAt.y}; }
    [[nodiscard]] std::int32_t dx() const noexcept { return dx_; }
    // #115 (Modern): R / Shift+R (dir +1 / -1) cycles the variants of the selected item; false = this tool has none.
    // The tool redraws its marks and the ghost itself.
    virtual bool cycle_variant(WindowContext& /*ctx*/, int /*dir*/) { return false; }
    // #400 (Modern): Shift + wheel; `dir` +1 / -1 steps the tool's build height, 0 only asks. Returns the height
    // afterwards, nullopt for a tool without one.
    virtual std::optional<int> step_build_height(WindowContext& /*ctx*/, int /*dir*/) { return std::nullopt; }
    // #198 (Modern): the level keys changed the view level the tool works on; a drag in progress is dropped here (its
    // start level is fixed). The cursor cell is drawn again afterwards.
    virtual void on_level(WindowContext& /*ctx*/) {}
    // The tool window was just drawn (open), before its first draw_state.
    virtual void on_window_drawn(WindowContext& /*ctx*/) {}
    // The window hook (2.8): marks and price of the tool's current state.
    virtual void draw_state(WindowContext& ctx) = 0;
    // A button of the tool window other than the two mode buttons (ids 1002...).
    virtual void on_button(WindowContext& ctx, std::uint16_t id) = 0;
    // Ctrl went down or up (Modern, WindowContext::remove_key_held) in a tool that does not use ctrl_removes; the
    // cursor cell is `cell` (#215: the vehicle placement's remove marker).
    virtual void on_ctrl(WindowContext& /*ctx*/, bool /*held*/, std::optional<ScreenCell> /*cell*/) {}
    // The mode changed (button 0x3E8 / 0x3E9); draw_state runs afterwards.
    virtual void on_mode(WindowContext& /*ctx*/) {}
    // The left button went down over the map (once per press) at `cell`.
    virtual void on_press(WindowContext& ctx, ScreenCell cell) = 0;
    // The left button went up again after a press (`cell` = nullopt off the map).
    virtual void on_release(WindowContext& /*ctx*/, std::optional<ScreenCell> /*cell*/) {}
    // The cell under the mouse changed (nullopt: the mouse left the map view).
    virtual void on_cursor(WindowContext& ctx, std::optional<ScreenCell> cell) = 0;
    // True while a drag line follows the mouse: the end cell is then picked over the whole map view, also under the
    // tool window and the side panels (capture 2026-12-06, #61), not only in the part right of the window.
    [[nodiscard]] virtual bool drag_follows_mouse() const noexcept { return false; }
    // A held Ctrl puts the tool in remove mode (WindowContext::remove_key_held, #120): the build tools with ENTFERNEN
    // (track, road, tunnel, bridge, monorail and their slopes, stations, bus stops, buildings). Not the land tool (its
    // second mode sells land), the vehicle tools or the demolish tool.
    [[nodiscard]] virtual bool ctrl_removes() const noexcept { return false; }
    // A held Ctrl also switches the mode button to remove, without the hover removal and the hint (the vehicle
    // placement, #317; the land tool's sell mode, #324); the build tools get it through ctrl_removes.
    [[nodiscard]] virtual bool ctrl_switches_mode() const noexcept { return ctrl_removes(); }
    // Shift replaces property of others (WindowContext::build_over_held): only the building tools (#250).
    [[nodiscard]] virtual bool supports_build_over() const noexcept { return false; }
    // The player's own building under the mouse may be highlighted for removal in build mode (#117); false while the
    // tool is in the middle of something (a drag line).
    [[nodiscard]] virtual bool hover_removal_allowed() const noexcept { return true; }
    // The price field with the removal price of the hovered building (nullopt: refused, the dash). The default is the
    // track tools' field; tools with another field override it.
    virtual void show_removal_price(WindowContext& ctx, std::optional<std::int32_t> price);
    // The mode button that shows the current mode green (0x3E8 build, 0x3E9 remove; a held Ctrl counts).
    [[nodiscard]] std::uint16_t mode_button() const noexcept {
        return static_cast<std::uint16_t>(remove_mode() ? kRemoveButton : kBuildButton);
    }

    // Footprint outline on the map (XOR, ui.md 16.3): replaces the current one; an empty list erases it. It also
    // takes the ghost preview away (show_ghost draws the new one).
    void show_outline(WindowContext& ctx, const std::vector<ScreenCell>& cells);
    // Takes the footprint outline and the drag lines off the map.
    void hide_outline(WindowContext& ctx) {
        show_outline(ctx, {});
        show_lines(ctx, {});
    }
    // The drag preview lines (XOR 0x0F; canvas pixels from drag_line_pixels / rectangle_pixels): replace the current
    // ones, an empty list erases them.
    void show_lines(WindowContext& ctx, std::vector<render::Point> points);
    // 454e:184a: the line(s) of a straight drag from `start` to `end` on level `level` (verified: COMO captures of a
    // screen-horizontal and a diagonal drag): one line through the cells' centres, or two lines beside it for the
    // directions whose offset table entry has a != c; the road tool's lines lie three times as far apart.
    [[nodiscard]] std::vector<render::Point> drag_line_pixels(WindowContext& ctx, ScreenCell start, ScreenCell end,
                                                              int level, bool road) const;
    // 2282:2b6a: the outline of the land rectangle with these four corner cells (start, end and the other two): one
    // diamond through the outer corners, in screen cells (no level).
    [[nodiscard]] std::vector<render::Point> rectangle_pixels(WindowContext& ctx,
                                                              const std::array<ScreenCell, 4>& corners) const;
    // Remake extra P2 (ghost.hpp): `command` as it would come out, semi-transparent under the outline (`remove`: the
    // part it takes away highlighted), red with the reason when refused; `footprint` is tinted red when not even the
    // free run gives a picture. Does nothing while the option is off (vanilla).
    void show_ghost(WindowContext& ctx, const sim::cmd::Command& command, bool remove,
                    const std::vector<ScreenCell>& footprint);
    // Remake extra (transport.md 3.8.5i): the reserved building sites drawn faint under the outline and the cursor
    // ghost, while a tool window is open. Drawn again after every command (build); nothing without reservations.
    void show_reservations(WindowContext& ctx);
    // The demolish tool (#81): a removal that goes through is shown green (GhostStyle::remove_ok) instead of amber.
    void set_green_removal(bool on) noexcept { green_removal_ = on; }
    // 1822:1362: entries first..last of the window's hit table, the one with id `selected` green (0x0B -> 0xCB, text
    // 0xBB -> 0xBF), the others back to grey.
    void mark_buttons(WindowContext& ctx, std::uint16_t selected, std::size_t first, std::size_t last);
    // The price field (number_print, white box): `width` cells, the last one at the window's price cell
    // (set_price_cell, default x 108) or at `last_cell` (window-relative x) when given (454e:22f8: slopes at 104).
    void show_price(WindowContext& ctx, std::int32_t value, std::int32_t width,
                    std::optional<std::int32_t> last_cell = std::nullopt);
    // number_print of the value 0 (no valid preview): a field of `cells` cells whose last cell, at window-relative x
    // `last_cell`, holds a dash. Default: 10 cells at x 104 (454e:22f8's slope branch, the station tools' field); the
    // straight drags use 11 cells at x 108, the cells of their prices (#194). Cells right of the field keep their
    // pixels.
    void show_price_dash(WindowContext& ctx, std::int32_t last_cell = 0x68, std::int32_t cells = 10);
    // Window-relative y of the tool window's price box (the empty D record under the mode buttons).
    void set_price_box_y(std::int32_t y) noexcept { price_box_y_ = y; }
    // Last cell x and the cells' y below the box top when they differ from the building tools' (108, 2).
    void set_price_cell(std::int32_t x, std::int32_t dy) noexcept {
        price_x_ = x;
        price_dy_ = dy;
    }
    // Issues a construction command: the original's message for a refusal, the map repainted after a change.
    sim::cmd::Result build(WindowContext& ctx, const sim::cmd::Command& command);
    // The level the window's view shows (DS:0x0ED4 + offset; 15 = above ground).
    [[nodiscard]] std::int32_t view_level(WindowContext& ctx) const;
    [[nodiscard]] std::optional<ScreenCell> cursor_cell() const noexcept { return cursor_; }
    // #198 / #400: sets the view level D of the map window the tool picks in (clamped 0..15) as the level keys do: the
    // map drawn again under the window, on_level, then the cursor cell. False when nothing changed.
    bool set_view_level(WindowContext& ctx, int level);
    // The rectangle the tool's own pictures cover (the window, #400: with its build-height strip).
    [[nodiscard]] const render::Rect& window_rect() const noexcept { return window_rect_; }
    // What a removal at `cell` would take away and the command that does it (sim::cmd::plan_demolish with the view's
    // level, validated through ctx.check); an empty plan without a game.
    [[nodiscard]] sim::cmd::DemolishPlan removal_plan(WindowContext& ctx, ScreenCell cell,
                                                      sim::cmd::DemolishScope scope) const;
    // Modern (#323): in the remove mode (Ctrl or ENTFERNEN) the player's own object of this tool's menu under `cell`,
    // whichever variant is selected: the plan with its remove command (the object's own tool rules and prices). Empty
    // in Classic, outside the remove mode and for objects of another menu: the tool then keeps the selected variant.
    [[nodiscard]] std::optional<sim::cmd::DemolishPlan> category_removal(WindowContext& ctx, ScreenCell cell) const;
    // The plan's map cells as screen cells (for show_outline / show_ghost).
    [[nodiscard]] static std::vector<ScreenCell> plan_cells(const sim::cmd::DemolishPlan& plan);

private:
    // Draws the window, its hit tables and the tool's state (open, and again after a panel event moved the layout).
    bool build_window(WindowContext& ctx);
    // Takes the window, the hint strip and the marks off the screen (restores what they covered).
    void release_window(WindowContext& ctx);
    void redo_window(WindowContext& ctx);
    [[nodiscard]] std::optional<ScreenCell> cell_at(WindowContext& ctx, render::Point p) const;
    [[nodiscard]] bool hover_removal_applies(WindowContext& ctx) const;
    // The cursor cell changed: the hover removal of the player's own building (#117) or the tool's on_cursor.
    void update_cursor(WindowContext& ctx, std::optional<ScreenCell> cell);
    // A right click on the hovered building removes it (#117); true when it was used.
    bool right_click_removal(WindowContext& ctx);
    // #198: moves the deepest visible level of the map window the tools pick in by `dir` (clamped 0..15, like a row of
    // the EBENE window); the map is drawn again under the tool window, then the cursor cell. False at a limit.
    bool step_level(WindowContext& ctx, int dir);
    // Bounding box of the map part the tool picks and draws in: Classic the band right of the window (16.1 step 1),
    // Modern the whole view (#222, #399).
    [[nodiscard]] render::Rect map_clip(WindowContext& ctx) const;
    // Modern: the exact UI rectangles over map_clip (the tool window, open sub-menus, bars, panels, other windows:
    // WindowContext::ui_overlay_rects, the same the ghost leaves out); Classic: nothing.
    [[nodiscard]] std::vector<render::Rect> covered_rects(WindowContext& ctx) const;
    // map_clip (in Modern split views every view, #187) without covered_rects: the map's hit boxes and the repaint
    // areas (hit area = drawn area, #222).
    [[nodiscard]] std::vector<render::Rect> pick_rects(WindowContext& ctx) const;
    [[nodiscard]] bool in_pick_area(WindowContext& ctx, render::Point p) const;
    // Removes the points the window or the hint strip cover (Modern; the outlines never XOR over them).
    void drop_covered(WindowContext& ctx, std::vector<render::Point>& points) const;
    // The whole map view in canvas pixels (map_clip without the tool window's cut): where drag lines are drawn.
    [[nodiscard]] render::Rect view_clip(WindowContext& ctx) const;
    void xor_outline(WindowContext& ctx);
    void xor_lines(WindowContext& ctx);
    // 1e54:05d4: the screen position (x, y) of a screen cell at full size; its diamond's top corner is (x + 16, y).
    [[nodiscard]] std::optional<render::Point> cell_screen(WindowContext& ctx, ScreenCell c) const;
    // Magnified like the view and clipped to the tool's part of it.
    [[nodiscard]] std::vector<render::Point> finish_points(WindowContext& ctx, std::vector<render::Point> points,
                                                           const render::Rect& clip) const;
    // Canvas pixels of the cells' diamonds on the picking plane (`fill`: the inside, else the edges), clipped to the
    // tool's part of the map view, sorted and unique.
    [[nodiscard]] std::vector<render::Point> cell_pixels(WindowContext& ctx, const std::vector<ScreenCell>& cells,
                                                         bool fill, std::optional<render::Rect> clip = {}) const;

    int tool_;
    std::uint32_t window_id_;
    render::Rect window_rect_{};
    std::int32_t dx_ = 0;  // shift of the window beside the left menu (#114)
    std::int32_t price_box_y_ = -1;
    std::int32_t price_x_ = 0x6C;  // 454e:22f8: last cell of the price field
    std::int32_t price_dy_ = 2;
    std::optional<ScreenCell> cursor_{};
    bool build_over_ = false;   // WindowContext::build_over_held() or reserve_held() at the last on_cursor
    bool remove_held_ = false;  // Ctrl held in a tool that allows it (#120)
    bool ctrl_seen_ = false;    // Ctrl state last passed to on_ctrl
    bool refresh_ = false;      // an event was handled: the cursor cell is drawn again at the next poll
    std::optional<sim::cmd::DemolishPlan> hover_{};  // the own building highlighted for removal (#117)
    bool green_removal_ = false;                     // set_green_removal
    bool dialog_pending_ = false;                    // a right-panel window is open over the tool (#246)
    bool pressed_ = false;                           // a press on the map was reported and the button is still down
    bool button_held_ = false;                       // the same for a button of the window
    std::vector<render::Point> outline_;
    std::vector<render::Point> lines_;
    render::SavedPixels outline_saved_;  // the solid outline's covered pixels (Modern with the ghost, #376)
    GhostOverlay ghost_;
    GhostOverlay reserved_;  // the reservations, below ghost_
};

}  // namespace oa4::app::tools
