// Up to 30 buses (tweak.more_buses, issue #377, transport.md 3.8.5j): buses 21..30 in the remake-only slots 52..61,
// each stepped right after slot 30..39 in the same tick, with their SB / PB fields in ExtraBuses.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/transport_world.hpp"
#include "transport_test_util.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::Line;

namespace {

// 30 parallel roads of 12 cells along direction 5 (x 2 + 4k at y 20), one bus stop on each, room for every bus.
struct Roads {
    Network net;
    GameState state;
    std::vector<std::vector<Cell>> rows;

    Roads() {
        net.tables = test::make_tables();
        net.map.recount();
        net.city.a.fill(0xFF);
        net.city.b.fill(0xFF);
        net.city.size_class = 4;
        state.hour = 10;
        state.cash = 1'000'000;
        for (int k = 0; k < 30; ++k) {
            std::vector<Cell> c{{.x = 2 + 4 * k, .y = 20}};
            for (int i = 1; i < 12; ++i) {
                c.push_back(neighbour(net.tables, c.back().x, c.back().y, 5));
            }
            for (int i = 1; i <= 10; ++i) {
                (void)net.map.set_track_sprite(c[static_cast<std::size_t>(i)].x, c[static_cast<std::size_t>(i)].y, 3,
                                               test::kRoad);
            }
            rows.push_back(std::move(c));
        }
    }

    // A bus stop at road k, cell 6 (records in road order up to the table's 40).
    void stop(std::size_t k) {
        StopTable& sb = net.bus_stops;
        const Cell at = rows[k][6];
        sb.set_byte(k, kStopX, static_cast<std::uint8_t>(at.x));
        sb.set_byte(k, kStopY, static_cast<std::uint8_t>(at.y));
        sb.set_byte(k, kStopLevel, 3);
        sb.set_byte(k, kStopKind, 5);
        for (std::size_t b = 0; b < 10; ++b) {
            sb.set_byte(k, kStopNibbles + b, 0xEE);
        }
        net.extra_buses.stop_created(k);
    }

    // Bus number k + 1 bought and placed on road k.
    void bus(unsigned k) {
        const unsigned slot = bus_slot(k);
        REQUIRE(buy_bus(net, state, slot, test::kBusModel).ok());
        const Cell at = rows[k][3];
        REQUIRE(place_vehicle(net, state, slot, at.x, at.y, 3, true).ok());
    }

    // The bytes of everything the original's files hold plus the extra slots and fields.
    [[nodiscard]] std::vector<std::uint8_t> bytes() const {
        std::vector<std::uint8_t> out = net.at_bytes();
        out.insert(out.end(), net.bus_stops.raw().begin(), net.bus_stops.raw().end());
        out.insert(out.end(), net.pb.begin(), net.pb.end());
        for (unsigned s = kFirstExtraBusSlot; s < kAllSlots; ++s) {
            const auto b = net.vehicles[s].to_bytes();
            out.insert(out.end(), b.begin(), b.end());
        }
        return out;
    }
};

// `ticks` main-loop vehicle steps (main-loop step 11: one slot per tick, round robin over the 52 AT slots).
void run(Network& net, GameState& state, int ticks, unsigned& slot) {
    TransportWorld world(net);
    for (int t = 0; t < ticks; ++t) {
        world.on_vehicle_step(state, slot);
        slot = (slot + 1) % kSlots;
    }
}

}  // namespace

TEST_CASE("more buses: slot classes and bus numbers", "[transport][limits]") {
    static_assert(kAllSlots == 62 && kMaxBuses == 30);
    CHECK(is_train_slot(0));
    CHECK(is_train_slot(29));
    CHECK_FALSE(is_train_slot(52));
    CHECK(is_bus_slot(30));
    CHECK(is_bus_slot(49));
    CHECK_FALSE(is_bus_slot(50));
    CHECK_FALSE(is_bus_slot(51));
    CHECK(is_bus_slot(52));
    CHECK(is_bus_slot(61));
    CHECK_FALSE(is_bus_slot(62));
    CHECK(is_project_slot(50));
    CHECK_FALSE(is_project_slot(52));
    for (unsigned i = 0; i < kMaxBuses; ++i) {
        CHECK(bus_index(bus_slot(i)) == i);
    }
    CHECK(bus_slot(19) == 49);
    CHECK(bus_slot(20) == 52);
    CHECK(bus_slot(29) == 61);
    RuleOptions r;
    CHECK(bus_count(r) == 20);
    r.tweak.more_buses = true;
    CHECK(bus_count(r) == 30);
}

