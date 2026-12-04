// Purchase, sale, placement and the construction price functions (transport.md 3.8, 6); values by hand.
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "transport_test_util.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::Line;

namespace {

std::string name_of(const Vehicle& v) {
    return {reinterpret_cast<const char*>(v.name.data())};  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

}  // namespace

TEST_CASE("buying and selling trains", "[transport]") {
    Line l;
    // ((6000 * 3 / 3 + 6000) * 333) / 4 = 999,000
    CHECK(train_price(l.net.tables, test::kTrainModel, 5, false) == 999'000);
    CHECK(train_price(l.net.tables, test::kTrainModel, 5, true) == 599'400);
    const ActionResult bought = buy_train(l.net, l.state, 0, test::kTrainModel, 5);
    REQUIRE(bought.ok());
    CHECK(bought.amount == 999'000);
    CHECK(l.state.cash == 1'000);
    CHECK(l.state.expense[0][0][0] == 999'000);
    const Vehicle& v = l.net.vehicles[0];
    CHECK(v.model == test::kTrainModel);
    CHECK(v.cars_n == 5);
    CHECK(v.flags == 0);  // slot 0: DS:0x00B2[0] = 0, passenger model
    CHECK(v.state == static_cast<std::uint8_t>(VehicleState::bought));
    CHECK(name_of(v) == "ZUG   01");
    CHECK(l.state.vehicle_records[0].model == test::kTrainModel);
    CHECK(l.state.vehicle_records[0].b == 5);

    CHECK(buy_train(l.net, l.state, 0, test::kTrainModel, 2).refusal == Refusal::slot_occupied);
    CHECK(buy_train(l.net, l.state, 1, test::kTrainModel, 2).refusal == Refusal::cannot_afford);
    CHECK(l.net.vehicles[1].model == 0);

    const ActionResult sold = sell_train(l.net, l.state, 0);
    REQUIRE(sold.ok());
    CHECK(sold.amount == 599'400);
    CHECK(l.state.cash == 600'400);
    CHECK(l.state.income[0][0][0] == 599'400);
    CHECK(l.net.vehicles[0] == Vehicle{});
    CHECK(sell_train(l.net, l.state, 0).refusal == Refusal::slot_empty);

    // freight: g = 6 for model >= 33; flag 0x20 plus slot flag 1 << 2; 2 cars -> (0 + 8000) * 333 / 4 = 666,000
    l.state.cash = 1'000'000;
    REQUIRE(buy_train(l.net, l.state, 11, test::kFreightModel, 2).ok());
    CHECK(l.net.vehicles[11].flags == 0x24);
    CHECK(l.net.vehicles[11].speed_delay == 1);
    CHECK(name_of(l.net.vehicles[11]) == "ZUG   12");
    CHECK(l.state.cash == 334'000);
    l.net.vehicles[11].flags |= kFlagOnMap;
    CHECK(sell_train(l.net, l.state, 11).refusal == Refusal::on_map);
}

TEST_CASE("buying and selling buses", "[transport]") {
    Line l;
    CHECK(bus_price(l.net.tables, test::kBusModel) == 3125);       // 500 * 25 / 4
    CHECK(bus_sale_value(l.net.tables, test::kBusModel) == 1875);  // 500 * 25 * 3 / 5 / 4
    REQUIRE(buy_bus(l.net, l.state, 30, test::kBusModel).ok());
    CHECK(l.state.expense[1][0][0] == 3125);
    CHECK(name_of(l.net.vehicles[30]) == "BUS 01");
    CHECK(l.net.vehicles[30].cars_n == 1);
    CHECK(buy_bus(l.net, l.state, 12, test::kBusModel).refusal == Refusal::invalid_argument);
    l.state.cash = 1'000;  // quirk 8: selling needs cash >= sale value
    CHECK(sell_bus(l.net, l.state, 30).refusal == Refusal::cannot_afford);
    l.state.cash = 2'000;
    REQUIRE(sell_bus(l.net, l.state, 30).ok());
    CHECK(l.state.cash == 3'875);
    CHECK(l.state.income[1][0][0] == 1875);
}

TEST_CASE("placing and removing a train", "[transport]") {
    Line l;
    l.state.cash = 5'000'000;
    REQUIRE(buy_train(l.net, l.state, 0, test::kTrainModel, 5).ok());
    REQUIRE(buy_train(l.net, l.state, 2, test::kTrainModel, 2).ok());
    CHECK(place_fee(l.net, 0, false) == 600);  // (6000 / 50) * 5
    CHECK(place_fee(l.net, 0, true) == 1200);
    const std::int32_t cash = l.state.cash;
    const ActionResult placed = place_vehicle(l.net, l.state, 2, l.c[5].x, l.c[5].y, 3, false);
    REQUIRE(placed.ok());
    CHECK(placed.amount == 60);  // (6000 / 50) * 2 / 4
    CHECK(l.state.cash == cash - 60);
    // laid on c4, c3 (direction 1 ahead of the click), reversed to face c5, then one step into c5
    const Vehicle& v = l.net.vehicles[2];
    CHECK(l.head_at(2, 5));
    CHECK(v.cars[1].x == l.c[4].x);
    CHECK(v.cars[1].y == l.c[4].y);
    CHECK(v.dirs[0] == 5);
    CHECK(v.flags == 0x05);
    CHECK(v.diagram_id == 0xFF);
    CHECK(v.state == static_cast<std::uint8_t>(VehicleState::running));

    CHECK(place_vehicle(l.net, l.state, 0, l.c[5].x, l.c[5].y, 3, false).refusal == Refusal::cell_occupied);
    CHECK(place_vehicle(l.net, l.state, 0, 70, 70, 3, false).refusal == Refusal::wrong_piece);
    l.lay(8, test::kSlope);
    CHECK(place_vehicle(l.net, l.state, 0, l.c[8].x, l.c[8].y, 3, false).refusal == Refusal::slope_or_switch);

    CHECK(remove_vehicle(l.net, l.state, l.c[4].x, l.c[4].y, 3, true, 0).refusal == Refusal::train_in_bus_tool);
    const std::int32_t before = l.state.cash;
    const ActionResult removed = remove_vehicle(l.net, l.state, l.c[4].x, l.c[4].y, 3, false, 0);
    REQUIRE(removed.ok());
    CHECK(removed.slot == 2);
    CHECK(removed.amount == 300);  // quirk 10: fee of the selected slot 0 in remove mode, 1200 / 4
    CHECK(l.state.cash == before - 300);
    CHECK(v.flags == 0x04);
    CHECK(v.model == test::kTrainModel);
    CHECK(v.cars_n == 2);
    CHECK(v.cars[0] == Car{});
    CHECK(v.state == static_cast<std::uint8_t>(VehicleState::bought));
    CHECK(remove_vehicle(l.net, l.state, l.c[4].x, l.c[4].y, 3, false, 0).refusal == Refusal::no_vehicle);
}

TEST_CASE("track drag prices", "[transport]") {
    CHECK(drag_price(TrackTool::rail, false, 9, 10, 3, false).cost == 2'250);
    CHECK(drag_price(TrackTool::rail, false, 9, 10, 3, false).shown() == 2'260);
    CHECK(drag_price(TrackTool::rail, true, 9, 10, 3, false).cost == 450);
    const DragPrice tunnel = drag_price(TrackTool::tunnel_rail, false, 4, 5, 2, false);
    CHECK(tunnel.cost == 4'050'000);  // 27 * 4 = 108, x 3 = 324, x 50 = 16200, * 1000 / 4
    CHECK(tunnel.land == 15);
    CHECK(drag_price(TrackTool::tunnel_road, false, 4, 5, 2, true).shown() == 0);  // diagonal tunnel: nothing
    const DragPrice bridge = drag_price(TrackTool::bridge_road, false, 2, 4, 5, false);
    CHECK(bridge.cost == 50'000);  // 50 * 2 = 100, x (5 - 3) = 200
    CHECK(bridge.land == 8);
    CHECK(drag_price(TrackTool::monorail, false, 10, 7, 5, false).shown() == 125'000 + 14);
    CHECK(drag_price(TrackTool::monorail, false, 10, 7, 5, true).shown() == 125'000);
    // quirk 13: i16(27 * 1300) = -30436 -> * 50 * 1000 / 4
    CHECK(drag_price(TrackTool::tunnel_rail, false, 1300, 0, 3, false).cost == -380'450'000);
    CHECK(track_category(TrackTool::bridge_rail) == Category::trains);
    CHECK(track_category(TrackTool::tunnel_road) == Category::buses);
    GameState s;
    book_drag(s, TrackTool::road, 2'260, 5, 10);
    CHECK(s.expense[1][0][0] == 1'130);
}

TEST_CASE("slope prices", "[transport]") {
    CHECK(slope_price(3, false) == 10'000);
    CHECK(slope_price(1, false) == 60'000);
    CHECK(slope_price(5, false) == 20'000);
    CHECK(slope_price(3, true) == 2'000);
    CHECK(slope_afford_amount(10'000) == 2'500);
}

TEST_CASE("land helpers", "[transport]") {
    Line l;
    l.net.city.a.fill(0x23);
    l.net.city.b.fill(0x12);
    l.net.map.mr[MapLayers::index(40, 40)] |= static_cast<std::uint16_t>(2U << 10U);
    // (2*3 + 3*2 + 1 + 2 + 9*2) / 16 + 1 = 33 / 16 + 1 = 3
    CHECK(land_class_price(l.net, 40, 40) == 3);
    CHECK(land_class_price(l.net, 40, 41) == 1);  // landclass 0: 15 / 16 + 1
    // first cell 3 (not > 3), second cell (40, 41) 1 -> 4 > 3: stop; min(4, 3) * 100
    CHECK(land_price(l.net, 40, 40, 4, 4) == 300);
    l.net.map.db[0 * 16 + 3] = 1;  // own land everywhere: nothing to pay
    CHECK(land_price(l.net, 40, 40, 4, 4) == 0);
    l.net.map.db[0 * 16 + 3] = kNoSprite;
    CHECK(cell_free(l.net, 40, 40, 3, 2, 1, 0, 3) == 1 + 3 + 1);
    CHECK(cell_free(l.net, 40, 40, 2, 1, 1, 0, 3) == 0);              // corner 12 > 4 * 2 with sprite 0xFF
    CHECK(cell_free(l.net, 40, 40, 3, 1, 1, 0, 2) == 0);              // underground view and an empty level
    CHECK(cell_free(l.net, l.c[3].x, l.c[3].y, 3, 1, 1, 1, 3) == 0);  // flag 1: occupied track entry
}

TEST_CASE("station expansion stages", "[transport]") {
    Line l;
    l.station(0, 1);
    CHECK(station_expand_price(l.net, 0, 300) == 400'300);
    CHECK(station_reduce_price(l.net, 0) == 0);
    CHECK(apply_station_stage(l.net, l.state, 0, false, 0).refusal == Refusal::stage_refused);
    const ActionResult expanded = apply_station_stage(l.net, l.state, 0, true, 300);
    REQUIRE(expanded.ok());
    CHECK(expanded.amount == 100'075);
    CHECK(l.net.stations.byte(0, kStationTrack) == 0x75);
    CHECK(l.net.stations.byte(0, kStationTrack + 1) == 0x00);
    CHECK(l.state.stations[0].word3a == 0x0075);
    CHECK(station_reduce_price(l.net, 0) == 80'000);
    REQUIRE(apply_station_stage(l.net, l.state, 0, true, 0).ok());  // stage 4: 7 cells
    CHECK(l.net.stations.byte(0, kStationTrack + 1) == 0x1D);
    CHECK(station_expand_price(l.net, 0, 0) == 0);
    REQUIRE(apply_station_stage(l.net, l.state, 0, false, 0).ok());  // stage 5
    CHECK(l.net.stations.byte(0, kStationTrack + 1) == 0x00);
    REQUIRE(apply_station_stage(l.net, l.state, 0, false, 0).ok());  // stage 6
    CHECK(l.net.stations.byte(0, kStationTrack) == 0x01);
    l.net.stations.set_byte(0, kStopKind, 0x45);  // size class 4
    CHECK(station_expand_price(l.net, 0, 0) == 800'000);
    CHECK(station_build_price(10, 400, false) == 2'600);
    CHECK(station_build_price(10, 400, true) == 500);
    l.station(1, 8);
    l.net.stations.set_stat(0, kStatRevenue, 50);
    l.net.stations.set_stat(1, kStatRevenue, 70);
    CHECK(station_rank(l.net, 0) == 2);
    CHECK(station_rank(l.net, 1) == 1);
}

TEST_CASE("super project cost lines", "[transport]") {
    const ProjectCost star = super_project_cost(0, 10, 20, 5);
    CHECK(star.lines == std::array<std::int16_t, 5>{30, 150, 550, 720, 142});
    CHECK(star.total == 1592 * 2500);
    const ProjectCost mag = super_project_cost(1, 10, 20, 5);
    CHECK(mag.lines == std::array<std::int16_t, 5>{30, 300, 600, 745, 164});
    CHECK(mag.total == 1839 * 3750);
}
