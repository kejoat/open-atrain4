// Vehicle and station lists and the long-term history (issue #264): the ledgers follow the vehicles' day counters, the
// rows equal the simulation state, sorting is stable, the monthly samples and the sidecar round trip work, observing
// never changes the simulation, and Classic keeps no extra bookkeeping. Own synthetic data only (no game data).
#include "oa4/app/insights.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "../test_tmp.hpp"
#include "oa4/app/session.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
namespace tr = sim::transport;

constexpr unsigned kModel = 18;

sim::GameState start_state() {
    sim::GameState s;
    s.year = 1;
    s.month = 4;
    s.day = 1;
    return s;
}

tr::Vehicle& add_vehicle(tr::Network& net, std::size_t slot, std::uint8_t cars, std::uint8_t load,
                         tr::VehicleState state = tr::VehicleState::running) {
    tr::Vehicle& v = net.vehicles[slot];
    v.model = kModel;
    v.flags = tr::kFlagOnMap;
    v.cars_n = cars;
    v.load = load;
    v.state = static_cast<std::uint8_t>(state);
    v.cars[0] = {.x = static_cast<std::uint8_t>(10 + slot), .y = 20, .level = 0x35};
    const std::string name = std::format("ZUG   {:02}", slot + 1);
    std::ranges::copy(name, v.name.begin());
    net.tables.set_u8(0x01C6 + kModel, 100);  // capacity per car
    return v;
}

void set_stop(tr::StopTable& table, std::size_t i, int x, int y, std::string_view name, std::uint16_t pass,
              std::uint16_t revenue, std::uint16_t freight = 0) {
    table.set_byte(i, tr::kStopX, static_cast<std::uint8_t>(x));
    table.set_byte(i, tr::kStopY, static_cast<std::uint8_t>(y));
    table.set_byte(i, tr::kStopLevel, 3);
    for (std::size_t k = 0; k < name.size(); ++k) {
        table.set_byte(i, 0x10 + k, static_cast<std::uint8_t>(name[k]));
    }
    table.set_stat(i, tr::kStatPassengers, pass);
    table.set_stat(i, tr::kStatRevenue, revenue);
    table.set_stat(i, tr::kStatFreight, freight);
}

}  // namespace

TEST_CASE("insights: a ledger books the day counters, a new day starts from zero", "[app][insights]") {
    sim::GameState s = start_state();
    tr::Network net;
    tr::Vehicle& v = add_vehicle(net, 3, 2, 20);
    app::Insights ins;
    ins.observe(s, &net);  // the first look only takes the baseline
    CHECK(ins.ledger(3).used);
    CHECK(ins.ledger(3).income_year == 0);

    v.income_today = 50;
    v.cost_today = 10;
    ins.observe(s, &net);
    v.income_today = 80;
    ins.observe(s, &net);
    CHECK(ins.ledger(3).income_year == 80);
    CHECK(ins.ledger(3).cost_year == 10);

    s.day = 2;  // midnight: the simulation resets the counters, bookings of the new day start from zero
    v.income_today = 5;
    v.cost_today = 0;
    ins.observe(s, &net);
    CHECK(ins.ledger(3).income_year == 85);
    CHECK(ins.ledger(3).cost_year == 10);

    // The rows equal the ledger and the vehicle record.
    s.month = 6;
    const std::vector<app::VehicleRow> rows = app::vehicle_rows(ins, s, net);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].slot == 3);
    CHECK_FALSE(rows[0].bus);
    CHECK(rows[0].profit_year == 75);
    CHECK(rows[0].profit_last == 0);
    CHECK(rows[0].age_months == 2);
    CHECK(rows[0].x == 13);
    CHECK(rows[0].y == 20);
    CHECK(rows[0].level == 5);
    CHECK(rows[0].state == tr::VehicleState::running);
    // load 20 of 100 x 2 cars x 2 / 10 = 40: half full on every sampled tick
    CHECK(rows[0].load_permille == 500);
}

