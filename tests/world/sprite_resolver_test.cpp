#include "oa4/world/sprite_resolver.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::world;

namespace {

// Synthetic tables: id 0xA8 = building 3x2 (pieces 100..105), id 0xA9 = building 2x2 (pieces 200..203),
// id 0xB3 (k=11) = scatter kind 1, id 0xB8 (k=16) = scatter kind 6, id 0xBC/0xBD = kinds 10/11, 0xAA = keep.
GameTables synthetic_tables() {
    GameTables t;
    t.modes[0] = 2;
    t.footprints[0] = 0x23;  // width 3, height 2
    t.modes[1] = 2;
    t.footprints[1] = 0x22;
    t.modes[11] = 1;
    t.modes[16] = 1;
    t.modes[20] = 1;
    t.modes[21] = 1;
    for (std::uint16_t i = 0; i < 6; ++i) {
        t.pieces.push_back(static_cast<std::uint16_t>(100 + i));
    }
    for (std::uint16_t i = 0; i < 4; ++i) {
        t.pieces.push_back(static_cast<std::uint16_t>(200 + i));
    }
    return t;
}

std::vector<std::uint8_t> tv_table() {
    std::vector<std::uint8_t> tv(kTotalSpriteIds, kNoMirror);
    tv[0x45] = 3;   // sheet 1: sprite 64 + 3 = 67
    tv[0x140] = 5;  // sheet 5: sprite 320 + 5 = 325
    return tv;
}

}  // namespace

TEST_CASE("scatter hash uses C integer division", "[world][sprites]") {
    CHECK(SpriteResolver::scatter_hash(0, 0) == 0);
    CHECK(SpriteResolver::scatter_hash(10, 5) == 18);  // 2*10/3=6, (90+0)/7=12
    CHECK(SpriteResolver::scatter_hash(7, 2) == 12);   // 3*7/3=7, (36+2)/7=5
    CHECK(SpriteResolver::scatter_hash(14, 1) == 11);  // 2*14/3=9, (18+0... 1&14=0)=18/7=2
}

TEST_CASE("scatter kinds", "[world][sprites]") {
    // h = 18 at (10,5): h%4=2, h%5=3, h%3=0, (h%4)/2=1, h%2=0
    CHECK(SpriteResolver::scatter(1, 10, 5, 0) == 0x18E);
    CHECK(SpriteResolver::scatter(10, 10, 5, 0) == 0x1B3);
    CHECK(SpriteResolver::scatter(11, 10, 5, 0) == 0x1AE);
    CHECK(SpriteResolver::scatter(0x1E, 10, 5, 0) == 0x30);
    // h = 12 at (7,2): all remainders 0
    CHECK(SpriteResolver::scatter(1, 7, 2, 0) == 0x18C);
    CHECK(SpriteResolver::scatter(10, 7, 2, 0) == 0x1B2);
    CHECK(SpriteResolver::scatter(11, 7, 2, 0) == 0x1A6);
    // h = 11 at (14,1): h%4=3, h%5=1, h%3=2, h%2=1
    CHECK(SpriteResolver::scatter(1, 14, 1, 0) == 0x18F);
    CHECK(SpriteResolver::scatter(10, 14, 1, 0) == 0x1B1);
    CHECK(SpriteResolver::scatter(11, 14, 1, 0) == 0x1AF);
    CHECK(SpriteResolver::scatter(0x1E, 14, 1, 0) == 0x32);
    // kind 6: MR bits 14-15 pick 0x198 + v unless v = 3
    CHECK(SpriteResolver::scatter(6, 10, 5, 0x8000) == 0x19A);
    CHECK(SpriteResolver::scatter(6, 10, 5, 0x4123) == 0x199);
    CHECK(SpriteResolver::scatter(6, 10, 5, 0x0000) == 0x198);
    CHECK(SpriteResolver::scatter(6, 10, 5, 0xC000) == 0x19B);  // h%3 = 0
    CHECK(SpriteResolver::scatter(6, 14, 1, 0xC000) == 0x19D);  // h%3 = 2
}

TEST_CASE("variant ids are replaced by mode", "[world][sprites]") {
    const SpriteResolver r(synthetic_tables(), {});
    // ids 0x30..0x32: kind 0x1E regardless of the table
    CHECK(r.variant(0x31, 14, 1, 0, 0) == 0x32);
    CHECK(r.variant(0x30, 10, 5, 0, 0) == 0x30);
    // mode 1: kind = id - 0xB2
    CHECK(r.variant(0xB3, 10, 5, 0, 0) == 0x18E);
    CHECK(r.variant(0xB8, 10, 5, 0, 0x8000) == 0x19A);
    CHECK(r.variant(0xBC, 10, 5, 0, 0) == 0x1B3);
    CHECK(r.variant(0xBD, 10, 5, 0, 0) == 0x1AE);
    // mode 0 and ids outside the variant ranges stay
    CHECK(r.variant(0xAA, 10, 5, 0, 0) == 0xAA);
    CHECK(r.variant(0x33, 10, 5, 0, 0) == 0x33);
    CHECK(r.variant(0xC0, 10, 5, 0, 0) == 0xC0);
    CHECK(r.variant(0x1FF, 10, 5, 0, 0) == 0x1FF);
}

