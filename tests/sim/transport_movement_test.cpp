// Transport rules of docs/spec/transport.md 3-5 on a synthetic line; every expected value is computed by hand in the
// comments from the spec's formulas.
#include <catch2/catch_test_macros.hpp>
#include <numeric>

#include "oa4/sim/transport/movement.hpp"
#include "transport_test_util.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::Line;

namespace {

std::int32_t income(const GameState& s, Category c) {
    return s.income[static_cast<std::size_t>(c)][0][0];
}
std::int32_t expense(const GameState& s, Category c) {
    return s.expense[static_cast<std::size_t>(c)][0][0];
}

}  // namespace

TEST_CASE("neighbour follows the staggered grid", "[transport]") {
    const Tables t = test::make_tables();
    CHECK(neighbour(t, 10, 10, 5) == Cell{10, 11});  // even row: dx 0, dy +1
    CHECK(neighbour(t, 10, 11, 5) == Cell{11, 12});  // odd row: dx +1
    CHECK(neighbour(t, 10, 10, 1) == Cell{9, 9});
    CHECK(neighbour(t, 10, 11, 1) == Cell{10, 10});
    CHECK(neighbour(t, 10, 10, 0) == Cell{10, 8});
    CHECK(neighbour(t, 10, 10, 6) == Cell{11, 10});
}

TEST_CASE("route_next dispatches by class and kind", "[transport]") {
    const Tables t = test::make_tables();
    CHECK(route_next(t, kClassRail, test::kRail, 5) == 5);
    CHECK(route_next(t, kClassRail, test::kRail, 3) == -1);
    CHECK(route_next(t, kClassRoad, test::kRail, 5) == -1);
    CHECK(route_next(t, kClassProject, test::kRail, 1) == 1);    // class 3 uses the rail tables
    CHECK(route_next(t, kClassProject, test::kSlope, 5) == -1);  // but never slopes
    CHECK(route_next(t, kClassRoad, test::kCrossingClosed, 5) == 5);
    CHECK(route_next(t, kClassRoad, test::kRoad, 1) == 1);
    CHECK(route_next(t, kClassMonorail, test::kRoad, 1) == -1);
    CHECK(route_next(t, kClassRail, test::kStationPiece, 5) == 5);
    CHECK(vehicle_class(18) == kClassRail);
    CHECK(vehicle_class(31) == kClassMonorail);
    CHECK(vehicle_class(40) == kClassRail);
    CHECK(vehicle_class(43) == kClassRoad);
    CHECK(vehicle_class(53) == kClassProject);
}

TEST_CASE("passenger demand formula", "[transport]") {
    Line l;
    l.net.city.a.fill(0x23);  // A = 3, B = 2
    l.net.city.b.fill(0x12);  // C = 2 + 1 = 3
    l.net.tables.set_u8(0x395E + 10, 10);
    l.net.tables.set_u8(0x3976 + 10, 5);
    // working day: s = 20/5 + 10/5 + 10*3 + 5*3 = 51; (100/10 + 13) * (51/4) = 23 * 12 = 276; / 20 = 13
    CHECK(demand(l.net, l.state, 5, 5) == 13);
    l.state.day_type = 1;  // s = 30/5 + 15*2 + 15/5 = 39 -> 23 * 9 / 20 = 10
    CHECK(demand(l.net, l.state, 5, 5) == 10);
    l.state.day_type = 0;
    l.net.tables.set_u8(0x395E + 10, static_cast<std::uint8_t>(-10));  // s = -4 + 2 - 30 + 15 = -17 -> 23 * -4 / 20
    CHECK(demand(l.net, l.state, 5, 5) == -4);
    // 16-bit product wraps: factor 35 (index 220), s/4 = 1050 -> 36750 -> -28786 / 20 = -1439
    l.net.city.a.fill(0xFF);
    l.net.city.b.fill(0xFF);
    l.net.tables.set_u8(0x395E + 10, 100);
    l.net.tables.set_u8(0x3976 + 10, 50);
    l.state.economy_index = 220;
    CHECK(demand(l.net, l.state, 5, 5) == -1439);
    l.state.economy_index = 100;
    CHECK(demand(l.net, l.state, 5, 5) == 1207);  // 23 * 1050 / 20
}

TEST_CASE("one train between two stations: revenue, boarding, running cost", "[transport]") {
    Line l;
    l.station(0, 1);  // stop cell c2
    l.station(1, 8);  // stop cell c9
    Vehicle& v = l.vehicle(0, test::kTrainModel, {5});
    v.load = 37;
    v.last_x = static_cast<std::uint8_t>(l.c[1].x);
    v.last_y = static_cast<std::uint8_t>(l.c[1].y);
    for (int i = 0; i < 4; ++i) {
        l.step();
    }
    REQUIRE(l.head_at(0, 9));
    // c1 (20,21) -> c8 (24,28): (4 + 7) / 4 = 2 -> factor 30 / 5 = 6, q = 1; R = 990 * 37 / 100 = 366; train: R / 4
    CHECK(l.net.counters.arrivals == 1);
    CHECK(income(l.state, Category::trains) == 91);
    CHECK(v.income_today == 91);
    CHECK(v.load == 0);
    CHECK(v.countdown == 6);  // default nibble 0xE: one hour
    CHECK(v.state == static_cast<std::uint8_t>(VehicleState::stop_short));
    CHECK(v.station == 1);
    CHECK(l.net.stations.stat(1, kStatGrowth) == 74);
    CHECK(l.net.stations.stat(1, kStatPassengers) == 37);
    CHECK(l.net.stations.stat(1, kStatRevenue) == 366);  // quirk 4: the undivided R
    CHECK(v.dirs[0] == 1);                               // terminus: dead end ahead -> reversed at the station
    CHECK(v.last_x == l.c[8].x);

    l.step();
    l.step();
    CHECK(v.load == 0);
    l.step();  // countdown reaches 3: boarding
    // demand 1207, f = 12 (no boarding today): 12 * 1207 = 14484 / 12 = 1207 -> cap 220 * 1 * 2 = 440 -> load 44
    CHECK(v.load == 44);
    CHECK(l.net.counters.boardings == 1);
    CHECK(expense(l.state, Category::trains) == 2);  // (2 * (44 / 10)) / 4
    CHECK(l.net.stations.byte(1, kStopLastHour) == 10);
    CHECK(l.net.stations.stat(1, kStatPassengers) == 81);
    for (int i = 0; i < 3; ++i) {
        l.step();
    }
    CHECK(v.countdown == 0);
    for (int i = 0; i < 7; ++i) {
        l.step();
    }
    REQUIRE(l.head_at(0, 2));
    // back at A: R = 990 * 44 / 100 = 435 -> 108; the 10th move booked running cost n = 1
    CHECK(l.net.counters.arrivals == 2);
    CHECK(income(l.state, Category::trains) == 91 + 108);
    CHECK(expense(l.state, Category::trains) == 2 + 1);
    CHECK(v.income_today == 199);
    CHECK(v.cost_today == 3);
    CHECK(v.run_counter == 1);
    CHECK(l.state.cash == 1'000'000 + 199 - 3);
    CHECK(v.dirs[0] == 5);
}

