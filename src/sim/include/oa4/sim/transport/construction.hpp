#pragma once
// Construction prices and the land helpers (docs/spec/transport.md 3.8, 6.3) as pure functions, plus the station
// expand/reduce stages. Editing the map for track drags, slopes and new stations is not specified yet (transport.md
// 10) and is not implemented here.

#include <array>
#include <cstdint>

#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::transport {

enum class TrackTool : std::uint8_t { rail, road, tunnel_rail, tunnel_road, bridge_rail, bridge_road, monorail };

struct DragPrice {
    std::int32_t cost = 0;  // 6a1a:9B66
    std::int32_t land = 0;  // 6a1a:641C
    [[nodiscard]] std::int32_t shown() const noexcept { return cost + land; }
};

// Straight drag price (3.8.2): `steps` from start to end cell (0 if not reached), `land` = sum of cell_free over the
// cells, `level` of the drag, `diagonal` = even direction.
[[nodiscard]] DragPrice drag_price(TrackTool tool, bool remove, int steps, std::int32_t land, int level, bool diagonal);
// Booking category of a track tool: 0 rail/rail tunnel/rail bridge/monorail, 1 road family.
[[nodiscard]] Category track_category(TrackTool tool) noexcept;
// After a drag: book_expense(category, shown x built / visited) (visited >= 1).
void book_drag(GameState& state, TrackTool tool, std::int32_t shown, int built, int visited);

// Slope piece price (3.8.3) and the quirky affordability amount (cost / 4).
[[nodiscard]] std::int32_t slope_price(int level, bool remove) noexcept;
[[nodiscard]] constexpr std::int32_t slope_afford_amount(std::int32_t cost) noexcept {
    return cost / 4;
}

// land_class_price(x, y) (2142:0a06): 1..15 from the city blocks and the landclass of the cell.
[[nodiscard]] int land_class_price(const Network& net, int x, int y);
// cell_free(x, y, L, w, h, flags) (2142:079e): 0 if any cell is unbuildable, else 1 + sum of land_class_price.
// `view_level` is the window's current level (DS:0x0ED4 + offset). flags: 1 refuse occupied, 2 class from the track
// piece, 4 refuse empty track entries.
[[nodiscard]] int cell_free(const Network& net, int x, int y, int level, int w, int h, unsigned flags, int view_level);
// land_price(x, y, a, b) (2142:0b6c): a + 1 rows (direction 3) of b + 1 cells (direction 5); sum of
// land_class_price over cells whose ground-level sprite is not 1, stopping once above 3; min(sum, 3) x 100.
[[nodiscard]] std::int32_t land_price(const Network& net, int x, int y, int a, int b);

// Station build price shown by 3c1f:0ab8: tool price x 1000 / 4 (/5 removing) + land / 4 when building.
[[nodiscard]] std::int32_t station_build_price(std::int32_t tool_price, std::int32_t land, bool remove) noexcept;
// EXPAND / REDUCE prices of station `st` (3c1f:0e26); 0 = button not available.
[[nodiscard]] std::int32_t station_expand_price(const Network& net, std::size_t st, std::int32_t land);
[[nodiscard]] std::int32_t station_reduce_price(const Network& net, std::size_t st);
// Applies an expand (stage 3/4) or reduce (5/6) stage with its booking. The map rebuild of the stage (3c1f:15ae) is
// not specified yet and not done (TODO), only the platform bytes change.
ActionResult apply_station_stage(Network& net, GameState& state, std::size_t st, bool expand, std::int32_t land);
// Station window rank: 1 + number of stations with a larger revenue statistic.
[[nodiscard]] int station_rank(const Network& net, std::size_t st);

// Super Project cost lines (6.3): right of way, R&D, foundations, infrastructure, miscellaneous (i16) and total.
struct ProjectCost {
    std::array<std::int16_t, 5> lines{};
    std::int32_t total = 0;
};
// project 0 = Starlight, 1 = Mag-Lev; n = cells to the edge, land = sum of land_class_price, terrain = terrain sum.
[[nodiscard]] ProjectCost super_project_cost(int project, int n, int land, int terrain) noexcept;

}  // namespace oa4::sim::transport
