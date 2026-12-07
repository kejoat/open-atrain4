#pragma once
// Terrain tools of the map editor (docs/design/map-editor.md 4.1, roadmap M9.4): raise/lower, level, smooth, set
// height and water areas with a round brush, on the MH corner points (maps.md "Heights", "Corner heights").
//
// Rules every edit keeps:
//   - heights stay in 0..63 quarter levels; MH bits 6-7 (water frame, slope sub-step) are never touched;
//   - the four corners of every cell differ by at most 4 quarters (else the original draws no terrain): the brush
//     points are pinned and the neighbours follow (raise the peak, the base grows), nothing else changes;
//   - a cell with a track piece, a building (any DB sprite that is not ground, soil, scatter or water) or an MA byte
//     keeps its corners: an edit that would move one of them is refused as a whole, naming the cell.
//
// plan() is the dry run (the brush preview), apply() changes the layers; both are deterministic and pure functions
// of the layers and the edit, so the journal replays them.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/sim/transport/map_layers.hpp"

namespace oa4::editor {

enum class TerrainOp : std::uint8_t { raise, lower, level, smooth, set, water };

[[nodiscard]] std::string_view terrain_op_name(TerrainOp op) noexcept;
[[nodiscard]] std::optional<TerrainOp> terrain_op_from_name(std::string_view name) noexcept;

inline constexpr std::int32_t kMaxTerrainHeight = 63;  // bits 0..5 of MH
inline constexpr std::int32_t kMaxCornerSpread = 4;    // quarters between the corners of one cell
inline constexpr std::int32_t kMaxTerrainRadius = 8;
inline constexpr std::int32_t kMaxTerrainStrength = 16;
inline constexpr std::int32_t kWaterSprite = 0x34;  // DB sprite of open water (maps.md Terrain step 1)
inline constexpr std::int32_t kWaterLevel = 3;      // the DB level the water sprite goes to
inline constexpr std::int32_t kGroundHeight = 12;   // level 3 = normal ground; water corners stay below it

// One brush application (a stroke is a sequence of them in one transaction). Journaled as "terrain".
struct TerrainEdit {
    static constexpr std::string_view kName = "terrain";
    std::string tool = "raise";  // terrain_op_name
    std::int32_t x = 0;          // brush centre: the corner point (x, y) = the left corner of cell (x, y)
    std::int32_t y = 0;
    std::int32_t radius = 0;    // 0..8 cells; 0 = the centre point only
    std::int32_t strength = 4;  // raise/lower/smooth: quarters per application, 1..16
    std::int32_t height = 12;   // level/set: target 0..63; water: surface corners 0..11
    std::int32_t smooth = 0;    // raise/lower: 1 = a dome that falls to nothing one cell past the brush (even slopes)
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("tool", s.tool);
        f("x", s.x);
        f("y", s.y);
        f("radius", s.radius);
        f("strength", s.strength);
        f("height", s.height);
        f("smooth", s.smooth);
    }
};

namespace terrain {

struct GridPoint {
    std::int32_t x = 0;
    std::int32_t y = 0;
    friend bool operator==(const GridPoint&, const GridPoint&) = default;
};

// Corner points (top, left, right, bottom) of cell (x, y), coordinates clamped to the map (maps.md).
[[nodiscard]] std::array<GridPoint, 4> cell_corners(std::int32_t x, std::int32_t y) noexcept;
// Highest minus lowest corner of the cell in quarters.
[[nodiscard]] std::int32_t cell_spread(const sim::transport::MapLayers& map, std::int32_t x, std::int32_t y);
// Every cell whose corners differ by more than kMaxCornerSpread.
[[nodiscard]] std::vector<GridPoint> spread_violations(const sim::transport::MapLayers& map);
// True when the cell holds a track piece, a building or tower sprite, or an MA byte (its corners are locked).
[[nodiscard]] bool cell_occupied(const sim::transport::MapLayers& map, std::int32_t x, std::int32_t y);

// Grid points (corner points or cells) within `radius` cells of (x, y), measured on the ground (a cell is a diamond
// twice as wide as high, odd rows shifted by half a cell), clipped to the map. Radius 0 = the centre only.
[[nodiscard]] std::vector<GridPoint> brush(std::int32_t x, std::int32_t y, std::int32_t radius);

enum class Outcome : std::uint8_t {
    ok,
    invalid_argument,  // tool name, centre, radius, strength or height outside its range
    occupied,          // a corner of a track/building cell would move
    catalogue_full,    // water: no free DB row for the water stack
    conflict,          // the pinned heights cannot be joined within the spread (only on maps that break it already)
};

struct HeightChange {
    GridPoint point{};
    std::uint8_t before = 0;  // quarters (bits 0..5)
    std::uint8_t after = 0;
};

struct Plan {
    Outcome outcome = Outcome::ok;
    std::string message{};                 // why it was refused, with the values
    std::vector<HeightChange> changes{};   // every corner point that moves, propagation included
    std::vector<GridPoint> blocked{};      // occupied cells that refused the edit
    std::vector<GridPoint> water_cells{};  // cells that get the water sprite (water tool)
    [[nodiscard]] bool ok() const noexcept { return outcome == Outcome::ok; }
};

// The dry run: what apply() would change, or why it refuses. Never changes the map.
[[nodiscard]] Plan plan(const sim::transport::MapLayers& map, const TerrainEdit& edit);
// Applies the edit; a refused edit leaves the map unchanged. Returns the plan that was carried out (or refused).
Plan apply(sim::transport::MapLayers& map, const TerrainEdit& edit);

}  // namespace terrain
}  // namespace oa4::editor
