#pragma once
// The right panel of a map window (docs/spec/ui.md 4.4, formats/maps.md "Satellite map"): the per-window view state
// the panel's buttons change, the panel's hit table, the satellite part (map rows, scroll bar, XOR view marker and
// hover rectangle), the movement-index box and the dual-mode geometry. Pure logic plus drawers on a framebuffer, no
// game state: GameApp owns the windows and calls these.
//
// Map window 0 is the main view; window 1 exists only in dual mode (DS:0x0EAA != 0) and lies LEFT of window 0
// (x 32 .. split - its panel), window 0 from the split (DS:0x0EA6) to its own panel. Both use the screen origin
// (32, 16): window 0 shows the part right of the split of the picture its camera gives (ui.md 4.4 "Dual mode").
// Modern only (#187): a third view, window 2, left of window 1 (x 32 .. its panel), window 1 then from window 2's
// panel to its own; all three keep the screen origin.
#include <array>
#include <cstdint>
#include <optional>

#include "oa4/formats/font.hpp"
#include "oa4/render/camera.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/satellite.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/hit.hpp"

namespace oa4::app {

inline constexpr int kMapWindows = 2;               // the original's map windows (AV.DAT keeps these two)
inline constexpr int kMaxMapViews = 3;              // Modern (#187): window 2, the third view
inline constexpr std::int32_t kPanelColumn = 48;    // the right 48 pixels of every panel: pad, buttons
inline constexpr std::int32_t kDefaultSplit = 352;  // DS:0x0EA6 at a new game (AV 0x66)
inline constexpr std::int32_t kSplitMin = 320;      // events 0xCF / 0xD0 move the split by 32 within 320..448
inline constexpr std::int32_t kSplitMax = 448;
inline constexpr std::int32_t kSplitStep = 32;
inline constexpr std::int32_t kDualMinView = 128;  // Modern: the narrowest map view of either window (#127)
// Modern (#187): the third view is offered only while all three views are at least this wide (ten 32-pixel columns,
// half the original screen); narrower, window 1's split button steps the divider as with two views.
inline constexpr std::int32_t kTripleMinView = 320;
inline constexpr std::uint8_t kMovementIndexBox = 0x0C;  // 1e19:0094: the box and the cell background

// One map window's view settings (DS:0x0E94 + 2w and the words next to it).
struct MapWindowView {
    render::Camera camera{};  // top-left cell (window 0: GameApp keeps its own camera_, this one is unused)
    int zoom = 1;             // DS:0x0ECA + 2w: 1 NORMAL, 2 BREIT (half size)
    bool rotated = false;     // DS:0x0ECE + 2w: the 180-degree picture while window 21 is open
    int level = 15;           // DS:0x0ED4 + 2w: deepest visible level D
    int stage = 3;            // DS:0x0EAC + 2w: satellite stage 1..3
    int last_stage = 3;       // DS:0x0EB0 + 2w: the last stage set with the arrows (the SATELLIT toggle)
    int sat_scroll = 0;       // DS:0x0EB4 + 2w: first map column of the satellite rows
    int step = 1;             // DS:0x1F0C + 2w: movement index 1..99
    friend bool operator==(const MapWindowView&, const MapWindowView&) = default;
};

// Right-panel events of window w: window 1 uses the window-0 code + kWindow1Offset for the stage buttons, the map
// buttons and the satellite (DS:0x2DEE table).
namespace panel {
inline constexpr std::uint16_t smaller = 0x93;
inline constexpr std::uint16_t toggle = 0x94;  // the SATELLIT label, also Ctrl-S
inline constexpr std::uint16_t larger = 0x95;
inline constexpr std::uint16_t display = 0x96;         // window 20
inline constexpr std::uint16_t rotate = 0x97;          // window 21
inline constexpr std::uint16_t level = 0x98;           // window 22
inline constexpr std::uint16_t codes = 0x99;           // the CODES picture (4c42:0574)
inline constexpr std::uint16_t dual_on = 0x9A;         // window 1: 0xCF split left
inline constexpr std::uint16_t dual_off = 0x9B;        // window 1: 0xD0 split right
inline constexpr std::uint16_t fast = 0x9C;            // window 27
inline constexpr std::uint16_t sat_map = 0x9D;         // window 1: 0xD2
inline constexpr std::uint16_t sat_bar = 0x9E;         // window 1: 0xE5
inline constexpr std::uint16_t bmp = 0x42;             // window 0 only
inline constexpr std::uint16_t step_plus = 0xE6;       // window 1: 0xE8
inline constexpr std::uint16_t step_minus = 0xE7;      // window 1: 0xE9
inline constexpr std::uint16_t kWindow1Offset = 0x35;  // 0x93..0x9C -> 0xC8..0xD1
inline constexpr std::uint16_t split_left = 0xCF;
inline constexpr std::uint16_t split_right = 0xD0;
inline constexpr std::uint16_t sat_map_1 = 0xD2;
inline constexpr std::uint16_t sat_bar_1 = 0xE5;
inline constexpr std::uint16_t pad_first = 0x31;    // 0x31..0x39 window 0 (also the digit keys)
inline constexpr std::uint16_t pad_first_1 = 0xD3;  // 0xD3..0xDB window 1 (dual mode only)
// Modern (#187): window 2 has no codes in the original; its are the window-0 codes + 0x700 (0x793..0x79E, the pad
// 0x731..0x739, the movement index 0x7E6 / 0x7E7), a range no other map-screen table uses. 0x79A / 0x79B are its
// split and [] buttons.
inline constexpr std::uint16_t kWindow2Offset = 0x700;
inline constexpr std::uint16_t split_left_2 = dual_on + kWindow2Offset;
inline constexpr std::uint16_t split_right_2 = dual_off + kWindow2Offset;
}  // namespace panel

// What a right-panel event means.
struct PanelAction {
    enum class Kind : std::uint8_t {
        stage,    // 0x93..0x95: arg = the code of window 0 (smaller / toggle / larger)
        button,   // 0x96..0x9C: arg = the code of window 0 (display .. fast); window 1's 0x9A/0x9B are the split
        split,    // window 1's 0xCF / 0xD0 (window 2's 0x79A / 0x79B): arg = -1 / +1
        sat_map,  // 0x9D / 0xD2
        sat_bar,  // 0x9E / 0xE5
        pad,      // 0x31..0x39 / 0xD3..0xDB: arg = the window-0 code 0x31..0x39
        step,     // 0xE6 / 0xE7 / 0xE8 / 0xE9: arg = +1 / -1
    };
    Kind kind = Kind::stage;
    int window = 0;
    int arg = 0;
    friend bool operator==(const PanelAction&, const PanelAction&) = default;
};
// Decodes an event of the map screen; nullopt for other events, for window-1 codes outside dual mode and for window-2
// codes without the third view (`triple`, Modern only).
[[nodiscard]] std::optional<PanelAction> decode_panel_event(std::uint16_t code, bool dual,
                                                            bool triple = false) noexcept;

// 3df6:0096: the stage after a stage event (0x93 smaller, 0x94 toggle, 0x95 larger); updates last_stage for the
// arrows. Returns true when the stage changed.
bool apply_stage_event(MapWindowView& view, std::uint16_t code) noexcept;
// 1e19:0004: the movement index +1 / -1. Returns false at the limits 1 / 99: the original returns there without
// printing the box again (the value is clamped).
bool apply_step_event(MapWindowView& view, int delta) noexcept;

// Positions of window w's panel: x_sat (left edge of the MENUSAT pictures) and the right column (pad, buttons).
struct PanelGeometry {
    std::int32_t x_sat = 480;
    std::int32_t column = 592;  // x_sat + width - 48
    int stage = 3;
    // The original's SCHNELLGANG box starts one column left of the other buttons' (data: 25, they start at 26) and
    // inverts the button's light edge. Classic keeps that; the remake's other canvases start at 26 (#128).
    bool trim_fast_edge = false;
    // Modern (#311): the right column's boxes reach the panel's last pixel column (full edge hit areas, ui.md 1).
    bool edge_right = false;
    // Modern (#336): windows 1 and 2 get the BMP box too (code 0x42, the same action as window 0's).
    bool bmp = false;
    // Modern (#358): at stage 3 the satellite box and bar reach the picture's grey end (render::kWideBoxRight).
    bool wide_box = false;
};

// The panel's hit table (DS:0x2B30 / 0x2DEE, data: Berlin snapshot) without the vehicle grid and TRAIN / BUS / info
// boxes (the vehicle panel window, ui.md 10, adds those): the stage buttons and satellite boxes relative to x_sat
// (map box x2 = 35 / 75 / 138 by stage), the pad, movement index and map buttons relative to the right column.
// Window 1's BMP box is disabled; its dual buttons are the split arrows. Hover flags as the original's (12, BMP 11).
// Window 2 (Modern, #187) is window 1's table with the window-2 codes.
[[nodiscard]] ui::HitTable panel_hit_table(int window, const PanelGeometry& g);

// Modern (#187): the places of three views side by side in the map area left .. right (window 0's panel), with window
// 1's and window 2's panels `width1` / `width2` wide. The views are equally wide, window 0 takes the remainder.
struct TripleSplit {
    std::int32_t panel2 = 0;  // window 2's panel x_sat; window 2's view is left .. panel2
    std::int32_t split2 = 0;  // its right edge = where window 1's view starts
    std::int32_t panel1 = 0;  // window 1's panel x_sat
    std::int32_t split1 = 0;  // its right edge = where window 0's view starts (the split)
    friend bool operator==(const TripleSplit&, const TripleSplit&) = default;
};
// nullopt when a view would be narrower than kTripleMinView.
[[nodiscard]] std::optional<TripleSplit> triple_split(std::int32_t left, std::int32_t right, std::int32_t width1,
                                                      std::int32_t width2) noexcept;

// 1e19:0094: the movement index of a window whose screen part ends at `right_edge` (DS:0x0EA4 + 2w): a 0x0C box
// (right_edge - 28, 300) .. (right_edge - 14, 312), then the count in two cells right-aligned at right_edge - 20,
// y 299 (number printer mode 1: 14-row cells, black on 0x0C, empty cells blank).
void draw_movement_index(ui::Canvas& canvas, const formats::BitmapFont& font, std::int32_t right_edge, int value);

// The satellite part of one panel: rows, bar, and the XOR rectangles drawn on top. The marker and the hover
// rectangle are XOR-ed (formats/maps.md), so they are erased by drawing them again; the state remembers what is on
// the screen.
class SatelliteView {
public:
    // Draws the scroll bar (normalises view.sat_scroll), the map rows and the marker of `camera` (3df6:0594 + 1092).
    // Forgets any earlier marker / hover (the panel picture under them was drawn anew).
    void draw(render::Framebuffer8& fb, const render::SatelliteMap& sat, const world::MapData& map,
              const render::SatelliteGeometry& g, MapWindowView& view, render::Point camera, render::Rect view_rect);
    // Moves the marker: XORs the old one away and the new one in (3df6:1e36 + 1092). No-op without a drawn panel.
    void move_marker(render::Framebuffer8& fb, render::Point camera, int sat_scroll, int zoom, render::Rect view_rect);
    // The hover rubber band (2844:0102): over the map box the view-sized rectangle of 3df6:1a6a (XOR 0xBF), over the
    // scroll bar the thumb-sized one of 3df6:1d02 (XOR 0x0F, needs `tables`); erased when the cursor leaves both.
    // Returns true when the screen changed.
    bool hover(render::Framebuffer8& fb, std::optional<render::Point> cursor, int zoom, render::Rect view_rect,
               const world::SatelliteTables* tables = nullptr);
    // Takes the hover rectangle off the screen (before a redraw or a window over the panel).
    void clear_hover(render::Framebuffer8& fb);
    // The panel was covered or redrawn by someone else: nothing of ours is on the screen any more.
    void forget() noexcept {
        drawn_ = false;
        lose_overlays();
    }
    // The panel picture was drawn over the box (3df6:034e alone): marker and hover are gone, the box keeps working.
    void lose_overlays() noexcept {
        marker_.reset();
        hover_.reset();
        hover_bar_ = false;
    }
    [[nodiscard]] bool drawn() const noexcept { return drawn_; }
    [[nodiscard]] const render::SatelliteGeometry& geometry() const noexcept { return geometry_; }
    [[nodiscard]] std::optional<render::SatelliteRect> marker() const noexcept { return marker_; }
    [[nodiscard]] std::optional<render::SatelliteRect> hover_rect() const noexcept { return hover_; }
    // The hover rectangle lies in the scroll bar (the thumb band), not in the map box.
    [[nodiscard]] bool hover_in_bar() const noexcept { return hover_ && hover_bar_; }

private:
    void xor_hover(render::Framebuffer8& fb) const;

