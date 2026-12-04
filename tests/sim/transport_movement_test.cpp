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
    // fields with shift j % 4: 1, 2, 1, 2 | 1, 2, 3 -> cells c2..c7 are platforms, c8 (field 3) is not
    for (std::size_t i = 2; i <= 7; ++i) {
        CHECK(train_station_at(l.net,
                               Car{static_cast<std::uint8_t>(l.c[i].x), static_cast<std::uint8_t>(l.c[i].y), 3}) == 0);
    }
    CHECK(train_station_at(l.net, Car{static_cast<std::uint8_t>(l.c[8].x), static_cast<std::uint8_t>(l.c[8].y), 3}) ==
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
    CHECK(v.income_today == (bytes[0x1F] | (bytes[0x20] << 8U)));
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
    CHECK(m.dr[crossing * 12U + 3U] == kNoSprite);  // freed entry reset
}
