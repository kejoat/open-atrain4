// Build layouts of `_.EXE` (issue #174): lookup by hash and the reference-offset mapping, on synthetic bytes.
#include "oa4/formats/exe_layout.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
#include <set>
#include <vector>

#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;

TEST_CASE("exe layouts: known builds and lookup", "[formats][exe-layout]") {
    const auto known = known_exes();
    REQUIRE(known.size() >= 3);
    std::set<std::string_view> layouts;
    for (const KnownExe& k : known) {
        REQUIRE(k.layout != nullptr);
        CHECK(k.sha256.size() == 64);
        CHECK(find_exe_layout(k.size, k.sha256) == k.layout);
        layouts.insert(k.layout->id);
        // Every block maps a non-empty range; blocks are sorted and do not overlap.
        std::uint16_t end = 0;
        for (const DsBlock& b : k.layout->blocks) {
            CHECK(b.begin < b.end);
            CHECK(b.begin >= end);
            end = b.end;
        }
    }
    CHECK(layouts == std::set<std::string_view>{"de-cd", "us-cd", "en-floppy", "de-floppy"});
    CHECK(reference_exe_layout().is_reference());
    // Only the English builds draw the date year first (#280); the German floppy keeps the German order (#302).
    for (const KnownExe& k : known) {
        CHECK(k.layout->english_date == (k.layout->id == "us-cd" || k.layout->id == "en-floppy"));
    }
    CHECK(find_exe_layout(1000, std::string(64, '0')) == nullptr);
    const std::vector<std::uint8_t> other{'M', 'Z', 0, 0};
    CHECK(find_exe_layout(other) == nullptr);
}

TEST_CASE("exe layouts: reference offsets map through the blocks", "[formats][exe-layout]") {
    constexpr std::array<DsBlock, 2> blocks{
        {{.begin = 0x10, .end = 0x20, .delta = 4}, {.begin = 0x20, .end = 0x30, .delta = -8}}};
    constexpr std::array<DsMove, 2> texts{{{.reference = 0x40, .here = 0x44}, {.reference = 0x50, .here = 0}}};
    const ExeLayout layout{.id = "test", .name = "test", .ds_file = 0x100, .blocks = blocks, .texts = texts};
    std::vector<std::uint8_t> exe(0x200, 0);
    exe[0x100 + 0x14] = 0x34;
    exe[0x100 + 0x15] = 0x12;
    const ExeDgroup dg(exe, layout);
    CHECK(dg.map(0x10) == 0x14U);
    CHECK(dg.map(0x28) == 0x20U);
    CHECK_FALSE(dg.map(0x30).has_value());
    CHECK(dg.u16(0x10) == 0x1234);
    CHECK(dg.at(0x10, 16) == 0x114);
    // A range that runs into the next block or past the last one is refused.
    CHECK_THROWS_WITH(dg.at(0x1E, 4), ContainsSubstring("DS:0x001e (+4) is not mapped for the test build"));
    CHECK_THROWS_AS(dg.u8(0x35), FormatError);
    CHECK(dg.own(0x10) == 0x110);
    CHECK_THROWS_WITH(dg.own(0x100, 2), ContainsSubstring("outside the 512-byte file"));
    CHECK(dg.text(0x40) == 0x44U);
    CHECK_FALSE(dg.text(0x50).has_value());             // known to be absent in this build
    CHECK_FALSE(dg.text(0x60).has_value());             // not listed
    CHECK_FALSE(dg.pointer_table(0x0A3C).has_value());  // this layout lists no tables

    // The reference itself maps every offset unchanged.
    const ExeDgroup ref(exe, reference_exe_layout());
    CHECK(ref.map(0x1234) == 0x1234U);
    CHECK(ref.text(0x5884) == 0x5884U);
    CHECK(ref.pointer_table(0x0A3C) == 0x0A3CU);
}

TEST_CASE("exe layouts: far addresses use the MZ header size", "[formats][exe-layout]") {
    std::vector<std::uint8_t> exe(0x400, 0);
    exe[0] = 'M';
    exe[1] = 'Z';
    exe[8] = 0x20;  // 0x20 paragraphs = 0x200 header bytes
    const ExeDgroup dg(exe, reference_exe_layout());
    CHECK(dg.far(0x0010, 0x0004) == 0x200 + 0x100 + 4);
    CHECK_THROWS_AS(dg.far(0x1000, 0), FormatError);
}