    bool drawn_ = false;
    render::SatelliteGeometry geometry_{};
    std::optional<render::SatelliteRect> marker_;
    std::optional<render::SatelliteRect> hover_;
    bool hover_bar_ = false;
};

// The ONLINE / SELECT code window (4c42:0574, reached by 0x99 and at the end of a game): the I.D. from the drive's
// serial number and the 8-digit end code (economy.md 9.7, ui.md 4.4.2).
// I.D. (4c42:051e): INT 21h AX=6900h for drive C:, (serial high word - low word) as an unsigned 16-bit value, modulo
// 99999. DOSBox reports the serial 0x00001234 for a mounted folder, which gives 60876 (capture panels/14).
inline constexpr std::uint32_t kDosBoxDriveSerial = 0x00001234;
[[nodiscard]] std::int32_t online_id(std::uint32_t drive_serial) noexcept;
// The end code (4c42:000c): `scenario_word` = DS:0x0FA6, `lost` = game-over bit 0 of 6a1a:61BE, `year` = DS:0x0FAC,
// `majorities` = number of majority flags, `profit` = aktiva - liabilities of the current month (0 when negative).
// `currency`: the profit bands of the edition (2.5 / 3.75 million units in DM; #274).
[[nodiscard]] std::int32_t end_code(unsigned scenario_word, bool lost, unsigned year, unsigned majorities,
                                    std::uint32_t profit, sim::Currency currency = sim::Currency::dm) noexcept;

// Vehicle follow (1177:2f66, maps.md "Vehicle follow"): the top-left cell, before the camera clamp, that brings the
// head car at (x, y, level) into the middle of map window `view` (l = view.x, r - l = view.w) at zoom z. The row term
// uses `rows_h` = b - t of the shared view top and bottom (5c31:1B18 / 6a1a:4B24, window 0's even for window 1). C
// division. Verified in DOSBox (#225): zoom 1 and 2, window 0 alone and in the dual view.
[[nodiscard]] render::Point follow_cell(render::Rect view, std::int32_t rows_h, int zoom, int x, int y,
                                        int level) noexcept;

}  // namespace oa4::app
