// The schedule window's stop list and edits (transport.md 4.10) on the synthetic line: route trace, actions and
// times, VERLÄNGERN rows, LÖSCHEN through the router, renaming, and the schedule_stop / *_rename commands. The
// byte-exact comparison with the original runs in the local oracle (local/tmp/sched/cmp_sched.py, 1,160 cases).
#include <catch2/catch_test_macros.hpp>

#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/transport/schedule.hpp"
#include "transport_test_util.hpp"

namespace {

using namespace oa4::sim;
using namespace oa4::sim::test;
namespace tr = oa4::sim::transport;

// Station 0 with its platform at c[2], station 1 at c[9]; a one-car train at c[5] heading for station 1.
struct Shuttle : Line {
    Shuttle() {
        station(0, 1);
        station(1, 8);
        vehicle(0, kTrainModel, {5});
    }
    [[nodiscard]] tr::StopList list() const { return tr::stop_list(net, 0, state.hour, state.sub_tick); }
    cmd::Result run(const cmd::Command& command) {
        RuleOptions rules;
        return cmd::apply(command, {.state = &state, .rules = &rules, .net = &net}, false);
    }
};

std::vector<int> stations_of(const tr::StopList& l) {
    std::vector<int> out;
    for (const tr::StopRow& r : l.rows) {
        if (!r.empty()) {
            out.push_back(r.station);
        }
    }
    return out;
}

}  // namespace

TEST_CASE("stop list: the trace drives the train to both ends of the line", "[sim][transport][schedule]") {
    Shuttle s;
    const tr::StopList l = s.list();
    REQUIRE(l.result == 0);
    CHECK(l.error == 0);
    // First stop station 1 (reached heading 5, leaving reversed), then station 0, then station 1 again: the trace
    // ends when it is back at its first stop with the same platform and direction.
    CHECK(stations_of(l) == std::vector<int>{1, 0, 1});
    CHECK(l.count == 3);
    CHECK(l.rows[0].flags == tr::kRowHour);  // default nibble 14: one-hour stop
    CHECK(l.rows[0].departure == (l.rows[0].hour + 1) % 24);
    CHECK(l.rows[0].platform == 0);
    // The trace does not change the vehicle.
    CHECK(s.net.vehicles[0].cars[0].x == s.c[5].x);
    CHECK(s.net.vehicles[0].countdown == 0);
}

TEST_CASE("stop list: refusals for an empty slot and a vehicle off the map", "[sim][transport][schedule]") {
    Shuttle s;
    CHECK(tr::stop_list(s.net, 1, 10, 0).result == -2);
    CHECK(tr::stop_list(s.net, 1, 10, 0).error == 6);
    s.net.vehicles[0].flags = 0;
    const tr::StopList l = s.list();
    CHECK(l.result == -2);
    CHECK(l.error == 7);
    // A train that never reaches a station: the trace sees it return to its start without a stop.
    Shuttle none;
    none.net.stations.set_byte(0, tr::kStopX, 0);
    CHECK(none.list().result == -1);
}

TEST_CASE("schedule_stop: actions and times write the station's schedule bits", "[sim][transport][schedule]") {
    Shuttle s;
    // DURCH on row 0 (station 1): nibble 15, TURN 0.
    REQUIRE(s.run(cmd::ScheduleStop{.slot = 0, .edit = 0, .row = 0, .value = 0}).ok());
    CHECK((s.net.stations.byte(1, tr::kStopNibbles) & 0x0F) == 15);
    // UMKEHR on row 0 after DURCH: the row becomes a one-hour stop with TURN (36bd:301a, 318a index 6).
    REQUIRE(s.run(cmd::ScheduleStop{.slot = 0, .edit = 0, .row = 0, .value = 2}).ok());
    CHECK((s.net.stations.byte(1, tr::kStopNibbles) & 0x0F) == 14);
    CHECK((s.net.stations.byte(1, tr::kStopTurn) & 1) == 1);
    // SETZEN 17:00 on row 1 (station 0): nibble 5, PM 1, TURN unchanged.
    const int row1 = s.list().rows[1].station;
    REQUIRE(row1 == 0);
    REQUIRE(s.run(cmd::ScheduleStop{.slot = 0, .edit = 1, .row = 1, .value = 17}).ok());
    CHECK((s.net.stations.byte(0, tr::kStopNibbles) & 0x0F) == 5);
    CHECK((s.net.stations.byte(0, tr::kStopPm) & 1) == 1);
    const tr::StopList l = s.list();
    CHECK((l.rows[1].flags & tr::kRowTimed) != 0);
    CHECK(l.rows[1].departure == 17);
    // AB on row 1: the list starts at station 0 (AT 0x26 / 0x25).
    REQUIRE(s.run(cmd::ScheduleStop{.slot = 0, .edit = 0, .row = 1, .value = 3}).ok());
    CHECK(s.net.vehicles[0].diagram_id == 0);
    const tr::StopList ab = s.list();
    CHECK(ab.rows[0].station == 0);
    CHECK((ab.rows[0].flags & tr::kRowStart) != 0);
    // An empty row does nothing.
    CHECK(s.run(cmd::ScheduleStop{.slot = 0, .edit = 0, .row = 20, .value = 1}).reason == cmd::Reason::no_effect);
    CHECK(s.run(cmd::ScheduleStop{.slot = 0, .edit = 7}).reason == cmd::Reason::invalid_argument);
    CHECK(s.run(cmd::ScheduleStop{.slot = 3}).reason == cmd::Reason::slot_empty);
}

