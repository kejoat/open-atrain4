#include "month_chart.hpp"

#include <algorithm>
#include <array>
#include <exception>

#include "oa4/core/log.hpp"

namespace oa4::app::chart {
namespace {

// DS:0x1E32 (ui.md 2.11): n, h, g, label mode, colour mode. Rows 8, 9, 11, 13 are the scroll-bar tracks.
constexpr std::array<Series, kSeriesCount> kSeries{{
    {12, 4, 6, 1, 0},   // 0..2: Umsatz stages 1..3
    {12, 20, 6, 1, 0},  //
    {12, 28, 6, 1, 0},  //
    {12, 43, 6, 1, 0},  // 3..7: Bericht 73..77
    {12, 51, 6, 1, 0},  //
    {12, 28, 6, 1, 0},  //
    {12, 18, 6, 1, 0},  //
    {12, 41, 6, 1, 0},  //
    {3, 22, 3, 0, 0},   // 8: Filialen list track
    {3, 28, 3, 0, 0},   // 9: stop list track
    {18, 26, 6, 1, 0},  // 10: Wachstum, 18 years
    {3, 18, 3, 0, 0},   // 11: Börse list track
    {13, 35, 5, 2, 0},  // 12: Börse, 13 weeks
    {3, 62, 3, 0, 0},   // 13: unused
}};

constexpr std::uint8_t kInk = 0xBB;
constexpr std::uint8_t kNegative = 0xCC;
constexpr std::uint8_t kGrid = 0x0B;
constexpr std::uint8_t kGridMajor = 0xCB;
constexpr std::uint8_t kBackdrop = 0x0F;
constexpr std::int32_t kMaxScaleRounds = 64;  // the steps reach 10^9 after 19 rounds; a guard against wrapped steps

// The original's 32- and 16-bit arithmetic (truncating division, wrapping products).
constexpr std::int32_t s32(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(v)));
}
constexpr std::int32_t s16(std::int64_t v) noexcept {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint64_t>(v)));
}
constexpr std::int64_t cdiv(std::int64_t a, std::int64_t b) noexcept {
    return b == 0 ? 0 : a / b;  // C++ division truncates towards zero like the original's idiv
}

std::int32_t value_at(std::span<const std::int32_t> values, std::int32_t i) noexcept {
    return static_cast<std::size_t>(i) < values.size() ? values[static_cast<std::size_t>(i)] : 0;
}

Call rect(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::uint8_t colour, ui::DrawMode mode) {
    return {
        .kind = Call::Kind::rect, .x1 = x1, .y1 = y1, .x2 = x2, .y2 = y2, .colour = colour, .mode = mode, .text = {}};
}

}  // namespace

std::optional<Series> series(std::int32_t s) noexcept {
    if (s < 0 || s >= kSeriesCount) {
        return std::nullopt;
    }
    return kSeries.at(static_cast<std::size_t>(s));
}

Scale chart_scale(std::span<const std::int32_t> values, const Series& sr) noexcept {
    std::int32_t most = 0;
    std::int32_t least = 0;
    for (std::int32_t i = 0; i < sr.bars; ++i) {
        most = std::max(most, value_at(values, i));
        least = std::min(least, value_at(values, i));
    }
    const std::int32_t neg = s32(-static_cast<std::int64_t>(least));
    Scale sc{};
    std::int32_t base = 1;
    for (std::int32_t round = 0; round < kMaxScaleRounds; ++round) {
        std::int32_t cells = s32(cdiv(s32(cdiv(neg, sc.step) + 4), 5) * 5);
        if (neg > 0 && cells == 0 && sr.height > 6) {
            cells = 5;
        }
        sc.negative_cells = cells;
        if (s32(cdiv(s32(static_cast<std::int64_t>(most) + 1), sc.step) + cells) < sr.height) {
            return sc;
        }
        if (sc.phase == 1) {
            sc.phase = 2;
            sc.step = s32(2 * static_cast<std::int64_t>(base));
        } else {
            sc.phase = 1;
            base = s32(static_cast<std::int64_t>(base) * 10);
            sc.step = base;
        }
        if (sc.step == 0) {
            break;
        }
    }
    OA4_LOG_WARN("ui", "chart scale: no step fits (max {}, min {}, height {}); using step {}", most, least, sr.height,
                 sc.step);
    if (sc.step == 0) {
        sc.step = 1;
    }
    return sc;
}

