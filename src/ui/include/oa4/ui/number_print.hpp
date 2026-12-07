#pragma once
// The original's number fields (docs/spec/ui.md 8.2: `number_print` 28ad:0150 and its five wrappers). Money is kept in
// units of 10 DM and shown in DM: the printer writes a `0` cell first (the units digit), then the digits, with a `,`
// cell after every 3 digits. Cells are drawn right to left, the first at x, each further one 8 px to the left; digits
// beyond the field width are cut off on the left without warning.
//
// Remake (Modern, issue #152): money may be 64-bit, and a money field whose number does not fit shows it abbreviated
// instead ("12,345 MRD" / "12,345 BN"); see set_compact_money. Classic keeps the original printer.
#include <cstdint>
#include <string>
#include <string_view>

#include "oa4/formats/font.hpp"
#include "oa4/ui/canvas.hpp"

namespace oa4::ui {

struct NumberFormat {
    bool units_cell = true;  // mode 0: a value in units of 10 DM, shown in DM (mode 1, counts: no units cell)
    bool separators = true;  // ',' after every 3 digits (DS:0x0EEA = 3 in every observed state)
    bool sign = false;       // '-' for negative values, only when a cell is left; unsigned forms print |value|
    bool white_box = false;  // cell colour: grey field (0x0F) or white box (0xBF); the digits are black (index 0)
};

// The five wrappers of ui.md 8.2 (oracle-verified) and the count form (mode 1).
namespace number_format {
inline constexpr NumberFormat grey_signed{.sign = true};                        // 28ad:00a0
inline constexpr NumberFormat grey{};                                           // 28ad:00c4
inline constexpr NumberFormat grey_plain{.separators = false};                  // 28ad:00e6
inline constexpr NumberFormat box_signed{.sign = true, .white_box = true};      // 28ad:0108
inline constexpr NumberFormat box{.white_box = true};                           // 28ad:012e
inline constexpr NumberFormat count{.units_cell = false, .separators = false};  // mode 1
}  // namespace number_format

inline constexpr std::uint8_t kNumberGreyBackground = 0x0F;
// The inverse glyph drawer 2965:42cf writes the text pixels in index 0 (formats/fonts.md); the style words 8 / 0x0A of
// the wrappers do not reach the screen (captures of the Bericht: black digits on both fields).
inline constexpr std::uint8_t kNumberGreyForeground = 0;
inline constexpr std::uint8_t kNumberBoxBackground = 0xBF;
inline constexpr std::uint8_t kNumberBoxForeground = 0;
inline constexpr std::int32_t kNumberCellPitch = 8;

// Suffixes of the compact money form: whole thousand millions and whole million millions of DM, like the original's
// "MILLIARDEN" messages (German MRD / BIO, English BN / TN).
struct MoneySuffixes {
    std::string_view billions;   // 10^9 DM
    std::string_view trillions;  // 10^12 DM
};
inline constexpr MoneySuffixes kMoneySuffixesDe{.billions = "MRD", .trillions = "BIO"};
inline constexpr MoneySuffixes kMoneySuffixesEn{.billions = "BN", .trillions = "TN"};

// The compact form of the money fields (format.units_cell) for every draw_number / number_cells without an explicit
// choice: null (the default, Classic and test fakes) = the original printer; the app sets the suffixes of the game's
// language outside Classic. Process-wide like a locale (the UI draws on one thread).
void set_compact_money(const MoneySuffixes* suffixes) noexcept;
[[nodiscard]] const MoneySuffixes* compact_money() noexcept;
// The cells the printer writes, left to right (the field is right-aligned: the last character is the cell at x). At
// most `width` cells, plus one when a separator falls on the limit (see the loop in number_print.cpp).
[[nodiscard]] std::string number_cells(std::int64_t value, std::int32_t width, NumberFormat format);
// The same with an explicit compact choice (null = the original printer). With suffixes, a money value whose full form
// (sign included, when the format shows one) does not fit width cells is written as whole thousand millions
// ("12,345 MRD"), or, when that does not fit either, whole million millions ("1,234 BIO"), truncated towards zero; a
// value below one thousand million DM, or one no suffix makes fit, keeps the original form.
[[nodiscard]] std::string number_cells(std::int64_t value, std::int32_t width, NumberFormat format,
                                       const MoneySuffixes* compact);

// Draws the field with its last cell at (x, y) in the inverse 16-pixel glyph mode (2965:42cf). The empty cells to the
// left, up to the field width, are drawn blank (*hypothesis*: compare with a capture). `rows`: glyph rows of the
// cell font (14 for the 8-px-advance number font 5c31:1B20).
void draw_number(Canvas& canvas, const formats::BitmapFont& font, std::int64_t value, std::int32_t x, std::int32_t y,
                 std::int32_t width, NumberFormat format, std::uint32_t rows = 14) noexcept;

}  // namespace oa4::ui