TEST_CASE("boarding factor from the hours since the last boarding", "[transport]") {
    Line l;
    l.station(0, 1);
    Vehicle& v = l.vehicle(0, test::kTrainModel, {2}, 1);
    v.countdown = 4;
    v.station = 0;
    l.net.stations.set_byte(0, kStopLastHour, 8);
    l.step();  // countdown 3: f = clamp(10 - 8, 2, 12) = 2 -> 2 * 1207 / 12 = 201 -> load 20, cost (2 * 2) / 4 = 1
    CHECK(v.load == 20);
    CHECK(expense(l.state, Category::trains) == 1);
    v.countdown = 4;
    l.step();  // same hour again: u16(10 - 10) = 0 -> clamped to 2
    CHECK(v.load == 20);
}

TEST_CASE("schedules: departure time, pass and turn", "[transport]") {
    // The station table is dense: the scan ends at the first unused record, so these use record 0.
    SECTION("departure nibble with PM bit") {
        Line l;
        l.station(0, 8);
        l.net.stations.set_byte(0, kStopNibbles, 0xE3);  // slot 0: low nibble 3
        l.net.stations.set_byte(0, kStopPm, 0x01);
        l.vehicle(0, test::kTrainModel, {8});
        l.step();
        // D = (12 + 3) * 6 = 90, now 10:00 -> N = 60: wait 30 turns
        CHECK(l.net.vehicles[0].countdown == 30);
        CHECK(l.net.vehicles[0].state == static_cast<std::uint8_t>(VehicleState::stop_long));
        Line late;
        late.station(0, 8);
        late.net.stations.set_byte(0, kStopNibbles, 0xE3);
        late.net.stations.set_byte(0, kStopPm, 0x01);
        late.state.hour = 16;
        late.state.sub_tick = 104;  // N = 96 + 2 = 98: 90 - 98 + 144 = 136
        late.vehicle(0, test::kTrainModel, {8});
        late.step();
        CHECK(late.net.vehicles[0].countdown == 136);
    }
    SECTION("nibble 15 passes") {
        Line l;
        l.station(0, 8);
        l.net.stations.set_byte(0, kStopNibbles, 0xEF);
        l.vehicle(0, test::kTrainModel, {8}).load = 30;
        l.step();
        CHECK(l.head_at(0, 9));
        CHECK(l.net.counters.arrivals == 0);
        CHECK(l.net.vehicles[0].load == 30);
        CHECK(l.net.vehicles[0].countdown == 0);
    }
    SECTION("turn bit reverses once") {
        Line l;
        l.station(0, 3);  // stop cell c4
        l.net.stations.set_byte(0, kStopTurn, 0x01);
        l.vehicle(0, test::kTrainModel, {3});
        l.step();
        CHECK(l.head_at(0, 4));
        CHECK(l.net.counters.reversals == 1);
        CHECK(l.net.vehicles[0].dirs[0] == 1);
    }
    SECTION("odd slot uses the high nibble") {
        Line l;
        l.station(0, 8);
        l.net.stations.set_byte(0, kStopNibbles, 0xFE);  // slot 1 -> 15: pass
        l.vehicle(1, test::kTrainModel, {8});
        l.step(1);
        CHECK(l.net.counters.arrivals == 0);
    }
}

TEST_CASE("bus stop: revenue category 1, boarding demand / 2", "[transport]") {
    Line l;
    for (std::size_t i = 2; i <= 9; ++i) {
        l.lay(i, test::kRoad);
    }
    StopTable& sb = l.net.bus_stops;
    sb.set_byte(0, kStopX, static_cast<std::uint8_t>(l.c[4].x));
    sb.set_byte(0, kStopY, static_cast<std::uint8_t>(l.c[4].y));
    sb.set_byte(0, kStopLevel, 3);
    sb.set_byte(0, kStopKind, 5);
    sb.set_byte(0, kStopNibbles, 0xEE);
    Vehicle& bus = l.vehicle(30, test::kBusModel, {3});
    bus.load = 20;
    bus.last_x = static_cast<std::uint8_t>(l.c[4].x);
    bus.last_y = static_cast<std::uint8_t>(l.c[4].y);
    l.step(30);
    l.step(30);
    REQUIRE(l.head_at(30, 5));
    // distance 0 -> factor 1 / 5 = 0 -> q = 1: R = 120 * 20 / 100 = 24, not divided for buses
    CHECK(income(l.state, Category::buses) == 24);
    CHECK(sb.stat(0, kStatRevenue) == 24);
    CHECK(sb.stat(0, kStatPassengers) == 20);
    for (int i = 0; i < 3; ++i) {
        l.step(30);
    }
    // demand 1207 >> 1 = 603, f = 12 -> 603 -> cap 50 * 1 * 2 = 100 -> load 10; boarding cost category 0 (quirk 5)
    CHECK(bus.load == 10);
    CHECK(expense(l.state, Category::trains) == 0);  // (2 * (10 / 10)) / 4 = 0
    CHECK(sb.byte(0, kStopLastHour) == 10);
}

