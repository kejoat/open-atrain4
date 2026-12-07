#pragma once
// The original's bar charts (docs/spec/ui.md 2.11): `month_bar_chart` 1822:26e0 (bars, scale, labels), the grid
// 1822:2568 (drawn by the P widgets 73-82) and the backdrop 1822:2b74. One routine serves every chart of the game
// (Bericht 12 months, Umsatz, Wachstum, Börse); a series row of the table DS:0x1E32 selects size and labels.
// Shared by the windows of this folder (G5 Bericht first; G4 Umsatz, G7 Wachstum, G8 Börse can use it too).
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "oa4/formats/font.hpp"
#include "oa4/ui/canvas.hpp"

namespace oa4::app::chart {

// One row of the series table DS:0x1E32 (5 signed bytes).
struct Series {
    std::int32_t bars = 0;         // n
    std::int32_t height = 0;       // h, in 4-pixel units
    std::int32_t major_step = 0;   // g: major (green) column every g bars
    std::int32_t label_mode = 0;   // 0 none, 1 Bericht / Umsatz / Wachstum, 2 Börse
    std::int32_t colour_mode = 0;  // 0 in every row
};

inline constexpr std::int32_t kSeriesCount = 14;

// Series s (0..13); nullopt outside the table.
[[nodiscard]] std::optional<Series> series(std::int32_t s) noexcept;

// The scale the chart routine settles on (ui.md 2.11): steps 1, 2, 10, 20, 100, 200, ... (phase 1 / 2).
struct Scale {
    std::int32_t step = 1;
    std::int32_t phase = 1;
    std::int32_t negative_cells = 0;  // c: grid rows below the zero line
};
[[nodiscard]] Scale chart_scale(std::span<const std::int32_t> values, const Series& series) noexcept;

// 64-bit values (money with tweak.cash_64bit, #152) for the chart routine's i32 arithmetic: unchanged when all fit the
// i32 range (always without the tweak); otherwise all are divided by the same power of ten until every |v| <= 10^9.
// The bars keep their proportions, and the axis labels, which show two leading digits of the scale, stay right.
template <std::size_t N>
[[nodiscard]] std::array<std::int32_t, N> chart_values(const std::array<std::int64_t, N>& values) noexcept {
    constexpr std::int64_t kLimit = 1'000'000'000;
    std::int64_t most = 0;
    bool fits = true;
    for (const std::int64_t v : values) {
        fits = fits && v >= INT32_MIN && v <= INT32_MAX;
        most = std::max(most, v < 0 ? -v : v);  // money is far from the i64 limits
    }
    std::int64_t divisor = 1;
    while (!fits && most / divisor > kLimit) {
        divisor *= 10;
    }
    std::array<std::int32_t, N> out{};
    for (std::size_t i = 0; i < N; ++i) {
        out[i] = static_cast<std::int32_t>(values[i] / divisor);
    }
    return out;
}

// One primitive call of the chart routines, in the original's order (for the oracle comparison in the tests).
struct Call {
    enum class Kind : std::uint8_t { rect, text };
    Kind kind = Kind::rect;
    std::int32_t x1 = 0;
    std::int32_t y1 = 0;
    std::int32_t x2 = 0;
    std::int32_t y2 = 0;
    std::uint8_t colour = 0;
    ui::DrawMode mode = ui::DrawMode::line;
    std::string text{};  // kind text: the two label characters at (x1, y1)
    friend bool operator==(const Call&, const Call&) = default;
};

// The calls of month_bar_chart(x, y, s, values) (values[0] = rightmost bar; fewer values than bars count as 0),
// of the grid and of the backdrop. Empty for an unknown series.
[[nodiscard]] std::vector<Call> chart_calls(std::int32_t x, std::int32_t y, std::int32_t s,
                                            std::span<const std::int32_t> values);
[[nodiscard]] std::vector<Call> grid_calls(std::int32_t x, std::int32_t y, std::int32_t s, std::int32_t phase = 0);
[[nodiscard]] std::vector<Call> backdrop_calls(std::int32_t x, std::int32_t y, std::int32_t s);

// Runs calls on the canvas; label text in the 8-pixel font `small` (ASC08S, advance 6), transparent.
void draw_calls(ui::Canvas& canvas, const formats::BitmapFont* small, std::span<const Call> calls) noexcept;

// month_bar_chart: bars and labels over an already drawn grid (the window hooks, ui.md 2.8).
void draw_chart(ui::Canvas& canvas, const formats::BitmapFont* small, std::int32_t x, std::int32_t y, std::int32_t s,
                std::span<const std::int32_t> values) noexcept;
// The P 73-82 widget: the grid alone.
void draw_grid(ui::Canvas& canvas, std::int32_t x, std::int32_t y, std::int32_t s) noexcept;
// 1822:2c1e: backdrop, grid and bars in one go. The original draws them off screen and copies the block back to
// avoid flicker; the remake presents whole frames, so drawing in place gives the same picture.
void redraw_chart(ui::Canvas& canvas, const formats::BitmapFont* small, std::int32_t x, std::int32_t y, std::int32_t s,
                  std::span<const std::int32_t> values) noexcept;

}  // namespace oa4::app::chart