TEST_CASE("multi-cell building pieces", "[world][sprites]") {
    const SpriteResolver r(synthetic_tables(), {});
    // building 0 (3x2), level 0, (4,6): y'=6, p=4+6-3=7, q=-1; p=3007%3=1, q=1999%2=1 -> index 3*1+1
    CHECK(r.variant(0xA8, 4, 6, 0, 0) == 104);
    // level 1: y'=4, p=4+4-2=6, q=-2; p=3006%3=0, q=1998%2=0 -> index 0
    CHECK(r.variant(0xA8, 4, 6, 1, 0) == 100);
    // building 1 (2x2, pieces start after the 6 of building 0), (5,4), level 0: y'=4, p=7, q=-3 -> p=1, q=1
    CHECK(r.variant(0xA9, 5, 4, 0, 0) == 203);
}

TEST_CASE("building rule truncates toward zero", "[world][sprites]") {
    const SpriteResolver r(synthetic_tables(), {});
    // building 0 at (2,1), level 3: y' = 1-6 = -5. C: -5/2 = -2, so p = 2-5+2 = -1, q = -5+1 = -4;
    // p = 2999%3 = 2, q = 1996%2 = 0 -> index 2 -> 102. (Floor division would give p=0 -> 100.)
    CHECK(r.variant(0xA8, 2, 1, 3, 0) == 102);
}

TEST_CASE("footprint nibble 15 means 16, zero stays zero", "[world][sprites]") {
    GameTables t;
    t.modes[0] = 2;
    t.footprints[0] = 0x1F;  // 16 x 1
    for (std::uint16_t i = 0; i < 16; ++i) {
        t.pieces.push_back(static_cast<std::uint16_t>(300 + i));
    }
    t.footprints[1] = 0x00;  // width 0, not a building: allowed and contributes 0 pieces
    t.modes[2] = 2;
    t.footprints[2] = 0xF1;  // 1 x 16
    for (std::uint16_t i = 0; i < 16; ++i) {
        t.pieces.push_back(static_cast<std::uint16_t>(400 + i));
    }
    const SpriteResolver r(t, {});
    // (20,0), level 0: p=20, q=-20 -> p = 16020%16 = 4, q = (−20+1000)%1 = 0 -> index 4
    CHECK(r.variant(0xA8, 20, 0, 0, 0) == 304);
    // building 2 starts at word 16; w=1,h=16, (0,5): y'=5, p=0+5-2=3, q=5-3=2 (computed before p is reduced);
    CHECK(r.variant(0xAA, 0, 5, 0, 0) == 402);
}

TEST_CASE("TV.DAT mirroring", "[world][sprites]") {
    const SpriteResolver r(synthetic_tables(), tv_table());
    CHECK(r.mirror(0x45) == ResolvedSprite{67, true});
    CHECK(r.mirror(0x140) == ResolvedSprite{325, true});
    CHECK(r.mirror(0x46) == ResolvedSprite{0x46, false});
    CHECK(r.mirror(600) == ResolvedSprite{600, false});
    // variant first, then mirror
    CHECK(r.resolve(0x45, 0, 0, 0, 0) == ResolvedSprite{67, true});
    const SpriteResolver none(synthetic_tables(), {});
    CHECK(none.mirror(0x45) == ResolvedSprite{0x45, false});
}

TEST_CASE("inconsistent tables are rejected", "[world][sprites]") {
    GameTables t = synthetic_tables();
    SECTION("TV.DAT size") {
        CHECK_THROWS_WITH(SpriteResolver(t, std::vector<std::uint8_t>(100)), ContainsSubstring("TV.DAT must be 512"));
    }
    SECTION("mode above 2") {
        t.modes[5] = 3;
        CHECK_THROWS_AS(SpriteResolver(t, {}), oa4::formats::FormatError);
        CHECK_THROWS_WITH(SpriteResolver(t, {}), ContainsSubstring("id 173 is 3"));
    }
    SECTION("building without footprint") {
        t.modes[3] = 2;
        CHECK_THROWS_WITH(SpriteResolver(t, {}), ContainsSubstring("footprint byte 0"));
    }
    SECTION("too few piece words") {
        t.pieces.pop_back();
        CHECK_THROWS_WITH(SpriteResolver(t, {}), ContainsSubstring("needs piece words up to 10"));
    }
}