TEST_CASE("running cost every 10 moves: trains n, buses 4n", "[transport]") {
    Line l;
    l.vehicle(0, test::kTrainModel, {4, 3, 2}).run_counter = 9;
    l.step();
    CHECK(expense(l.state, Category::trains) == 3);
    Line b;
    for (std::size_t i = 2; i <= 9; ++i) {
        b.lay(i, test::kRoad);
    }
    b.vehicle(30, test::kBusModel, {4}).run_counter = 9;
    b.step(30);
    CHECK(expense(b.state, Category::buses) == 4);
    // A car count byte of 0 (a stray city write, city-and-market.md 1.12; Vancouver slot 50) costs 0 like the
    // original's n x cost, while the cars still move as one car.
    Line z;
    Vehicle& v = z.vehicle(0, test::kTrainModel, {4});
    v.run_counter = 9;
    v.cars_n = 0;
    z.step();
    CHECK(expense(z.state, Category::trains) == 0);
    CHECK(z.head_at(0, 5));
}

TEST_CASE("speed delay and month mask", "[transport]") {
    Line l;
    Vehicle& v = l.vehicle(0, test::kTrainModel, {4});
    v.speed_delay = 2;
    l.step();
    CHECK(l.head_at(0, 5));
    l.step();
    l.step();
    CHECK(l.head_at(0, 5));
    l.step();
    CHECK(l.head_at(0, 6));
    v.month_mask = static_cast<std::uint16_t>(1U << (l.state.month - 1U));
    for (int i = 0; i < 5; ++i) {
        l.step();
    }
    CHECK(l.head_at(0, 6));
}

TEST_CASE("collisions and blocked vehicles", "[transport]") {
    Line l;
    l.vehicle(0, test::kTrainModel, {4});
    l.vehicle(1, test::kTrainModel, {5});
    Position p = head_position(l.net.vehicles[0]);
    CHECK(follow(l.net, 0, p, FollowMode::move) == kBlocked);
    l.net.vehicles[1].state = static_cast<std::uint8_t>(VehicleState::blocked);
    p = head_position(l.net.vehicles[0]);
    CHECK(follow(l.net, 0, p, FollowMode::move) == kBlockedByBlocked);
    l.net.vehicles[0].state = static_cast<std::uint8_t>(VehicleState::blocked);
    p = head_position(l.net.vehicles[0]);
    CHECK(follow(l.net, 0, p, FollowMode::move) == kBlocked);
    p = head_position(l.net.vehicles[0]);
    CHECK(follow(l.net, 0, p, FollowMode::look_ahead) == kMoved);  // look-ahead ignores vehicles

    l.state.hour = 8;
    l.step();
    CHECK(l.head_at(0, 4));
    CHECK(l.net.counters.blocked_turns == 1);
    REQUIRE(l.net.news.size() == 1);
    CHECK(l.net.news[0].a == 3);
    CHECK(expense(l.state, Category::trains) == 0);
}

TEST_CASE("dead end reverses without a move", "[transport]") {
    Line l;
    Vehicle& v = l.vehicle(0, test::kTrainModel, {9, 8, 7});
    v.dirs[3] = 5;
    l.step();
    CHECK(l.head_at(0, 7));
    CHECK(v.cars[2].x == l.c[9].x);
    CHECK(v.dirs[0] == 1);
    CHECK((v.flags & kFlagReversed) != 0);
    CHECK(l.net.counters.moves == 0);
    l.step();
    CHECK(l.head_at(0, 6));
}

TEST_CASE("level crossings close ahead and reopen behind", "[transport]") {
    Line l;
    l.lay(6, test::kCrossingOpen);
    l.vehicle(0, test::kTrainModel, {4});
    l.step();
    CHECK(l.head_at(0, 5));
    CHECK(l.net.map.track_sprite(l.c[6].x, l.c[6].y, 3) == test::kCrossingClosed);
    // a bus facing a closed crossing is blocked
    l.vehicle(30, test::kBusModel, {5}).cars[0].level = 3;
    l.net.vehicles[0].flags = 0;  // take the train off the map for the bus check
    Position p = head_position(l.net.vehicles[30]);
    CHECK(follow(l.net, 30, p, FollowMode::move) == kBlocked);
    l.net.vehicles[30] = Vehicle{};
    l.net.vehicles[0].flags = kFlagOnMap;
    l.step();
    CHECK(l.head_at(0, 6));
    CHECK(l.net.map.track_sprite(l.c[6].x, l.c[6].y, 3) == test::kCrossingClosed);
    l.step();
    CHECK(l.head_at(0, 7));
    CHECK(l.net.map.track_sprite(l.c[6].x, l.c[6].y, 3) == test::kCrossingOpen);
}

