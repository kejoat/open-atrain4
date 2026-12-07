// Per-stop freight settings (remake, issue #200, tweak.freight_stop_control, transport.md 4.6a) on the synthetic line
// of transport_test_util.hpp: load / unload per setting, top-up, revenue from the pick-up place, passenger trains,
// portals, the freight_stop command, record moves, the sidecar object and a replay across a save and a load.
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "build_test_util.hpp"
#include "oa4/save/command_json.hpp"
#include "oa4/save/sidecar.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/transport_world.hpp"
#include "transport_test_util.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::Line;

namespace {

constexpr std::uint8_t kNoLoad = FreightStops::kNoLoad;
constexpr std::uint8_t kNoUnload = FreightStops::kNoUnload;
constexpr std::uint8_t kOneUnit = 0xFB;  // material sprite 0xFF - (5 - units): 1..4 units = 0xFB..0xFE

std::int32_t income(const GameState& s) {
    return s.income[static_cast<std::size_t>(Category::trains)][0][0];
}
std::int32_t expense(const GameState& s) {
    return s.expense[static_cast<std::size_t>(Category::trains)][0][0];
}

// The line of "freight trains deliver and take material": station 0 at c1 (6 platform cells), its yard on c1.
struct FreightLine : Line {
    explicit FreightLine(bool on) {
        station(0, 1, 0x75, 0x1D);
        net.map.mb[static_cast<std::size_t>(c[1].y) * 128 + static_cast<std::size_t>(c[1].x)] = 1;
        net.map.db[1 * 16 + 3] = 1;
        net.map.recount();
        net.rules.tweak.freight_stop_control = on;
    }
    // A freight train of 4 cars (3 units) one step before station 0, last stop 8 cells away (f = 6).
    Vehicle& arrive(std::uint8_t load, std::uint8_t blocked) {
        Vehicle& v = vehicle(0, test::kFreightModel, {5, 4, 3, 2});
        v.load = load;
        v.last_x = static_cast<std::uint8_t>(c[1].x + 8);
        v.last_y = static_cast<std::uint8_t>(c[1].y);
        net.freight.blocked[0][0] = blocked;
        const auto before = net.counters.arrivals;
        step();
        REQUIRE(net.counters.arrivals == before + 1);
        return v;
    }
    [[nodiscard]] std::uint8_t yard() const { return net.map.track_sprite(c[1].x, c[1].y, 3); }
};

}  // namespace

TEST_CASE("freight stops: switch off keeps the original rule whatever is stored", "[transport][freight200]") {
    FreightLine l(false);
    Vehicle& v = l.arrive(3, kNoLoad | kNoUnload);
    CHECK(v.load == 0);  // delivered anyway
    CHECK(l.yard() == 0xFD);
    CHECK(income(l.state) == 15);  // f 6 from the last stop (transport_movement_test)
    l.net.freight.origin[0] = {.x = 0, .y = 0, .set = true};
    l.arrive(0, kNoLoad | kNoUnload);
    CHECK(v.load == 3);                                           // picked up anyway
    CHECK_FALSE(l.net.freight.origin[0].set);                     // and no pick-up place kept while off
    CHECK(l.net.freight.blocked[0][0] == (kNoLoad | kNoUnload));  // stored, not used
}

TEST_CASE("freight stops: load-only, unload-only and no-freight stops", "[transport][freight200]") {
    FreightLine l(true);
    // Load only, full train: nothing to top up, nothing delivered.
    Vehicle& v = l.arrive(3, kNoUnload);
    CHECK(v.load == 3);
    CHECK(l.yard() == kNoSprite);
    CHECK(income(l.state) == 0);
    // Both (the default): the original's rule, deliver.
    l.arrive(3, 0);
    CHECK(v.load == 0);
    CHECK(l.yard() == 0xFD);
    CHECK(income(l.state) == 15);
    // Unload only, empty train: stays empty, the material stays.
    l.arrive(0, kNoLoad);
    CHECK(v.load == 0);
    CHECK(l.yard() == 0xFD);
    // Neither: a partly loaded train keeps its load.
    l.arrive(2, kNoLoad | kNoUnload);
    CHECK(v.load == 2);
    CHECK(l.yard() == 0xFD);
    CHECK(income(l.state) == 15);
    // Load only, partly loaded: tops up to n - 1 = 3 (2 units, charge (2 x 2) / 4 = 1), the pick-up place is kept.
    l.net.freight.origin[0] = {};
    const std::int32_t cost = expense(l.state);
    l.arrive(1, kNoUnload);
    CHECK(v.load == 3);
    CHECK(l.yard() == kOneUnit);
    CHECK(expense(l.state) == cost + 1);
    CHECK(l.net.freight.origin[0] == FreightStops::Origin{.x = static_cast<std::uint8_t>(l.c[1].x),
                                                          .y = static_cast<std::uint8_t>(l.c[1].y),
                                                          .set = true});
    // Default stop, partly loaded: the original delivers (never both at one stop).
    l.arrive(2, 0);
    CHECK(v.load == 0);
    CHECK_FALSE(l.net.freight.origin[0].set);  // empty again: no pick-up place
}

