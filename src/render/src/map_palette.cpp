// Season and hour palette rules of docs/spec/formats/palettes.md.
#include "oa4/render/map_palette.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace oa4::render {
namespace {

// Bank by hour; columns: seasons 0 and 1, season 2, season 3 (palettes.md table).
constexpr std::array<std::array<std::uint8_t, 3>, 24> kBanks{{
    {7, 7, 7},  // 0
    {0, 0, 0},  // 1
    {0, 0, 0},  // 2
    {0, 0, 0},  // 3
    {0, 0, 0},  // 4
    {0, 0, 0},  // 5
    {1, 1, 0},  // 6
    {1, 1, 1},  // 7
    {2, 2, 1},  // 8
    {2, 2, 2},  // 9
    {3, 3, 2},  // 10
    {3, 3, 3},  // 11
    {3, 3, 3},  // 12
    {3, 3, 3},  // 13
    {3, 3, 3},  // 14
    {3, 3, 3},  // 15
    {3, 3, 4},  // 16
    {3, 3, 4},  // 17
    {3, 3, 5},  // 18
    {4, 4, 5},  // 19
    {4, 4, 6},  // 20
    {5, 4, 6},  // 21
    {6, 5, 7},  // 22
    {6, 6, 7},  // 23
}};

int wrap(int v, int n) noexcept {
    const int r = v % n;
    return r < 0 ? r + n : r;
}

}  // namespace

int season_of_month(int month) noexcept {
    const int m = wrap(month - 1, 12) + 1;
    if (m >= 3 && m <= 6) {
        return 0;
    }
    if (m >= 7 && m <= 9) {
        return 1;
    }
    if (m >= 10 && m <= 11) {
        return 2;
    }
    return 3;
}

std::string_view season_palette_file(int season) noexcept {
    switch (std::clamp(season, 0, kSeasons - 1)) {
        case 2:
            return "PLT2.COL";
        case 3:
            return "PLT3.COL";
        default:
            return "PLT1.COL";
    }
}

int palette_bank(int hour, int season, bool day_night) noexcept {
    if (!day_night) {
        return kDaylightBank;
    }
    const int s = std::clamp(season, 0, kSeasons - 1);
    const std::size_t column = s <= 1 ? 0 : static_cast<std::size_t>(s - 1);
    return kBanks[static_cast<std::size_t>(wrap(hour, 24))][column];
}

MapPaletteChoice map_palette_for(int month, int hour, bool day_night) noexcept {
    const int season = season_of_month(month);
    return {.file = season_palette_file(season), .bank = palette_bank(hour, season, day_night), .season = season};
}

}  // namespace oa4::render