TEST_CASE("slopes: sub-steps up and down", "[transport]") {
    Line l;
    for (std::size_t i = 4; i <= 7; ++i) {
        l.lay(i, test::kSlope);
        const std::size_t at = static_cast<std::size_t>(l.c[i].y) * 128 + static_cast<std::size_t>(l.c[i].x);
        l.net.map.mh[at] = static_cast<std::uint8_t>(12 | ((i - 4) << 6U));
    }
    l.lay(8, test::kRail, 4);
    l.vehicle(0, test::kTrainModel, {3});
    Position p = head_position(l.net.vehicles[0]);
    const std::array<std::uint8_t, 5> up{0x13, 0x23, 0x33, 0x43, 0x04};
    for (const std::uint8_t expected : up) {
        REQUIRE(follow(l.net, 0, p, FollowMode::look_ahead) == kMoved);
        CHECK(p.level == expected);
    }
    CHECK(p.x == l.c[8].x);
    p.d = 1;
    const std::array<std::uint8_t, 5> down{0x43, 0x33, 0x23, 0x13, 0x03};
    for (const std::uint8_t expected : down) {
        REQUIRE(follow(l.net, 0, p, FollowMode::look_ahead) == kMoved);
        CHECK(p.level == expected);
    }
    CHECK(p.x == l.c[3].x);
    CHECK(p.y == l.c[3].y);
}

TEST_CASE("map-edge portal: drain, wait, return loaded", "[transport]") {
    Line l;
    l.lay(10, test::kPortalPiece);
    Vehicle& v = l.vehicle(0, test::kTrainModel, {9, 8});
    l.step();
    CHECK(l.head_at(0, 10));
    l.step();  // the head waits in the portal, the last car follows
    CHECK(v.cars[1].x == l.c[10].x);
    CHECK(v.countdown == 0);
    l.step();  // last car in: portal arrival
    // P = 1207 * 4 * 2 + 220 = 9876 -> cap 220 * 2 * 2 = 880 -> load 88; countdown 128 / 5 + 127 = 152
    CHECK(l.net.counters.portal_arrivals == 1);
    CHECK(v.load == 88);
    CHECK(v.countdown == 152);
    CHECK((v.flags & kFlagOutside) != 0);
    CHECK(v.last_x == l.c[10].x);
    for (int i = 0; i < 152; ++i) {
        l.step();
    }
    CHECK(v.load == 88);  // no boarding while outside
    l.step();
    CHECK(l.head_at(0, 9));
    CHECK((v.flags & kFlagOutside) == 0);
}

TEST_CASE("map-edge portal: a car count of 0 drains forever (car -1 is never in)", "[transport]") {
    Line l;
    l.lay(10, test::kPortalPiece);
    Vehicle& v = l.vehicle(0, test::kTrainModel, {9, 8});
    v.cars_n = 0;  // left by a stray city write (city-and-market.md 1.12)
    for (int i = 0; i < 6; ++i) {
        l.step();
    }
    CHECK(l.head_at(0, 10));
    CHECK(v.cars[1].x == l.c[10].x);
    CHECK(l.net.counters.portal_arrivals == 0);
    CHECK((v.flags & kFlagOutside) == 0);
}

TEST_CASE("freight trains deliver and take material", "[transport]") {
    Line l;
    l.station(0, 1, 0x75, 0x1D);  // 6 platform cells c2..c7
    // yard on c1 (the first spiral cell around c2): cell type 1 with sprite 1 at level 3
    l.net.map.mb[static_cast<std::size_t>(l.c[1].y) * 128 + static_cast<std::size_t>(l.c[1].x)] = 1;
    l.net.map.db[1 * 16 + 3] = 1;
    l.net.map.recount();
    const auto fresh = [&l](std::uint8_t load) -> Vehicle& {
        Vehicle& v = l.vehicle(0, test::kFreightModel, {5, 4, 3, 2});
        v.load = load;
        v.last_x = static_cast<std::uint8_t>(l.c[1].x + 8);  // distance 8 -> d 2 -> f 6
        v.last_y = static_cast<std::uint8_t>(l.c[1].y);
        return v;
    };
    Vehicle& v = fresh(3);
    l.step();
    REQUIRE(l.net.counters.arrivals == 1);
    CHECK(v.load == 0);
    CHECK(l.net.map.track_sprite(l.c[1].x, l.c[1].y, 3) == 0xFD);  // 3 units
    // income = ((u16(500 * 3) * 6) mod 65536) / 150 >> 2 = 9000 / 150 >> 2 = 15
    CHECK(income(l.state, Category::trains) == 15);
    CHECK(l.net.stations.stat(0, kStatFreight) == 3);
    CHECK(l.net.stations.stat(0, kStatGrowth) == 3);
    for (int i = 0; i < 6; ++i) {
        l.step();  // freight trains never board
    }
    CHECK(v.load == 0);

    fresh(0);
    l.step();
    CHECK(v.load == 3);  // n - 1 = 3 units taken
    CHECK(l.net.map.track_sprite(l.c[1].x, l.c[1].y, 3) == kNoSprite);
    CHECK(expense(l.state, Category::trains) == 1);  // (2 * 3) / 4

    l.net.tables.set_u16(0x0158 + 2 * test::kFreightModel, 30000);
    fresh(3);
    l.step();
    // u16(30000 * 3) = 24464; u16(24464 * 6) = 15712; / 150 = 104; >> 2 = 26
    CHECK(income(l.state, Category::trains) == 15 + 26);
}

