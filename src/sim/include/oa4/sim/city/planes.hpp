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
// With tweak.more_airports (#363) and an airport standing (stats.airport > 1 after the build) the new airport gets a
// new pair of records instead of overwriting records 0 and 1.
void planes_place(const City& city, GameState& state, int x, int y);
// #363: the airport at (x, y) of several was removed: its pair of records is erased from the map and the list (the
// next pair moves up; records 0 and 1 stay those of an airport that stands). Returns false when no pair parks there.
bool planes_remove_airport(City& city, GameState& state, int x, int y);
// 4fa9:0348: both records are switched off and both planes erased from the map.
void planes_remove(City& city, GameState& state);
// 4fa9:0360, main-loop step 12 (every tick, after the vehicle): without an airport planes_remove, else the countdown
// and one plane step at 0 and at 6 (with several airports: every even record at 0, every odd one at 6).
void planes_tick(City& city, GameState& state);

}  // namespace oa4::sim::city