TEST_CASE("insights: the fiscal year moves on 1 April, a sold slot is forgotten, a new model starts afresh",
          "[app][insights]") {
    sim::GameState s = start_state();
    s.month = 3;
    tr::Network net;
    tr::Vehicle& v = add_vehicle(net, 31, 1, 0);  // a bus slot
    app::Insights ins;
    ins.observe(s, &net);
    v.income_today = 100;
    v.cost_today = 40;
    ins.observe(s, &net);
    s.month = 4;  // 1 April: midnight, the simulation resets the day counters
    s.year = 2;
    v.income_today = 0;
    v.cost_today = 0;
    ins.observe(s, &net);
    CHECK(ins.ledger(31).income_last == 100);
    CHECK(ins.ledger(31).cost_last == 40);
    CHECK(ins.ledger(31).income_year == 0);
    const auto rows = app::vehicle_rows(ins, s, net);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].bus);
    CHECK(rows[0].profit_last == 60);

    net.vehicles[31] = {};  // sold
    ins.observe(s, &net);
    CHECK_FALSE(ins.ledger(31).used);
    CHECK(app::vehicle_rows(ins, s, net).empty());
}

TEST_CASE("insights: vehicle sorting by every column, both ways, ties by slot", "[app][insights]") {
    sim::GameState s = start_state();
    tr::Network net;
    tr::Vehicle& a = add_vehicle(net, 0, 1, 10);
    tr::Vehicle& b = add_vehicle(net, 1, 1, 20, tr::VehicleState::stop_short);
    tr::Vehicle& c = add_vehicle(net, 30, 1, 20, tr::VehicleState::blocked);  // a bus
    app::Insights ins;
    ins.observe(s, &net);
    a.income_today = 30;
    b.income_today = 90;
    b.cost_today = 10;
    c.income_today = 30;
    ins.observe(s, &net);
    s.month = 5;  // ages differ only through the purchase month: buy slot 1 later
    net.vehicles[1] = {};
    ins.observe(s, &net);
    add_vehicle(net, 1, 1, 20, tr::VehicleState::stop_short);
    ins.observe(s, &net);
    s.month = 6;

    std::vector<app::VehicleRow> rows = app::vehicle_rows(ins, s, net);
    REQUIRE(rows.size() == 3);
    const auto slots = [&] {
        std::vector<std::size_t> out;
        for (const app::VehicleRow& r : rows) {
            out.push_back(r.slot);
        }
        return out;
    };
    app::sort_vehicle_rows(rows, app::VehicleColumn::number, true);
    CHECK(slots() == std::vector<std::size_t>{30, 1, 0});
    app::sort_vehicle_rows(rows, app::VehicleColumn::number, false);
    CHECK(slots() == std::vector<std::size_t>{0, 1, 30});
    app::sort_vehicle_rows(rows, app::VehicleColumn::type, true);  // buses first, ties by slot ascending
    CHECK(slots() == std::vector<std::size_t>{30, 0, 1});
    app::sort_vehicle_rows(rows, app::VehicleColumn::age, true);  // the oldest first: slots 0 and 30 bought in April
    CHECK(slots() == std::vector<std::size_t>{0, 30, 1});
    app::sort_vehicle_rows(rows, app::VehicleColumn::age, false);
    CHECK(slots() == std::vector<std::size_t>{1, 0, 30});
    app::sort_vehicle_rows(rows, app::VehicleColumn::profit_year, true);
    CHECK(rows.front().slot == 0);  // 30 (slot 0) and 30 (slot 30) tie ahead of the new vehicle's 0
    CHECK(rows[1].slot == 30);
    CHECK(rows.back().slot == 1);
    app::sort_vehicle_rows(rows, app::VehicleColumn::profit_year, false);
    CHECK(rows.front().slot == 1);
    app::sort_vehicle_rows(rows, app::VehicleColumn::profit_last, true);
    CHECK(rows.front().slot == 0);  // all zero: ties by slot
    app::sort_vehicle_rows(rows, app::VehicleColumn::load, true);
    CHECK(rows.back().slot == 0);  // 10 of 20 is the lowest load
    app::sort_vehicle_rows(rows, app::VehicleColumn::status, true);
    CHECK(rows.front().state == tr::VehicleState::blocked);
    CHECK(rows.back().state == tr::VehicleState::running);
}

