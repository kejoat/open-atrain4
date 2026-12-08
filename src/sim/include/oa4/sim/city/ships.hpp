#pragma once
// Port ships (docs/spec/transport.md 3.8.5e, 4.12): every port with a way to the open sea has a ship record; one ship
// at a time sails from the map edge to its dock, trades material units there and sails back out. The ship is three
// track pieces at level 3 (DR sprites 0x12..0x1D), so it changes MR, DR and DC like a vehicle. State: GameState::ships.

#include <cstdint>
#include <vector>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::city {

// Directions are the 8 neighbour directions of 1e54:0466.
inline constexpr int kShipLevel = 3;
inline constexpr std::uint8_t kSeaSprite = 0x34;

// 41ce:0e0a: the sprite of a cell at level 3 for the ship; the border rows and columns and cells off the map read as
// water, a water cell with a track piece reads as the piece (so a ship blocks other ships and itself).
[[nodiscard]] std::uint8_t sea_sprite(const City& city, int x, int y);
// 41ce:0342: water from (x, y) in direction d until the map is left (at most 128 steps).
[[nodiscard]] bool open_sea(const City& city, int d, int x, int y);
// --- Modern run (#142; RuleOptions::modern_construction): Super Project pillars give way to the ships ---
// The cells a ship of the dock (x, y) with shore direction d uses, with Super Project pillars counted as water: the
// lane the route tests (41ce:0254, from k cells out), the ship's own way in and out (one cell further out, from the
// entry E = dock + (k + 1) d, 41ce:012a), and the band from the dock to E with the ship's length along its course.
// Empty without a way out.
[[nodiscard]] std::vector<transport::Cell> ship_lane(const transport::Network& net, int x, int y, int d);
// The lanes of every record in use, as a mask over the map (index MapLayers::index(x, y)).
[[nodiscard]] std::vector<bool> ship_lanes(const transport::Network& net, const Ships& ships);
// Removes the Super Project pillars on the lane of dock (x, y) / d (transport::remove_project_pillar); returns how
// many. The original never does: its pillars on a lane stop the ship for good (super-projects.md 13).
int clear_ship_lane(transport::Network& net, int x, int y, int d);
// 41ce:0054: shore direction d of a port's side s 0..3 (the original passes 2s - 1): 5, 3, 7, 1.
[[nodiscard]] int shore_direction(int side);
// 41ce:0254: the way out of a dock with shore direction d: n * 16 + course (n = steps beyond the dock's first
// neighbour in d where the course to the open sea starts), -1 = none (3.8.5e).
[[nodiscard]] int ship_route(const City& city, int x, int y, int d);
// 41ce:012a: (re)plans record r from its dock and direction: in_dir, entry and edge. Returns the edge's row (the
// original's return register; negative = no trip, also for a way out across the top edge), -1 without a route.
int ship_plan(const City& city, ShipRecord& r);
// 41ce:0008: a port was built at dock (x, y) with shore direction d: the first free record gets the ship.
// Returns the record index, -1 when all five are in use; with tweak.more_ports (#363) a new record is added instead.
int ship_add(const City& city, GameState& state, int x, int y, int d);
// 41ce:009c: a port was removed: the records with dock (x, y) are freed; the ship under way leaves if it is one.
// Free records beyond the original's five are dropped from the end (#363).
void ships_remove(GameState& state, int x, int y);
// 41ce:04ba, main-loop step 13: at sub-tick 7 of every hour one step of the ship under way (or, at 14:00 with no ship
// under way, the start of the next record's trip). Books its trades and writes the map.
void ships_tick(City& city, GameState& state);

}  // namespace oa4::sim::city