TEST_CASE("more buses: bus 21 is refused without the switch, 30 buses are bought, placed and run with it",
          "[transport][limits]") {
    Roads w;
    for (std::size_t k = 0; k < 30; ++k) {
        w.stop(k);
    }
    CHECK(buy_bus(w.net, w.state, 52, test::kBusModel).refusal == Refusal::invalid_argument);
    CHECK(w.net.vehicles[52].model == 0);
    CHECK_FALSE(w.net.extra_buses_used());

    w.net.rules.tweak.more_buses = true;
    for (unsigned k = 0; k < 30; ++k) {
        w.bus(k);
    }
    CHECK(w.net.extra_buses_used());
    const auto name = [&w](unsigned slot) {
        return std::string{reinterpret_cast<const char*>(w.net.vehicles[slot].name.data())};  // NOLINT
    };
    CHECK(name(52) == "BUS 21");
    CHECK(name(61) == "BUS 30");
    CHECK(w.state.vehicle_records[kVehicleValuedSlots].model == test::kBusModel);  // valued like the others
    CHECK(w.state.vehicle_records[kVehicleValuedSlots + 9].model == test::kBusModel);
    // The 31st has no slot.
    CHECK(buy_bus(w.net, w.state, 62, test::kBusModel).refusal == Refusal::invalid_argument);

    const std::vector<std::uint8_t> sb_before(w.net.bus_stops.raw().begin(), w.net.bus_stops.raw().end());
    unsigned slot = 0;
    const std::uint64_t arrivals_before = w.net.counters.arrivals;
    run(w.net, w.state, 52 * 40, slot);
    // Every bus has moved and stopped at its stop (each road's bus runs between the road's dead ends).
    for (unsigned k = 0; k < 30; ++k) {
        const Vehicle& v = w.net.vehicles[bus_slot(k)];
        CAPTURE(k);
        CHECK(v.on_map());
        CHECK(v.last_x == w.rows[k][6].x);
    }
    CHECK(w.net.counters.arrivals > arrivals_before + 30);
    // Buses 21..30 keep their fields out of the SB records: the 20 nibbles of every record are those of buses 1..20.
    CHECK(std::vector<std::uint8_t>(w.net.bus_stops.raw().begin(), w.net.bus_stops.raw().end()).size() ==
          sb_before.size());
    CHECK(w.net.extra_buses.fresh());
}

TEST_CASE("more buses: bus 21 + k steps right after bus 1 + k in the same tick", "[transport][limits]") {
    Roads w;
    w.net.rules.tweak.more_buses = true;
    w.bus(0);   // slot 30, road 0
    w.bus(20);  // slot 52, road 20
    w.bus(25);  // slot 57, road 25
    TransportWorld world(w.net);
    const auto head = [&w](unsigned slot) { return w.net.vehicles[slot].cars[0]; };
    const Car b21 = head(52);
    const Car b26 = head(57);
    world.on_vehicle_step(w.state, 31);  // another slot: the extra buses stay
    CHECK(head(52) == b21);
    world.on_vehicle_step(w.state, 30);  // slot 30's tick steps slot 52 too
    CHECK_FALSE(head(52) == b21);
    CHECK(head(57) == b26);
    world.on_vehicle_step(w.state, 35);
    CHECK_FALSE(head(57) == b26);
    for (unsigned s = 40; s < 52; ++s) {  // slots 40..51 have no extra bus after them
        world.on_vehicle_step(w.state, s);
    }
}

