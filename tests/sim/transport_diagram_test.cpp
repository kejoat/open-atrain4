// Schedule diagram (transport.md 4.10, 3a59:02ea): the dry run of a vehicle along its line and the rows it lists.
// Synthetic cases on the straight test line; a real-data case compares with rows the original computed in the Unicorn
// oracle (local files, see the second test case).
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "oa4/formats/byte_source.hpp"
#include "oa4/sim/transport/diagram.hpp"
#include "oa4/world/exe_tables.hpp"
#include "transport_test_util.hpp"

namespace {

using namespace oa4::sim;
using oa4::sim::test::kTrainModel;
using oa4::sim::test::Line;
namespace tr = oa4::sim::transport;

// Stations 0 (platform at c[2]) and 1 (platform at c[9]) at both ends of the line; the rail ends behind them.
Line two_stations() {
    Line l;
    l.station(0, 1);
    l.station(1, 8);
    return l;
}

// A train at c[5] heading for station 1, without a diagram link (AT 0x26 = 0xFF as every map sets it).
tr::Vehicle& train(Line& l) {
    tr::Vehicle& v = l.vehicle(0, kTrainModel, {5});
    v.diagram_id = 0xFF;
    return v;
}

std::string env(const char* name) {
    std::string value;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, name) == 0 && raw != nullptr) {
        value = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv(name)) {  // NOLINT(concurrency-mt-unsafe)
        value = v;
    }
#endif
    return value;
}

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE("diagram: a shuttle between two termini lists both stops and the first again", "[sim][transport][diagram]") {
    Line l = two_stations();
    train(l);
    // Phase 1: c[6..9] (4 turns) to station 1, turned at the terminus (direction 1). The round: 6 turns stop, 7 moves
    // to station 0 (step 17), 6 turns stop, 7 moves back to station 1 (step 30) = the first stop in the same direction.
    const tr::Diagram d = tr::schedule_diagram(l.net, 10, 0, 0);
    REQUIRE(d.status == 0);
    REQUIRE(d.rows.size() == 3);
    CHECK(d.rows[0] ==
          tr::DiagramRow{
              .station = 1, .flags = tr::kDiagramOneHour, .arrive = 10, .depart = 11, .platform = 0, .direction = 1});
    CHECK(d.rows[1] ==
          tr::DiagramRow{
              .station = 0, .flags = tr::kDiagramOneHour, .arrive = 12, .depart = 13, .platform = 0, .direction = 5});
    CHECK(d.rows[2].station == 1);
    CHECK(d.rows[2].arrive == 15);  // (60 + 30) / 6
    // The network is not touched.
    CHECK(l.head_at(0, 5));
}

TEST_CASE("diagram: passing and fixed departure stops", "[sim][transport][diagram]") {
    Line l = two_stations();
    train(l);
    SECTION("nibble 15 passes: flags 0, departure 15") {
        l.net.stations.set_byte(0, tr::kStopNibbles, 0xEF);  // slot 0 = low nibble
        const tr::Diagram d = tr::schedule_diagram(l.net, 10, 0, 0);
        REQUIRE(d.rows.size() >= 2);
        CHECK(d.rows[1].station == 0);
        CHECK(d.rows[1].flags == 0);
        CHECK(d.rows[1].depart == 15);
    }
    SECTION("nibble 3 with the PM bit: departs at 15:00, the stop lasts until then") {
        l.net.stations.set_byte(0, tr::kStopNibbles, 0xE3);
        l.net.stations.set_byte(0, tr::kStopPm, 0x01);
        const tr::Diagram d = tr::schedule_diagram(l.net, 10, 0, 0);
        REQUIRE(d.rows.size() == 3);
        CHECK(d.rows[1] == tr::DiagramRow{.station = 0,
                                          .flags = tr::kDiagramFixedTime,
                                          .arrive = 12,
                                          .depart = 15,
                                          .platform = 0,
                                          .direction = 5});
        // Stop from the clock 76 to 90 (14 turns), then 7 moves: back at station 1 on step 38.
        CHECK(d.rows[2].arrive == 16);
    }
    SECTION("the TURN bit marks the row") {
        l.net.stations.set_byte(0, tr::kStopTurn, 0x01);
        const tr::Diagram d = tr::schedule_diagram(l.net, 10, 0, 0);
        REQUIRE(d.rows.size() >= 2);
        CHECK(d.rows[1].flags == (tr::kDiagramOneHour | tr::kDiagramTurn));
    }
}

