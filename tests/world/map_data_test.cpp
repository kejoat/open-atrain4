#include "oa4/world/map_data.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

#include "../test_tmp.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/world/exe_tables.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::world;

namespace {

MapFiles blank_files() {
    MapFiles f;
    f.mb.assign(16384, 0);
    f.mr.assign(32768, 0);
    f.mh.assign(16384, 12);
    f.ma.assign(16384, 0);
    f.db.assign(8192, 0xFF);
    f.dr.assign(12288, 0xFF);
    f.dc.assign(3072, 0);
    f.av.assign(7168, 0);
    return f;
}

void put_mr(MapFiles& f, int x, int y, std::uint16_t v) {
    const std::size_t i = (static_cast<std::size_t>(y) * 128 + static_cast<std::size_t>(x)) * 2;
    f.mr[i] = static_cast<std::uint8_t>(v);
    f.mr[i + 1] = static_cast<std::uint8_t>(v >> 8U);
}

// Cell (3,5): type 0x123 (MB 0x23 + MR bit 12), track entry 0x155, MR bits 14-15 = 2, height level 7 quarter 2 flag 1.
MapFiles sample_files() {
    MapFiles f = blank_files();
    f.mb[5 * 128 + 3] = 0x23;
    put_mr(f, 3, 5, static_cast<std::uint16_t>(0x1000 | 0x8000 | 0x155));
    f.mh[5 * 128 + 3] = (7 << 2) | 2 | 0x40;  // y*128+x like MB
    f.ma[5 * 128 + 3] = 9;
    const std::size_t type = 0x123 * 16;
    f.db[type + 0] = 0x10;
    f.db[type + 1] = 0x36;
    f.db[type + 2] = 0x20;
    f.db[type + 14] = 0x40;
    const std::size_t entry = 0x155 * 12;
    f.dr[entry + 0] = 0x11;
    f.dr[entry + 2] = 0x21;
    f.dr[entry + 11] = 0x50;
    const char* name = "BERLIN          ";
    for (std::size_t i = 0; i < 16; ++i) {
        f.av[0x20 + i] = static_cast<std::uint8_t>(name[i]);
    }
    f.av[0x06] = 0xB8;  // 1976 = 0x07B8
    f.av[0x07] = 0x07;
    f.av[0x08] = 4;
    f.av[0x0A] = 12;
    f.av[0x0C] = 9;
    return f;
}

}  // namespace

TEST_CASE("cell, track and height accessors", "[world][map]") {
    const MapData m = MapData::from_files(sample_files(), "synthetic");
    CHECK(m.cell_type(3, 5) == 0x123);
    CHECK(m.track_entry(3, 5) == 0x155);
    CHECK(m.mr_word(3, 5) == 0x9155);
    CHECK(m.height_raw(3, 5) == 0x5E);
    CHECK(m.height_level(3, 5) == 7);
    CHECK(m.height_quarter(3, 5) == 2);
    CHECK(m.height_flags(3, 5) == 1);
    CHECK(m.ma_raw(3, 5) == 9);
    CHECK(m.cell_type(5, 3) == 0);  // x and y are not interchangeable
    CHECK(m.height_level(5, 3) == 3);
}

TEST_CASE("180 degree rotation mirrors every accessor", "[world][map]") {
    MapData m = MapData::from_files(sample_files(), "synthetic");
    m.set_rotated(true);
    CHECK(m.rotated());
    CHECK(m.cell_type(124, 122) == 0x123);
    CHECK(m.track_entry(124, 122) == 0x155);
    CHECK(m.height_level(124, 122) == 7);
    CHECK(m.ma_raw(124, 122) == 9);
    CHECK(m.cell_type(3, 5) == 0);
    CHECK(m.sprites_at(124, 122).size() == 6);
}

