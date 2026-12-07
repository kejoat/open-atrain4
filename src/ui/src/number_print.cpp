#include "oa4/ui/number_print.hpp"

#include <algorithm>
#include <atomic>
#include <limits>
#include <utility>

namespace oa4::ui {

namespace {

std::atomic<const MoneySuffixes*> g_compact{nullptr};

constexpr std::int64_t kThousandMillions = 1'000'000'000;
constexpr std::int64_t kMillionMillions = 1'000'000'000'000;

// The digits of n >= 0 with a ',' after every 3 (no field limit).
std::string grouped(std::uint64_t n) {
    std::string reversed;
    for (int digits = 1;; ++digits) {
        reversed.push_back(static_cast<char>('0' + n % 10));
        n /= 10;
        if (n == 0) {
            break;
        }
        if (digits % 3 == 0) {
            reversed.push_back(',');
        }
    }
    return {reversed.rbegin(), reversed.rend()};
}

}  // namespace

void set_compact_money(const MoneySuffixes* suffixes) noexcept {
    g_compact.store(suffixes, std::memory_order_relaxed);
}

const MoneySuffixes* compact_money() noexcept {
    return g_compact.load(std::memory_order_relaxed);
}

std::string number_cells(std::int64_t value, std::int32_t width, NumberFormat format) {
    return number_cells(value, width, format, compact_money());
}

std::string number_cells(std::int64_t value, std::int32_t width, NumberFormat format, const MoneySuffixes* compact) {
    // Money is at most about 10^15 units (sim::kCashMax64); the bound only keeps |value| * 10 inside 64 bits.
    constexpr std::int64_t kBound = std::numeric_limits<std::int64_t>::max() / 10;
    value = std::clamp(value, -kBound, kBound);
    const bool negative = value < 0;
    std::uint64_t v = static_cast<std::uint64_t>(negative ? -value : value);
    if (format.units_cell) {
        v *= 10;
    }
    const std::uint64_t dm = v;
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
    const bool cut = v != 0;  // digits were left over
    const bool sign_lost = negative && format.sign && cells >= width;
    if (compact != nullptr && format.units_cell && (cut || sign_lost) && dm >= kThousandMillions) {
        const std::string sign = negative && format.sign ? "-" : "";
        for (const auto& [scale, suffix] :
             {std::pair{kThousandMillions, compact->billions}, std::pair{kMillionMillions, compact->trillions}}) {
            if (dm < static_cast<std::uint64_t>(scale)) {
                break;
            }
            std::string text = sign + grouped(dm / static_cast<std::uint64_t>(scale)) + " " + std::string(suffix);
            if (std::cmp_less_equal(text.size(), width)) {
                return text;
            }
        }
    }
    if (negative && format.sign && cells < width) {
        reversed.push_back('-');
    }
    return {reversed.rbegin(), reversed.rend()};
}

void draw_number(Canvas& canvas, const formats::BitmapFont& font, std::int64_t value, std::int32_t x, std::int32_t y,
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
