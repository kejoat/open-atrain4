#pragma once
// Internal helpers of the city rules: the RNG call with the game-clock term and the map accessors as the original
// uses them: no range check, the cell offset wraps inside one 64 KB block holding MB, MR and MH back to back, so
// coordinates just outside the map read neighbouring rows or the other layers (city-and-market.md 1.3, 1.12).

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "oa4/sim/city/map_alias.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/map_layers.hpp"

namespace oa4::sim::city::detail {

// random_range(lo, hi) with the game-clock term of `state`. Without an attached generator it logs an error once and
// returns lo (no draw).
std::int16_t rr(City& city, const GameState& state, int lo, int hi);

// Linear cell index of (x, y), nullopt outside the 16,384-cell buffer.
[[nodiscard]] std::optional<std::size_t> lin(int x, int y) noexcept;

// The aliased map reads and the range-checked setters (oa4/sim/city/map_alias.hpp) under their usual names here.
using city::db_read;
using city::frame_byte;
using city::kBeyondFrame;
using city::landclass_at;
using city::ma_read;
using city::ma_write;
using city::mb_read;
using city::mr_read;
using city::sprite_at;
using city::track_at;
using city::type_read;

// The four corner heights (quarter levels, maps.md "Corner heights": each coordinate clamped to 0..127).
[[nodiscard]] std::array<int, 4> corners(const transport::MapLayers& map, int x, int y);
[[nodiscard]] int ground_level(const transport::MapLayers& map, int x, int y);
[[nodiscard]] bool flat(const transport::MapLayers& map, int x, int y);

using city::set_sprite;
using city::set_track;

// Material stock exchange (1b60:02ec / 03aa / 0438, 1.8): a square spiral of `radius` rings around (x, y); take mode
// takes from piles on sprite 0x01/0x0B cells, deposit mode puts on cells whose sprite is `target`. A negative amount
// is a dry run (nothing written). Returns the units not found / not placed.
int material_ring(City& city, int x, int y, int level, int amount, bool take, int radius, std::uint8_t target);
// One cell of the spiral (1b60:03aa): moves up to `amount` (<= 4) units; returns the units moved.
int material_cell(City& city, int x, int y, int level, int amount, bool take, std::uint8_t target, bool dry);

// News flag byte DS:0x253D..0x2559 (253F / 2547 are the GameState fields the bank reads).
[[nodiscard]] bool flag(const City& city, const GameState& state, std::uint32_t ds);
void set_flag(City& city, GameState& state, std::uint32_t ds, bool on);

}  // namespace oa4::sim::city::detail
