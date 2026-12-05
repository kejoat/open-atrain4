#pragma once
// City growth (docs/spec/city-and-market.md section 1): the 101-slot growth tick around stations and bus stops, the
// growth step per site with every random draw in the original's order, building types, towers and their storeys,
// materials, factory production, city blocks, land class and the track statistics.

#include <array>
#include <cstdint>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/map_layers.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::city {

// town_growth_tick (1bba:14a8), called every 78 sub-ticks: advances DS:0x398E (101 slots) and grows one site.
void town_growth_tick(City& city, GameState& state);
// town_growth_site(k) (1bba:14de): k < 60 station k, else bus stop k - 60.
void town_growth_site(City& city, GameState& state, int k);
// choose_type(n) (1bba:244c): up to 10 rounds of two draws; -1 when every round fails.
[[nodiscard]] int choose_type(City& city, GameState& state, int n);
// Material units a building type costs (material_check, 1.5).
[[nodiscard]] int material_cost(int type) noexcept;
// material_check(x, y, L, type) (1bba:22fa): 0 = ok (cost consumed within 16 rings), -1 = no unit nearby.
[[nodiscard]] int material_check(City& city, int x, int y, int level, int type);
// tower_start (1bba:24ca) with the land class of the growth try; tower_remove (1bba:25a0).
void tower_start(City& city, GameState& state, int x, int y, int level, int landclass);
void tower_remove(City& city, int x, int y, int level);
// cell_free (transport.md 3.8.2) as town growth calls it: w = h = 1, with the view-mode quirk unless the rule
// option fix.city.growth_view_independent is set.
[[nodiscard]] int growth_cell_free(const City& city, int x, int y, int level, unsigned flags);

// Index -> cell of the scrambled scans (4178:024c): a permutation of all 16,384 cells.
[[nodiscard]] transport::Cell scan_cell(unsigned index) noexcept;
// map_tiles_hourly_scan (4178:00a2): 50 cells per hour, one storey per growing tower with 6 material units.
void tower_storeys_hourly(City& city);
// Odd hours (4178:000c): one cell of sprite 0xB8 advances its stage (MR bits 14-15).
void stage_odd_hour(City& city);
// factory_production (1b60:0002), odd hours 9..19.
void factory_production(City& city, GameState& state);

// City blocks (1.9). block_sums returns c0..c5 of block b (0..255) from the map and the weight table.
[[nodiscard]] std::array<unsigned, 6> block_sums(const transport::MapLayers& map,
                                                 const std::array<std::uint8_t, 256>& weights, int b);
void block_update(City& city, int b);
// Land-class sum S of a cell (1bba:07fe) and landclass_update(b) (1bba:075e).
[[nodiscard]] int landclass_sum(const City& city, int x, int y);
void landclass_update(City& city, int b);
// city_block_update_hourly (1bba:009a).
void city_block_update_hourly(City& city, GameState& state);
// track_stats (1bba:0452): tunnels, bridges and the track length GameState::track_length.
void track_stats(City& city, GameState& state);
// city_blocks_rebuild (1bba:0182) after every load: all blocks, statistics with sums from 0, track_stats.
void rebuild_on_load(City& city, GameState& state);

}  // namespace oa4::sim::city
