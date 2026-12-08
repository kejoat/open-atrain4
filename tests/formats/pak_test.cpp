// PAK archives of the floppy installers and the implode decoder (issue #302), on synthetic archives only.
#include "oa4/formats/pak.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "oa4/formats/error.hpp"
#include "pak_writer.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;
using namespace oa4::test;

namespace {

std::vector<std::uint8_t> sample(std::size_t size) {
    std::vector<std::uint8_t> v(size);
    std::uint32_t x = 12345;
    for (std::size_t i = 0; i < size; ++i) {
        x = x * 1103515245U + 12345U;
        // Mostly short repeats with some noise: matches of every length and many distances.
        v[i] = i % 97 < 60 ? static_cast<std::uint8_t>(i % 13) : static_cast<std::uint8_t>(x >> 24U);
    }
    v.insert(v.end(), 700, 0x42);  // one long run: the length's extra byte
    return v;
}

}  // namespace

TEST_CASE("explode: round trip with both windows and with or without literal tree", "[formats][pak]") {
    const std::vector<std::uint8_t> data = sample(9000);
    for (const bool large : {false, true}) {
        for (const bool lit : {false, true}) {
            INFO("large " << large << " literal tree " << lit);
            const std::vector<std::uint8_t> packed = implode(data, large, lit);
            CHECK(packed.size() < data.size());
            CHECK(explode(packed, data.size(), large, lit, "test") == data);
        }
    }
    CHECK(explode(implode({}, false, false), 0, false, false, "empty").empty());
}

TEST_CASE("explode: a distance before the start reads zeros", "[formats][pak]") {
    std::vector<std::uint8_t> packed;
    uniform_tree(packed, 64, 6);
    uniform_tree(packed, 64, 6);
    BitWriter w;
    w.bits(0, 1);  // match
    w.bits(4, 6);  // distance 5 (low bits)
    w.code(0, 6);  // high bits 0
    w.code(1, 6);  // length 2 + 1
    w.bits(1, 1);  // literal
    w.bits(7, 8);
    const std::vector<std::uint8_t> bits = w.finish();
    packed.insert(packed.end(), bits.begin(), bits.end());
    CHECK(explode(packed, 4, false, false, "t") == std::vector<std::uint8_t>{0, 0, 0, 7});
}

TEST_CASE("explode: broken data is reported", "[formats][pak]") {
    const std::vector<std::uint8_t> data = sample(500);
    std::vector<std::uint8_t> packed = implode(data, false, false);
    const std::vector<std::uint8_t> cut(packed.begin(), packed.begin() + 30);
    CHECK_THROWS_WITH(explode(cut, data.size(), false, false, "X.DAT"),
                      ContainsSubstring("X.DAT") && ContainsSubstring("ends early"));
    // A tree with the wrong number of symbols.
    std::vector<std::uint8_t> bad = packed;
    bad[1] = 0xE5;  // 15 instead of 16 symbols in the first byte
    CHECK_THROWS_WITH(explode(bad, data.size(), false, false, "X.DAT"), ContainsSubstring("63 symbols"));
    // An over-subscribed tree: 64 codes of one bit.
    std::vector<std::uint8_t> over{3, 0xF0, 0xF0, 0xF0, 0xF0};
    CHECK_THROWS_WITH(explode(over, 1, false, false, "X.DAT"), ContainsSubstring("over-subscribed"));
    CHECK_THROWS_WITH(explode({}, 1, false, false, "X.DAT"), ContainsSubstring("length tree"));
}

TEST_CASE("pak: entries, methods and extraction", "[formats][pak]") {
    const std::vector<std::uint8_t> a = sample(3000);
    const std::vector<std::uint8_t> b{1, 2, 3, 4, 5};
    const std::vector<std::uint8_t> c = sample(20000);
    const Pak pak = Pak::parse(build_pak({{"AP.DAT", a, 1}, {"VER", b, 0}, {"_.EXE", c, 2}}), "TEST.PAK");
    REQUIRE(pak.entries().size() == 3);
    const PakEntry& e0 = pak.entries()[0];
    CHECK(e0.name == "AP.DAT");
    CHECK(e0.method == 1);
    CHECK_FALSE(e0.large_window);
    CHECK_FALSE(e0.literal_tree);
    CHECK(e0.size == a.size());
    CHECK(pak.entries()[1].method == 0);
    CHECK(pak.entries()[2].large_window);
    CHECK(pak.entries()[2].literal_tree);
    CHECK(pak.extract(e0) == a);
    CHECK(pak.extract(pak.entries()[1]) == b);
    CHECK(pak.extract(pak.entries()[2]) == c);
}

TEST_CASE("pak: damaged archives are reported", "[formats][pak]") {
    CHECK_THROWS_WITH(Pak::parse({1, 2, 3}, "A.PAK"), ContainsSubstring("A.PAK: too small"));
    CHECK_THROWS_WITH(Pak::parse(std::vector<std::uint8_t>(16, 0xFF), "A.PAK"), ContainsSubstring("not a PAK"));
    std::vector<std::uint8_t> p = build_pak({{"AP.DAT", sample(100), 1}});
    std::vector<std::uint8_t> bad_method = p;
    bad_method[8 + 12] = 5;
    CHECK_THROWS_WITH(Pak::parse(bad_method, "A.PAK"), ContainsSubstring("unknown method"));
    std::vector<std::uint8_t> bad_size = p;
    bad_size[8 + 4] = 0xFF;
    bad_size[8 + 5] = 0xFF;
    CHECK_THROWS_WITH(Pak::parse(bad_size, "A.PAK"), ContainsSubstring("'AP.DAT' has bad sizes"));
    std::vector<std::uint8_t> cut(p.begin(), p.begin() + 30);
    CHECK_THROWS_WITH(Pak::parse(cut, "A.PAK"), ContainsSubstring("bad offset"));
}
