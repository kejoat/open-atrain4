// Vehicles and schedules in the map editor (roadmap M9.8): the game's vehicle and schedule commands in free mode
// (nothing booked, one undo step each), the editor-only names and junction choices, round trips through a saved
// folder, the byte layout of an exported MAPnn folder (AT / AS / SB / AP / PB as the original reads them), the
// validator rules of map-editor.md 4.8 and a remake run of the placed vehicles. Synthetic tables
// (tests/sim/build_test_util.hpp).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/export.hpp"
#include "oa4/editor/scenario.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/editor/vehicle_tools.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/transport_world.hpp"

using namespace oa4::editor;
namespace fs = std::filesystem;
namespace sc = oa4::sim::cmd;
namespace tr = oa4::sim::transport;
using oa4::save::SaveFile;

namespace {

constexpr std::int32_t kTrain = 18;    // passenger train (transport.md 2.3 example)
constexpr std::int32_t kFreight = 33;  // freight train
constexpr std::int32_t kBus = 43;

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

MapCell step(const Document& doc, MapCell c, int d, int n = 1) {
    for (int k = 0; k < n; ++k) {
        const tr::Cell p = tr::neighbour(doc.network().tables, c.x, c.y, d);
        c = {p.x, p.y};
    }
    return c;
}

fs::path temp_dir(const std::string& name) {
    const fs::path dir = oa4::test::unique_root("oa4-vehicle-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::vector<std::uint8_t> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    const std::string t = s.str();
    return {t.begin(), t.end()};
}

void write_file(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::unique_ptr<Document> reopen(const fs::path& dir) {
    oa4::save::IoReport report;
    auto doc = Document::open(dir, test_tables(), report);
    REQUIRE(doc != nullptr);
    return doc;
}

std::size_t count(const std::vector<Finding>& v, std::string_view id) {
    return static_cast<std::size_t>(std::ranges::count(v, id, &Finding::rule));
}

Result run(Document& doc, const sc::Command& c) {
    return doc.execute(SimCommand{c});
}

// A small network: a rail line of 13 cells along direction 5 with station 0 (type 1) on it, and a road along 3 with
// bus stop 0 (type 3) on it, both built with the game's tools.
struct Lines {
    std::unique_ptr<Document> doc = Document::create_blank(test_tables(), 3, "LINES");
    MapCell row{};   // first cell of the rail line
    MapCell road{};  // first cell of the road
    Lines() {
        const auto& tables = doc->network().tables;
        const MapCell cursor{40, 40};
        row = step(*doc, cursor, 7);
        REQUIRE(run(*doc, track_drag_command(tables, tr::TrackTool::rail, false, row, step(*doc, row, 5, 12), 3)).ok());
        REQUIRE(run(*doc, station_command(false, 1, false, cursor, 3)).ok());
        REQUIRE(doc->network().stations.active(0));
        road = {60, 70};
        REQUIRE(
            run(*doc, track_drag_command(tables, tr::TrackTool::road, false, road, step(*doc, road, 3, 8), 3)).ok());
        REQUIRE(run(*doc, station_command(true, 3, false, step(*doc, step(*doc, road, 3, 2), 1), 3)).ok());
        REQUIRE(doc->network().bus_stops.active(0));
    }
    [[nodiscard]] MapCell train_cell() const { return step(*doc, row, 5, 9); }
    [[nodiscard]] MapCell bus_cell() const { return step(*doc, road, 3, 6); }
};

// Buys and places train 0 (3 cars) and bus 31 with names, a schedule, a month mask and junction choices.
void furnish(Lines& n) {
    Document& doc = *n.doc;
    REQUIRE(run(doc, sc::VehicleBuy{.slot = 0, .model = kTrain, .cars = 3}).ok());
    REQUIRE(doc.execute(SetVehicleName{.slot = 0, .name = "Nord-Süd"}).ok());
    REQUIRE(run(doc, place_command(0, n.train_cell(), 3)).ok());
    REQUIRE(run(doc, sc::VehicleBuy{.slot = 31, .model = kBus, .cars = 1}).ok());
    REQUIRE(run(doc, place_command(31, n.bus_cell(), 3)).ok());
    REQUIRE(run(doc, sc::ScheduleSet{.slot = 0, .stop = 0, .departure = 9, .pm = 1, .turn = 0}).ok());
    REQUIRE(run(doc, sc::ScheduleSet{.slot = 31, .stop = 0, .departure = 15, .pm = 0, .turn = 1}).ok());
    REQUIRE(run(doc, sc::ScheduleMonths{.slot = 0, .mask = 0x0801}).ok());
    // A switch and a road junction (format tier: raw pieces with their records), then the choices.
    REQUIRE(doc.execute(SetTrackPiece{.x = 90, .y = 20, .level = 3, .sprite = 0x50}).ok());
    REQUIRE(doc.execute(SetTrackPiece{.x = 92, .y = 30, .level = 3, .sprite = 0x8E}).ok());
    REQUIRE(doc.execute(SetJunctionChoice{.x = 90, .y = 20, .level = 3, .slot = 0, .field = 0, .value = 1}).ok());
    REQUIRE(doc.execute(SetJunctionChoice{.x = 92, .y = 30, .level = 3, .slot = 31, .field = 2, .value = 2}).ok());
}

}  // namespace

TEST_CASE("vehicles: buy, name, place, reverse, remove and sell are the game's commands, free and one step each",
          "[editor][vehicle]") {
    Lines n;
    Document& doc = *n.doc;
    const std::int64_t cash = doc.av().state.cash;
    const auto expense = doc.av().state.expense;
    const std::string base = doc.state_hash();
    const std::size_t steps = doc.history().cursor();

    REQUIRE(run(doc, sc::VehicleBuy{.slot = 0, .model = kTrain, .cars = 3}).ok());
    const tr::Vehicle& v = doc.network().vehicles[0];
    CHECK(v.model == kTrain);
    CHECK(v.cars_n == 3);
    CHECK(v.state == static_cast<std::uint8_t>(tr::VehicleState::bought));
    REQUIRE(doc.execute(SetVehicleName{.slot = 0, .name = "Nord-Süd"}).ok());
    std::string stored;
    for (std::size_t k = 0; k < v.name.size() && v.name[k] != 0; ++k) {
        stored.push_back(static_cast<char>(v.name[k]));
    }
    CHECK(stored == oa4::formats::utf8_to_game_text("Nord-Süd"));
    CHECK(oa4::formats::game_text_to_utf8(stored) == "NORD-SÜD");

    const MapCell click = n.train_cell();
    CHECK(vehicle_level(doc.map(), click, std::nullopt) == 3);
    CHECK(vehicle_level(doc.map(), click, 7) == 7);
    REQUIRE(run(doc, place_command(0, click, 3)).ok());
    CHECK(v.on_map());
    CHECK(v.state != static_cast<std::uint8_t>(tr::VehicleState::bought));
    // The train stands on the three cells around the clicked one, the head entered it with the placement's step.
    CHECK(vehicle_at(doc.network(), click, 3) == 0);
    const auto heads = std::array{v.cars[0], v.cars[2]};
    const auto rev = reverse_command(doc.network(), click, 3);
    REQUIRE(rev.has_value());
    REQUIRE(run(doc, *rev).ok());
    CHECK(v.cars[0] == heads[1]);
    CHECK(v.cars[2] == heads[0]);
    const auto rem = remove_command(doc.network(), click, 3);
    REQUIRE(rem.has_value());
    CHECK(rem->bus_tool == 0);
    CHECK(rem->selected == 0);
    REQUIRE(run(doc, *rem).ok());
    CHECK_FALSE(v.on_map());
    CHECK(v.model == kTrain);  // removal keeps model, cars and name (6.2)
    REQUIRE(run(doc, sc::VehicleSell{.slot = 0}).ok());
    CHECK(v.model == 0);

    // A bus on the road with the bus tool.
    REQUIRE(run(doc, sc::VehicleBuy{.slot = 30, .model = kBus, .cars = 1}).ok());
    REQUIRE(run(doc, place_command(30, n.bus_cell(), 3)).ok());
    const auto bus_rem = remove_command(doc.network(), n.bus_cell(), 3);
    REQUIRE(bus_rem.has_value());
    CHECK(bus_rem->bus_tool == 1);

    // Nothing was booked; every command was one undo step; undo gives back the network without vehicles.
    CHECK(doc.av().state.cash == cash);
    CHECK(doc.av().state.expense == expense);
    CHECK(doc.history().cursor() == steps + 8);
    const std::string done = doc.state_hash();
    while (doc.history().cursor() > steps) {
        REQUIRE(doc.undo());
    }
    CHECK(doc.state_hash() == base);
    while (doc.redo()) {
    }
    CHECK(doc.state_hash() == done);
}

TEST_CASE("vehicles: refusals change nothing; the Super Project slots stay read-only (E10)", "[editor][vehicle]") {
    Lines n;
    Document& doc = *n.doc;
    REQUIRE(run(doc, sc::VehicleBuy{.slot = 1, .model = kTrain, .cars = 2}).ok());
    const std::string hash = doc.state_hash();
    const std::size_t steps = doc.history().cursor();
    const auto refused = [&](const Command& c) {
        INFO(to_string(c));
        const Result r = doc.execute(c);
        CHECK_FALSE(r.ok());
        CHECK_FALSE(r.message.empty());
        CHECK(doc.state_hash() == hash);
        CHECK(doc.history().cursor() == steps);
    };
    refused(SimCommand{sc::VehicleBuy{.slot = 50, .model = 53, .cars = 2}});
    refused(SimCommand{sc::VehicleBuy{.slot = 2, .model = kBus, .cars = 2}});     // a bus model in a train slot
    refused(SimCommand{sc::VehicleBuy{.slot = 2, .model = kTrain, .cars = 1}});   // the train dialog has 2..5 cars
    refused(SimCommand{sc::VehicleBuy{.slot = 1, .model = kTrain, .cars = 2}});   // occupied
    refused(SimCommand{place_command(1, {100, 100}, 3)});                         // no track
    refused(SimCommand{place_command(2, n.train_cell(), 3)});                     // empty slot
    refused(SimCommand{sc::ScheduleSet{.slot = 5, .stop = 0, .departure = 9}});   // no vehicle in slot 5
    refused(SimCommand{sc::ScheduleSet{.slot = 1, .stop = 0, .departure = 12}});  // 12 / 13 have no UI path
    refused(SimCommand{sc::ScheduleMonths{.slot = 50, .mask = 1}});
    refused(SetVehicleName{.slot = 50, .name = "STARLIGHT"});
    refused(SetVehicleName{.slot = 2, .name = "LEER"});                               // empty slot
    refused(SetVehicleName{.slot = 1, .name = "ZU LANGER ZUGNAME 18"});               // 20 characters
    refused(SetVehicleName{.slot = 1, .name = "ZUG €"});                              // not in the font
    refused(SetJunctionChoice{.x = 90, .y = 20, .level = 3, .slot = 1, .value = 1});  // no record there
    REQUIRE(doc.execute(SetTrackPiece{.x = 90, .y = 20, .level = 3, .sprite = 0x50}).ok());
    const std::string with_switch = doc.state_hash();
    const std::size_t steps2 = doc.history().cursor();
    const auto refused2 = [&](const SetJunctionChoice& c) {
        INFO(to_string(Command{c}));
        CHECK_FALSE(doc.execute(c).ok());
        CHECK(doc.state_hash() == with_switch);
        CHECK(doc.history().cursor() == steps2);
    };
    refused2({.x = 90, .y = 20, .level = 3, .slot = 1, .field = 0, .value = 2});  // trains: 0 / 1
    refused2({.x = 90, .y = 20, .level = 3, .slot = 1, .field = 1, .value = 1});  // trains: field 0
    refused2({.x = 90, .y = 20, .level = 3, .slot = 3, .field = 0, .value = 1});  // empty slot
    refused2({.x = 90, .y = 20, .level = 3, .slot = 51, .field = 0, .value = 1});
    refused2({.x = 90, .y = 20, .level = 4, .slot = 1, .field = 0, .value = 1});  // the record is at level 3
    CHECK_FALSE(remove_command(doc.network(), {100, 100}, 3).has_value());
    CHECK_FALSE(reverse_command(doc.network(), {100, 100}, 3).has_value());
    CHECK(model_range(0) == std::array<std::int32_t, 2>{1, 42});
    CHECK(model_range(49) == std::array<std::int32_t, 2>{43, 52});
    CHECK(model_range(50) == std::array<std::int32_t, 2>{0, 0});
}

TEST_CASE("schedules: departure nibbles, PM / TURN bits and the month mask in AS / SB / AT", "[editor][vehicle]") {
    Lines n;
    furnish(n);
    const tr::Network& net = n.doc->network();
    CHECK(schedule_entry(net, 0, 0) == ScheduleEntry{.departure = 9, .pm = true, .turn = false});
    CHECK(net.stations.byte(0, tr::kStopNibbles) == 0xE9);  // slot 0: low nibble; slot 1 keeps the default 14
    CHECK(net.stations.byte(0, tr::kStopPm) == 0x01);
    CHECK(schedule_entry(net, 31, 0) == ScheduleEntry{.departure = 15, .pm = false, .turn = true});
    CHECK(net.bus_stops.byte(0, tr::kStopNibbles) == 0xFE);  // bus index 1: high nibble
    CHECK(net.bus_stops.byte(0, tr::kStopTurn) == 0x02);
    CHECK(net.vehicles[0].month_mask == 0x0801);
    // Slots without a vehicle keep the default nibble (14).
    CHECK(schedule_entry(net, 5, 0).departure == 14);

    // The schedule window's edits run the game's stop list and router: the editor gives the same result and bytes as
    // the game's command on a copy.
    for (int edit = 0; edit <= 6; ++edit) {
        const sc::Command c = sc::ScheduleStop{.slot = 0, .edit = edit, .row = 0, .value = edit == 1 ? 15 : 0};
        INFO(sc::to_string(c));
        tr::Network copy = n.doc->network();
        oa4::sim::GameState state = n.doc->av().state;
        oa4::sim::RuleOptions rules;
        const sc::Result game =
            sc::apply(c, {.state = &state, .rules = &rules, .net = &copy, .city = nullptr, .controls = nullptr}, true);
        const Result e = n.doc->execute(SimCommand{c});
        CHECK(e.sim.reason == game.reason);
        CHECK(std::ranges::equal(n.doc->network().stations.raw(), copy.stations.raw()));
        CHECK(n.doc->network().ap == copy.ap);
        CHECK(n.doc->network().vehicles == copy.vehicles);
    }
}

TEST_CASE("junction choices: AP bits and PB fields per slot, read like the vehicles read them", "[editor][vehicle]") {
    Lines n;
    furnish(n);
    Document& doc = *n.doc;
    const tr::Network& net = doc.network();
    CHECK(net.ap[0] == 90);
    CHECK(net.ap[3] == 0x01);                      // slot 0: bit 0 of byte 3
    CHECK(tr::ap_choice(net, 90, 20, 3, 0) == 1);  // the follower's reader agrees
    CHECK(net.pb[3 + 1] == 0x20);                  // slot 31: byte 3 + 1, field 2 = bits 4-5
    const auto rows = junction_choices(net, 0);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].cell == MapCell{90, 20});
    CHECK(rows[0].piece == 0x50);
    CHECK(rows[0].values[0] == 1);
    const auto bus_rows = junction_choices(net, 31);
    REQUIRE(bus_rows.size() == 1);
    CHECK(bus_rows[0].values == std::array<std::int32_t, 4>{0, 0, 2, 0});
    // A train in slot 9 uses bit 1 of byte 4.
    REQUIRE(run(doc, sc::VehicleBuy{.slot = 9, .model = kFreight, .cars = 2}).ok());
    REQUIRE(doc.execute(SetJunctionChoice{.x = 90, .y = 20, .level = 3, .slot = 9, .field = 0, .value = 1}).ok());
    CHECK(net.ap[4] == 0x02);
    REQUIRE(doc.execute(SetJunctionChoice{.x = 90, .y = 20, .level = 3, .slot = 9, .field = 0, .value = 0}).ok());
    CHECK(net.ap[4] == 0x00);
    // The commands replay from the journal form.
    for (const Command& c : {Command{SetJunctionChoice{.x = 1, .y = 2, .level = 3, .slot = 4, .field = 1, .value = 1}},
                             Command{SetVehicleName{.slot = 7, .name = "Güterzug 1"}}}) {
        std::string error;
        const auto back = from_json(to_json(c), error);
        REQUIRE(back.has_value());
        CHECK(to_string(*back) == to_string(c));
    }
}

