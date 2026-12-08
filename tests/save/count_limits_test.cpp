// Ports and airports beyond the original's count in the save (issue #363, saves.md 14d): AV.DAT keeps the original's
// five ship and two plane records (and record 4 for a ship of a further port under way), the sidecar's
// "count_limits" object the rest; stale parts (the original changed AV.DAT since) are not taken.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "../test_tmp.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/save/sidecar.hpp"

using namespace oa4;
using namespace oa4::save;
namespace fs = std::filesystem;

namespace {

// A save with seven ship records (the ship of record 6 under way) and two airports (four plane records).
SaveSet limits_set() {
    SaveSet set(SetKind::save);
    AvImage image = set.av();
    image.set_word(av::ports, 7);
    image.set_word(av::airport, 1);
    sim::Ships& s = image.state.ships;
    s.records.resize(7);
    for (std::size_t i = 0; i < s.records.size(); ++i) {
        s.records[i] = {.active = 1,
                        .dock = {static_cast<std::int16_t>(10 + i), 20},
                        .dir = 5,
                        .entry = {static_cast<std::int16_t>(11 + i), 21},
                        .in_dir = 3,
                        .edge = {-1, static_cast<std::int16_t>(-2 - static_cast<int>(i))},
                        .cargo = 1};
    }
    s.current = 6;
    s.phase = 1;
    sim::Planes& p = image.state.planes;
    p.records.resize(4);
    for (std::size_t i = 0; i < p.records.size(); ++i) {
        p.records[i].active = 1;
        p.records[i].dir = 7;
        p.records[i].phase = 4;
        p.records[i].home_x = static_cast<std::int16_t>(40 + i);
        p.records[i].pos = {.x = 5512, .y = -10696, .level = 15};
        p.records[i].spare[1] = 0x1234;
    }
    set.set_av(image, AvWriteMode::canonical);
    return set;
}

}  // namespace

TEST_CASE("count limits: AV.DAT keeps the original's tables, the sidecar the rest, a round trip restores it",
          "[save][limits]") {
    const SaveSet set = limits_set();
    // What the original reads: five ship records, the ship under way as record 4, two planes, the port count.
    const AvImage plain = decode_av(set.file(SaveFile::av));
    CHECK(plain.state.ships.records.size() == sim::kShipRecords);
    CHECK(plain.state.ships.current == 4);
    CHECK(plain.state.planes.records.size() == sim::kPlaneRecords);
    CHECK(plain.word(av::ports) == 7);
    REQUIRE(set.has_sidecar());
    const Json* limits = set.sidecar_opt()->unknown.find(kCountLimitsKey);
    REQUIRE(limits != nullptr);
    CHECK(limits->find("ships")->items().size() == 2);
    CHECK(limits->find("planes")->items().size() == 2);

    const fs::path dir = oa4::test::unique_root("oa4-count-limits-test") / "SAV01";
    IoReport wr;
    set.write(dir, WriteKind::save_folder, wr);
    REQUIRE(wr.ok());
    IoReport rr;
    const SaveSet back = SaveSet::read(dir, SetKind::detect, rr);
    const sim::GameState s = back.av().state;
    REQUIRE(s.ships.records.size() == 7);
    CHECK(s.ships.current == 6);
    CHECK(s.ships.records[6].dock.x == 16);
    CHECK(s.ships.records[6].edge.y == -8);
    REQUIRE(s.planes.records.size() == 4);
    CHECK(s.planes.records[3].home_x == 43);
    CHECK(s.planes.records[3].pos.y == -10696);
    CHECK(s.planes.records[3].spare[1] == 0x1234);
    // Written again: the same files.
    SaveSet again = back;
    again.set_av(back.av(), AvWriteMode::canonical);
    CHECK(again.file(SaveFile::av) == back.file(SaveFile::av));
    CHECK(again.sidecar_opt()->unknown.find(kCountLimitsKey)->dump() == limits->dump());
}

TEST_CASE("count limits: stale parts are not taken, a state within the tables writes no object", "[save][limits]") {
    SaveSet set = limits_set();
    // The original removed ports and the airport since (and its ship moved on to record 2).
    AvImage image = decode_av(set.file(SaveFile::av));
    image.set_word(av::ports, 5);
    image.set_word(av::airport, 0);
    image.state.ships.current = 2;
    set.file(SaveFile::av) = encode_av(image, AvWriteMode::preserve);
    const sim::GameState s = set.av().state;
    CHECK(s.ships.records.size() == sim::kShipRecords);
    CHECK(s.ships.current == 2);
    CHECK(s.planes.records.size() == sim::kPlaneRecords);

    SaveSet plain(SetKind::save);
    plain.set_av(plain.av(), AvWriteMode::canonical);
    CHECK_FALSE(plain.has_sidecar());  // a vanilla save gets no sidecar for this
}

TEST_CASE("count limits: malformed records are skipped with a problem", "[save][limits]") {
    sim::GameState s;
    Json limits = Json::object();
    Json ships = Json::array();
    ships.push_back(Json::array());  // wrong length
    Json big = Json::array();
    for (int k = 0; k < 10; ++k) {
        big.push_back(Json::number(k == 3 ? 70'000 : 1));  // outside i16
    }
    ships.push_back(std::move(big));
    limits.set("ships", std::move(ships));
    limits.set("planes", Json::array());
    limits.set("ship_current", Json::number(9));
    std::vector<std::string> problems;
    CHECK(apply_count_limits(limits, 9, 1, s, &problems) == 0);
    CHECK(s.ships.records.size() == sim::kShipRecords);
    CHECK(problems.size() == 2);  // two bad ship records; ship_current is stale (AV.DAT does not say 4)
}