TEST_CASE("diagram: the vehicle's link starts the list and it wraps around", "[sim][transport][diagram]") {
    Line l = two_stations();
    tr::Vehicle& v = train(l);
    v.diagram_id = 0;    // station 0 ...
    v.diagram_link = 5;  // ... reached in direction 5
    const tr::Diagram d = tr::schedule_diagram(l.net, 10, 0, 0);
    REQUIRE(d.rows.size() == 3);
    CHECK(d.rows[0].station == 0);
    CHECK(d.rows[0].flags == (tr::kDiagramOneHour | tr::kDiagramFirst));
    CHECK(d.rows[0].arrive == 12);
    CHECK(d.rows[1].station == 1);
    CHECK(d.rows[1].arrive == 15);
    // Wrapped: the list starts again after the entry equal to the last one, shifted by the round's 26 steps.
    CHECK(d.rows[2].station == 0);
    CHECK(d.rows[2].arrive == 17);  // (60 + 17 + 26) / 6
}

TEST_CASE("diagram: a link that names no stop is dropped and the list built again", "[sim][transport][diagram]") {
    Line l = two_stations();
    tr::Vehicle& v = train(l);
    v.diagram_id = 7;  // no such stop on the line
    const tr::Diagram d = tr::schedule_diagram(l.net, 10, 0, 0);
    REQUIRE_FALSE(d.rows.empty());
    // The second run starts from the copy as the first run left it: at station 1, 26 steps later.
    CHECK(d.rows[0].station == 1);
    CHECK((d.rows[0].flags & tr::kDiagramFirst) == 0);
}

TEST_CASE("diagram: no diagram for an empty slot or a vehicle off the map", "[sim][transport][diagram]") {
    Line l = two_stations();
    CHECK(tr::schedule_diagram(l.net, 10, 0, 3).error == 6);
    l.vehicle(0, kTrainModel, {5}).flags = 0;
    const tr::Diagram d = tr::schedule_diagram(l.net, 10, 0, 0);
    CHECK(d.error == 7);
    CHECK(d.status == -2);
    CHECK(d.rows.empty());
}

TEST_CASE("diagram: a line without a stop comes back to its start", "[sim][transport][diagram]") {
    Line l;  // no stations: the train shuttles between the two rail ends
    train(l);
    const tr::Diagram d = tr::schedule_diagram(l.net, 10, 0, 0);
    CHECK(d.status == -1);
    CHECK(d.rows.empty());
}

// Rows the original computed (3a59:02ea in the Unicorn oracle on DOSBox snapshots; local files, never committed):
// OA4_DIAGRAM_CASES names a text file of lines "map <folder>" (a map folder dumped from the snapshot) followed by
// "<slot> <hour> <tick> <rows>" with rows as "station.flags.arrive.depart.platform.direction" joined by ','.
TEST_CASE("diagram: rows equal the original's (A4_TEST_EXE, OA4_DIAGRAM_CASES)", "[sim][transport][diagram][real]") {
    const std::string exe_path = env("A4_TEST_EXE");
    const std::string cases = env("OA4_DIAGRAM_CASES");
    if (exe_path.empty() || cases.empty()) {
        SKIP("A4_TEST_EXE or OA4_DIAGRAM_CASES not set");
    }
    const oa4::world::GameTables exe = oa4::world::read_exe_tables(oa4::formats::FileSource(exe_path));
    std::ifstream in(cases);
    REQUIRE(in);
    tr::Network net;
    std::string line;
    int compared = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream ls(line);
        if (line.starts_with("map ")) {
            const std::string folder = line.substr(4);
            net = tr::Network{};
            for (const oa4::world::DgroupWindow& w : exe.transport.windows) {
                net.tables.load(w.ds, w.bytes);
            }
            const auto f = [&](const char* name) { return read_file(folder + "/" + name); };
            REQUIRE(net.map.load_raw(f("MB.DAT"), f("MR.DAT"), f("MH.DAT"), f("MA.DAT"), f("DB.DAT"), f("DR.DAT"),
                                     f("DC.DAT")));
            REQUIRE(net.load_records(f("AT.DAT"), f("AS.DAT"), f("SB.DAT"), f("AP.DAT"), f("PB.DAT")));
            continue;
        }
        unsigned slot = 0;
        int hour = 0;
        int tick = 0;
        std::string rows;
        ls >> slot >> hour >> tick >> rows;
        std::vector<tr::DiagramRow> want;
        std::istringstream rs(rows);
        std::string row;
        while (std::getline(rs, row, ',')) {
            std::istringstream fs(row);
            std::array<int, 6> v{};
            for (int& x : v) {
                fs >> x;
                fs.ignore(1);
            }
            want.push_back({.station = v[0],
                            .flags = static_cast<std::uint8_t>(v[1]),
                            .arrive = v[2],
                            .depart = v[3],
                            .platform = v[4],
                            .direction = v[5]});
        }
        INFO("slot " << slot << " at " << hour << ":" << tick);
        CHECK(tr::schedule_diagram(net, hour, tick, slot).rows == want);
        ++compared;
    }
    CHECK(compared > 0);
}