TEST_CASE("buses 21..30 (slots 52..61): the editor buys, names, places, schedules and routes them (#382)",
          "[editor][vehicle][more_buses]") {
    Lines n;
    Document& doc = *n.doc;
    const tr::Network& net = doc.network();
    CHECK(editable_slot(52));
    CHECK(editable_slot(61));
    CHECK_FALSE(editable_slot(62));
    CHECK_FALSE(editable_slot(51));
    CHECK(bus_slot(61));
    CHECK(model_range(52) == std::array<std::int32_t, 2>{43, 52});
    REQUIRE(run(doc, sc::VehicleBuy{.slot = 52, .model = kBus, .cars = 1}).ok());
    REQUIRE(run(doc, sc::VehicleBuy{.slot = 61, .model = kBus, .cars = 1}).ok());
    REQUIRE(doc.execute(SetVehicleName{.slot = 61, .name = "Bus 30"}).ok());
    CHECK_FALSE(doc.execute(SetVehicleName{.slot = 53, .name = "LEER"}).ok());  // empty slot
    REQUIRE(run(doc, place_command(52, n.bus_cell(), 3)).ok());
    CHECK(vehicle_at(net, n.bus_cell(), 3) == std::optional<std::int32_t>{52});
    // The schedule bits live in ExtraBuses; bus 1 (slot 30) and bus 20 stay untouched.
    REQUIRE(run(doc, sc::ScheduleSet{.slot = 52, .stop = 0, .departure = 9, .pm = 1, .turn = 1}).ok());
    CHECK(schedule_entry(net, 52, 0) == ScheduleEntry{.departure = 9, .pm = true, .turn = true});
    CHECK(net.extra_buses.nibble[0][0] == 9);
    CHECK(schedule_entry(net, 61, 0).departure == 14);
    CHECK(schedule_entry(net, 30, 0).departure == 14);
    CHECK(net.bus_stops.byte(0, tr::kStopNibbles) == 0xEE);
    // The junction choice goes to ExtraBuses, not into the PB record.
    REQUIRE(doc.execute(SetTrackPiece{.x = 92, .y = 30, .level = 3, .sprite = 0x8E}).ok());
    const std::vector<std::uint8_t> pb = net.pb;
    REQUIRE(doc.execute(SetJunctionChoice{.x = 92, .y = 30, .level = 3, .slot = 61, .field = 1, .value = 3}).ok());
    CHECK(net.pb == pb);
    CHECK(net.extra_buses.pb[0][9] == 0x0C);
    const auto rows = junction_choices(net, 61);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].values == std::array<std::int32_t, 4>{0, 3, 0, 0});
    CHECK(junction_choices(net, 30)[0].values == std::array<std::int32_t, 4>{0, 0, 0, 0});
    // Reverse, remove, sell: the game's commands with the bus tool.
    REQUIRE(reverse_command(net, n.bus_cell(), 3).has_value());
    const auto removal = remove_command(net, n.bus_cell(), 3);
    REQUIRE(removal.has_value());
    CHECK(removal->selected == 52);
    CHECK(removal->bus_tool == 1);
    REQUIRE(run(doc, *removal).ok());
    REQUIRE(run(doc, sc::VehicleSell{.slot = 52}).ok());
    // Undo brings the bought bus back; the whole sequence round-trips through a saved folder (sidecar extra_buses).
    const fs::path dir = temp_dir("extra_buses");
    REQUIRE(doc.save(dir / "a").ok());
    const auto again = reopen(dir / "a");
    CHECK(again->network().vehicles == net.vehicles);
    CHECK(again->network().extra_buses == net.extra_buses);
    CHECK(again->network().vehicles[61].model == kBus);
    CHECK(again->state_hash() == doc.state_hash());
}

