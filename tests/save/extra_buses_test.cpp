// Buses 21..30 in the save (tweak.more_buses, issue #377, saves.md 14d): AT.DAT keeps the original's 52 records, the
// sidecar's "extra_buses" object the extra slots 52..61 and their SB / PB fields; a round trip restores them.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/save/sidecar.hpp"

using namespace oa4;
using namespace oa4::save;
namespace tr = oa4::sim::transport;
namespace fs = std::filesystem;

namespace {

// A network with bus 1 (slot 30), bus 21 (slot 52) and bus 30 (slot 61), two stops and a road junction.
tr::Network buses_network() {
    tr::Network net;
    for (std::size_t i = 0; i < 2; ++i) {
        net.bus_stops.set_byte(i, tr::kStopX, static_cast<std::uint8_t>(10 + i));
        net.bus_stops.set_byte(i, tr::kStopY, 20);
    }
    net.pb[0] = 40;
    net.pb[1] = 41;
    for (const unsigned slot : {30U, 52U, 61U}) {
        tr::Vehicle& v = net.vehicles[slot];
        v.model = 45;
        v.cars_n = 1;
        v.flags = tr::kFlagOnMap;
        v.cars[0] = {.x = static_cast<std::uint8_t>(slot), .y = 33, .level = 2};
        v.name = {'B', 'U', 'S'};
    }
    net.vehicles[52].load = 7;
    net.extra_buses.nibble[1][0] = 3;  // bus 21 departs at 15:00 from stop 1, turning there
    net.extra_buses.pm[1][0] = 1;
    net.extra_buses.turn[1][0] = 1;
    net.extra_buses.pb[0][9] = 0x08;  // bus 30's junction field
    return net;
}

}  // namespace

TEST_CASE("extra buses: AT.DAT keeps 52 records, the sidecar the rest, a round trip restores them", "[save][limits]") {
    const tr::Network net = buses_network();
    SaveSet set(SetKind::save);
    set.write_network(net);
    // What the original reads: 52 records, bus 1 in slot 30, no trace of buses 21..30.
    REQUIRE(set.file(SaveFile::at).size() == tr::kSlots * tr::kVehicleBytes);
    CHECK(set.file(SaveFile::at)[30 * tr::kVehicleBytes + 1] == 45);
    REQUIRE(set.has_sidecar());
    const Json* extra = set.sidecar_opt()->unknown.find(kExtraBusesKey);
    REQUIRE(extra != nullptr);
    CHECK(extra->find("vehicles")->items().size() == 2);
    CHECK(extra->find("stops")->items().size() == 1);
    CHECK(extra->find("junctions")->items().size() == 1);

    const fs::path dir = oa4::test::unique_root("oa4-extra-buses-test") / "SAV01";
    IoReport wr;
    set.write(dir, WriteKind::save_folder, wr);
    REQUIRE(wr.ok());
    IoReport rr;
    const SaveSet back = SaveSet::read(dir, SetKind::detect, rr);
    tr::Network loaded;
    REQUIRE(back.read_network(loaded));
    CHECK(loaded.vehicles[52] == net.vehicles[52]);
    CHECK(loaded.vehicles[61] == net.vehicles[61]);
    CHECK(loaded.vehicles[30] == net.vehicles[30]);
    CHECK(loaded.extra_buses == net.extra_buses);
    CHECK(loaded.extra_buses_used());
    // Written again: the same object.
    SaveSet again = back;
    again.write_network(loaded);
    CHECK(again.sidecar_opt()->unknown.find(kExtraBusesKey)->dump() == extra->dump());
}

TEST_CASE("extra buses: a network without them writes no object and loads with empty slots", "[save][limits]") {
    tr::Network net;
    net.vehicles[30].model = 45;
    SaveSet set(SetKind::save);
    set.write_network(net);
    CHECK((!set.has_sidecar() || set.sidecar_opt()->unknown.find(kExtraBusesKey) == nullptr));
    // A loaded network forgets slots 52..61 of a network used before (load_records clears them).
    tr::Network reused = buses_network();
    REQUIRE(set.read_network(reused));
    CHECK_FALSE(reused.extra_buses_used());
    CHECK(reused.extra_buses.fresh());
}

TEST_CASE("extra buses: the timetable vehicle 21..30 is kept in the sidecar (#383)", "[save][limits]") {
    tr::Network net;
    net.vehicles[30].model = 45;
    net.extra_buses.diagram_vehicle = 57;  // bus 26 picked in Spielinfo, no extra bus bought: the object still exists
    SaveSet set(SetKind::save);
    set.write_network(net);
    const Json* extra = set.sidecar_opt()->unknown.find(kExtraBusesKey);
    REQUIRE(extra != nullptr);
    CHECK(extra->find("diagram_vehicle")->as_int(0) == 57);
    tr::Network loaded;
    REQUIRE(set.read_network(loaded));
    CHECK(loaded.extra_buses.diagram_vehicle == 57);
    // No pick: no key and no object.
    net.extra_buses.diagram_vehicle = 0;
    SaveSet plain(SetKind::save);
    plain.write_network(net);
    CHECK((!plain.has_sidecar() || plain.sidecar_opt()->unknown.find(kExtraBusesKey) == nullptr));
    // A value outside 52..61 is skipped with a problem.
    Json bad = Json::object();
    bad.set("diagram_vehicle", Json::number(40));
    std::vector<std::string> problems;
    tr::Network other;
    (void)apply_extra_buses(bad, other, &problems);
    CHECK(other.extra_buses.diagram_vehicle == 0);
    CHECK(problems.size() == 1);
}

TEST_CASE("extra buses: malformed and stale entries are skipped with a problem", "[save][limits]") {
    tr::Network net;
    net.bus_stops.set_byte(0, tr::kStopX, 10);  // stop 0 in use, stop 1 not
    net.pb[0] = 40;                             // PB record 0 in use
    Json extra = Json::object();
    Json vehicles = Json::array();
    Json wrong_slot = Json::array();
    wrong_slot.push_back(Json::number(40));  // not an extra slot
    wrong_slot.push_back(Json::array());
    vehicles.push_back(std::move(wrong_slot));
    Json train = Json::array();
    train.push_back(Json::number(53));
    Json bytes = Json::array();
    for (int k = 0; k < 64; ++k) {
        bytes.push_back(Json::number(k == 1 ? 18 : 0));  // a train model
    }
    train.push_back(std::move(bytes));
    vehicles.push_back(std::move(train));
    extra.set("vehicles", std::move(vehicles));
    Json stops = Json::array();
    const auto row = [](std::initializer_list<int> v) {
        Json e = Json::array();
        for (const int x : v) {
            e.push_back(Json::number(x));
        }
        return e;
    };
    stops.push_back(row({0, 52, 1, 0, 9}));   // taken
    stops.push_back(row({1, 52, 1, 0, 9}));   // stop 1 is not in use
    stops.push_back(row({0, 52, 1, 0, 16}));  // nibble outside 0..15
    extra.set("stops", std::move(stops));
    Json junctions = Json::array();
    junctions.push_back(row({0, 61, 4}));  // taken
    junctions.push_back(row({1, 61, 4}));  // PB record 1 is not in use
    extra.set("junctions", std::move(junctions));
    std::vector<std::string> problems;
    CHECK(apply_extra_buses(extra, net, &problems) == 2);
    CHECK(problems.size() == 5);
    CHECK_FALSE(net.extra_buses_used());
    CHECK(net.extra_buses.nibble[0][0] == 9);
    CHECK(net.extra_buses.pb[0][9] == 4);
}