TEST_CASE("sprites_at lists levels bottom to top", "[world][map]") {
    const MapData m = MapData::from_files(sample_files(), "synthetic");
    using S = SpriteSource;
    const std::vector<CellSprite> hidden{{0, 0x10, S::cell_type}, {0, 0x11, S::track},  {2, 0x20, S::cell_type},
                                         {2, 0x21, S::track},     {11, 0x50, S::track}, {14, 0x40, S::cell_type}};
    CHECK(m.sprites_at(3, 5) == hidden);
    const auto all = m.sprites_at(3, 5, false);
    REQUIRE(all.size() == hidden.size() + 1);
    CHECK(all[2] == CellSprite{1, 0x36, S::cell_type});
    CHECK(m.sprites_at(0, 0).empty());
}

TEST_CASE("resolved_sprites_at applies the variant rules", "[world][map]") {
    MapFiles f = sample_files();
    f.db[0x123 * 16 + 0] = 0xB3;  // scatter kind 1 when the table says so
    GameTables t;
    t.modes[11] = 1;
    std::vector<std::uint8_t> tv(kTotalSpriteIds, kNoMirror);
    tv[0x20] = 2;
    const MapData m = MapData::from_files(std::move(f), "synthetic");
    const SpriteResolver r(t, tv);
    const auto list = m.resolved_sprites_at(3, 5, r);
    REQUIRE(list.size() == 6);
    // (3,5): h = (2)*3/3 + (90+1)/7 = 2 + 13 = 15 -> 0x18C + 3
    CHECK(list[0].stored_id == 0xB3);
    CHECK(list[0].sprite == ResolvedSprite{0x18F, false});
    CHECK(list[2].sprite == ResolvedSprite{2, true});  // id 0x20: sheet 0, TV entry 2
}

TEST_CASE("map info and histogram", "[world][map]") {
    const MapData m = MapData::from_files(sample_files(), "synthetic");
    const MapInfo i = m.info();
    CHECK(i.name == "BERLIN");
    CHECK(i.year == 1976);
    CHECK(i.month == 4);
    CHECK(i.day == 12);
    CHECK(i.hour == 9);
    const auto h = m.type_histogram();
    CHECK(h[0] == 16383);
    CHECK(h[0x123] == 1);
}

TEST_CASE("map errors name file, expected and actual size", "[world][map]") {
    MapFiles f = sample_files();
    f.mr.resize(100);
    CHECK_THROWS_WITH(MapData::from_files(f, "MAP01"),
                      ContainsSubstring("MAP01/MR.DAT: expected 32768 bytes, found 100"));
    const MapData m = MapData::from_files(sample_files(), "synthetic");
    CHECK_THROWS_WITH(m.cell_type(128, 0), ContainsSubstring("(128, 0)"));
    CHECK_THROWS_AS(m.height_raw(0, -1), oa4::formats::FormatError);
    CHECK_THROWS_AS(m.db_sprite(512, 0), oa4::formats::FormatError);
    CHECK_THROWS_AS(m.dr_sprite(0, 12), oa4::formats::FormatError);
    MapFiles g = blank_files();
    put_mr(g, 0, 0, 0x3000);  // cell type 0x300 is beyond the 512 types of DB.DAT
    g.mb[0] = 5;
    CHECK_THROWS_WITH(MapData::from_files(g, "x").sprites_at(0, 0), ContainsSubstring("cell type 773"));
}

TEST_CASE("load reads a folder", "[world][map]") {
    namespace fs = std::filesystem;
    const fs::path dir = oa4::test::unique_root("oa4_map_data_test");
    fs::remove_all(dir);
    fs::create_directories(dir);
    const MapFiles f = sample_files();
    const auto write = [&](const char* name, const std::vector<std::uint8_t>& b) {
        std::ofstream out(dir / name, std::ios::binary);
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): ostream writes chars
        out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    };
    write("MB.DAT", f.mb);
    write("MR.DAT", f.mr);
    write("MH.DAT", f.mh);
    write("MA.DAT", f.ma);
    write("DB.DAT", f.db);
    write("DR.DAT", f.dr);
    write("DC.DAT", f.dc);
    CHECK_THROWS_WITH(MapData::load(dir), ContainsSubstring("AV.DAT: file not found"));
    write("AV.DAT", std::vector<std::uint8_t>(10));
    CHECK_THROWS_WITH(MapData::load(dir), ContainsSubstring("AV.DAT: expected 7168 bytes, found 10"));
    write("AV.DAT", f.av);
    CHECK(MapData::load(dir).cell_type(3, 5) == 0x123);
    fs::remove_all(dir);
}

