#pragma once
// Parts shared by the vehicle tools (windows 31, 32, 36, 37) and the schedule windows (34, 39, 23, 28) of package G3
// (docs/spec/ui.md 2.9, 10, 16.4; transport.md 6.1, 6.2): the vehicle number grid of the `P` widgets 0-3
// (1822:1ada), the vehicle info rows (1822:2026 as the tool windows place it), the button marks of 1822:1362 for
// windows that are not map tools, and the run-long selections the original keeps in DGROUP bytes.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/windows/game_window.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/ui/hit.hpp"

namespace oa4::app::tools {

inline constexpr int kTrainSlots = 30;
inline constexpr int kBusSlots = 20;                // the original's; 30 with tweak.more_buses (#377, bus_slots())
inline constexpr std::uint16_t kGridEvent = 0x132;  // kind 60 grid: 60 + 246 + cell

// Palette indices of the vehicle windows (captures tools/02, 03, 05).
namespace vcolour {
inline constexpr std::uint8_t cell = 0x0B;         // grid cell and stop row background
inline constexpr std::uint8_t selected = 0xCB;     // marked cell / row / button
inline constexpr std::uint8_t on_map = 0xBB;       // number of a vehicle on the map, row text
inline constexpr std::uint8_t off_map = 0x0F;      // number of any other slot
inline constexpr std::uint8_t marked_text = 0xBF;  // text of a marked cell
inline constexpr std::uint8_t interior = 0x0F;     // window interior
inline constexpr std::uint8_t white = 0xBF;        // title and value boxes
inline constexpr std::uint8_t ink = 0x00;          // info text (glyph_inverse foreground)
inline constexpr std::uint8_t no_slot = 0x0D;      // the dash of a bus-grid cell without a slot (21..30)
inline constexpr std::uint8_t panel = 0x0C;        // right panel background (1822:2026 with the panel's colour 0x0F)
}  // namespace vcolour

// The number grid of P n at window position (x, y) on the screen: title box (columns x 20 - 1 wide, 20 high), cells
// of 19 x 15 with a pitch of 20 x 16 from y + 22.
struct VehicleGrid {
    render::Point at{};  // screen position of the P record
    int columns = 5;
    int rows = 6;
    bool buses = false;
    int bus_count = kBusSlots;  // 30 with tweak.more_buses (#377): numbers 21..30 are slots 52..61

