#pragma once
// Which palette the map screen shows (docs/spec/formats/palettes.md "Map screen: palette by season and hour"): the
// season picks the .COL file (PLT1 for seasons 0 and 1, PLT2 for 2, PLT3 for 3), the hour picks one of its 8 banks.
// With day/night colours off the bank stays 3 (daylight). Pure functions; loading the files is the caller's job.
#include <cstdint>
#include <string_view>

namespace oa4::render {

inline constexpr int kDaylightBank = 3;
inline constexpr int kSeasons = 4;

// Season of a month (main-loop.md "New month"): Mar-Jun 0, Jul-Sep 1, Oct-Nov 2, Dec-Feb 3. Months outside 1..12
// are wrapped into it (13 = January), so a corrupt date still gives a valid season.
[[nodiscard]] int season_of_month(int month) noexcept;
// "PLT1.COL", "PLT2.COL" or "PLT3.COL" (season clamped to 0..3).
[[nodiscard]] std::string_view season_palette_file(int season) noexcept;
// Bank 0..7 for an hour (wrapped into 0..23) and season (clamped to 0..3); 3 when day/night colours are off.
[[nodiscard]] int palette_bank(int hour, int season, bool day_night) noexcept;

struct MapPaletteChoice {
    std::string_view file{};  // .COL file name
    int bank = kDaylightBank;
    int season = 0;
    friend bool operator==(const MapPaletteChoice&, const MapPaletteChoice&) = default;
};

// File and bank for a date (month 1..12) and hour.
[[nodiscard]] MapPaletteChoice map_palette_for(int month, int hour, bool day_night) noexcept;

}  // namespace oa4::render
