#pragma once
// Internal helpers of the city rules: the RNG call with the game-clock term and the map accessors as the original
// uses them (linear cell index y * 128 + x without a range check, so coordinates just outside the map address the
// neighbouring row, city-and-market.md 1.3/1.11).

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/map_layers.hpp"

namespace oa4::sim::city::detail {

// random_range(lo, hi) with the game-clock term of `state`. Without an attached generator it logs an error once and
// returns lo (no draw).
std::int16_t rr(City& city, const GameState& state, int lo, int hi);

// Linear cell index of (x, y), nullopt outside the 16,384-cell buffer.
[[nodiscard]] std::optional<std::size_t> lin(int x, int y) noexcept;

// Cell sprite / track sprite at a level through the linear index; 0xFF outside the buffer or the level range.
[[nodiscard]] std::uint8_t sprite_at(const transport::MapLayers& map, int x, int y, int level);
[[nodiscard]] std::uint8_t track_at(const transport::MapLayers& map, int x, int y, int level);
[[nodiscard]] int landclass_at(const transport::MapLayers& map, int x, int y);

// The four corner heights (quarter levels, maps.md "Corner heights": each coordinate clamped to 0..127).
[[nodiscard]] std::array<int, 4> corners(const transport::MapLayers& map, int x, int y);
[[nodiscard]] int ground_level(const transport::MapLayers& map, int x, int y);
[[nodiscard]] bool flat(const transport::MapLayers& map, int x, int y);

// The cell setter (1f6e:00aa, saves.md 8): sprite of a cell type level through the DB catalogue (reuse an entry with
// the same 16 sprites, else the first free one, never entry 0), keeping DC. False (nothing changed) outside the
// buffer, outside levels 0..15 or with a full catalogue.
bool set_sprite(transport::MapLayers& map, int x, int y, int level, std::uint8_t sprite);
// The track setter on the linear index (transport::MapLayers::set_track_sprite).
bool set_track(transport::MapLayers& map, int x, int y, int level, std::uint8_t sprite);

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