TEST_CASE("vehicles round-trip: place, save, load gives identical files and records", "[editor][vehicle]") {
    Lines n;
    furnish(n);
    const fs::path dir = temp_dir("roundtrip");
    REQUIRE(n.doc->save(dir / "a").ok());
    const auto again = reopen(dir / "a");
    CHECK(again->network().vehicles == n.doc->network().vehicles);
    CHECK(std::ranges::equal(again->network().stations.raw(), n.doc->network().stations.raw()));
    CHECK(std::ranges::equal(again->network().bus_stops.raw(), n.doc->network().bus_stops.raw()));
    CHECK(again->network().ap == n.doc->network().ap);
    CHECK(again->network().pb == n.doc->network().pb);
    CHECK(again->state_hash() == n.doc->state_hash());
    REQUIRE(again->save(dir / "b").ok());
    for (std::size_t f = 0; f < oa4::save::kMapFileCount; ++f) {
        const std::string name(oa4::save::file_spec(static_cast<SaveFile>(f)).name);
        INFO(name);
        CHECK(read_file(dir / "a" / name) == read_file(dir / "b" / name));
    }
}

TEST_CASE("export: an exported MAPnn carries the vehicles in the original's AT / AS / SB / AP / PB layout",
          "[editor][vehicle][export]") {
    Lines n;
    furnish(n);
    const fs::path dir = temp_dir("export");
    const ExportResult r = export_map(*n.doc, dir / "MAP03", {.validate = {.track_kinds = true}});
    INFO(r.message);
    for (const Finding& f : r.blocking) {
        INFO(f.rule << " " << f.message);
    }
    REQUIRE(r.ok);
    const fs::path map = dir / "MAP03";
    CHECK(count_severity(validate_folder(map), Severity::error) == 0);

    // AT.DAT: 52 records of 64 bytes (saves.md 5, transport.md 4.1).
    const auto at = read_file(map / "AT.DAT");
    REQUIRE(at.size() == 52U * 64U);
    const auto rec = [&](std::size_t slot, std::size_t off) { return at[slot * 64 + off]; };
    CHECK((rec(0, 0x00) & 0x01) == 0x01);  // on the map
    CHECK((rec(0, 0x00) & 0x20) == 0x00);  // no freight bit for model 18
    CHECK(rec(0, 0x01) == kTrain);
    CHECK(rec(0, 0x17) == 3);
    CHECK(rec(0, 0x1C) >= 2);
    CHECK(rec(0, 0x1D) == n.doc->network().tables.speed_delay(kTrain));
    CHECK(rec(0, 0x23) == 0x01);  // month mask 0x0801, little-endian
    CHECK(rec(0, 0x24) == 0x08);
    const std::string name = oa4::formats::utf8_to_game_text("Nord-Süd");
    for (std::size_t k = 0; k < 18; ++k) {
        CHECK(rec(0, 0x2E + k) == (k < name.size() ? static_cast<std::uint8_t>(name[k]) : 0));
    }
    // Car 0 stands on a rail piece of the line, the other two follow on neighbouring cells.
    const tr::Network& net = n.doc->network();
    for (std::size_t j = 0; j < 3; ++j) {
        CHECK(rec(0, 0x02 + 3 * j) == net.vehicles[0].cars[j].x);
        CHECK(rec(0, 0x03 + 3 * j) == net.vehicles[0].cars[j].y);
        CHECK((rec(0, 0x04 + 3 * j) & 0x0F) == 3);
    }
    CHECK(rec(31, 0x01) == kBus);
    CHECK(rec(31, 0x17) == 1);
    CHECK((rec(31, 0x00) & 0x01) == 0x01);
    std::string bus_name;
    for (std::size_t k = 0x2E; k < 0x40 && rec(31, k) != 0; ++k) {
        bus_name.push_back(static_cast<char>(rec(31, k)));
    }
    CHECK(bus_name == "BUS 02");
    for (std::size_t slot = 1; slot < 52; ++slot) {
        if (slot != 31) {
            CHECK(rec(slot, 0x01) == 0);  // every other slot is empty
        }
    }
    // AS.DAT record 0 (60 bytes): slot 0's departure nibble 9 (low nibble of 0x2A), PM bit 0 of 0x26.
    const auto as = read_file(map / "AS.DAT");
    REQUIRE(as.size() == 60U * 60U);
    CHECK((as[0x2A] & 0x0F) == 9);
    CHECK((as[0x26] & 0x01) == 0x01);
    CHECK((as[0x22] & 0x01) == 0x00);
    // SB.DAT record 0 (52 bytes): bus slot 31 = index 1: high nibble of 0x2A = 15 (pass), TURN bit 1 of 0x22.
    const auto sb = read_file(map / "SB.DAT");
    REQUIRE(sb.size() == 40U * 52U);
    CHECK((sb[0x2A] >> 4U) == 15);
    CHECK((sb[0x22] & 0x02) == 0x02);
    // AP.DAT (100 x 7): key 90, 20, 3 and bit 0 of byte 3; PB.DAT (150 x 23): key 92, 30, 3, byte 3 + 1 = 0x20.
    const auto ap = read_file(map / "AP.DAT");
    REQUIRE(ap.size() == 100U * 7U);
    CHECK((ap[0] == 90 && ap[1] == 20 && ap[2] == 3 && ap[3] == 0x01));
    CHECK(ap[7] == 0);  // the list ends after it
    const auto pb = read_file(map / "PB.DAT");
    REQUIRE(pb.size() == 150U * 23U);
    CHECK((pb[0] == 92 && pb[1] == 30 && pb[2] == 3 && pb[4] == 0x20));
    CHECK(pb[23] == 0);
    // The folder opens with the same records (what the remake and the original load).
    const auto again = reopen(map);
    CHECK(again->network().vehicles == net.vehicles);
}