TEST_CASE("schedule_stop: ALLE SET from the first visible row", "[sim][transport][schedule]") {
    Shuttle s;
    REQUIRE(s.run(cmd::ScheduleStop{.slot = 0, .edit = 2, .row = 1, .value = 8}).ok());
    CHECK((s.net.stations.byte(1, tr::kStopNibbles) & 0x0F) == 8);  // row 2 is station 1 again
    CHECK((s.net.stations.byte(0, tr::kStopNibbles) & 0x0F) == 8);
    CHECK((s.net.stations.byte(0, tr::kStopPm) & 1) == 0);
}

TEST_CASE("stop list: VERLAENGERN inserts an empty row that keeps the displaced row's bytes",
          "[sim][transport][schedule]") {
    Shuttle s;
    tr::StopList l = s.list();
    const tr::StopRow before = l.rows[1];
    REQUIRE(tr::stop_list_extend(l, 1));
    CHECK(l.rows[1].empty());
    CHECK(l.rows[1].dir == before.dir);
    CHECK(l.rows[2] == before);
    CHECK_FALSE(tr::stop_list_extend(l, 1));  // the row is empty now
    CHECK(tr::stop_list_last(l) == 8);
    // A station picked for the empty row runs the router; the list is rebuilt from the trace afterwards. Without an
    // AB mark (AT 0x26 = 0xFF) the old station of the empty row "equals" the mark, so the picked station becomes the
    // AB start (quirk of 36bd:2c32).
    const auto extend = static_cast<std::int32_t>(0xFFFFFF01U);
    const cmd::Result r = s.run(cmd::ScheduleStop{.slot = 0, .edit = 6, .row = 1, .value = 0, .extend = extend});
    CHECK(r.ok());
    CHECK(s.net.vehicles[0].diagram_id == 0);
    CHECK(stations_of(s.list()) == std::vector<int>{0, 1, 0});
}

TEST_CASE("schedule_stop: LOESCHEN routes the row that moved up", "[sim][transport][schedule]") {
    Shuttle s;
    REQUIRE(s.run(cmd::ScheduleStop{.slot = 0, .edit = 3, .row = 1}).ok());
    // Row 1 is station 1 again (the repeat at the end of the trace): the router finds it without a junction, so
    // nothing changes and the rebuilt list is the old one (the line has no other way).
    CHECK((s.net.stations.byte(0, tr::kStopNibbles) & 0x0F) == 14);
    const tr::StopList l = s.list();
    CHECK(l.result == 0);
    CHECK(stations_of(l) == std::vector<int>{1, 0, 1});
}

TEST_CASE("vehicle_rename and station_rename write 17 bytes and a zero (quirk: AS 0x21)",
          "[sim][transport][schedule]") {
    Shuttle s;
    s.net.stations.set_byte(1, tr::kStopLastHour, 9);
    REQUIRE(s.run(cmd::StationRename{.bus = 0, .station = 1, .name = cmd::make_name_text("HAUPTBAHNHOF")}).ok());
    CHECK(s.net.stations.byte(1, 0x10) == 'H');
    CHECK(s.net.stations.byte(1, 0x1B) == 'F');
    CHECK(s.net.stations.byte(1, 0x1C) == 0);
    CHECK(s.net.stations.byte(1, tr::kStopLastHour) == 0);
    REQUIRE(s.run(cmd::VehicleRename{.slot = 0, .name = cmd::make_name_text("ABCDEFGHIJKLMNOPQRS")}).ok());
    CHECK(s.net.vehicles[0].name[16] == 'Q');
    CHECK(s.net.vehicles[0].name[17] == 0);
    CHECK(cmd::name_text(cmd::make_name_text("ABCDEFGHIJKLMNOPQRS")) == "ABCDEFGHIJKLMNOPQ");
    CHECK(s.run(cmd::StationRename{.bus = 0, .station = 5, .name = cmd::make_name_text("X")}).reason ==
          cmd::Reason::invalid_argument);
    CHECK(s.run(cmd::VehicleRename{.slot = 0, .name = cmd::make_name_text("")}).reason ==
          cmd::Reason::invalid_argument);
    CHECK(s.run(cmd::VehicleRename{.slot = 0, .name = cmd::make_name_text("a\x01")}).reason ==
          cmd::Reason::invalid_argument);
}
