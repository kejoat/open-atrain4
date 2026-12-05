#include "oa4/ui/number_print.hpp"

#include <algorithm>

namespace oa4::ui {

std::string number_cells(std::int32_t value, std::int32_t width, NumberFormat format) {
    // 64-bit so that |INT32_MIN| times 10 (the units digit) fits.
    const bool negative = value < 0;
    std::int64_t v = negative ? -static_cast<std::int64_t>(value) : static_cast<std::int64_t>(value);
    if (format.units_cell) {
        v *= 10;
    }
    // The printer's loop (reproduces the oracle vectors of ui.md 8.2): after each digit it stops when the value is
    // used up or `width` cells are written; a separator after a third digit is written without that check, so a
    // narrow field can end in one cell more than its width (1,234,567 units, width 4 -> "5,670").
    std::string reversed;
    std::int32_t cells = 0;
    std::int32_t digits = 0;
    for (;;) {
        reversed.push_back(static_cast<char>('0' + v % 10));
        v /= 10;
        ++cells;
        ++digits;
        if (v == 0 || cells >= width) {
            break;
        }
        if (format.separators && digits % 3 == 0) {
            reversed.push_back(',');
            ++cells;
        }
    }
    if (negative && format.sign && cells < width) {
        reversed.push_back('-');
    }
    return {reversed.rbegin(), reversed.rend()};
}

void draw_number(Canvas& canvas, const formats::BitmapFont& font, std::int32_t value, std::int32_t x, std::int32_t y,
                 std::int32_t width, NumberFormat format, std::uint32_t rows) noexcept {
    const std::uint8_t background = format.white_box ? kNumberBoxBackground : kNumberGreyBackground;
    const std::uint8_t foreground = format.white_box ? kNumberBoxForeground : kNumberGreyForeground;
    std::string cells;
    try {
        cells = number_cells(value, width, format);
    } catch (...) {  // allocation failure: nothing sensible to draw
        return;
    }
    const auto total = std::max<std::size_t>(cells.size(), static_cast<std::size_t>(std::max(width, 0)));
    std::int32_t pen = x;
    for (std::size_t i = 0; i < total; ++i) {
        const char ch = i < cells.size() ? cells[cells.size() - 1 - i] : ' ';
        canvas.glyph_inverse(font, static_cast<std::uint8_t>(ch), pen, y, background, rows, foreground);
        pen -= kNumberCellPitch;
    }
}

}  // namespace oa4::ui