TEST_CASE("placed vehicles run in the remake sim", "[editor][vehicle]") {
    Lines n;
    furnish(n);
    tr::Network net = n.doc->network();
    const auto start = net.vehicles;
    // The start the new game gives (saves.md 11); the blank template itself holds no cash, which ends a game at once.
    oa4::sim::GameState state = n.doc->av().state;
    state.cash = 12'500'000;
    tr::TransportWorld world{net};
    oa4::sim::Simulation sim{state, world};
    REQUIRE(sim.run_ticks(2ULL * 24 * 312) == oa4::sim::Outcome::running);
    CHECK(net.counters.moves > 0);
    CHECK(net.vehicles[0].on_map());
    CHECK(net.vehicles[31].on_map());
    CHECK((net.vehicles[0].cars != start[0].cars || net.vehicles[31].cars != start[31].cars));
}

TEST_CASE("validator rules 4.8: fixtures and random vehicle sequences", "[editor][vehicle][validator]") {
    Lines n;
    furnish(n);
    const auto good = validate(*n.doc, {.track_kinds = true});
    for (const Finding& f : good) {
        INFO(f.rule << " (" << f.x << ", " << f.y << ") " << f.message);
        CHECK(f.severity == Severity::info);
    }
    const fs::path dir = temp_dir("rules");
    REQUIRE(n.doc->save(dir).ok());
    const auto patched = [&](SaveFile file, std::size_t off, std::uint8_t value) {
        const std::string name(oa4::save::file_spec(file).name);
        auto bytes = read_file(dir / name);
        const std::uint8_t old = bytes[off];
        bytes[off] = value;
        write_file(dir / name, bytes);
        const auto findings = validate(*reopen(dir), {.track_kinds = true});
        bytes[off] = old;
        write_file(dir / name, bytes);
        return findings;
    };
    const tr::Vehicle& v = n.doc->network().vehicles[0];
    // Car 1 moved three columns off the line: no piece there and no neighbour of cars 0 and 2 (both rules).
    const auto off_line = patched(SaveFile::at, 0x02 + 3 + 0, static_cast<std::uint8_t>(v.cars[1].x + 3));
    CHECK(count(off_line, "F-VEHICLE-PIECE") == 1);
    CHECK(count(off_line, "F-VEHICLE-CHAIN") >= 1);
    // The bus put on the rail line's level 4 (no piece there).
    CHECK(count(patched(SaveFile::at, 31 * 64 + 0x04, 4), "F-VEHICLE-PIECE") == 1);
    // Without the EXE tables the two rules are not checked.
    {
        const std::string name(oa4::save::file_spec(SaveFile::at).name);
        auto bytes = read_file(dir / name);
        bytes[0x05] = static_cast<std::uint8_t>(v.cars[1].x + 3);
        write_file(dir / name, bytes);
        const auto findings = validate(*reopen(dir));
        CHECK(count(findings, "F-VEHICLE-PIECE") + count(findings, "F-VEHICLE-CHAIN") == 0);
        bytes[0x05] = v.cars[1].x;
        write_file(dir / name, bytes);
    }
    // The freight bit on a passenger train; departure nibble 12.
    CHECK(count(patched(SaveFile::at, 0, static_cast<std::uint8_t>(v.flags | 0x20)), "B-VEHICLE-FLAGS") == 1);
    const auto nibble = patched(SaveFile::as, 0x2A, 0xEC);
    CHECK(count(nibble, "B-SCHEDULE-DEPARTURE") == 1);
    CHECK(count(nibble, "B-SCHEDULE-DEPARTURE") == count_severity(nibble, Severity::warning));
    // Nibble 12 of a slot without a vehicle is not a finding.
    CHECK(count(patched(SaveFile::as, 0x2A + 2, 0xCC), "B-SCHEDULE-DEPARTURE") == 0);

    // Random sequences of the vehicle tools keep every rule of 4.8 green; undo gives back the start.
    for (std::uint32_t seed = 1; seed <= 4; ++seed) {
        Lines m;
        const std::string start = m.doc->state_hash();
        const std::size_t steps = m.doc->history().cursor();
        std::uint32_t x = seed * 2654435761U;
        const auto rnd = [&x](std::int32_t lo, std::int32_t hi) {
            x ^= x << 13U;
            x ^= x >> 17U;
            x ^= x << 5U;
            return lo + static_cast<std::int32_t>(x % static_cast<std::uint32_t>(hi - lo + 1));
        };
        std::size_t placed = 0;
        for (int k = 0; k < 80; ++k) {
            const std::int32_t slot = rnd(0, 1) == 0 ? rnd(0, 3) : rnd(30, 33);
            const MapCell cell = slot < 30 ? step(*m.doc, m.row, 5, rnd(0, 12)) : step(*m.doc, m.road, 3, rnd(0, 8));
            const auto [lo, hi] = model_range(slot);
            Command c = SimCommand{sc::VehicleSell{.slot = slot}};
            switch (rnd(0, 7)) {
                case 0:
                case 1:
                    c = SimCommand{sc::VehicleBuy{.slot = slot, .model = rnd(lo, hi), .cars = rnd(2, 5)}};
                    break;
                case 2:
                case 3:
                    c = SimCommand{place_command(slot, cell, 3)};
                    break;
                case 4:
                    if (const auto r = remove_command(m.doc->network(), cell, 3)) {
                        c = SimCommand{*r};
                    }
                    break;
                case 5:
                    if (const auto r = reverse_command(m.doc->network(), cell, 3)) {
                        c = SimCommand{*r};
                    }
                    break;
                case 6:
                    c = SimCommand{sc::ScheduleSet{
                        .slot = slot, .stop = 0, .departure = rnd(0, 1) == 0 ? rnd(0, 11) : 14, .pm = rnd(0, 1)}};
                    break;
                default:
                    c = SimCommand{sc::ScheduleMonths{.slot = slot, .mask = rnd(0, 0xFFF)}};
                    break;
            }
            (void)m.doc->execute(c);
            for (const tr::Vehicle& w : m.doc->network().vehicles) {
                placed += w.on_map() ? 1U : 0U;
            }
        }
        CHECK(placed > 0);
        for (const Finding& f : validate(*m.doc, {.track_kinds = true})) {
            INFO("seed " << seed << ": " << f.rule << " (" << f.x << ", " << f.y << ") " << f.message);
            CHECK(f.severity == Severity::info);
        }
        while (m.doc->history().cursor() > steps) {
            REQUIRE(m.doc->undo());
        }
        CHECK(m.doc->state_hash() == start);
    }
}

TEST_CASE("smoke run: the remake's new game runs the placed vehicles for N days", "[editor][vehicle][smoke]") {
    Lines n;
    furnish(n);
    const std::string hash = n.doc->state_hash();
    const SmokeResult r = smoke_run(*n.doc, 3);
    INFO(r.message);
    CHECK(r.ok);
    CHECK(r.days == 3);
    CHECK(r.moves > 0);
    CHECK(r.cash > 0);
    CHECK(n.doc->state_hash() == hash);  // the document does not change

    // Invalid remake-only options stop the new game: the run fails with the reason.
    oa4::save::Json info = n.doc->map_info();
    oa4::save::Json date = oa4::save::Json::object();
    date.set("year", oa4::save::Json::number(1));
    date.set("month", oa4::save::Json::number(2));
    date.set("day", oa4::save::Json::number(30));
    oa4::save::Json remake = oa4::save::Json::object();
    remake.set("start_date", std::move(date));
    info.set("remake_only", std::move(remake));
    n.doc->set_map_info(std::move(info));
    const SmokeResult bad = smoke_run(*n.doc, 3);
    CHECK_FALSE(bad.ok);
    CHECK(bad.days == 0);
    CHECK_FALSE(bad.message.empty());
}
