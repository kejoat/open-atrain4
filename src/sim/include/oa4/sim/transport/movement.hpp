#pragma once
// Per-tick vehicle update and its helpers (docs/spec/transport.md 3-5): track kinds and route tables, path follower,
// moving, reversal, portals, level crossings, station stops with schedules, revenue, boarding, freight exchange and
// the daily/monthly resets. No random numbers are drawn anywhere in transport (transport.md 9).

#include <cstdint>

#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::transport {

// Vehicle classes of vehicle_class(model) (2.2): 0 rail, 1 road, 2 monorail, 3 Super Project trains.
inline constexpr int kClassRail = 0;
inline constexpr int kClassRoad = 1;
inline constexpr int kClassMonorail = 2;
inline constexpr int kClassProject = 3;

[[nodiscard]] int vehicle_class(unsigned model) noexcept;
[[nodiscard]] constexpr bool is_freight_model(unsigned model) noexcept {
    return model >= 33 && model <= 42;
}
[[nodiscard]] constexpr bool is_bus_slot(unsigned slot) noexcept {
    return slot >= kFirstBusSlot && slot < kFirstProjectSlot;
}
// Models that close level crossings: passenger trains 1..30 and freight trains 33..42.
[[nodiscard]] constexpr bool uses_crossings(unsigned model) noexcept {
    return (model >= 1 && model <= 30) || is_freight_model(model);
}

struct Cell {
    int x = 0;
    int y = 0;
    bool operator==(const Cell&) const = default;
};

// Neighbour of (x, y) in direction d (3.2); may leave the map.
[[nodiscard]] Cell neighbour(const Tables& tables, int x, int y, int d);
// route_next(class, t, d) (3.3): -1 = no connection, else new direction r & 7, r / 16 == 2 = junction.
[[nodiscard]] int route_next(const Tables& tables, int cls, std::uint8_t t, int d);
// Slope step sign of piece t of kind 4 or 8 entered in direction d (3.4); 0 for other kinds.
[[nodiscard]] int slope_sign(const Tables& tables, int kind, std::uint8_t t, int d);
// road_can_enter (3.6).
[[nodiscard]] bool road_can_enter(const Network& net, int x, int y, int level, int d, int cls);
// Passenger demand of the city block around (x, y) at the current hour (5.1).
[[nodiscard]] std::int16_t demand(const Network& net, const GameState& state, int x, int y);
// The same before its integer divisions (factor * s, about 80 times demand()): the map overlay's relative levels use it
// so that the small night values do not truncate to 0 and blank the overlay (#335). Not a game value.
[[nodiscard]] std::int32_t demand_fine(const Network& net, const GameState& state, int x, int y);

// Path follower (4.3).
inline constexpr int kMoved = 0;
inline constexpr int kDeadEnd = -1;
inline constexpr int kPortal = -2;
inline constexpr int kBlocked = -3;
inline constexpr int kBlockedByBlocked = -4;
inline constexpr int kCrossingAhead = -5;

enum class FollowMode : std::uint8_t { move = 0, look_ahead = 1 };

struct Position {
    int x = 0;
    int y = 0;
    std::uint8_t level = 0;  // level byte: bits 0-3 level, bits 4-7 slope sub-step
    int d = 0;
};
[[nodiscard]] Position head_position(const Vehicle& v);
[[nodiscard]] int follow(const Network& net, unsigned slot, Position& p, FollowMode mode);

// First vehicle slot (0..51, on the map) with a car j < n on (x, y) at level nibble `level`; -1 if none.
// skip_slot (fix.transport.no_self_block): cars of that slot do not count.
[[nodiscard]] int vehicle_at(const Network& net, int x, int y, int level, unsigned skip_slot = kSlots);
// AP choice bit of `slot` at (x, y, level); -1 when there is no record (3.5).
[[nodiscard]] int ap_choice(const Network& net, int x, int y, int level, unsigned slot);
// Train station whose platform track holds the car (station_at, 4.6); -1 if none.
[[nodiscard]] int train_station_at(const Network& net, const Car& car);
// Bus stop whose stopping cell is the car's position (4.6); -1 if none.
[[nodiscard]] int bus_stop_at(const Network& net, const Car& car);

// vehicle_step(slot) (4.2): one turn of one vehicle; books money into `state`.
void vehicle_step(Network& net, GameState& state, unsigned slot);
// Reversal (1177:30e4) including the sprite-code update.
void reverse(Network& net, unsigned slot);
// Sprite code of car j (4.4 step 4) and the update of all cars j < n of a vehicle (bytes of cars j >= n are left as
// they are, the original leaves them undefined). `after_reversal` selects the reversal rule: the car's whole level
// byte is the level and there is no slope fix-up, so cars on slope cells get code 0.
[[nodiscard]] std::uint8_t car_sprite_code(const Network& net, unsigned slot, unsigned j, bool after_reversal = false);
void update_sprite_codes(Network& net, unsigned slot, bool after_reversal = false);

// vehicle_book_income/expense (economy.md 4): booking plus the vehicle's u16 day counter.
void vehicle_book_income(Network& net, GameState& state, unsigned slot, Category cat, std::int32_t value);
void vehicle_book_expense(Network& net, GameState& state, unsigned slot, Category cat, std::int32_t value);

// Material stock spiral (5.3): moves up to `amount` units around (x, y) - take (load) or deliver; returns the units
// not taken / not delivered. `level` is the head's level byte (both levels of a cell are offered the cell's quota).
[[nodiscard]] int material_exchange(Network& net, int x, int y, int level, int amount, bool take);

// Monday 0:00 (4d31:1318): runs down the countdown of news 3 and clears its shown mark when it reaches 0 (4.7).
void news_weekly(Network& net);

// 0:00 every day: vehicle day counters and the stations' last-boarding hour are cleared.
void daily_reset(Network& net);
// Day 1, 0:00: station and bus-stop statistics 6..0x0B are cleared.
void monthly_reset(Network& net);
// Copies what the economy reads (station/stop activity and kind, vehicle model and cars) into the GameState mirror.
void sync_economy(const Network& net, GameState& state);

}  // namespace oa4::sim::transport