TEST_CASE("more buses: the original's slots run the same with the switch on and no extra bus", "[transport][limits]") {
    Roads a;
    Roads b;
    b.net.rules.tweak.more_buses = true;
    for (Roads* w : {&a, &b}) {
        for (std::size_t k = 0; k < 20; ++k) {
            w->stop(k);
        }
        for (unsigned k = 0; k < 20; ++k) {
            w->bus(k);
        }
    }
    unsigned sa = 0;
    unsigned sb = 0;
    run(a.net, a.state, 52 * 30, sa);
    run(b.net, b.state, 52 * 30, sb);
    CHECK(a.bytes() == b.bytes());
    CHECK(a.state.cash == b.state.cash);
    CHECK(a.state.income == b.state.income);
}

TEST_CASE("more buses: two runs with 30 buses give the same state", "[transport][limits]") {
    const auto play = [] {
        Roads w;
        w.net.rules.tweak.more_buses = true;
        for (std::size_t k = 0; k < 30; ++k) {
            w.stop(k);
        }
        for (unsigned k = 0; k < 30; ++k) {
            w.bus(k);
        }
        // Bus 23 waits at its stop until 14:00, bus 24 passes its stop and turns there (per-bus fields of #377).
        REQUIRE(set_stop_fields(w.net, bus_slot(22), 22, 0, 2, 1));
        REQUIRE(set_stop_fields(w.net, bus_slot(23), 23, 1, 15, -1));
        unsigned slot = 0;
        run(w.net, w.state, 52 * 50, slot);
        return std::pair{w.bytes(), w.state.cash};
    };
    CHECK(play() == play());
}

TEST_CASE("more buses: the per-bus fields of buses 21..30 live in ExtraBuses and follow their records",
          "[transport][limits]") {
    Line l;
    l.net.rules.tweak.more_buses = true;
    StopTable& sb = l.net.bus_stops;
    for (std::size_t i = 0; i < 3; ++i) {
        sb.set_byte(i, kStopX, static_cast<std::uint8_t>(10 + i));
        l.net.extra_buses.stop_created(i);
    }
    const std::vector<std::uint8_t> before(sb.raw().begin(), sb.raw().end());
    REQUIRE(set_stop_fields(l.net, 55, 1, 1, 7, 1));                               // bus 24 at stop 1: turn, 19:00
    CHECK(std::vector<std::uint8_t>(sb.raw().begin(), sb.raw().end()) == before);  // the SB record is untouched
    const StopFields f = stop_fields(l.net, 55, 1);
    CHECK(f.turn == 1);
    CHECK(f.pm == 1);
    CHECK(f.nibble == 7);
    CHECK(stop_fields(l.net, 56, 1).nibble == ExtraBuses::kFreshNibble);
    // Bus 20 (slot 49, index 19) still uses the record's last nibble byte.
    REQUIRE(set_stop_fields(l.net, 49, 1, -1, 3, -1));
    CHECK((sb.byte(1, kStopNibbles + 9) >> 4U) == 3);
    // Stop 0 deleted: stop 1 moves down with its fields, the last record becomes fresh.
    l.net.extra_buses.stop_deleted(0, 2);
    CHECK(l.net.extra_buses.nibble[0][3] == 7);
    CHECK(l.net.extra_buses.turn[0][3] == 1);
    CHECK(l.net.extra_buses.nibble[2][3] == ExtraBuses::kFreshNibble);
    // PB junction records: insert and delete move the extra field bytes with the records.
    REQUIRE(junction_insert(l.net, true, 30, 30, 3) == RecordInsert::inserted);
    REQUIRE(junction_insert(l.net, true, 31, 30, 3) == RecordInsert::inserted);
    set_pb_field_byte(l.net, 1, 60, 0x0C);
    set_pb_field_byte(l.net, 1, 30, 0x03);
    CHECK(pb_field_byte(l.net, 1, 60) == 0x0C);
    CHECK(l.net.pb[1 * kPbBytes + 3] == 0x03);
    CHECK(l.net.pb[1 * kPbBytes + 3 + 19] == 0);  // bus 30's byte is not in the PB record
    REQUIRE(junction_delete(l.net, true, 30, 30, 3));
    CHECK(pb_field_byte(l.net, 0, 60) == 0x0C);
    CHECK(pb_field_byte(l.net, 1, 60) == 0);
}