TEST_CASE("insights: station rows equal the records and sort by every column", "[app][insights]") {
    sim::GameState s = start_state();
    tr::Network net;
    set_stop(net.stations, 0, 30, 40, "ZENTRAL", 120, 500, 7);
    set_stop(net.stations, 1, 31, 41, "ALPHA", 30, 0xFFFF, 100);  // revenue is a signed 16-bit value: -1
    set_stop(net.bus_stops, 0, 5, 6, "MARKT", 300, 20);
    std::vector<app::StationRow> rows = app::station_rows(s, net);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].name == "ZENTRAL");
    CHECK(rows[0].passengers == 1200);
    CHECK(rows[0].freight == 14);
    CHECK(rows[0].revenue == 500);
    CHECK(rows[0].x == 30);
    CHECK(rows[0].y == 40);
    CHECK(rows[0].level == 3);
    CHECK(rows[0].catchment == tr::demand(net, s, 30, 40));
    CHECK(rows[1].revenue == -1);
    CHECK(rows[2].bus);
    CHECK(rows[2].freight == 0);  // bus stops carry no freight

    const auto names = [&] {
        std::vector<std::string> out;
        for (const app::StationRow& r : rows) {
            out.push_back(r.name);
        }
        return out;
    };
    app::sort_station_rows(rows, app::StationColumn::name, false);
    CHECK(names() == std::vector<std::string>{"ALPHA", "MARKT", "ZENTRAL"});
    app::sort_station_rows(rows, app::StationColumn::passengers, true);
    CHECK(names() == std::vector<std::string>{"MARKT", "ZENTRAL", "ALPHA"});
    app::sort_station_rows(rows, app::StationColumn::freight, true);
    CHECK(rows.front().name == "ALPHA");
    app::sort_station_rows(rows, app::StationColumn::revenue, false);
    CHECK(names() == std::vector<std::string>{"ALPHA", "MARKT", "ZENTRAL"});
    app::sort_station_rows(rows, app::StationColumn::type, true);  // stops first
    CHECK(rows.front().name == "MARKT");
    app::sort_station_rows(rows, app::StationColumn::catchment, false);  // all equal in the synthetic city: by record
    CHECK(rows.front().name == "ZENTRAL");
}

TEST_CASE("insights: one sample per game month, the ranges, the series", "[app][insights]") {
    sim::GameState s = start_state();
    s.cash = 1000;
    s.profit = -50;
    s.population_history[0] = 4000;
    s.share_price[0] = 321;
    app::Insights ins;
    ins.observe(s, nullptr);
    ins.observe(s, nullptr);  // the same month: no second sample
    REQUIRE(ins.samples().size() == 1);
    CHECK(app::history_value(ins.samples()[0], app::HistorySeries::cash) == 1000);
    CHECK(app::history_value(ins.samples()[0], app::HistorySeries::profit) == -50);
    CHECK(app::history_value(ins.samples()[0], app::HistorySeries::population) == 4000);
    CHECK(app::history_value(ins.samples()[0], app::HistorySeries::share_price) == 321);

    for (int m = 1; m < 70; ++m) {  // 70 months in all
        s.month = static_cast<std::uint16_t>((3 + m) % 12 + 1);
        s.year = static_cast<std::uint16_t>(1 + (3 + m) / 12);
        s.cash = 1000 + m;
        ins.observe(s, nullptr);
    }
    REQUIRE(ins.samples().size() == 70);
    CHECK(app::history_window(ins.samples(), app::HistoryRange::year_1).size() == 12);
    CHECK(app::history_window(ins.samples(), app::HistoryRange::years_5).size() == 60);
    CHECK(app::history_window(ins.samples(), app::HistoryRange::all).size() == 70);
    CHECK(app::history_window(ins.samples(), app::HistoryRange::year_1).back().cash == 1069);  // the newest included
    CHECK(app::history_window({}, app::HistoryRange::all).empty());
}

TEST_CASE("insights: the sidecar object round-trips, bad content is skipped", "[app][insights][saves]") {
    sim::GameState s = start_state();
    tr::Network net;
    tr::Vehicle& v = add_vehicle(net, 2, 1, 5);
    app::Insights ins;
    ins.observe(s, &net);
    v.income_today = 40;
    s.month = 5;
    s.cash = -123456789012;
    ins.observe(s, &net);
    const app::Insights back = app::Insights::from_json(save::Json::parse(ins.to_json().dump(false)));
    CHECK(back == ins);
    CHECK(back.samples().size() == 2);
    CHECK(back.ledger(2).income_year == 40);

    std::vector<std::string> problems;
    const save::Json bad = save::Json::parse(R"({"samples": [[1,4,5,6,7,8], [0,4,5,6,7,8], "x", [1,13,1,1,1,1]],
        "vehicles": [[2,18,1,4,5,6,7,8,9,10], [99,18,1,4,5,6,7,8,9,10], [1,0,1,4,5,6,7,8,9,10], [1,2]]})");
    const app::Insights part = app::Insights::from_json(bad, &problems);
    CHECK(part.samples().size() == 1);
    CHECK(part.ledger(2).used);
    CHECK(part.ledger(2).load_samples == 10);
    CHECK_FALSE(part.ledger(1).used);
    CHECK(problems.size() == 2);
    CHECK(app::Insights::from_json(save::Json::string("nope")).empty());
}