std::vector<Call> chart_calls(std::int32_t x, std::int32_t y, std::int32_t s, std::span<const std::int32_t> values) {
    const std::optional<Series> sr = series(s);
    if (!sr) {
        OA4_LOG_ERROR("ui", "chart: unknown series {} at {},{}", s, x, y);
        return {};
    }
    std::vector<Call> out;
    const std::int32_t bottom = y + (4 * sr->height);
    const Scale sc = chart_scale(values, *sr);
    const std::int32_t zero = s16(bottom - (4 * (sc.negative_cells & 0xFFFF)));
    const auto clamp = [bottom](std::int32_t v) { return (v > 640 || v < 0) ? bottom : v; };
    for (std::int32_t i = 0; i < sr->bars; ++i) {
        const std::int32_t bx = x + ((sr->bars - 1 - i) * 4);  // index 0 is the rightmost bar
        const std::int32_t v = value_at(values, i);
        const std::int32_t h = s16(cdiv(v, sc.step) * 4);
        const std::int32_t lo = std::min(h, 0);
        const std::int32_t hi = std::max(h, 0);
        if (v >= 0) {
            const std::uint8_t colour = (lo >= 0 && sr->colour_mode == 0) ? kInk : kNegative;
            out.push_back(
                rect(bx + 1, clamp(s16(zero - lo)), bx + 3, clamp(s16(zero - hi)), colour, ui::DrawMode::outline));
        } else {
            out.push_back(rect(bx + 1, clamp(s16(zero - hi)), bx + 3, clamp(zero), kInk, ui::DrawMode::outline));
            out.push_back(rect(bx + 1, clamp(s16(zero - lo)), bx + 3, clamp(zero), kNegative, ui::DrawMode::outline));
        }
    }
    if (sr->label_mode == 0) {
        return out;
    }
    for (std::int32_t j = 0; j <= sr->height; j += 5) {
        std::int32_t v = s16(static_cast<std::int64_t>(j - (sc.negative_cells & 0xFFFF)) * sc.phase);
        std::uint8_t colour = kInk;
        if (v < 0) {
            v = s16(-static_cast<std::int64_t>(v));
            colour = kNegative;
        }
        if (sc.phase == 2) {
            v = static_cast<std::int32_t>(cdiv(v, 10));
        }
        const std::int32_t m = v % 100;
        // Label mode 1 shows the last two digits when their tens digit is set; otherwise tens and units of v.
        const std::int32_t shown = (m / 10 != 0 && sr->label_mode == 1) ? m : v;
        std::string text;
        text.push_back(static_cast<char>(static_cast<std::uint8_t>(48 + (shown / 10))));
        text.push_back(static_cast<char>(static_cast<std::uint8_t>(48 + (shown % 10))));
        const std::int32_t row = bottom - (4 * j);
        out.push_back({.kind = Call::Kind::text, .x1 = x - 12, .y1 = row - 2, .colour = colour, .text = text});
        out.push_back(rect(x - 2, row, x - 1, row, kInk, ui::DrawMode::line));
    }
    return out;
}

std::vector<Call> grid_calls(std::int32_t x, std::int32_t y, std::int32_t s, std::int32_t phase) {
    const std::optional<Series> sr = series(s);
    if (!sr) {
        OA4_LOG_ERROR("ui", "chart grid: unknown series {} at {},{}", s, x, y);
        return {};
    }
    std::vector<Call> out;
    const std::int32_t g = std::max(sr->major_step, 1);
    const std::int32_t bottom = y + (4 * sr->height);
    for (std::int32_t i = 0; i <= sr->bars; ++i) {
        if (i % g != 0 || g <= 3) {
            out.push_back(rect(x + (4 * i), y, x + (4 * i), bottom, kGrid, ui::DrawMode::line));
        }
    }
    for (std::int32_t j = 0; j <= sr->height; ++j) {
        const bool major = g > 3 && (j - phase + 5) % 5 == 0;
        out.push_back(rect(x, bottom - (4 * j), x + (4 * sr->bars), bottom - (4 * j), major ? kGridMajor : kGrid,
                           ui::DrawMode::line));
    }
    if (g > 3) {
        for (std::int32_t i = 0; i <= sr->bars; ++i) {
            if (i % g == 0 || i == sr->bars) {
                out.push_back(rect(x + (4 * i), y, x + (4 * i), bottom, kGridMajor, ui::DrawMode::line));
            }
        }
    }
    return out;
}

std::vector<Call> backdrop_calls(std::int32_t x, std::int32_t y, std::int32_t s) {
    const std::optional<Series> sr = series(s);
    if (!sr) {
        OA4_LOG_ERROR("ui", "chart backdrop: unknown series {} at {},{}", s, x, y);
        return {};
    }
    constexpr std::array<std::array<std::int32_t, 2>, 3> kMargin{{{0, 0}, {15, 3}, {10, 3}}};
    const auto& m = kMargin.at(static_cast<std::size_t>(std::clamp(sr->label_mode, 0, 2)));
    return {rect(x - m[0], y - m[1], x + (4 * sr->bars), y + (4 * sr->height) + m[1], kBackdrop, ui::DrawMode::box)};
}

void draw_calls(ui::Canvas& canvas, const formats::BitmapFont* small, std::span<const Call> calls) noexcept {
    for (const Call& c : calls) {
        if (c.kind == Call::Kind::rect) {
            canvas.rect(c.x1, c.y1, c.x2, c.y2, c.colour, c.mode);
        } else if (small != nullptr) {
            ui::draw_text8(canvas, *small, c.text, c.x1, c.y1, c.colour);
        }
    }
}

void draw_chart(ui::Canvas& canvas, const formats::BitmapFont* small, std::int32_t x, std::int32_t y, std::int32_t s,
                std::span<const std::int32_t> values) noexcept {
    try {
        draw_calls(canvas, small, chart_calls(x, y, s, values));
    } catch (const std::exception& e) {  // allocation failure: the chart stays empty, the window still works
        OA4_LOG_ERROR("ui", "chart at {},{} series {}: {}", x, y, s, e.what());
    }
}

void draw_grid(ui::Canvas& canvas, std::int32_t x, std::int32_t y, std::int32_t s) noexcept {
    try {
        draw_calls(canvas, nullptr, grid_calls(x, y, s));
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("ui", "chart grid at {},{} series {}: {}", x, y, s, e.what());
    }
}

void redraw_chart(ui::Canvas& canvas, const formats::BitmapFont* small, std::int32_t x, std::int32_t y, std::int32_t s,
                  std::span<const std::int32_t> values) noexcept {
    try {
        draw_calls(canvas, nullptr, backdrop_calls(x, y, s));
        draw_calls(canvas, nullptr, grid_calls(x, y, s));
        draw_calls(canvas, small, chart_calls(x, y, s, values));
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("ui", "chart redraw at {},{} series {}: {}", x, y, s, e.what());
    }
}

}  // namespace oa4::app::chart