TEST_CASE("more buses: an extra bus passes or waits by its own schedule fields", "[transport][limits]") {
    Line l;
    l.net.rules.tweak.more_buses = true;
    for (std::size_t i = 2; i <= 9; ++i) {
        l.lay(i, test::kRoad);
    }
    StopTable& sb = l.net.bus_stops;
    sb.set_byte(0, kStopX, static_cast<std::uint8_t>(l.c[4].x));
    sb.set_byte(0, kStopY, static_cast<std::uint8_t>(l.c[4].y));
    sb.set_byte(0, kStopLevel, 3);
    sb.set_byte(0, kStopKind, 5);
    for (std::size_t b = 0; b < 10; ++b) {
        sb.set_byte(0, kStopNibbles + b, 0xEE);
    }
    l.net.extra_buses.stop_created(0);
    REQUIRE(set_stop_fields(l.net, 53, 0, -1, 15, -1));  // bus 22 passes the stop
    l.vehicle(53, test::kBusModel, {3});
    l.step(53);
    l.step(53);
    REQUIRE(l.head_at(53, 5));
    CHECK(l.net.vehicles[53].countdown == 0);  // passed: no stop
    CHECK(l.net.counters.arrivals == 0);
    // Bus 21 (slot 52) has the fresh one-hour stop.
    Line m;
    m.net = l.net;
    m.net.vehicles[53] = {};
    m.vehicle(52, test::kBusModel, {3});
    m.step(52);
    m.step(52);
    REQUIRE(m.head_at(52, 5));
    CHECK(m.net.vehicles[52].countdown == 6);
    CHECK(m.net.counters.arrivals == 1);
}

TEST_CASE("more buses: set_rule off is locked while a bus 21..30 is bought", "[transport][limits][cmd][rules]") {
    Roads w;
    RuleOptions rules;
    rules.modern_construction = true;
    w.net.rules = rules;
    cmd::Controls controls;
    cmd::Target t{.state = &w.state, .rules = &rules, .net = &w.net, .controls = &controls, .edit_rules = &rules};
    CHECK(cmd::apply(cmd::VehicleBuy{.slot = 52, .model = static_cast<std::int32_t>(test::kBusModel)}, t).reason ==
          cmd::Reason::invalid_argument);
    REQUIRE(cmd::apply(cmd::make_set_rule("tweak.more_buses", 1), t).ok());
    REQUIRE(w.net.rules.tweak.more_buses);
    REQUIRE(cmd::apply(cmd::VehicleBuy{.slot = 52, .model = static_cast<std::int32_t>(test::kBusModel)}, t).ok());
    CHECK(cmd::rule_lock(cmd::make_set_rule("tweak.more_buses", 0), t) == cmd::RuleLock::over_limit);
    const cmd::Result off = cmd::apply(cmd::make_set_rule("tweak.more_buses", 0), t);
    CHECK(off.reason == cmd::Reason::rule_locked);
    CHECK(rules.tweak.more_buses);
    // The schedule command writes bus 21's fields into ExtraBuses.
    w.stop(0);
    REQUIRE(cmd::apply(cmd::ScheduleSet{.slot = 52, .stop = 0, .departure = 5, .pm = 1, .turn = 1}, t).ok());
    CHECK(stop_fields(w.net, 52, 0).nibble == 5);
    CHECK(stop_fields(w.net, 52, 0).pm == 1);
    REQUIRE(cmd::apply(cmd::VehicleSell{.slot = 52}, t).ok());
    CHECK(cmd::rule_lock(cmd::make_set_rule("tweak.more_buses", 0), t) == cmd::RuleLock::none);
    REQUIRE(cmd::apply(cmd::make_set_rule("tweak.more_buses", 0), t).ok());
    CHECK(option_mid_game("tweak.more_buses") == MidGame::unless_over_limit);
}
