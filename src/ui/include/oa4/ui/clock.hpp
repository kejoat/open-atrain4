#pragma once
// Date and time in the top bar (docs/spec/ui.md 1, `draw_status_clock`).
#include <array>
#include <cstdint>
#include <span>
#include <string>

#include "oa4/formats/font.hpp"
#include "oa4/ui/canvas.hpp"

namespace oa4::ui {

struct ClockTime {
    int weekday = 0;  // 0..6, 0 = the first name of the table (Monday)
    int day = 1;      // 1..31
    int month = 1;    // 1..12
    int year = 1;     // number shown in three digits
    int hour = 0;     // 0..23
};

struct ClockNames {
    std::array<std::string, 7> weekday;  // three characters each
    std::array<std::string, 12> month;
    // The English builds (US CD, English floppy) draw the date as YEAR y MON d (WDAY) to fit their top bar picture
    // (draw_status_clock 1178:2158, #280); the German one as WDAY d MON ... y.
    bool english_order = false;
};

// Weekday and month abbreviations from the user's `_.EXE` (two near pointers at reference DS 0x1ED4 and 0x1F04 lead
// to 7 x 3 and 12 x 3 characters; other builds through formats::ExeLayout). Throws formats::FormatError when the
// file is too short. `english_order` is set for the English builds' layouts (ExeLayout::english_date).
[[nodiscard]] ClockNames read_clock_names_from_exe(std::span<const std::uint8_t> exe);

// Draws the changed fields (or all with `full`). `y_origin` = 0 on the map screen. Black on index 12, top 10 glyph
// rows. `hour12` selects the 12-hour display with AM/PM.
// `x_offset` moves every field (the widescreen date bar, MapScreenLayout::clock_dx).
void draw_status_clock(Canvas& canvas, const formats::BitmapFont& asc16s, const ClockNames& names,
                       const ClockTime& time, bool hour12, bool full, std::int32_t y_origin = 0,
                       std::int32_t x_offset = 0);

}  // namespace oa4::ui
