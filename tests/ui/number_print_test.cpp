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

struct Vector {
    std::int32_t value;
    std::int32_t width;
    std::array<const char*, 5> expected;  // grey signed, grey, grey plain, box signed, box
};

}  // namespace

TEST_CASE("number printer: oracle vectors of the five wrappers (ui.md 8.2)", "[ui][number]") {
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
