// Season/hour palette rules (docs/spec/formats/palettes.md "Map screen: palette by season and hour").
#include "oa4/render/map_palette.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>

using namespace oa4::render;

TEST_CASE("map palette: season by month", "[render][palette]") {
    const std::array<int, 12> expected{3, 3, 0, 0, 0, 0, 1, 1, 1, 2, 2, 3};
    for (int m = 1; m <= 12; ++m) {
        CHECK(season_of_month(m) == expected[static_cast<std::size_t>(m - 1)]);
    }
    CHECK(season_of_month(13) == 3);  // wraps to January
    CHECK(season_of_month(0) == 3);   // December
}

TEST_CASE("map palette: file by season", "[render][palette]") {
    CHECK(season_palette_file(0) == "PLT1.COL");
    CHECK(season_palette_file(1) == "PLT1.COL");
    CHECK(season_palette_file(2) == "PLT2.COL");
    CHECK(season_palette_file(3) == "PLT3.COL");
    CHECK(season_palette_file(9) == "PLT3.COL");
    CHECK(season_palette_file(-1) == "PLT1.COL");
}

TEST_CASE("map palette: bank by hour and season (the spec's table)", "[render][palette]") {
    // Rows: hour 0..23; columns: seasons 0/1, 2, 3.
    constexpr std::array<std::array<int, 3>, 24> table{
        {{7, 7, 7}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {1, 1, 0}, {1, 1, 1},
         {2, 2, 1}, {2, 2, 2}, {3, 3, 2}, {3, 3, 3}, {3, 3, 3}, {3, 3, 3}, {3, 3, 3}, {3, 3, 3},
         {3, 3, 4}, {3, 3, 4}, {3, 3, 5}, {4, 4, 5}, {4, 4, 6}, {5, 4, 6}, {6, 5, 7}, {6, 6, 7}}};
    for (int h = 0; h < 24; ++h) {
        const auto& row = table[static_cast<std::size_t>(h)];
        CHECK(palette_bank(h, 0, true) == row[0]);
        CHECK(palette_bank(h, 1, true) == row[0]);
        CHECK(palette_bank(h, 2, true) == row[1]);
        CHECK(palette_bank(h, 3, true) == row[2]);
    }
    CHECK(palette_bank(24, 0, true) == 7);  // wraps to 0:00
    CHECK(palette_bank(-1, 0, true) == 6);  // 23:00
}

TEST_CASE("map palette: day/night colours off keep the daylight bank", "[render][palette]") {
    for (int h = 0; h < 24; ++h) {
        for (int s = 0; s < 4; ++s) {
            CHECK(palette_bank(h, s, false) == kDaylightBank);
        }
    }
}

TEST_CASE("map palette: choice for a date", "[render][palette]") {
    CHECK(map_palette_for(4, 10, true) == MapPaletteChoice{.file = "PLT1.COL", .bank = 3, .season = 0});
    CHECK(map_palette_for(8, 21, true) == MapPaletteChoice{.file = "PLT1.COL", .bank = 5, .season = 1});
    CHECK(map_palette_for(10, 21, true) == MapPaletteChoice{.file = "PLT2.COL", .bank = 4, .season = 2});
    CHECK(map_palette_for(1, 6, true) == MapPaletteChoice{.file = "PLT3.COL", .bank = 0, .season = 3});
    CHECK(map_palette_for(1, 23, false) == MapPaletteChoice{.file = "PLT3.COL", .bank = 3, .season = 3});
}