TEST_CASE("material spiral fills up to 4 units per cell", "[transport]") {
    Line l;
    for (int dy = -3; dy <= 3; ++dy) {
        for (int dx = -3; dx <= 3; ++dx) {
            l.net.map.mb[static_cast<std::size_t>(50 + dy) * 128 + static_cast<std::size_t>(50 + dx)] = 1;
        }
    }
    l.net.map.db[1 * 16 + 3] = 1;
    l.net.map.recount();
    CHECK(material_exchange(l.net, 50, 50, 3, 10, false) == 0);
    const Cell first = neighbour(l.net.tables, 50, 50, 1);
    const Cell second = neighbour(l.net.tables, first.x, first.y, 3);
    const Cell third = neighbour(l.net.tables, second.x, second.y, 5);  // ring 2 starts with direction 5
    CHECK(l.net.map.track_sprite(first.x, first.y, 3) == 0xFE);
    CHECK(l.net.map.track_sprite(second.x, second.y, 3) == 0xFE);
    CHECK(l.net.map.track_sprite(third.x, third.y, 3) == 0xFC);  // 2 units
    CHECK(l.net.map.track_sprite(50, 50, 3) == kNoSprite);       // the centre is never used
    CHECK(material_exchange(l.net, 50, 50, 3, 12, true) == 2);   // only 10 units exist
}