TEST_CASE("freight stops: no material in range and a full train without an unload stop", "[transport][freight200]") {
    FreightLine l(true);
    // A load stop without material: the train stays empty, no charge, no pick-up place.
    Vehicle& v = l.arrive(0, kNoUnload);
    CHECK(v.load == 0);
    CHECK(expense(l.state) == 0);
    CHECK_FALSE(l.net.freight.origin[0].set);
    // A full train whose stops may not unload runs full: no delivery, no revenue, round after round.
    for (int round = 0; round < 3; ++round) {
        l.arrive(3, kNoUnload);
        CHECK(v.load == 3);
    }
    CHECK(income(l.state) == 0);
    CHECK(l.net.stations.stat(0, kStatFreight) == 0);
}

TEST_CASE("freight stops: the delivery is paid from the pick-up place", "[transport][freight200]") {
    FreightLine l(true);
    // Picked up 40 cells away: d = 10, f = 110 / 5 = 22 instead of f 6 from the last stop.
    l.net.freight.origin[0] = {
        .x = static_cast<std::uint8_t>(l.c[1].x + 40), .y = static_cast<std::uint8_t>(l.c[1].y), .set = true};
    Vehicle& v = l.arrive(3, 0);
    CHECK(v.load == 0);
    // u16(500 x 3) x 22 = 33,000; / 150 = 220; >> 2 = 55
    CHECK(income(l.state) == 55);
    CHECK_FALSE(l.net.freight.origin[0].set);
    // A pick-up here (the yard's 3 units) and a delivery here again: distance 0 earns nothing (f = 1 / 5 = 0).
    l.arrive(0, 0);
    REQUIRE(v.load == 3);
    CHECK(l.net.freight.origin[0].set);
    l.arrive(3, 0);
    CHECK(v.load == 0);
    CHECK(income(l.state) == 55);
    // Without a pick-up place (loaded while the switch was off): the last stop counts (f 6), as in the original.
    l.arrive(0, 0);
    REQUIRE(v.load == 3);
    l.net.freight.origin[0] = {};
    l.arrive(3, 0);
    CHECK(income(l.state) == 55 + 15);
}

TEST_CASE("freight stops: passenger trains are not affected", "[transport][freight200]") {
    const auto run = [](bool on) {
        Line l;
        l.station(0, 1, 0x75, 0x1D);
        l.net.rules.tweak.freight_stop_control = on;
        l.net.freight.blocked[0][0] = kNoLoad | kNoUnload;
        Vehicle& v = l.vehicle(0, test::kTrainModel, {5, 4, 3, 2});
        v.load = 10;
        v.last_x = static_cast<std::uint8_t>(l.c[1].x + 8);
        v.last_y = static_cast<std::uint8_t>(l.c[1].y);
        for (int i = 0; i < 8; ++i) {
            l.step();
        }
        REQUIRE(l.net.counters.arrivals >= 1);
        return std::vector<std::int64_t>{income(l.state), v.load, l.net.stations.stat(0, kStatPassengers),
                                         static_cast<std::int64_t>(l.net.counters.boardings)};
    };
    CHECK(run(true) == run(false));
}

TEST_CASE("freight stops: a portal's material counts from the portal", "[transport][freight200]") {
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.tweak.freight_stop_control = on;
        l.lay(10, test::kPortalPiece);
        Vehicle& v = l.vehicle(0, test::kFreightModel, {9, 8});
        for (int i = 0; i < 3; ++i) {
            l.step();
        }
        REQUIRE(l.net.counters.portal_arrivals == 1);
        CHECK(v.load == 1);  // empty in, n - 1 out: unchanged by the switch
        const FreightStops::Origin o = l.net.freight.origin[0];
        CHECK(o.set == on);
        if (on) {
            CHECK(o.x == l.c[10].x);
            CHECK(o.y == l.c[10].y);
        }
    }
}