// Optional check against real map folders: A4_TEST_MAPS=<folder>;<folder>... (A4_TEST_EXE adds the variant rules).
// Every cell of every map must resolve without an error; only counts are printed.
TEST_CASE("real maps (A4_TEST_MAPS)", "[world][real]") {
    const auto env = [](const char* name) {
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
    };
    const std::string maps = env("A4_TEST_MAPS");
    if (maps.empty()) {
        SKIP("A4_TEST_MAPS not set");
    }
    const std::string exe = env("A4_TEST_EXE");
    const SpriteResolver resolver = exe.empty() ? SpriteResolver(GameTables{}, {})
                                                : SpriteResolver(read_exe_tables(oa4::formats::FileSource(exe)), {});
    std::stringstream list(maps);
    std::string folder;
    while (std::getline(list, folder, ';')) {
        const MapData map = MapData::load(folder);
        std::size_t sprites = 0;
        for (int y = 0; y < kMapSize; ++y) {
            for (int x = 0; x < kMapSize; ++x) {
                sprites += map.resolved_sprites_at(x, y, resolver).size();
            }
        }
        std::cout << folder << ": '" << map.info().name << "', " << sprites << " sprites\n";
        CHECK(sprites > 0);
    }
}

TEST_CASE("corner heights use the staggered neighbours and clamp at the edge", "[world][map]") {
    MapFiles f = blank_files();
    const auto put = [&](int x, int y, std::uint8_t v) {
        f.mh[static_cast<std::size_t>(y) * 128 + static_cast<std::size_t>(x)] = v;
    };
    put(5, 4, 13);         // top of (5, 5): (x + (y & 1), y - 1) = (6, 4) for odd y
    put(6, 4, 14 | 0x80);  // bits 6-7 are not part of the height
    put(5, 5, 11);         // left = own value
    put(6, 5, 10);         // right
    put(6, 6, 9);          // bottom
    const MapData m = MapData::from_files(std::move(f), "synthetic");
    const CornerHeights c = m.corners(5, 5);
    CHECK(c == CornerHeights{{14, 11, 10, 9}});
    CHECK(c.min() == 9);
    CHECK(c.max() == 14);
    CHECK(c.lowest_level() == 2);
    CHECK(m.corners(0, 0) == CornerHeights{{12, 12, 12, 12}});  // (0, -1) is clamped to (0, 0)
    CHECK(m.corners(127, 127).c[kCornerRight] == 12);
    CHECK_THROWS_AS(m.corners(128, 0), oa4::formats::FormatError);
}

TEST_CASE("vehicle cars come from the active AT.DAT records", "[world][map]") {
    MapFiles f = blank_files();
    CHECK(MapData::from_files(f, "x").vehicle_cars().empty());  // AT.DAT is optional
    f.at.assign(kVehicleSlots * kVehicleRecordSize, 0);
    std::uint8_t* r = f.at.data() + 3 * kVehicleRecordSize;  // slot 3
    r[0] = 0x15;                                             // bit 0: on the map
    r[1] = 18;                                               // model
    r[0x17] = 0x32;                                          // low nibble: 2 cars
    r[2] = 24;
    r[3] = 108;
    r[4] = 0x11;  // level = low 4 bits
    r[5] = 24;
    r[6] = 106;
    r[7] = 1;
    r[0x27] = 0x00;
    r[0x28] = 0x70;  // 0x1B0 is beyond 0x19F: left out
    f.at[0] = 0;     // slot 0 inactive
    const auto cars = MapData::from_files(f, "x").vehicle_cars();
    REQUIRE(cars.size() == 1);
    CHECK(cars[0] == VehicleCar{.x = 24, .y = 108, .level = 1, .sprite = 0x140, .model = 18, .slot = 3});
    f.at.resize(100);
    CHECK_THROWS_WITH(MapData::from_files(f, "MAP01"), ContainsSubstring("MAP01/AT.DAT: expected 3328 bytes"));
}