TEST_CASE("insights: observing changes nothing of the simulation", "[app][insights]") {
    sim::GameState s = start_state();
    s.cash = 777;
    tr::Network net;
    add_vehicle(net, 0, 2, 9);
    set_stop(net.stations, 0, 30, 40, "ZENTRAL", 120, 500);
    const sim::GameState s_before = s;
    const std::vector<std::uint8_t> at_before = net.at_bytes();
    const std::vector<std::uint8_t> as_before(net.stations.raw().begin(), net.stations.raw().end());
    app::Insights ins;
    for (int i = 0; i < 5; ++i) {
        ins.observe(s, &net);
        static_cast<void>(app::vehicle_rows(ins, s, net));
        static_cast<void>(app::station_rows(s, net));
    }
    CHECK(net.at_bytes() == at_before);
    CHECK(std::equal(net.stations.raw().begin(), net.stations.raw().end(), as_before.begin()));
    CHECK(s.cash == s_before.cash);
    CHECK(s.year == s_before.year);
    CHECK(s.month == s_before.month);
    CHECK(s.day == s_before.day);
    CHECK(s.profit == s_before.profit);
    CHECK(s.share_price == s_before.share_price);
    CHECK(s.population_history == s_before.population_history);
}

TEST_CASE("insights: short numbers", "[app][insights]") {
    CHECK(app::short_number(0, false) == "0");
    CHECK(app::short_number(9999, false) == "9999");
    CHECK(app::short_number(12'345, false) == "12K");
    CHECK(app::short_number(12'345, true) == "12T");
    CHECK(app::short_number(-2'500'000, false) == "-2.5M");
    CHECK(app::short_number(3'400'000'000, true) == "3,4MRD");
}

namespace {

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-insights-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

fs::path write_map(const fs::path& root) {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.stammkapital = 4000;
    const std::string name = "LISTSTADT";
    std::copy(name.begin(), name.end(), av.raw.begin() + save::av::name);
    set.set_av(av, save::AvWriteMode::preserve);
    const fs::path folder = root / "MAP01";
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    return folder;
}

std::string read_text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE("insights: a Modern game keeps the history in its sidecar and loads it back; Classic keeps none",
          "[app][insights][saves]") {
    const fs::path root = temp_dir("session");
    const fs::path map = write_map(root);

    auto modern = app::GameSession::new_game(map, 1, nullptr);
    modern->simulation().set_modern_construction(true);
    auto classic = app::GameSession::new_game(map, 1, nullptr);
    classic->simulation().set_modern_construction(false);
    for (int i = 0; i < 40; ++i) {
        REQUIRE(modern->tick() == sim::Outcome::running);
        REQUIRE(classic->tick() == sim::Outcome::running);
    }
    CHECK(modern->insights().samples().size() == 1);
    CHECK(classic->insights().empty());

    REQUIRE(modern->save(root / "SAV01").ok());
    REQUIRE(classic->save(root / "SAV02").ok());
    CHECK(read_text(root / "SAV01" / "OPENA4.JSON").find("\"history\"") != std::string::npos);
    CHECK(read_text(root / "SAV02" / "OPENA4.JSON").find("\"history\"") == std::string::npos);
    // The original-format files are identical: the bookkeeping never touched the simulation.
    CHECK(read_text(root / "SAV01" / "AV.DAT") == read_text(root / "SAV02" / "AV.DAT"));

    auto loaded = app::GameSession::load(root / "SAV01", nullptr);
    loaded->simulation().set_modern_construction(true);
    CHECK(loaded->insights() == modern->insights());
    // The next month's sample is appended to the loaded history.
    loaded->state().month = 5;
    REQUIRE(loaded->tick() == sim::Outcome::running);
    CHECK(loaded->insights().samples().size() == 2);
    CHECK(loaded->insights().samples()[0] == modern->insights().samples()[0]);
}