TEST_CASE("daily and monthly resets", "[transport]") {
    Line l;
    l.station(0, 1);
    l.net.vehicles[3].income_today = 5;
    l.net.vehicles[3].cost_today = 6;
    l.net.stations.set_byte(0, kStopLastHour, 9);
    l.net.bus_stops.set_byte(2, kStopLastHour, 9);
    l.net.stations.set_stat(0, kStatGrowth, 100);
    l.net.stations.set_stat(0, kStatPassengers, 7);
    l.net.stations.set_stat(0, kStatFreight, 8);
    daily_reset(l.net);
    CHECK(l.net.vehicles[3].income_today == 0);
    CHECK(l.net.vehicles[3].cost_today == 0);
    CHECK(l.net.stations.byte(0, kStopLastHour) == 0);
    CHECK(l.net.bus_stops.byte(2, kStopLastHour) == 0);
    CHECK(l.net.stations.stat(0, kStatPassengers) == 7);
    monthly_reset(l.net);
    CHECK(l.net.stations.stat(0, kStatPassengers) == 0);
    CHECK(l.net.stations.stat(0, kStatFreight) == 0);
    CHECK(l.net.stations.stat(0, kStatGrowth) == 100);  // growth potential is not cleared
    l.net.stations.add_stat(0, kStatRevenue, 29'000);
    l.net.stations.add_stat(0, kStatRevenue, 2'000);
    CHECK(l.net.stations.stat(0, kStatRevenue) == 30'000);
}

TEST_CASE("station platform test uses the shift quirk", "[transport]") {
    Line l;
    l.station(0, 1, 0x75, 0x1D);
    // unmasked values AS[0x3A + j/4] >> (j % 4): 117, 58, 29, 14 | 29, 14, 7, 3 -> c2..c8 are platforms (7 is not 3,
    // there is no `& 3`), c9 (value 3) is not
    for (std::size_t i = 2; i <= 8; ++i) {
        CHECK(train_station_at(l.net,
                               Car{static_cast<std::uint8_t>(l.c[i].x), static_cast<std::uint8_t>(l.c[i].y), 3}) == 0);
    }
    CHECK(train_station_at(l.net, Car{static_cast<std::uint8_t>(l.c[9].x), static_cast<std::uint8_t>(l.c[9].y), 3}) ==
          -1);
    l.net.stations.set_byte(0, kStationTrack, 0x01);  // stage 1: field j = 1 is 0 -> scan ends after c2
    CHECK(train_station_at(l.net, Car{static_cast<std::uint8_t>(l.c[3].x), static_cast<std::uint8_t>(l.c[3].y), 3}) ==
          -1);
}

TEST_CASE("junction choices from AP", "[transport]") {
    Line l;
    const std::array<std::uint8_t, 7> rec{30, 40, 3, 0x05, 0x00, 0x00, 0x80};
    std::ranges::copy(rec, l.net.ap.begin());
    CHECK(ap_choice(l.net, 30, 40, 3, 0) == 1);
    CHECK(ap_choice(l.net, 30, 40, 3, 1) == 0);
    CHECK(ap_choice(l.net, 30, 40, 3, 2) == 1);
    CHECK(ap_choice(l.net, 30, 40, 3, 31) == 1);
    CHECK(ap_choice(l.net, 31, 40, 3, 0) == -1);
    l.net.ap[7 + 2] = 0x01;  // slot 50 reads byte 3 + 6 = the next record's byte 2 (quirk 3); record 1 key x is 0
    CHECK(ap_choice(l.net, 30, 40, 3, 50) == 0);
    l.net.ap[7 + 2] = 0x04;
    CHECK(ap_choice(l.net, 30, 40, 3, 50) == 1);
}

TEST_CASE("vehicle records round-trip and far reads cross records", "[transport]") {
    std::array<std::uint8_t, kVehicleBytes> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::uint8_t>(i * 7 + 3);
    }
    const Vehicle v = Vehicle::from_bytes(bytes);
    CHECK(v.to_bytes() == bytes);
    CHECK(v.cars_n == bytes[0x17]);
    CHECK(v.income_today == ((bytes[0x1F] << 8U) | bytes[0x20]));  // day counters are big-endian
    CHECK(v.cost_today == ((bytes[0x21] << 8U) | bytes[0x22]));
    Line l;
    l.net.vehicles[0] = v;
    CHECK(l.net.far_byte(kFarAs + 59 * 60 + 60) == bytes[0]);  // past the last AS record lies AT slot 0
    l.net.pb[5] = 0x42;
    CHECK(l.net.far_byte(kFarSb + 40 * 52 + 5) == 0x42);  // past SB lies PB
}

TEST_CASE("track catalogue keeps DC counts", "[transport]") {
    Line l;
    const MapLayers& m = l.net.map;
    const std::uint16_t entry = m.track_entry(l.c[2].x, l.c[2].y);
    CHECK(entry != 0);
    CHECK(m.dc[kCellTypes + entry] == 8);  // c2..c9 share one entry
    CHECK(m.dc[kCellTypes] == 16384 - 8);
    REQUIRE(l.net.map.set_track_sprite(l.c[5].x, l.c[5].y, 3, test::kCrossingOpen));
    CHECK(m.dc[kCellTypes + entry] == 7);
    const std::uint16_t crossing = m.track_entry(l.c[5].x, l.c[5].y);
    CHECK(crossing != entry);
    REQUIRE(l.net.map.set_track_sprite(l.c[5].x, l.c[5].y, 3, test::kRail));
    CHECK(m.track_entry(l.c[5].x, l.c[5].y) == entry);
    CHECK(m.dc[kCellTypes + crossing] == 0);
    CHECK(m.dr[crossing * 12U + 3U] == 0xFE);  // a freed row is filled with 0xFE (3.6a)
}

TEST_CASE("track setter: free entry chosen before the release, entry 0 can be freed", "[transport]") {
    MapLayers m;
    m.recount();
    // cell (5, 5): entry 0 -> a new row in entry 1 (lowest free)
    REQUIRE(m.set_track_sprite(5, 5, 3, 0x40));
    CHECK(m.track_entry(5, 5) == 1);
    CHECK(m.dc[kCellTypes + 1] == 1);
    // the pattern changes again: the free entry is taken before entry 1 is released, so entry 2 is used
    REQUIRE(m.set_track_sprite(5, 5, 3, 0x41));
    CHECK(m.track_entry(5, 5) == 2);
    CHECK(m.dc[kCellTypes + 1] == 0);
    CHECK(m.dr[1 * 12 + 3] == 0xFE);
    CHECK(m.dr[1 * 12 + 0] == 0xFE);
    // back to the first pattern: the released row 1 is no match, a free entry is searched again (lowest = 1)
    REQUIRE(m.set_track_sprite(5, 5, 3, 0x40));
    CHECK(m.track_entry(5, 5) == 1);
    CHECK(m.dr[1 * 12 + 3] == 0x40);
    CHECK(m.dr[1 * 12 + 0] == kNoSprite);
    CHECK(m.dc[kCellTypes + 2] == 0);
    // an existing match is reused: another cell gets the same entry
    REQUIRE(m.set_track_sprite(6, 5, 3, 0x40));
    CHECK(m.track_entry(6, 5) == 1);
    CHECK(m.dc[kCellTypes + 1] == 2);
    // entry 0 loses its last user: its row is filled with 0xFE as well
    MapLayers z;
    z.dc[kCellTypes] = 1;
    REQUIRE(z.set_track_sprite(0, 0, 0, 0x50));
    CHECK(z.dc[kCellTypes] == 0);
    CHECK(z.dr[0] == 0xFE);
    CHECK(z.dr[11] == 0xFE);
    CHECK(z.set_track_sprite(0, 0, 0, 0x50));  // a sprite that is already there changes nothing
    // damaged count (entry 0 in use, count 0), no special case: decrement to 0xFFFF, fill 0xFE, count 0, then the copy
    MapLayers w;
    w.dc[kCellTypes] = 0;
    REQUIRE(w.set_track_sprite(3, 3, 1, 0x44));
    CHECK(w.track_entry(3, 3) == 1);
    CHECK(w.dr[0] == 0xFE);  // the old row 0 is released with 0xFE, never wiped to 0xFF
    CHECK(w.dr[11] == 0xFE);
    CHECK(w.dc[kCellTypes] == 0);
    CHECK(w.dr[12 + 1] == 0x44);
    CHECK(w.dc[kCellTypes + 1] == 1);
    // the free entry is the damaged entry itself (entry 1 in use with count 0 and the cell points at it)
    MapLayers v;
    v.mr[v.index(4, 4)] = 1;
    v.dc[kCellTypes + 1] = 0;
    std::fill_n(v.dr.begin() + 12, 12, std::uint8_t{0x10});
    REQUIRE(v.set_track_sprite(4, 4, 2, 0x45));
    CHECK(v.track_entry(4, 4) == 1);
    CHECK(v.dc[kCellTypes + 1] == 1);  // 0xFFFF -> 0, then +1
    CHECK(v.dr[12 + 2] == 0x45);
    CHECK(v.dr[12 + 0] == 0x10);  // the new row is the old row with level 2 replaced, copied after the 0xFE fill
}

TEST_CASE("track lookup addresses the cells linearly and never reads outside", "[transport]") {
    MapLayers m;
    m.recount();
    REQUIRE(m.set_track_sprite(0, 1, 3, 0x40));
    CHECK(m.track_sprite(128, 0, 3) == 0x40);  // x = 128 is the next row's x = 0 (1f6e:0536 has no x check)
    REQUIRE(m.set_track_sprite(127, 0, 3, 0x41));
    CHECK(m.track_sprite(-1, 1, 3) == 0x41);  // and x = -1 the previous row's x = 127
    CHECK(m.track_sprite(0, 128, 3) == kNoSprite);
    CHECK(m.track_sprite(5, -1, 3) == kNoSprite);
    CHECK(m.track_sprite(0, 1, 12) == kNoSprite);
    CHECK(m.track_sprite(0, 1, -1) == kNoSprite);
}

TEST_CASE("vehicle day counters are stored big-endian", "[transport]") {
    Vehicle v;
    v.income_today = 0x1234;
    v.cost_today = 0xABCD;
    const auto b = v.to_bytes();
    CHECK(b[0x1F] == 0x12);
    CHECK(b[0x20] == 0x34);
    CHECK(b[0x21] == 0xAB);
    CHECK(b[0x22] == 0xCD);
    CHECK(Vehicle::from_bytes(b) == v);
}

TEST_CASE("station statistics: signed cap and creep above 32,767", "[transport]") {
    StopTable t(1, kStationBytes);
    t.add_stat(0, kStatRevenue, 29'000);
    t.add_stat(0, kStatRevenue, 2'000);  // 31,000 is in 30,001..32,767: capped
    CHECK(t.stat(0, kStatRevenue) == 30'000);
    t.set_stat(0, kStatRevenue, 29'000);
    t.add_stat(0, kStatRevenue, 4'096);  // 33,096 = 0x8148 escapes the cap; the high byte gains 1 (0x8248)
    CHECK(t.stat(0, kStatRevenue) == 0x8248);
    t.add_stat(0, kStatRevenue, 0);  // even += 0 creeps while the low byte is not 0
    CHECK(t.stat(0, kStatRevenue) == 0x8348);
    t.set_stat(0, kStatRevenue, 0x8200);
    t.add_stat(0, kStatRevenue, 0);  // low byte 0: nothing
    CHECK(t.stat(0, kStatRevenue) == 0x8200);
    t.set_stat(0, kStatRevenue, 65'000);
    t.add_stat(0, kStatRevenue, 1'000);  // wraps at 16 bits to 464
    CHECK(t.stat(0, kStatRevenue) == 464);
    t.set_stat(0, kStatRevenue, 100);
    t.add_stat(0, kStatRevenue, 70'000);  // only the low 16 bits of the sum: 100 + 4,464
    CHECK(t.stat(0, kStatRevenue) == 4'564);
}

TEST_CASE("freight stops always add 0 to the revenue statistic", "[transport]") {
    Line l;
    l.station(0, 1, 0x75, 0x1D);
    l.net.map.mb[static_cast<std::size_t>(l.c[1].y) * 128 + static_cast<std::size_t>(l.c[1].x)] = 1;
    l.net.map.db[1 * 16 + 3] = 1;
    l.net.map.recount();
    l.net.stations.set_stat(0, kStatRevenue, 0x8148);
    Vehicle& v = l.vehicle(0, test::kFreightModel, {5, 4, 3, 2});
    v.load = 0;  // nothing to take: the load does not change
    v.last_x = static_cast<std::uint8_t>(l.c[1].x);
    v.last_y = static_cast<std::uint8_t>(l.c[1].y);
    l.step();
    REQUIRE(l.net.counters.arrivals == 1);
    CHECK(l.net.stations.stat(0, kStatFreight) == 0);
    CHECK(l.net.stations.stat(0, kStatRevenue) == 0x8248);
}

TEST_CASE("reversal recomputes sprite codes from the unmasked level byte", "[transport]") {
    Line l;
    for (std::size_t i = 4; i <= 5; ++i) {
        l.lay(i, test::kSlope);
    }
    Vehicle& v = l.vehicle(0, test::kTrainModel, {5, 4});
    v.cars[0].level = 0x13;  // sub-step 1 on a slope cell
    v.cars[1].level = 0x23;
    v.sprite_codes = {0x55, 0x55, 0x55, 0x55, 0x99};
    reverse(l.net, 0);
    CHECK(v.sprite_codes[0] == 0);  // the level byte >= 16 finds no piece
    CHECK(v.sprite_codes[1] == 0);
    CHECK(v.sprite_codes[4] == 0x99);  // cars j >= n are not touched
    // after a normal move the codes are masked and fixed up; code 12 = (0 & 0xF0) + (0x70 - 0x70) + 12
    v.dirs.fill(5);
    update_sprite_codes(l.net, 0);
    CHECK(v.sprite_codes[0] == 12);
    CHECK(v.sprite_codes[4] == 0x99);
    // the fix-up also applies when route_next gave -1 (direction 3 does not connect to the slope piece)
    v.dirs.fill(3);
    update_sprite_codes(l.net, 0);
    CHECK(v.sprite_codes[0] == 12);
}

TEST_CASE("news 3 is shown at most once per week", "[transport]") {
    Line l;
    l.vehicle(0, test::kTrainModel, {4});
    l.vehicle(1, test::kTrainModel, {5});
    l.state.hour = 8;
    l.step();
    l.step();
    l.step();
    CHECK(l.net.counters.blocked_turns == 3);
    CHECK(l.net.news.size() == 1);  // later blocked turns raise it again, but the shown mark suppresses it
    CHECK(l.net.news3_shown);
    l.state.hour = 9;
    l.net.news.clear();
    l.step();
    CHECK(l.net.news.empty());  // not at 8:00
    news_weekly(l.net);         // the Monday countdown (1) runs out and clears the mark
    CHECK_FALSE(l.net.news3_shown);
    l.state.hour = 8;
    l.step();
    CHECK(l.net.news.size() == 1);
}

TEST_CASE("schedule nibbles 12 and 13 use the stale stop length", "[transport]") {
    for (const std::uint8_t nibble : {std::uint8_t{0xEC}, std::uint8_t{0xED}}) {
        Line l;
        l.station(0, 8);
        l.net.stations.set_byte(0, kStopNibbles, nibble);
        Vehicle& v = l.vehicle(0, test::kTrainModel, {8});
        l.step();  // flat track, no running cost in this move: stop length 0
        REQUIRE(l.net.counters.arrivals == 1);
        CHECK(v.countdown == 0);
        CHECK(v.state == static_cast<std::uint8_t>(VehicleState::stop_short));
        Line c;
        c.station(0, 8);
        c.net.stations.set_byte(0, kStopNibbles, nibble);
        Vehicle& w = c.vehicle(0, test::kTrainModel, {8});
        w.run_counter = 9;  // this move books the running cost: 231 turns, state 4
        c.step();
        REQUIRE(c.net.counters.arrivals == 1);
        CHECK(w.countdown == 231);
        CHECK(w.state == static_cast<std::uint8_t>(VehicleState::stop_long));
    }
}

// transport.md 6.3 (verified in DOSBox 2026-12-06): slots 50/51 read their departure nibble at AS + 0x43 of their
// station, i.e. byte 7 of the next record (the high byte of its passenger counter; slot 50 low nibble, slot 51 high
// nibble) and, past the last record, byte 7 of AT slot 0. The PM bit is bit 2/3 of the station's own byte 0x2C.
TEST_CASE("Super Project trains read their departure nibble past the station record", "[transport]") {
    const auto stop_after = [](unsigned slot, std::size_t st, std::uint8_t next_byte7) {
        Line l;
        for (std::size_t i = 0; i < st; ++i) {  // the platform scan stops at the first unused record
            l.net.stations.set_byte(i, kStopX, 1);
            l.net.stations.set_byte(i, kStopY, 1);
        }
        l.station(st, 8);  // own byte 0x2C = 0xEE: PM bit set for both slots
        if (st + 1 < transport::kStationCount) {
            l.net.stations.set_byte(st + 1, 7, next_byte7);  // an unused record: only its byte 7 is read
        } else {
            l.net.vehicles[0].cars[1].level = next_byte7;  // AT slot 0 + 7 lies behind AS record 59
        }
        l.vehicle(slot, test::kTrainModel, {8});
        l.step(slot);
        REQUIRE(l.net.counters.arrivals == 1);
        return l.net.vehicles[slot].countdown;
    };
    // Now 10:00, N = 60. Next record empty: nibble 0, D = (12 + 0) * 6 = 72 -> wait 12 (the DOSBox stop until 12:00).
    CHECK(stop_after(51, 0, 0x00) == 12);
    // Byte 0x5A: slot 51 nibble 5 -> D = 102, wait 42; slot 50 nibble 10 -> D = 132, wait 72.
    CHECK(stop_after(51, 0, 0x5A) == 42);
    CHECK(stop_after(50, 0, 0x5A) == 72);
    // Station 59: the byte comes from AT slot 0 (car 1's level byte).
    CHECK(stop_after(51, 59, 0x5A) == 42);
    // An ordinary slot reads its own record (default 0xEE: one hour).
    CHECK(stop_after(0, 0, 0x5A) == 6);
}

TEST_CASE("bus boarding halves the unsigned demand", "[transport]") {
    Line l;
    for (std::size_t i = 2; i <= 9; ++i) {
        l.lay(i, test::kRoad);
    }
    StopTable& sb = l.net.bus_stops;
    sb.set_byte(0, kStopX, static_cast<std::uint8_t>(l.c[4].x));
    sb.set_byte(0, kStopY, static_cast<std::uint8_t>(l.c[4].y));
    sb.set_byte(0, kStopLevel, 3);
    sb.set_byte(0, kStopKind, 5);
    sb.set_byte(0, kStopNibbles, 0xEE);
    l.net.city.a.fill(0x23);
    l.net.city.b.fill(0x12);
    l.net.tables.set_u8(0x395E + 10, static_cast<std::uint8_t>(-10));  // demand -4 (see the demand test)
    l.net.tables.set_u8(0x3976 + 10, 5);
    Vehicle& bus = l.vehicle(30, test::kBusModel, {3});
    l.step(30);
    l.step(30);
    REQUIRE(l.head_at(30, 5));
    for (int i = 0; i < 3; ++i) {
        l.step(30);
    }
    // u16(-4) >> 1 = 32,766 (an arithmetic shift would give 65,534): f = 12 -> 12 * 32,766 mod 65,536 / 12 = 5,459
    // -> capped at 50 * 1 * 2 = 100 -> load 10
    CHECK(bus.load == 10);
}

TEST_CASE("material stock: both levels of a cell share its quota", "[transport]") {
    Line l;
    for (int dy = -3; dy <= 3; ++dy) {
        for (int dx = -3; dx <= 3; ++dx) {
            l.net.map.mb[static_cast<std::size_t>(50 + dy) * 128 + static_cast<std::size_t>(50 + dx)] = 1;
        }
    }
    l.net.map.db[1 * 16 + 1] = 1;
    l.net.map.db[1 * 16 + 2] = 1;
    l.net.map.recount();
    const Cell first = neighbour(l.net.tables, 50, 50, 1);
    REQUIRE(l.net.map.set_track_sprite(first.x, first.y, 1, 0xFD));  // 3 units on level 1
    // quota 3: level 1 takes 1 (-> 4 units), level 2 gets the other 2
    CHECK(material_exchange(l.net, 50, 50, 1, 3, false) == 0);
    CHECK(l.net.map.track_sprite(first.x, first.y, 1) == 0xFE);
    CHECK(l.net.map.track_sprite(first.x, first.y, 2) == 0xFC);
    // taking: level 1 holds 4, quota 4 comes from it alone
    CHECK(material_exchange(l.net, 50, 50, 1, 4, true) == 0);
    CHECK(l.net.map.track_sprite(first.x, first.y, 1) == kNoSprite);
    CHECK(l.net.map.track_sprite(first.x, first.y, 2) == 0xFC);

    // a level that does not qualify leaves the quota untouched and does not stop the cell
    Line m;
    m.net.map.mb[static_cast<std::size_t>(50) * 128 + 50] = 1;
    const Cell c1 = neighbour(m.net.tables, 50, 50, 1);
    m.net.map.mb[static_cast<std::size_t>(c1.y) * 128 + static_cast<std::size_t>(c1.x)] = 1;
    m.net.map.db[1 * 16 + 1] = 0;
    m.net.map.db[1 * 16 + 2] = 1;
    m.net.map.recount();
    CHECK(material_exchange(m.net, 50, 50, 1, 3, false) == 0);
    CHECK(m.net.map.track_sprite(c1.x, c1.y, 1) == kNoSprite);
    CHECK(m.net.map.track_sprite(c1.x, c1.y, 2) == 0xFD);
}
