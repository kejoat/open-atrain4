// The original's number printer (docs/spec/ui.md 8.2): the oracle vectors of the five wrappers and the drawing.
#include "oa4/ui/number_print.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>

#include "ui_test_support.hpp"

namespace {

using namespace oa4;
namespace nf = ui::number_format;

// The cap of tweak.cash_64bit (sim::kCashMax64; the ui module does not depend on sim).
constexpr std::int64_t sim_cap = 999'999'999'999'999;

struct Vector {
    std::int32_t value;
    std::int32_t width;
    std::array<const char*, 5> expected;  // grey signed, grey, grey plain, box signed, box
};

}  // namespace

TEST_CASE("number printer: oracle vectors of the five wrappers (ui.md 8.2)", "[ui][number]") {
    ui::set_compact_money(nullptr);  // the original printer (Classic)
    const std::array<ui::NumberFormat, 5> formats{nf::grey_signed, nf::grey, nf::grey_plain, nf::box_signed, nf::box};
    // Unicorn oracle on the Berlin snapshot, width 10.
    const std::array<Vector, 5> vectors{{
        {0, 10, {"0", "0", "0", "0", "0"}},
        {-7, 10, {"-70", "70", "70", "-70", "70"}},
        {1234, 10, {"12,340", "12,340", "12340", "12,340", "12,340"}},
        {1'234'567, 10, {"12,345,670", "12,345,670", "12345670", "12,345,670", "12,345,670"}},
        {2'147'483'647, 10, {"74,836,470", "74,836,470", "1474836470", "74,836,470", "74,836,470"}},
    }};
    for (const Vector& v : vectors) {
        for (std::size_t i = 0; i < formats.size(); ++i) {
            INFO("value " << v.value << " wrapper " << i);
            CHECK(ui::number_cells(v.value, v.width, formats[i]) == v.expected[i]);
        }
    }
    // A narrow field is cut on the left without warning.
    CHECK(ui::number_cells(1'234'567, 4, nf::grey) == "5,670");
    // INT32_MIN does not overflow.
    CHECK(ui::number_cells(INT32_MIN, 20, nf::grey_signed) == "-21,474,836,480");
    // Counts (mode 1): no units cell, no separators.
    CHECK(ui::number_cells(0, 5, nf::count) == "0");
    CHECK(ui::number_cells(1234, 5, nf::count) == "1234");
}

TEST_CASE("number printer draws right to left from x in the inverse glyph mode", "[ui][number]") {
    const formats::BitmapFont font = ui::test::make_font(16, "0123456789,-");
    render::Framebuffer8 fb({200, 40});
    fb.fill(0x55);
    ui::Canvas canvas(fb);
    ui::draw_number(canvas, font, 12, 100, 10, 4, nf::grey);  // "120" in a 4-cell field
    // Units cell at x 100: solid glyph = black text pixels.
    CHECK(fb.at({100, 10}) == ui::kNumberGreyForeground);
    CHECK(fb.at({107, 23}) == ui::kNumberGreyForeground);
    CHECK(fb.at({92, 10}) == ui::kNumberGreyForeground);  // '2'
    CHECK(fb.at({84, 10}) == ui::kNumberGreyForeground);  // '1'
    CHECK(fb.at({76, 10}) == ui::kNumberGreyBackground);  // blank fourth cell
    CHECK(fb.at({75, 10}) == 0x55);                       // left of the field: untouched
    CHECK(fb.at({100, 24}) == 0x55);                      // 14 rows only
    ui::draw_number(canvas, font, 5, 150, 10, 3, nf::box);
    CHECK(fb.at({150, 10}) == ui::kNumberBoxForeground);
    CHECK(fb.at({134, 10}) == ui::kNumberBoxBackground);
}

TEST_CASE("number printer: money beyond its field abbreviated in Modern (#152)", "[ui][number][cash64]") {
    const ui::MoneySuffixes* de = &ui::kMoneySuffixesDe;
    const ui::MoneySuffixes* en = &ui::kMoneySuffixesEn;
    // The full number while it fits: 14 cells hold 99,999,999,990 DM, signed -9,999,999,990 DM.
    CHECK(ui::number_cells(9'999'999'999, 14, nf::grey_signed, de) == "99,999,999,990");
    CHECK(ui::number_cells(2'147'483'647, 14, nf::grey_signed, de) == "21,474,836,470");
    CHECK(ui::number_cells(-999'999'999, 14, nf::grey_signed, de) == "-9,999,999,990");
    // One more digit: whole thousand millions.
    CHECK(ui::number_cells(10'000'000'000, 14, nf::grey_signed, de) == "100 MRD");
    CHECK(ui::number_cells(10'000'000'000, 14, nf::grey_signed, en) == "100 BN");
    CHECK(ui::number_cells(1'234'567'890'000, 14, nf::box, de) == "12,345 MRD");  // truncated towards zero
    // The sign no longer fits: abbreviated rather than dropped.
    CHECK(ui::number_cells(-1'000'000'000, 14, nf::grey_signed, de) == "-10 MRD");
    CHECK(ui::number_cells(-1'000'000'000, 14, nf::grey, de) == "10,000,000,000");  // unsigned form: fits
    // The cap of tweak.cash_64bit (9,999,999,999,999,990 DM) in a 14-cell field and in an 11-cell price field.
    CHECK(ui::number_cells(sim_cap, 14, nf::grey_signed, de) == "9,999,999 MRD");
    CHECK(ui::number_cells(sim_cap, 11, nf::box, de) == "9,999 BIO");
    CHECK(ui::number_cells(sim_cap, 11, nf::box, en) == "9,999 TN");
    CHECK(ui::number_cells(-sim_cap, 11, nf::box_signed, de) == "-9,999 BIO");
    // An 11-cell price field: 999,999,990 DM fits, 1,000,000,000 DM becomes 1 MRD.
    CHECK(ui::number_cells(99'999'999, 11, nf::box, de) == "999,999,990");
    CHECK(ui::number_cells(100'000'000, 11, nf::box, de) == "1 MRD");
    // Below one thousand million DM, counts and Classic keep the original printer.
    CHECK(ui::number_cells(1'234'567, 4, nf::grey, de) == "5,670");
    CHECK(ui::number_cells(10'000'000'000, 5, nf::count, de) == "00000");
    CHECK(ui::number_cells(10'000'000'000, 14, nf::grey_signed, nullptr) == "00,000,000,000");
    CHECK(ui::number_cells(-1'000'000'000, 14, nf::grey_signed, nullptr) == "10,000,000,000");
    // The process-wide choice (GameApp sets it outside Classic).
    ui::set_compact_money(de);
    CHECK(ui::compact_money() == de);
    CHECK(ui::number_cells(10'000'000'000, 14, nf::grey) == "100 MRD");
    ui::set_compact_money(nullptr);
    CHECK(ui::number_cells(10'000'000'000, 14, nf::grey) == "00,000,000,000");
}