TEST_CASE("freight stops: the freight_stop command", "[transport][freight200][cmd]") {
    FreightLine l(false);
    l.station(1, 8);
    cmd::Target t{.state = &l.state, .rules = &l.net.rules, .net = &l.net};
    const auto run = [&t](cmd::FreightStop c) { return cmd::apply(cmd::Command{c}, t).reason; };
    l.vehicle(0, test::kFreightModel, {5, 4});
    l.vehicle(1, test::kTrainModel, {7, 6});
    const cmd::FreightStop load_only{.slot = 0, .stop = 1, .load = 1, .unload = 0};
    CHECK(run(load_only) == cmd::Reason::unavailable);  // switch off (always in Classic)
    l.net.rules.tweak.freight_stop_control = true;
    CHECK(run({.slot = 30, .stop = 1}) == cmd::Reason::invalid_argument);  // buses carry no freight
    CHECK(run({.slot = 0, .stop = 60}) == cmd::Reason::invalid_argument);
    CHECK(run({.slot = 0, .stop = 1, .load = 2}) == cmd::Reason::invalid_argument);
    CHECK(run({.slot = 0, .stop = 5}) == cmd::Reason::invalid_argument);  // no station there
    CHECK(run({.slot = 2, .stop = 1}) == cmd::Reason::slot_empty);
    CHECK(run({.slot = 1, .stop = 1}) == cmd::Reason::invalid_argument);  // a passenger train
    CHECK(run({.slot = 0, .stop = 1}) == cmd::Reason::no_effect);         // already the automatic rule
    CHECK(cmd::validate(cmd::Command{load_only}, t).ok());
    CHECK(l.net.freight.blocked[0][1] == 0);  // validate changes nothing
    CHECK(run(load_only) == cmd::Reason::none);
    CHECK(l.net.freight.blocked[0][1] == kNoUnload);
    CHECK(run({.slot = 0, .stop = 1, .load = 0, .unload = 0}) == cmd::Reason::none);
    CHECK(l.net.freight.blocked[0][1] == (kNoLoad | kNoUnload));
    CHECK(cmd::to_string(cmd::Command{load_only}) == "freight_stop slot=0 stop=1 load=1 unload=0");
}

TEST_CASE("freight stops: settings follow their records and reset with the train", "[transport][freight200]") {
    FreightStops f;
    CHECK(f.empty());
    f.blocked[3][5] = kNoLoad;
    f.blocked[3][6] = kNoUnload;
    f.blocked[3][59] = kNoLoad;
    f.origin[3] = {.x = 1, .y = 2, .set = true};
    CHECK_FALSE(f.empty());
    f.station_deleted(5);  // record 6 becomes 5
    CHECK(f.blocked[3][5] == kNoUnload);
    CHECK(f.blocked[3][58] == kNoLoad);
    CHECK(f.blocked[3][59] == 0);
    f.station_created(5);
    CHECK(f.blocked[3][5] == 0);
    f.clear_slot(3);
    CHECK(f.empty());

    // A train bought into a slot starts with the automatic rule.
    Line l;
    l.net.freight.blocked[4][0] = kNoLoad;
    l.state.cash = 100'000'000;
    REQUIRE(buy_train(l.net, l.state, 4, test::kFreightModel, 3).ok());
    CHECK(l.net.freight.empty());
}

TEST_CASE("freight stops: the sidecar object round trip and bad entries", "[transport][freight200][save]") {
    FreightStops f;
    CHECK(oa4::save::freight_stops_to_json(f).kind() == oa4::save::Json::Kind::null);
    f.blocked[0][1] = kNoUnload;
    f.blocked[29][59] = kNoLoad | kNoUnload;
    f.origin[7] = {.x = 127, .y = 3, .set = true};
    const oa4::save::Json json = oa4::save::freight_stops_to_json(f);
    FreightStops back;
    back.blocked[2][2] = kNoLoad;  // replaced, not merged
    CHECK(oa4::save::apply_freight_stops(oa4::save::Json::parse(json.dump()), back) == 3);
    CHECK(back == f);
    std::vector<std::string> problems;
    const auto bad = oa4::save::Json::parse(
        R"({"stops": [[30, 1, 1], [0, 60, 1], [0, 1, 4], [0, 1], "x", [1, 2, 3]], "origins": [[0, 128, 0], [2, 5, 6]]})");
    CHECK(oa4::save::apply_freight_stops(bad, back, &problems) == 2);
    CHECK(problems.size() == 6);
    CHECK(back.blocked[1][2] == 3);
    CHECK(back.origin[2] == FreightStops::Origin{.x = 5, .y = 6, .set = true});
}

