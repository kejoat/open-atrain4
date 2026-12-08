// Player commands (oa4/sim/commands): validation and refusal codes, effects, free mode, serialisation, the tick
// dispatch and replay determinism.
#include "oa4/sim/commands/command.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "build_test_util.hpp"
#include "oa4/save/command_json.hpp"
#include "oa4/save/sidecar.hpp"
#include "oa4/sim/bank.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/transport_world.hpp"

using namespace oa4::sim;
using namespace oa4::sim::cmd;
using oa4::sim::test::BuildWorld;
namespace tr = oa4::sim::transport;

namespace {

struct Fixture : BuildWorld {
    Controls controls;
    Target target() { return {.state = &state, .rules = &rules, .net = &net, .city = &c, .controls = &controls}; }
    Result run(const Command& cmd, bool free = false) { return apply(cmd, target(), free); }
    Fixture() { state.aktiva[fiscal_column(state.month)] = 1'000'000; }  // loan limit 700,000
};

// Every command type with non-default values (serialisation round trip).
std::vector<Command> samples() {
    return {
        BankOpen{},
        LoanTake{.amount = 12'345, .term = 3},
        LoanRepay{.slot = 2},
        VehicleBuy{.slot = 31, .model = 44, .cars = 1},
        VehicleSell{.slot = 7},
        VehiclePlace{.slot = 3, .x = 10, .y = 20, .level = 4},
        VehicleRemove{.x = 11, .y = 21, .level = 3, .bus_tool = 1, .selected = 33},
        VehicleReverse{.slot = 9},
        ScheduleSet{.slot = 5, .stop = 2, .departure = 9, .pm = 1, .turn = 1},
        ScheduleMonths{.slot = 6, .mask = 0x0A5},
        TrackDrag{.tool = 4, .remove = 1, .x = 50, .ys = -6, .view_level = 6, .tunnel_level = 2, .dir = 3, .steps = 17},
        StationTool{.bus = 1, .type = 6, .remove = 1, .x = 7, .ys = 8, .view_level = 2},
        StationStage{.station = 12, .expand = 0, .view_level = 5},
        LandBuy{.x0 = 1, .ys0 = 2, .x1 = 3, .ys1 = 4, .view_level = 5},
        LandSell{.x0 = 3, .ys0 = 4, .x1 = 5, .ys1 = -6, .view_level = 2},
        Demolish{.x = 5, .y = 6, .level = 7},
        SharesBuy{.company = 35, .quantity = 999},
        SharesSell{.company = 1, .quantity = 2},
        SetSpeed{.speed = 80},
        SetPause{.paused = 0},
        SetFastForward{.on = 0},
        SetViewLevel{.level = 1},
        TrackSlope{.road = 1, .variant = 3, .remove = 1, .x = 40, .ys = 30, .view_level = 11, .connect = 1},
        BuildingPlace{.tool = 18, .variant = 4, .group = 2, .storeys = 3, .x = 9, .ys = -4, .view_level = 6},
        BuildingRemove{.tool = 23, .variant = 0, .group = 0, .x = 100, .ys = 90, .view_level = 4},
        ReportOpen{},
        SubsidiaryMarketOpen{},
        GrowthOpen{},
        SubsidiaryBuy{.category = 4, .entry = 17},
        SubsidiarySell{.category = 20, .entry = 3},
        SuperProjectStart{.project = 1},
        SuperProjectPick{.project = 1, .flag = 1, .x = 0, .y = 44},
        SuperProjectOpen{.project = 0},
        make_set_name(true, "AB CD"),
        StockOpen{},
        StockClose{.held_at_open = 6'000, .trend_key = 1},
        ScheduleStop{.slot = 31, .edit = 6, .row = 3, .value = 12, .extend = 0x02FF},
        VehicleRename{.slot = 4, .name = make_name_text("ICE EXPRESS")},
        StationRename{.bus = 1, .station = 7, .name = make_name_text("RATHAUS")},
        BuildingReplace{.tool = 13, .variant = 2, .group = 0, .storeys = 0, .x = 9, .ys = 4, .view_level = 15},
        BuildingDemolish{.x = 12, .ys = -3, .view_level = 9},
        PortalBuild{.x = 127, .y = 51, .level = 4, .remove = 1},
        FreightStop{.slot = 29, .stop = 59, .load = 0, .unload = 1},
        BuildingReserve{.tool = 13, .variant = 1, .group = 0, .storeys = 0, .x = 20, .ys = 5, .view_level = 7},
        DemolishGoods{.x = 30, .ys = 8, .view_level = 15, .remove = 1},

        make_set_rule("tweak.higher_loan_limit.percent", 150)};
}

}  // namespace

TEST_CASE("command records: names, fields and round trip", "[sim][cmd]") {
    const auto names = command_names();
    CHECK(names.size() == std::variant_size_v<Command>);
    CHECK(std::set<std::string_view>(names.begin(), names.end()).size() == names.size());
    const auto all = samples();
    REQUIRE(all.size() == names.size());
    for (const Command& c : all) {
        const CommandRecord r = to_record(c);
        CHECK(r.name == name(c));
        std::string error;
        const auto back = from_record(r, error);
        REQUIRE(back.has_value());
        CHECK(error.empty());
        CHECK(to_record(*back) == r);
        CHECK(back->index() == c.index());
    }
    CHECK(to_string(LoanTake{.amount = 5, .term = 2}) == "loan_take amount=5 term=2");
    std::string error;
    CHECK_FALSE(from_record({.name = "fly", .fields = {}}, error).has_value());
    CHECK(error.find("unknown command") != std::string::npos);
    CHECK_FALSE(from_record({.name = "loan_take", .fields = {{"amount", 1}, {"rate", 5}}}, error).has_value());
    CHECK(error.find("rate") != std::string::npos);
    CHECK_FALSE(from_record({.name = "loan_take", .fields = {{"amount", 1LL << 40}}}, error).has_value());
    const auto partial = from_record({.name = "loan_take", .fields = {{"amount", 7}}}, error);
    REQUIRE(partial.has_value());
    CHECK(std::get<LoanTake>(*partial).term == 1);  // missing fields keep the defaults
}

TEST_CASE("command lists in JSON: round trip and errors", "[sim][cmd][save]") {
    std::vector<Issued> list;
    std::uint64_t tick = 0;
    for (const Command& c : samples()) {
        list.push_back({.tick = tick, .free = tick % 3 == 0, .command = c});
        tick += 5;
    }
    const oa4::save::Json json = oa4::save::commands_to_json(list);
    const std::vector<Issued> back = oa4::save::parse_commands(json.dump());
    REQUIRE(back.size() == list.size());
    for (std::size_t i = 0; i < list.size(); ++i) {
        CHECK(back[i].tick == list[i].tick);
        CHECK(back[i].free == list[i].free);
        CHECK(to_record(back[i].command) == to_record(list[i].command));
    }
    const auto bare = oa4::save::parse_commands(R"([{"tick": 3, "cmd": "set_pause", "paused": true}])");
    REQUIRE(bare.size() == 1);
    CHECK(std::get<SetPause>(bare[0].command).paused == 1);
    CHECK_THROWS(oa4::save::parse_commands(R"([{"cmd": "bank_open"}])"));
    CHECK_THROWS(oa4::save::parse_commands(R"([{"tick": 4, "cmd": "bank_open"}, {"tick": 2, "cmd": "bank_open"}])"));
    CHECK_THROWS(oa4::save::parse_commands(R"([{"tick": 1, "cmd": "loan_take", "amount": "lots"}])"));
    CHECK_THROWS(oa4::save::parse_commands(R"({"format": "other", "commands": []})"));
}

TEST_CASE("bank commands: opening refusals with the banker's texts (economy.md 9.1)", "[sim][cmd]") {
    Fixture f;
    CHECK(f.run(BankOpen{}).code == 7);  // rate clamp(100 x 7 / 100, 6, 14)
    f.state.day_type = 6;
    Result r = f.run(LoanTake{.amount = 1'000, .term = 1});
    CHECK(r.reason == Reason::bank_closed);
    CHECK(r.message_a == 0x1C);
    CHECK(r.message_b == 6);
    f.state.day_type = 0;
    f.state.office_hours = 2;
    CHECK(f.run(BankOpen{}).message_b == 8);
    f.state.office_hours = 1;
    CHECK(f.run(BankOpen{}).message_b == 7);
    f.rules.tweak.bank_always_open = true;
    CHECK(f.run(BankOpen{}).ok());
    f.state.flag_bank_closed = true;
    r = f.run(BankOpen{});
    CHECK(r.reason == Reason::bank_closed);
    CHECK(r.message_a == 0);
    CHECK(r.message_b == 0x404);
}

TEST_CASE("loan_take: booking, slot, refusals (economy.md 9.3)", "[sim][cmd]") {
    Fixture f;
    const Result ok = f.run(LoanTake{.amount = 100'000, .term = 2});
    REQUIRE(ok.ok());
    CHECK(ok.amount == 14'000);  // 100,000 / 100 x 7 % x 2 years
    CHECK(ok.index == 0);
    CHECK_FALSE(ok.news);
    CHECK(f.state.cash == 10'000'000 + 100'000 - 14'000);
    CHECK(f.state.expense_loan_interest == 14'000);
    CHECK(f.state.loans == 100'000);
    CHECK(f.state.loan_slots[0].due == pack_date(f.state.year + 2U, f.state.month, f.state.day));
    // Refusals with the speaker's size class (digits of loans + amount).
    Result r = f.run(LoanTake{.amount = 0, .term = 1});
    CHECK(r.reason == Reason::amount_zero);
    CHECK(r.message_a == 0x1D);  // 100,000: 6 digits -> class 1
    CHECK(r.message_b == 0x59);
    r = f.run(LoanTake{.amount = 900'000, .term = 1});
    CHECK(r.reason == Reason::over_limit);
    CHECK(r.message_a == 0x1D);
    CHECK(r.message_b == 0x58);
    CHECK(f.run(LoanTake{.amount = 1, .term = 4}).reason == Reason::invalid_argument);
    // A big loan (> 70 % of the limit) raises news 0x32 without refusal.
    const Result big = f.run(LoanTake{.amount = 500'000, .term = 1});
    REQUIRE(big.ok());
    CHECK(big.news);
    for (int k = 0; k < 3; ++k) {
        REQUIRE(f.run(LoanTake{.amount = 1'000, .term = 1}).ok());
    }
    r = f.run(LoanTake{.amount = 1'000, .term = 1});
    CHECK(r.reason == Reason::no_loan_slot);
    CHECK(r.message_b == 0x404);
    f.state.cash = 1'500'000'000;
    r = f.run(LoanTake{.amount = 1'000, .term = 1});
    CHECK(r.reason == Reason::rich);
    CHECK(r.message_b == 0x5A);
}

TEST_CASE("loans cannot be repaid early; the editor clears a slot (economy.md 9.4)", "[sim][cmd]") {
    Fixture f;
    REQUIRE(f.run(LoanTake{.amount = 50'000, .term = 1}).ok());
    REQUIRE(f.run(LoanTake{.amount = 20'000, .term = 1}).ok());
    const std::int64_t cash = f.state.cash;
    CHECK(f.run(LoanRepay{.slot = 0}).reason == Reason::no_early_repayment);
    CHECK(f.run(LoanRepay{.slot = 7}, true).reason == Reason::invalid_argument);
    REQUIRE(f.run(LoanRepay{.slot = 0}, true).ok());
    CHECK(f.state.loan_slots[0].amount == 20'000);  // compacted
    CHECK(f.state.loans == 20'000);
    CHECK(f.state.cash == cash);
    // A free loan: slot set, no money.
    const Result free = f.run(LoanTake{.amount = 30'000, .term = 3}, true);
    REQUIRE(free.ok());
    CHECK(free.amount == 0);
    CHECK(f.state.cash == cash);
    CHECK(f.state.loans == 50'000);
}

TEST_CASE("vehicle commands: buy, sell, refusals with messages, free mode (transport.md 6.1)", "[sim][cmd]") {
    Fixture f;
    const std::int32_t price = tr::train_price(f.net.tables, test::kTrainModel, 2, false);
    Result r = f.run(VehicleBuy{.slot = 0, .model = static_cast<std::int32_t>(test::kTrainModel), .cars = 2});
    REQUIRE(r.ok());
    CHECK(r.amount == price);
    CHECK(f.net.vehicles[0].model == test::kTrainModel);
    CHECK(f.state.cash == 10'000'000 - price);
    r = f.run(VehicleBuy{.slot = 0, .model = static_cast<std::int32_t>(test::kTrainModel), .cars = 2});
    CHECK(r.reason == Reason::slot_occupied);
    CHECK(r.message_a == 0x19);
    CHECK(r.message_b == 0x3C);
    CHECK(f.run(VehicleBuy{.slot = 0, .model = 50, .cars = 2}).reason == Reason::invalid_argument);  // not a train
    CHECK(f.run(VehicleBuy{.slot = 1, .model = 50, .cars = 2}).reason == Reason::invalid_argument);
    CHECK(f.run(VehicleBuy{.slot = 52, .model = 1, .cars = 2}).reason == Reason::invalid_argument);
    CHECK(f.run(VehicleSell{.slot = 2}).message_b == 0x3D);
    const std::int64_t cash = f.state.cash;
    f.state.cash = 100;
    r = f.run(VehicleBuy{.slot = 1, .model = static_cast<std::int32_t>(test::kTrainModel), .cars = 3});
    CHECK(r.reason == Reason::cannot_afford);
    CHECK(r.message_b == 0x0C);
    // Free: bought without paying.
    r = f.run(VehicleBuy{.slot = 1, .model = static_cast<std::int32_t>(test::kTrainModel), .cars = 3}, true);
    REQUIRE(r.ok());
    CHECK(r.amount == 0);
    CHECK(f.state.cash == 100);
    CHECK(f.net.vehicles[1].cars_n == 3);
    f.state.cash = cash;
    const std::int32_t value = tr::train_price(f.net.tables, test::kTrainModel, 2, true);
    r = f.run(VehicleSell{.slot = 0});
    REQUIRE(r.ok());
    CHECK(r.amount == value);
    CHECK(f.state.cash == cash + value);
    CHECK(f.net.vehicles[0].model == 0);
    // Buses: slot 30..49.
    r = f.run(VehicleBuy{.slot = 30, .model = static_cast<std::int32_t>(test::kBusModel), .cars = 0});
    REQUIRE(r.ok());
    CHECK(r.amount == tr::bus_price(f.net.tables, test::kBusModel));
    CHECK(f.state.expense[1][0][0] == r.amount);
}

TEST_CASE("tool clicks step the RNG mix counter, refused or not (#247, rng.md, transport.md 9)", "[sim][cmd][rng]") {
    Fixture f;
    const std::int16_t start = f.rng.action_counter();
    // The land click of the Berlin run (2 April 10:00): counter 0 -> 1 in the original.
    (void)f.run(LandBuy{.x0 = 20, .ys0 = 20, .x1 = 21, .ys1 = 22, .view_level = 3});
    CHECK(f.rng.action_counter() == start + 1);
    (void)f.run(LandSell{.x0 = 20, .ys0 = 20, .x1 = 21, .ys1 = 22, .view_level = 3});
    CHECK(f.rng.action_counter() == start + 2);
    (void)f.run(BuildingPlace{.tool = 10, .variant = 0, .group = 0, .storeys = 0, .x = 30, .ys = 30, .view_level = 3});
    CHECK(f.rng.action_counter() == start + 3);
    (void)f.run(BuildingRemove{.tool = 10, .variant = 0, .group = 0, .x = 30, .ys = 30, .view_level = 3});
    CHECK(f.rng.action_counter() == start + 4);
    (void)f.run(Demolish{.x = 31, .y = 31, .level = 3});
    CHECK(f.rng.action_counter() == start + 5);
    (void)f.run(BuildingDemolish{.x = 31, .ys = 31, .view_level = 3});
    CHECK(f.rng.action_counter() == start + 6);
    // A malformed command is no click of the game; other tools do not enter the handler.
    (void)f.run(LandBuy{.x0 = 500, .ys0 = 0, .x1 = 0, .ys1 = 0, .view_level = 0});
    (void)f.run(BuildingPlace{.tool = 3, .variant = 0, .group = 0, .storeys = 0, .x = 1, .ys = 1, .view_level = 0});
    (void)f.run(VehicleSell{.slot = 2});
    CHECK(f.rng.action_counter() == start + 6);
}

TEST_CASE("selling a train leaves the sell-mode flag set until a train is bought (#248, transport.md 6.1)",
          "[sim][cmd]") {
    Fixture f;
    const auto model = static_cast<std::int32_t>(test::kTrainModel);
    REQUIRE(f.run(VehicleBuy{.slot = 0, .model = model, .cars = 2}).ok());
    REQUIRE(f.run(VehicleBuy{.slot = 1, .model = model, .cars = 2}).ok());
    CHECK_FALSE(f.state.vehicle_value_discount);
    REQUIRE(f.run(VehicleSell{.slot = 0}).ok());
    CHECK(f.state.vehicle_value_discount);  // 31 May 11:00 of the Berlin run; the 1 June valuation counts 60 %
    // Buses have their own window; free (editor) trades and malformed slots leave the flag alone.
    REQUIRE(f.run(VehicleBuy{.slot = 30, .model = static_cast<std::int32_t>(test::kBusModel), .cars = 0}).ok());
    CHECK(f.state.vehicle_value_discount);
    REQUIRE(f.run(VehicleBuy{.slot = 2, .model = model, .cars = 2}, true).ok());
    CHECK(f.state.vehicle_value_discount);
    CHECK(f.run(VehicleSell{.slot = 99}).reason == Reason::invalid_argument);
    CHECK(f.state.vehicle_value_discount);
    // The valuation of the following month: 60 % in Classic, 100 % with the fix (Modern).
    class PriceWorld final : public World {
    public:
        std::uint16_t vehicle_price(std::uint8_t /*model*/) override { return 6000; }
    } world;
    f.state.vehicle_records = {};  // only the one record below counts
    f.state.vehicle_records[0] = {.model = 18, .b = 3};
    economy::assets_monthly_valuation(f.state, world, RuleOptions{});
    CHECK(f.state.vehicles == economy::vehicle_book_value(6000, 18, 3, true));
    RuleOptions fixed;
    fixed.fix.vehicle_value_sell_mode = true;
    economy::assets_monthly_valuation(f.state, world, fixed);
    CHECK(f.state.vehicles == economy::vehicle_book_value(6000, 18, 3, false));
    // Buying a train (the window back in buy mode) clears it.
    REQUIRE(f.run(VehicleBuy{.slot = 0, .model = model, .cars = 2}).ok());
    CHECK_FALSE(f.state.vehicle_value_discount);
}

TEST_CASE("a map saved in sell mode values vehicles at 60 % until the first train buy (#352, CD map 10)",
          "[sim][cmd]") {
    // Lock-step on CD map 10 (AV word 0x130 = 1): 1 April 218,530 (60 %); the train bought on 1 April 10:00 puts
    // the window back in buy mode, so 1 May counts 100 % (863,218 in the original).
    Fixture f;
    f.state.vehicle_value_discount = true;  // as loaded from the map
    REQUIRE(f.run(VehicleBuy{.slot = 30, .model = static_cast<std::int32_t>(test::kBusModel), .cars = 0}).ok());
    CHECK(f.state.vehicle_value_discount);  // the bus window has its own mode
    REQUIRE(f.run(VehicleBuy{.slot = 0, .model = static_cast<std::int32_t>(test::kTrainModel), .cars = 3}).ok());
    CHECK_FALSE(f.state.vehicle_value_discount);
    class PriceWorld final : public World {
    public:
        std::uint16_t vehicle_price(std::uint8_t /*model*/) override { return 3120; }
    } world;
    f.state.vehicle_records = {};
    f.state.vehicle_records[0] = {.model = 3, .b = 3};
    economy::assets_monthly_valuation(f.state, world, RuleOptions{});
    CHECK(f.state.vehicles == 346'320);  // model 3, 3 cars: the full purchase price
}

TEST_CASE("vehicle placement and removal through commands (transport.md 6.2)", "[sim][cmd]") {
    Fixture f;
    const tr::Cell start{.x = 40, .y = 40};
    f.lay(start, 5, 8, 0x41);
    REQUIRE(f.run(VehicleBuy{.slot = 0, .model = static_cast<std::int32_t>(test::kTrainModel), .cars = 2}).ok());
    const tr::Cell click = f.step(start, 5, 2);
    // A slope/switch cell is refused with 0x37, a cell without any track with 0x3F.
    Result r = f.run(VehiclePlace{.slot = 0, .x = 10, .y = 10, .level = 3});
    CHECK(r.reason == Reason::no_track);
    CHECK(r.message_b == 0x3F);
    const std::int64_t cash = f.state.cash;
    r = f.run(VehiclePlace{.slot = 0, .x = click.x, .y = click.y, .level = 3});
    REQUIRE(r.ok());
    CHECK(f.net.vehicles[0].on_map());
    CHECK(r.amount == tr::place_fee(f.net, 0, false) / 4);
    CHECK(f.state.cash <= cash - r.amount);                  // the first step may book running cost as well
    CHECK(f.run(VehicleSell{.slot = 0}).message_a == 0x16);  // on the map
    const tr::Car head = f.net.vehicles[0].cars[0];
    r = f.run(VehicleRemove{.x = head.x, .y = head.y, .level = 3, .bus_tool = 1, .selected = 0});
    CHECK(r.reason == Reason::train_in_bus_tool);
    CHECK(r.message_b == 0x42);
    r = f.run(VehicleRemove{.x = head.x, .y = head.y, .level = 3, .bus_tool = 0, .selected = 0});
    REQUIRE(r.ok());
    CHECK_FALSE(f.net.vehicles[0].on_map());
    CHECK(f.run(VehicleReverse{.slot = 0}).reason == Reason::invalid_argument);  // not on the map
    r = f.run(VehicleRemove{.x = head.x, .y = head.y, .level = 3, .bus_tool = 0, .selected = 0});
    CHECK(r.reason == Reason::no_vehicle);
    CHECK(r.message_a == 0x23);
    CHECK(r.message_b == 0x46);
}

TEST_CASE("schedule commands write nibble, PM and TURN bits and the month mask (transport.md 4.6, 4.8)", "[sim][cmd]") {
    Fixture f;
    f.net.stations.set_byte(0, tr::kStopX, 10);
    f.net.bus_stops.set_byte(0, tr::kStopX, 12);
    CHECK(f.run(ScheduleSet{.slot = 3, .stop = 0, .departure = 9, .pm = 1, .turn = 1}).reason == Reason::slot_empty);
    REQUIRE(f.run(VehicleBuy{.slot = 3, .model = static_cast<std::int32_t>(test::kTrainModel), .cars = 2}).ok());
    REQUIRE(f.run(ScheduleSet{.slot = 3, .stop = 0, .departure = 9, .pm = 1, .turn = 1}).ok());
    CHECK(f.net.stations.byte(0, tr::kStopNibbles + 1) == 0x90);  // odd index: high nibble
    CHECK(f.net.stations.byte(0, tr::kStopPm) == 0x08);
    CHECK(f.net.stations.byte(0, tr::kStopTurn) == 0x08);
    REQUIRE(f.run(ScheduleSet{.slot = 3, .stop = 0, .departure = 15, .pm = 0, .turn = 0}).ok());
    CHECK(f.net.stations.byte(0, tr::kStopNibbles + 1) == 0xF0);
    CHECK(f.net.stations.byte(0, tr::kStopPm) == 0);
    CHECK(f.run(ScheduleSet{.slot = 3, .stop = 0, .departure = 12}).reason == Reason::invalid_argument);
    CHECK(f.run(ScheduleSet{.slot = 3, .stop = 1}).reason == Reason::invalid_argument);  // no record
    REQUIRE(f.run(VehicleBuy{.slot = 32, .model = static_cast<std::int32_t>(test::kBusModel)}).ok());
    REQUIRE(f.run(ScheduleSet{.slot = 32, .stop = 0, .departure = 4, .pm = 0, .turn = 1}).ok());
    CHECK(f.net.bus_stops.byte(0, tr::kStopNibbles + 1) == 0x04);  // bus index 2: low nibble of byte 1
    CHECK(f.net.bus_stops.byte(0, tr::kStopTurn) == 0x04);
    REQUIRE(f.run(ScheduleMonths{.slot = 3, .mask = 0x801}).ok());
    CHECK(f.net.vehicles[3].month_mask == 0x801);
    CHECK(f.run(ScheduleMonths{.slot = 3, .mask = 0x1000}).reason == Reason::invalid_argument);
}

TEST_CASE("construction commands: drag, station, stage; validate changes nothing", "[sim][cmd]") {
    Fixture f;
    const Command drag = TrackDrag{.tool = 0, .remove = 0, .x = 40, .ys = 34, .view_level = 3, .dir = 5, .steps = 4};
    const auto before = f.snapshot();
    const Result check = validate(drag, f.target());
    CHECK(check.ok());
    CHECK(check.amount == 1'010);
    CHECK(f.snapshot() == before);
    const Result r = f.run(drag);
    REQUIRE(r.ok());
    CHECK(r.amount == 1'010);
    CHECK(r.code == 5);
    CHECK(f.piece(40, 40) == 0x41);
    Result bad = f.run(TrackDrag{.tool = 0, .remove = 1, .x = 60, .ys = 54, .view_level = 3, .dir = 5, .steps = 1});
    CHECK(bad.reason == Reason::start_refused);
    CHECK(bad.message_a == 0x14);
    CHECK(bad.message_b == 0x28);
    CHECK(f.run(TrackDrag{.tool = 1, .x = 60, .ys = 54, .dir = 4, .steps = 1}).reason == Reason::invalid_argument);
    CHECK(f.run(TrackDrag{.tool = 9}).reason == Reason::invalid_argument);
    // Station of type 1 on straight rails along the track row (cursor + c, c = 7).
    f.lay(f.step({70, 70}, 7), 5, 5, 0x41);
    const StationTool station{.bus = 0, .type = 1, .remove = 0, .x = 70, .ys = 64, .view_level = 3};
    const Result st = f.run(station);
    REQUIRE(st.ok());
    CHECK(st.index == 0);
    CHECK(st.code == 1);
    CHECK(st.amount == 120'075);
    const Result pos = f.run(StationTool{.bus = 0, .type = 1, .remove = 0, .x = 100, .ys = 94, .view_level = 3});
    CHECK(pos.reason == Reason::position_refused);
    CHECK(pos.code == -1);
    const Result ex = f.run(StationStage{.station = 0, .expand = 1, .view_level = 3});
    REQUIRE(ex.ok());
    CHECK(f.net.stations.byte(0, tr::kStationTrack) == 0x75);
    CHECK(f.run(StationStage{.station = 5, .expand = 1}).reason == Reason::invalid_argument);
    // Free mode: no booking.
    const std::int64_t cash = f.state.cash;
    REQUIRE(f.run(StationStage{.station = 0, .expand = 0, .view_level = 3}, true).ok());
    CHECK(f.state.cash == cash);
}

TEST_CASE("share commands: trade, fees, closed market, free (city-and-market.md 4.6)", "[sim][cmd]") {
    Fixture f;
    f.state.share_price[3] = 500;
    f.c.state.market.volume[3] = 1'000;
    Result r = f.run(SharesBuy{.company = 3, .quantity = 10});
    REQUIRE(r.ok());
    CHECK(r.amount == 5'050);
    CHECK(f.state.shares_held[3] == 10);
    CHECK(f.state.expense_fees == 50);
    r = f.run(SharesSell{.company = 3, .quantity = 5});
    REQUIRE(r.ok());
    CHECK(r.amount == -2'475);
    CHECK(f.state.expense_fees == 50 + 875);
    CHECK(f.run(SharesBuy{.company = 3, .quantity = 2'000}).reason == Reason::over_volume);
    CHECK(f.run(SharesBuy{.company = 36, .quantity = 1}).reason == Reason::invalid_argument);
    const std::int64_t cash = f.state.cash;
    REQUIRE(f.run(SharesBuy{.company = 3, .quantity = 10}, true).ok());
    CHECK(f.state.cash == cash);
    CHECK(f.state.shares_held[3] == 15);
    f.state.office_hours = 1;
    CHECK(f.run(SharesBuy{.company = 3, .quantity = 1}).reason == Reason::market_closed);
}

TEST_CASE("stock window: opening check, share value recompute, news 0x26 on closing (ui.md 15.1, 8.4)", "[sim][cmd]") {
    Fixture f;
    f.state.day_type = 6;  // Saturday
    Result r = f.run(StockOpen{});
    CHECK(r.reason == Reason::market_closed);
    CHECK(r.message_a == 0x20);
    CHECK(r.message_b == 6);
    f.state.day_type = 0;
    f.state.office_hours = 2;  // before 9:00 -> text 8
    CHECK(f.run(StockOpen{}).message_b == 8);
    f.state.office_hours = 1;  // from 17:00 -> text 7
    CHECK(f.run(StockOpen{}).message_b == 7);
    f.state.office_hours = 0;
    f.state.shares_held[0] = 6'000;
    f.state.share_price[0] = 290;
    f.state.shares_held[4] = 100;
    f.state.share_price[4] = 10;
    r = f.run(StockOpen{});
    REQUIRE(r.ok());
    CHECK(f.state.shares_total == 6'100);
    CHECK(f.state.shares == (6'000 * 290) + 1'000);
    CHECK(r.code == f.state.shares);
    // Closing: a drop of exactly 5,000 gives no news, one more share does.
    f.state.shares_held[0] = 1'100;
    r = f.run(StockClose{.held_at_open = 6'200});
    REQUIRE(r.ok());
    CHECK(r.code == 1'200);
    CHECK_FALSE(r.news);
    f.state.shares_held[0] = 1'099;
    r = f.run(StockClose{.held_at_open = 6'200});
    REQUIRE(r.ok());
    CHECK(r.news);
    // The rule needs the city only when the news fires.
    const Target economy_only{.state = &f.state, .rules = &f.rules};
    CHECK(apply(StockClose{.held_at_open = 0}, economy_only).ok());
    CHECK(apply(StockClose{.held_at_open = 99'999}, economy_only).reason == Reason::unavailable);
    // #225: the '@' key during the visit (event 0x40, 518d:06d2) sets the market trend state to 8; verified in DOSBox.
    f.c.state.market.trend = 3;
    REQUIRE(f.run(StockClose{.held_at_open = 0}).ok());
    CHECK(f.c.state.market.trend == 3);
    REQUIRE(f.run(StockClose{.held_at_open = 0, .trend_key = 1}).ok());
    CHECK(f.c.state.market.trend == 8);
    CHECK(apply(StockClose{.held_at_open = 0, .trend_key = 1}, economy_only).reason == Reason::unavailable);
}

TEST_CASE("controls and missing models", "[sim][cmd]") {
    Fixture f;
    REQUIRE(f.run(SetSpeed{.speed = 80}).ok());
    CHECK(f.controls.speed == 80);
    CHECK(f.run(SetSpeed{.speed = 81}).reason == Reason::invalid_argument);
    REQUIRE(f.run(SetPause{.paused = 1}).ok());
    CHECK(f.controls.paused);
    REQUIRE(f.run(SetViewLevel{.level = 2}).ok());
    CHECK(f.c.view_level == 2);
    REQUIRE(f.run(SetFastForward{.on = 1}).ok());
    CHECK(f.state.fast_forward);
    Target economy_only{.state = &f.state, .rules = &f.rules};
    CHECK(apply(VehicleBuy{.slot = 0, .model = 1, .cars = 2}, economy_only).reason == Reason::unavailable);
    CHECK(apply(SharesBuy{.company = 0, .quantity = 1}, economy_only).reason == Reason::unavailable);
    CHECK(apply(SetSpeed{.speed = 1}, economy_only).reason == Reason::unavailable);
    CHECK(apply(BankOpen{}, economy_only).ok());
}

TEST_CASE("window openings: report, market list and growth effects; trade and declared-only commands (ui.md 8.4)",
          "[sim][cmd]") {
    Fixture f;
    // report_open: the balance sheet follows the current cash at once (the loan limit quirk).
    f.state.cash += 5000;
    const std::int64_t before = f.state.aktiva[fiscal_column(f.state.month)];
    REQUIRE(f.run(ReportOpen{}).ok());
    CHECK(f.state.aktiva[fiscal_column(f.state.month)] != before);
    // subsidiary_market_open: the list rebuild draws from the game's RNG.
    const auto rng_before = f.rng.state();
    const Result market = f.run(SubsidiaryMarketOpen{});
    REQUIRE(market.ok());
    CHECK(market.code >= 0);
    CHECK(f.rng.state() != rng_before);
    REQUIRE(f.run(GrowthOpen{}).ok());
    // The trade commands: an empty category refuses (silent beyond the list, message when nothing is owned).
    CHECK(f.run(SubsidiaryBuy{.category = 4, .entry = 63}).reason == Reason::slot_empty);
    CHECK(f.run(SubsidiaryBuy{.category = 11}).reason == Reason::category_refused);
    CHECK(f.run(SubsidiaryBuy{.category = 21}).reason == Reason::invalid_argument);
    const Result none = f.run(SubsidiarySell{.category = 3});
    CHECK(none.reason == Reason::none_owned);
    CHECK(none.message_a == 0x1F);
    CHECK(none.message_b == 0x10);
    CHECK(f.run(SuperProjectStart{}).reason == Reason::position_refused);  // both records (0, P 0 0): duplicate
    Target economy_only{.state = &f.state, .rules = &f.rules};
    CHECK(apply(ReportOpen{}, economy_only).ok());
    CHECK(apply(GrowthOpen{}, economy_only).reason == Reason::unavailable);
    CHECK(apply(SubsidiaryMarketOpen{}, economy_only).reason == Reason::unavailable);
}

namespace {

// A run of `ticks` ticks on a fresh fixture with the transport world, the commands scheduled up front.
struct Run {
    Fixture f;
    tr::TransportWorld world{f.net};
    Simulation sim{f.state, world, Rng{}, f.rules};
    Run() {
        sim.attach(&f.net, &f.c);
        f.c.rng = &sim.rng();
    }
    [[nodiscard]] std::vector<std::uint8_t> bytes() {
        f.state = sim.state();
        auto out = f.snapshot();
        out.push_back(static_cast<std::uint8_t>(sim.rng().action_counter()));
        const std::uint32_t rng = sim.rng().state();
        for (int k = 0; k < 4; ++k) {
            out.push_back(static_cast<std::uint8_t>((rng >> (8 * k)) & 0xFFU));
        }
        return out;
    }
};

std::vector<Issued> scenario() {
    const auto train = static_cast<std::int32_t>(test::kTrainModel);
    return {{.tick = 0, .free = false, .command = LoanTake{.amount = 200'000, .term = 1}},
            {.tick = 0, .free = false, .command = TrackDrag{.x = 40, .ys = 34, .view_level = 3, .dir = 5, .steps = 9}},
            {.tick = 3, .free = false, .command = VehicleBuy{.slot = 0, .model = train, .cars = 2}},
            {.tick = 5, .free = false, .command = VehiclePlace{.slot = 0, .x = 42, .y = 44, .level = 3}},
            {.tick = 900, .free = false, .command = SetFastForward{.on = 1}},
            {.tick = 2'000, .free = true, .command = VehicleBuy{.slot = 30, .model = 43}},
            {.tick = 2'500, .free = false, .command = SetFastForward{.on = 0}}};
}

}  // namespace

TEST_CASE("simulation: commands run at step 6 of their tick, journal and results", "[sim][cmd]") {
    Run run;
    run.sim.submit(LoanTake{.amount = 1'000, .term = 1});
    CHECK(run.sim.take_results().empty());
    CHECK(run.sim.pending_commands() == 1);
    (void)run.sim.tick();
    auto results = run.sim.take_results();
    REQUIRE(results.size() == 1);
    CHECK(results[0].issued.tick == 0);
    CHECK(results[0].result.ok());
    const Result now = run.sim.execute_now(BankOpen{});
    CHECK(now.ok());
    REQUIRE(run.sim.journal().size() == 2);
    CHECK(run.sim.journal()[1].tick == 1);
    CHECK_FALSE(run.sim.schedule({.tick = 0, .free = false, .command = BankOpen{}}));
    CHECK(run.sim.check(LoanTake{.amount = 0, .term = 1}).reason == Reason::amount_zero);
    CHECK(run.sim.journal().size() == 2);  // check() records nothing
    // Fast forward: the action counter grows on every later tick (rng.md).
    const std::int16_t counter = run.sim.rng().action_counter();
    run.sim.submit(SetFastForward{.on = 1});
    (void)run.sim.run_ticks(3);
    CHECK(run.sim.rng().action_counter() == counter + 2);
}

TEST_CASE("determinism: the same command list gives the same state; the journal replays it", "[sim][cmd]") {
    constexpr std::uint64_t kTicks = 3'000;
    Run a;
    Run b;
    for (const Issued& i : scenario()) {
        REQUIRE(a.sim.schedule(i));
        REQUIRE(b.sim.schedule(i));
    }
    (void)a.sim.run_ticks(kTicks);
    (void)b.sim.run_ticks(kTicks);
    CHECK(a.bytes() == b.bytes());
    CHECK(a.sim.journal().size() == scenario().size());
    CHECK(a.f.net.vehicles[0].on_map());
    // Live submissions at the same ticks, recorded and replayed through JSON.
    Run live;
    const auto list = scenario();
    std::size_t next = 0;
    for (std::uint64_t t = 0; t < kTicks; ++t) {
        while (next < list.size() && list[next].tick == t) {
            if (t % 2 == 0) {
                (void)live.sim.execute_now(list[next].command, list[next].free);
            } else {
                live.sim.submit(list[next].command, list[next].free);
            }
            ++next;
        }
        (void)live.sim.tick();
    }
    CHECK(live.bytes() == a.bytes());
    const auto replayed = oa4::save::parse_commands(oa4::save::commands_to_json(live.sim.journal()).dump());
    Run replay;
    for (const Issued& i : replayed) {
        REQUIRE(replay.sim.schedule(i));
    }
    (void)replay.sim.run_ticks(kTicks);
    CHECK(replay.bytes() == a.bytes());
}

// --- set_rule (issue #148): rule changes of a running Modern game are player commands ---

TEST_CASE("set_rule: option keys, record, JSON with the option's id", "[sim][cmd][rules]") {
    // Every option has its own key, and the key finds it again.
    std::set<std::int32_t> keys;
    for (const OptionInfo& o : option_catalogue()) {
        CAPTURE(o.id);
        CHECK(keys.insert(option_key(o.id)).second);
        CHECK(find_option_key(option_key(o.id)) == &o);
    }
    CHECK(find_option_key(option_key("tweak.no_such_rule")) == nullptr);
    const SetRule c = make_set_rule("tweak.no_tax", 1);
    CHECK(to_string(c) == "set_rule option=tweak.no_tax value=1");
    CHECK(to_string(SetRule{.option = 7, .value = 0}) == "set_rule option=7 value=0");
    // Journals name the option by id; the integer key is read too.
    const oa4::save::Json json = oa4::save::commands_to_json(std::vector<Issued>{{.tick = 9, .command = c}});
    CHECK(json.dump().find("\"option\": \"tweak.no_tax\"") != std::string::npos);
    const auto back = oa4::save::parse_commands(json.dump());
    REQUIRE(back.size() == 1);
    CHECK(to_record(back[0].command) == to_record(Command{c}));
    const auto by_key = oa4::save::parse_commands(
        std::format(R"([{{"tick": 1, "cmd": "set_rule", "option": {}, "value": 1}}])", option_key("tweak.no_tax")));
    REQUIRE(by_key.size() == 1);
    CHECK(std::get<SetRule>(by_key[0].command).option == c.option);
    CHECK_THROWS(oa4::save::parse_commands(R"([{"tick": 1, "cmd": "set_rule", "option": "tweak.nope", "value": 1}])"));
    CHECK_THROWS(oa4::save::parse_commands(R"([{"tick": 1, "cmd": "loan_take", "amount": "tweak.no_tax"}])"));
    // Mods do not get it: the rules stay the player's choice.
    const auto mods = mod_command_names();
    CHECK(std::ranges::find(mods, SetRule::kName) == mods.end());
    CHECK(mods.size() + 1 == command_names().size());
}

TEST_CASE("set_rule: refusals and what a change reaches", "[sim][cmd][rules]") {
    Fixture f;
    f.rules.modern_construction = true;
    Target t = f.target();
    t.edit_rules = &f.rules;
    f.net.rules = f.rules;
    // Classic keeps its rules; without options to edit (the editor) the command is unavailable.
    f.rules.modern_construction = false;
    CHECK(apply(make_set_rule("tweak.no_tax", 1), t).reason == Reason::rules_classic);
    f.rules.modern_construction = true;
    CHECK(apply(make_set_rule("tweak.no_tax", 1), f.target()).reason == Reason::unavailable);
    CHECK(apply(SetRule{.option = 12345, .value = 1}, t).reason == Reason::unknown_option);
    CHECK(apply(make_set_rule("tweak.no_tax", 2), t).reason == Reason::option_value);
    CHECK(apply(make_set_rule("tweak.loan_limit_percent", 1), t).reason == Reason::unknown_option);
    CHECK(apply(make_set_rule("tweak.higher_loan_limit.percent", 0), t).reason == Reason::option_value);
    CHECK(apply(make_set_rule("tweak.higher_loan_limit.percent", 1001), t).reason == Reason::option_value);
    CHECK(apply(make_set_rule("tweak.no_tax", 0), t).reason == Reason::no_effect);  // already off
    // The options a running game never changes, with the lock in Result::code; a number follows its switch.
    for (const auto& [id, lock] : {std::pair{"tweak.start_capital", RuleLock::new_game_only},
                                   std::pair{"tweak.start_capital.amount", RuleLock::new_game_only},
                                   std::pair{"tweak.real_time_rng", RuleLock::random_source},
                                   std::pair{"fix.market.stock_base_prices", RuleLock::price_base}}) {
        CAPTURE(id);
        const OptionInfo& info = *find_option(id);
        const Result r = apply(make_set_rule(id, info.is_switch() ? 1 : info.max), t);
        CHECK(r.reason == Reason::rule_locked);
        CHECK(r.code == static_cast<std::int32_t>(lock));
    }
    CHECK(f.rules == RuleOptions{.modern_construction = true});  // nothing changed
    // A change acts at once: the simulation's options, the network's copy, the money limits.
    REQUIRE(apply(make_set_rule("tweak.cash_64bit", 1), t).ok());
    CHECK(f.rules.tweak.cash_64bit);
    CHECK(f.net.rules.tweak.cash_64bit);
    CHECK(f.state.limits.cash_max == kCashMax64);
    CHECK(f.state.limits.saturate_all);
    REQUIRE(apply(make_set_rule("tweak.higher_loan_limit.percent", 250), t).ok());
    CHECK(f.rules.tweak.loan_limit_percent == 250);
    // validate() works on a copy of the options too.
    CHECK(validate(make_set_rule("fix.economy.saturating_cash", 1), t).ok());
    CHECK_FALSE(f.rules.fix.saturating_cash);
    CHECK_FALSE(f.net.rules.fix.saturating_cash);
}

TEST_CASE("set_rule: locks that depend on the game's state", "[sim][cmd][rules]") {
    Fixture f;
    f.rules.modern_construction = true;
    f.net.rules = f.rules;
    Target t = f.target();
    t.edit_rules = &f.rules;
    const auto lock_of = [&](std::string_view id, std::int32_t v) { return rule_lock(make_set_rule(id, v), t); };
    // Money: switching a cap off is refused while the money is above the lower cap; on is always fine.
    REQUIRE(apply(make_set_rule("tweak.cash_64bit", 1), t).ok());
    f.state.cash = 3'000'000'000;  // beyond the i32 range: only 64-bit money holds it
    CHECK(lock_of("tweak.cash_64bit", 0) == RuleLock::money_over_cap);
    const Result off = apply(make_set_rule("tweak.cash_64bit", 0), t);
    CHECK(off.reason == Reason::rule_locked);
    CHECK(off.code == static_cast<std::int32_t>(RuleLock::money_over_cap));
    CHECK(f.rules.tweak.cash_64bit);
    f.state.cash = 100;
    f.state.aktiva[3] = 5'000'000'000;  // a wide balance-sheet value alone locks it too
    CHECK(lock_of("tweak.cash_64bit", 0) == RuleLock::money_over_cap);
    f.state.aktiva[3] = 0;
    f.state.cash = 2'100'000'000;  // fits the i32 field, not the original cap (economy.cash.max)
    CHECK(lock_of("tweak.cash_64bit", 0) == RuleLock::money_over_cap);
    f.state.cash = 1'000;                                                // fits the original cap
    CHECK(lock_of("fix.economy.saturating_cash", 1) == RuleLock::none);  // other rules leave the cap alone
    CHECK(lock_of("tweak.cash_64bit", 0) == RuleLock::none);
    REQUIRE(apply(make_set_rule("tweak.cash_64bit", 0), t).ok());
    // Super Project cost: not while a project is picked but not accepted.
    f.state.super_projects[1].state = 0;
    f.state.super_projects[1].level = 3;
    CHECK(lock_of("fix.construction.super_project_cost", 1) == RuleLock::project_planned);
    f.state.super_projects[1].state = 1;  // accepted: the cost is booked, the lines are history
    CHECK(lock_of("fix.construction.super_project_cost", 1) == RuleLock::none);
    // Unlimited catalogue: on at any time; off only while the catalogue fits DB.DAT.
    REQUIRE(apply(make_set_rule("tweak.unlimited_catalogue", 1), t).ok());
    CHECK(f.net.map.unlimited_catalogue);
    CHECK(lock_of("tweak.unlimited_catalogue", 0) == RuleLock::none);
    f.net.map.db.resize(f.net.map.db.size() + static_cast<std::size_t>(tr::kDbLevels),
                        tr::kNoSprite);  // row 512 exists
    REQUIRE(f.net.map.extended());
    CHECK(lock_of("tweak.unlimited_catalogue", 0) == RuleLock::catalogue_extended);
    CHECK(apply(make_set_rule("tweak.unlimited_catalogue", 0), t).reason == Reason::rule_locked);
    CHECK(f.net.map.unlimited_catalogue);
}

namespace {

// The run of `scenario()` with two rule changes mid-game (issue #148): the higher loan limit lets the second loan
// through that the original's limit refuses; the locked start capital is refused and journaled as well.
std::vector<Issued> rule_scenario() {
    std::vector<Issued> out = scenario();
    out.push_back({.tick = 1'000, .free = false, .command = make_set_rule("tweak.higher_loan_limit", 1)});
    out.push_back({.tick = 1'000, .free = false, .command = make_set_rule("tweak.start_capital", 1)});
    out.push_back({.tick = 1'200, .free = false, .command = LoanTake{.amount = 600'000, .term = 2}});
    std::ranges::stable_sort(out, {}, &Issued::tick);
    return out;
}

std::vector<std::uint8_t> state_bytes(Fixture& f, Simulation& sim) {
    f.state = sim.state();
    auto out = f.snapshot();
    out.push_back(static_cast<std::uint8_t>(sim.rng().action_counter()));
    const std::uint32_t rng = sim.rng().state();
    for (int k = 0; k < 4; ++k) {
        out.push_back(static_cast<std::uint8_t>((rng >> (8 * k)) & 0xFFU));
    }
    for (const std::string& o : active_options(sim.rules())) {
        out.insert(out.end(), o.begin(), o.end());
    }
    return out;
}

// A game saved at `saved`'s current tick and loaded again: state, generator, network and city copied, the options
// through the save's JSON form (OPENA4.JSON "options") and the Modern flag set by the game, like GameSession's load.
struct Loaded {
    Fixture f;
    tr::TransportWorld world{f.net};
    Simulation sim;
    explicit Loaded(Run& saved)
        : sim{saved.sim.state(), world, saved.sim.rng(),
              oa4::save::options_from_json(
                  oa4::save::Json::parse(oa4::save::options_to_json(saved.sim.rules()).dump()))} {
        f.net = saved.f.net;
        f.c = saved.f.c;
        f.c.net = &f.net;
        sim.set_modern_construction(true);
        sim.attach(&f.net, &f.c);
        f.c.rng = &sim.rng();
    }
};

}  // namespace

TEST_CASE("set_rule: a mid-game rule change replays bit-exactly, also after a save and a load", "[sim][cmd][rules]") {
    constexpr std::uint64_t kTicks = 3'000;
    constexpr std::uint64_t kSaveAt = 1'100;
    const std::vector<Issued> list = rule_scenario();
    Run a;
    a.sim.set_modern_construction(true);
    for (const Issued& i : list) {
        REQUIRE(a.sim.schedule(i));
    }
    (void)a.sim.run_ticks(kSaveAt);
    CHECK(a.sim.rules().tweak.higher_loan_limit);
    CHECK_FALSE(a.sim.rules().tweak.start_capital);
    Loaded loaded(a);
    (void)a.sim.run_ticks(kTicks - kSaveAt);
    // The reasons of the rule changes and of the second loan, in execution order.
    const auto reasons = [](Simulation& sim) {
        std::vector<Reason> out;
        for (const Simulation::Executed& e : sim.take_results()) {
            const auto* loan = std::get_if<LoanTake>(&e.issued.command);
            if (std::holds_alternative<SetRule>(e.issued.command) || (loan != nullptr && loan->amount == 600'000)) {
                out.push_back(e.result.reason);
            }
        }
        return out;
    };
    CHECK(reasons(a.sim) == std::vector<Reason>{Reason::none, Reason::rule_locked, Reason::none});
    CHECK(a.sim.journal().size() == list.size());  // refused commands are journaled too
    const auto expect = state_bytes(a.f, a.sim);

    // The same list again, and its journal through JSON, give the same state.
    Run b;
    b.sim.set_modern_construction(true);
    for (const Issued& i : list) {
        REQUIRE(b.sim.schedule(i));
    }
    (void)b.sim.run_ticks(kTicks);
    CHECK(state_bytes(b.f, b.sim) == expect);
    Run replay;
    replay.sim.set_modern_construction(true);
    for (const Issued& i : oa4::save::parse_commands(oa4::save::commands_to_json(a.sim.journal()).dump())) {
        REQUIRE(replay.sim.schedule(i));
    }
    (void)replay.sim.run_ticks(kTicks);
    CHECK(state_bytes(replay.f, replay.sim) == expect);
    CHECK(replay.sim.journal().size() == a.sim.journal().size());

    // The game saved after the change and loaded again: the rest of the journal gives the same state.
    for (const Issued& i : a.sim.journal()) {
        if (i.tick >= kSaveAt) {
            REQUIRE(loaded.sim.schedule({.tick = i.tick - kSaveAt, .free = i.free, .command = i.command}));
        }
    }
    (void)loaded.sim.run_ticks(kTicks - kSaveAt);
    CHECK(state_bytes(loaded.f, loaded.sim) == expect);

    // Without the rule change the second loan is over the original's limit: the change made the difference.
    Run vanilla;
    vanilla.sim.set_modern_construction(true);
    for (const Issued& i : list) {
        if (!std::holds_alternative<SetRule>(i.command)) {
            REQUIRE(vanilla.sim.schedule(i));
        }
    }
    (void)vanilla.sim.run_ticks(kTicks);
    CHECK(reasons(vanilla.sim) == std::vector<Reason>{Reason::over_limit});
    CHECK(vanilla.sim.state().loans < a.sim.state().loans);
}

TEST_CASE("demolish_town (#191): a set_rule and a demolish of a field replay bit-exactly", "[sim][cmd][rules]") {
    constexpr std::uint64_t kTicks = 600;
    const BuildingDemolish field{.x = 60, .ys = 60 - 2 * 3, .view_level = 15};
    const std::vector<Issued> list{
        {.tick = 10, .free = false, .command = field},  // the switch is off: the original's refusal
        {.tick = 20, .free = false, .command = make_set_rule("tweak.demolish_town", 1)},
        {.tick = 30, .free = false, .command = field}};
    const auto start = [&](Run& r) {
        r.sim.set_modern_construction(true);
        REQUIRE(r.f.net.map.set_cell_sprite(60, 60, 3, 0xB3));
    };
    Run a;
    start(a);
    for (const Issued& i : list) {
        REQUIRE(a.sim.schedule(i));
    }
    (void)a.sim.run_ticks(kTicks);
    std::vector<Reason> reasons;
    for (const Simulation::Executed& e : a.sim.take_results()) {
        reasons.push_back(e.result.reason);
    }
    CHECK(reasons == std::vector<Reason>{Reason::building_refused, Reason::none, Reason::none});
    CHECK(a.f.net.map.cell_sprite(60, 60, 3) == 1);
    CHECK(a.f.c.state.demolish_town_used);
    const auto expect = state_bytes(a.f, a.sim);

    Run replay;
    start(replay);
    for (const Issued& i : oa4::save::parse_commands(oa4::save::commands_to_json(a.sim.journal()).dump())) {
        REQUIRE(replay.sim.schedule(i));
    }
    (void)replay.sim.run_ticks(kTicks);
    CHECK(state_bytes(replay.f, replay.sim) == expect);

    // Without the rule change the field stays.
    Run vanilla;
    start(vanilla);
    REQUIRE(vanilla.sim.schedule(list[0]));
    REQUIRE(vanilla.sim.schedule(list[2]));
    (void)vanilla.sim.run_ticks(kTicks);
    CHECK(vanilla.f.net.map.cell_sprite(60, 60, 3) == 0xB3);
    CHECK(state_bytes(vanilla.f, vanilla.sim) != expect);
}

TEST_CASE("set_rule: free building placement replays bit-exactly with its piece layer and lock (#195)",
          "[sim][cmd][rules][free_placement]") {
    // Screen cell (41, 40): u = 61, v = -21, both odd, so a 2 x 2 park there is off the grid.
    const std::vector<Issued> list{
        {.tick = 2, .free = false, .command = make_set_rule("tweak.free_building_placement", 1)},
        {.tick = 4,
         .free = true,
         .command = BuildingPlace{.tool = 11, .variant = 0, .x = 41, .ys = 40, .view_level = 15}},
        {.tick = 6, .free = false, .command = make_set_rule("tweak.free_building_placement", 0)},
    };
    const auto play = [](Run& r, const std::vector<Issued>& issued) {
        r.sim.set_modern_construction(true);
        r.f.c.tables.set_u8(city::kDsFootprints + (0xAA - 0xA8), 0x22);
        r.f.net.tables.set_u16(tr::kDsToolPriceCounts + 2 * 11, 4);  // tool 11 has four variants
        for (const Issued& i : issued) {
            REQUIRE(r.sim.schedule(i));
        }
        (void)r.sim.run_ticks(40);
    };
    Run a;
    play(a, list);
    std::vector<Reason> reasons;
    for (const Simulation::Executed& e : a.sim.take_results()) {
        reasons.push_back(e.result.reason);
    }
    CHECK(reasons == std::vector<Reason>{Reason::none, Reason::none, Reason::rule_locked});
    CHECK(a.f.net.map.has_piece_entries());
    CHECK(a.sim.rules().tweak.free_building_placement);
    const auto expect = state_bytes(a.f, a.sim);
    Run b;
    play(b, list);
    CHECK(state_bytes(b.f, b.sim) == expect);
    Run replay;
    play(replay, oa4::save::parse_commands(oa4::save::commands_to_json(a.sim.journal()).dump()));
    CHECK(state_bytes(replay.f, replay.sim) == expect);
    // Without the switch the same click follows the original: no entries.
    Run vanilla;
    play(vanilla, {list[1]});
    CHECK_FALSE(vanilla.f.net.map.has_piece_entries());
}
