#pragma once
// Airport planes (docs/spec/transport.md 4.13): the original's 4fa9 segment. Building the airport sets up two plane
// records; while the airport stands, each plane takes one step every 11 ticks: parked, take-off run, climb-out off
// the map, away, approach and landing (+700 income). A plane is one map piece 0xC6: a DB sprite above the parking
// cell's ground level, a DR piece at or below it, so it changes MB, MR, DB, DR and DC like any building or track.
// No random numbers. State: GameState::planes.

#include <cstdint>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"

namespace oa4::sim::city {

inline constexpr std::uint8_t kPlaneSprite = 0xC6;
inline constexpr int kPlaneTicks = 11;  // DS:0xAE40 runs 11..1

// 4fa9:0000: the airport was built at the cursor's map cell (x, y): both records start "away", ready to approach.
void planes_place(const City& city, GameState& state, int x, int y);
// 4fa9:0348: both records are switched off and both planes erased from the map.
void planes_remove(City& city, GameState& state);
// 4fa9:0360, main-loop step 12 (every tick, after the vehicle): without an airport planes_remove, else the countdown
// and one plane step at 0 and at 6.
void planes_tick(City& city, GameState& state);

}  // namespace oa4::sim::city