namespace {

// The line of the schedule window tests with a freight train (2 cars, 1 unit on board) between its two stations.
const GameState& freight_shuttle(test::BuildWorld& w) {
    const Cell start{.x = 40, .y = 40};
    w.lay(start, 5, 10, 0x41);
    const std::array<Cell, 2> anchors{w.step(start, 1), w.step(start, 5, 8)};
    for (std::size_t i = 0; i < anchors.size(); ++i) {
        w.net.stations.set_byte(i, kStopX, static_cast<std::uint8_t>(anchors[i].x));
        w.net.stations.set_byte(i, kStopY, static_cast<std::uint8_t>(anchors[i].y));
        w.net.stations.set_byte(i, kStopLevel, 3);
        w.net.stations.set_byte(i, kStopKind, 5);
        w.net.stations.set_byte(i, kStationTrack, 0x01);
        for (std::size_t k = kStopNibbles; k < kStopNibbles + 16; ++k) {
            w.net.stations.set_byte(i, k, 0xEE);
        }
    }
    w.state.cash = 100'000'000;
    REQUIRE(buy_train(w.net, w.state, 0, test::kFreightModel, 2).ok());
    Vehicle& v = w.net.vehicles[0];
    const Cell head = w.step(start, 5, 5);
    v.flags = static_cast<std::uint8_t>(v.flags | kFlagOnMap);
    v.cars[0] = {.x = static_cast<std::uint8_t>(head.x), .y = static_cast<std::uint8_t>(head.y), .level = 3};
    v.cars[1] = v.cars[0];
    v.dirs.fill(5);
    v.state = 2;
    v.load = 1;
    return w.state;
}

// A Simulation of the shuttle for the replay test. `saved`: the game saved by that run now and loaded again (the
// network as written, the freight settings through the sidecar's JSON).
struct FreightRun {
    test::BuildWorld w;
    TransportWorld world{w.net};
    Simulation sim;
    explicit FreightRun(FreightRun* saved = nullptr)
        : sim{saved != nullptr ? saved->sim.state() : freight_shuttle(w), world,
              saved != nullptr ? saved->sim.rng() : Rng{}, saved != nullptr ? saved->sim.rules() : w.rules} {
        sim.set_modern_construction(true);
        if (saved != nullptr) {
            w.net = saved->w.net;
            w.net.freight = {};
            REQUIRE(oa4::save::apply_freight_stops(
                        oa4::save::Json::parse(oa4::save::freight_stops_to_json(saved->w.net.freight).dump()),
                        w.net.freight) > 0);
            w.c = saved->w.c;
            w.c.net = &w.net;
        }
        sim.attach(&w.net, &w.c);
        w.c.rng = &sim.rng();
    }
    [[nodiscard]] std::string fingerprint() {
        w.state = sim.state();
        std::string out = oa4::save::freight_stops_to_json(w.net.freight).dump(false);
        for (const std::uint8_t b : w.snapshot()) {
            out.push_back(static_cast<char>(b));
        }
        out += std::to_string(sim.rng().state());
        return out;
    }
};

std::vector<cmd::Issued> freight_scenario() {
    return {{.tick = 0, .command = cmd::make_set_rule("tweak.freight_stop_control", 1)},
            {.tick = 2, .command = cmd::FreightStop{.slot = 0, .stop = 1, .load = 0, .unload = 1}},
            {.tick = 700, .command = cmd::FreightStop{.slot = 0, .stop = 0, .load = 1, .unload = 0}},
            {.tick = 1'500, .command = cmd::FreightStop{.slot = 0, .stop = 1, .load = 1, .unload = 1}}};
}

}  // namespace

TEST_CASE("freight stops: the commands replay bit-exactly, also after a save and a load", "[sim][cmd][freight200]") {
    constexpr std::uint64_t kTicks = 2'500;
    constexpr std::uint64_t kSaveAt = 1'100;
    FreightRun a;
    for (const cmd::Issued& i : freight_scenario()) {
        REQUIRE(a.sim.schedule(i));
    }
    (void)a.sim.run_ticks(kSaveAt);
    CHECK(a.w.net.freight.blocked[0][1] == kNoLoad);
    CHECK(a.w.net.freight.blocked[0][0] == kNoUnload);
    FreightRun loaded(&a);
    (void)a.sim.run_ticks(kTicks - kSaveAt);
    CHECK(a.w.net.counters.arrivals > 0);  // the shuttle really stops at the stations
    for (const Simulation::Executed& e : a.sim.take_results()) {
        CHECK(e.result.ok());
    }
    const std::string expect = a.fingerprint();

    FreightRun b;
    for (const cmd::Issued& i : oa4::save::parse_commands(oa4::save::commands_to_json(a.sim.journal()).dump())) {
        REQUIRE(b.sim.schedule(i));
    }
    (void)b.sim.run_ticks(kTicks);
    CHECK(b.fingerprint() == expect);

    for (const cmd::Issued& i : a.sim.journal()) {
        if (i.tick >= kSaveAt) {
            REQUIRE(loaded.sim.schedule({.tick = i.tick - kSaveAt, .free = i.free, .command = i.command}));
        }
    }
    (void)loaded.sim.run_ticks(kTicks - kSaveAt);
    CHECK(loaded.fingerprint() == expect);
}