    [[nodiscard]] int slots() const noexcept { return buses ? bus_count : kTrainSlots; }
    // Slot of grid cell `index` (0-based number) and the cell of a slot (-1 when it is not in this grid).
    [[nodiscard]] int slot_at(int index) const noexcept {
        return buses ? static_cast<int>(sim::transport::bus_slot(static_cast<unsigned>(index))) : index;
    }
    [[nodiscard]] int index_of(int slot) const noexcept;
    [[nodiscard]] render::Rect cell(int index) const noexcept;
    // The kind-60 hit grid (ids 0x132 + cell), absolute coordinates, rows only as far as slots exist.
    [[nodiscard]] ui::HitEntry hit_entry() const noexcept;
    // Slot of a grid event, nullopt for other ids.
    [[nodiscard]] std::optional<int> slot_of(std::uint16_t id) const noexcept;
};

// Buses the game may hold (20, or 30 with tweak.more_buses, #377); 20 without a transport model.
[[nodiscard]] int bus_slots(const sim::transport::Network* n) noexcept;

// Draws the grid (1822:1ada) with `selected_slot` marked (no mark when it is not in the grid). Numbers are black
// for vehicles on the map, light grey otherwise; bought vehicles get the model colour underline when the
// executable's texts are loaded. All columns x rows cells are drawn: the bus grid's cells 21..30 show a dash unless
// tweak.more_buses gives them slots.
void draw_vehicle_grid(WindowContext& ctx, const VehicleGrid& grid, int selected_slot);

// Text in the 16-pixel font as opaque cells on `background` (the inverse drawer of the info rows); stops at a code
// below 0x20.
void draw_cells(WindowContext& ctx, std::string_view text, std::int32_t x, std::int32_t y, std::uint8_t background,
                std::uint8_t foreground = vcolour::ink);
// A count (number_print mode 1) with its last cell at x, `width` cells; blank = only the empty cells.
void draw_count(WindowContext& ctx, std::int32_t value, std::int32_t x, std::int32_t y, std::int32_t width,
                bool blank = false);
// Number cells (ui::number_cells) right-aligned with the last cell at x, blank cells up to `width` to the left.
void draw_field(WindowContext& ctx, const std::string& cells, std::int32_t x, std::int32_t y, std::int32_t width,
                std::uint8_t background);

// 1822:2026 kind 0 (TYP / KM/H / ST, rows `row`, + 19, + 38) or kind 1 (load / KOST / ERTRAG: labels at `row`,
// + 38, + 57, values at + 19, + 38, + 76) with the labels at x (the routine's x - 1), names at x + 41 / 49, numbers
// with their last cell at x + 89. An empty slot shows "     -" for every value but the names. `labels` = false: the
// right panel, whose picture holds the labels at stages 1 and 2 (the remake draws them like stage 3, see
// vehicle_panel).
void draw_vehicle_values(WindowContext& ctx, const sim::transport::Vehicle* v, int kind, std::int32_t x,
                         std::int32_t row, std::uint8_t background, bool labels);
// The vehicle info of a tool window: kind 0 from `row0`, kind 1 from `row1` (< 0: kind 0 only).
void draw_vehicle_info(WindowContext& ctx, const sim::transport::Vehicle* v, std::int32_t x, std::int32_t row0,
                       std::int32_t row1);
// 1822:1df0: the load box above the info - (at.x, at.y + 2) .. (at.x + 80, at.y + 17) in white and the title of the
// vehicle's class (PASSAGIERE, GÜTER, BUS, S-BAHN, "----------" for an empty slot) in grey from at.x.
void draw_load_box(WindowContext& ctx, const sim::transport::Vehicle* v, render::Point at);
// The rules of the P widgets 6 (1822:1e9c) and 7 (1822:1ee2) of A4.FMT window `fmt_id` drawn at `window`.
void draw_info_frames(WindowContext& ctx, std::uint32_t fmt_id, render::Point window);

// 1822:1362 on one box: grey 0x0B <-> green 0xCB and text black 0xBB <-> white 0xBF.
void mark_box(WindowContext& ctx, render::Rect box, bool on);

// The vehicle record of `slot`, null without a transport model or outside 0..61.
[[nodiscard]] const sim::transport::Vehicle* vehicle(WindowContext& ctx, int slot);
// The vehicle name of the record (NUL-terminated, at most 18 characters).
[[nodiscard]] std::string vehicle_name(const sim::transport::Vehicle& v);
// Station (AS) or bus-stop (SB) name, bytes 0x10..0x1F, trailing spaces and NULs removed.
[[nodiscard]] std::string stop_name(const sim::transport::StopTable& table, std::size_t index);

// Remake-only strings (de, en) in the game's text encoding, in the language of A4.FMT window `fmt_id`
// (WindowContext::window_language, #169; -1: no original window, the data's language).
[[nodiscard]] std::string ui_text(WindowContext& ctx, std::int64_t fmt_id, std::string_view de, std::string_view en);

// Run-long selections (the original's DGROUP bytes; kept while the program runs, like tool_mode()).
struct VehicleSelections {
    int place_train = 0;  // DS:0x1094
    int place_bus = 30;   // DS:0x1096
    int buy_slot = 0;     // DS:0x1082
    int buy_bus_slot = 30;
    int buy_model = 1;  // DS:0x1088
    int buy_bus_model = 43;
    int buy_cars = 2;        // DS:0x1086
    bool sell_mode = false;  // DS:0x1084
    bool bus_sell_mode = false;
    std::array<bool, sim::transport::kAllSlots> reverse_marks{};  // DS:0xAD3E + slot (52..61: buses 21..30, #377)
};
[[nodiscard]] VehicleSelections& selections() noexcept;

// What the schedule window hands its child windows 23 and 28 (the original passes it in DGROUP too).
struct ScheduleSelection {
    int slot = 0;  // vehicle shown (trains 0..29)
    int bus_slot = 30;
    int first_row = 0;  // scroll top DS:0x109C
    int row = 0;        // selected row DS:0x10A2
    // Target of the departure chooser: SETZEN (edit 1) for row `edit_row`, ALLE SET (edit 2) from `edit_row`.
    int edit = 1;
    int edit_row = 0;
    // Rows where VERLAENGERN inserted an empty row since the list was last rebuilt (bytes, 0xFF = none).
    std::uint32_t extend = 0xFFFFFFFFU;
    int target_slot = -1;
    bool changed = false;  // a child changed the schedule: the window redraws its rows
};
[[nodiscard]] ScheduleSelection& schedule_selection() noexcept;

}  // namespace oa4::app::tools
