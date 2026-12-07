// Subsidiaries (city-and-market.md 3) and land (2): table operations, building categories, turnover with flags and
// months, value, monthly results, land valuation rows. Values by hand.
#include <catch2/catch_test_macros.hpp>

#include "city_test_util.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/land.hpp"
#include "oa4/sim/city/subsidiaries.hpp"

using namespace oa4::sim;
using namespace oa4::sim::city;
using oa4::sim::test::CityFixture;
namespace tr = oa4::sim::transport;

namespace {

// Block 85 = cells 40..47 x 40..47: c0 2, c1 4, c2 1, c3 3, c4 0, c5 6; size class 2, index 100.
void business_block(CityFixture& f, int c1 = 4) {
    f.net.city.a[85] = static_cast<std::uint8_t>((c1 << 4) | 2);
    f.net.city.b[85] = 0x31;
    f.net.city.c[85] = 0x60;
    f.net.city.size_class = 2;
    f.state.economy_index = 100;
    for (std::uint32_t c = 0; c < kCategories; ++c) {
        f.c.tables.set_u8(kDsTurnoverWeight + c, 20);
        f.c.tables.set_u8(kDsCategoryValue + 2 * c, 10);
        f.c.tables.set_u8(kDsCategoryValue + 2 * c + 1, 50);
    }
}

}  // namespace

TEST_CASE("subsidiary table: sorted by category, insert and remove shift", "[sim][city][subsidiary]") {
    CityFixture f;
    Subsidiaries& s = f.c.state.subs;
    CHECK(s.alloc(3, 10, 11) == 0);
    CHECK(s.alloc(1, 20, 21) == 0);  // category 1 goes before 3
    CHECK(s.alloc(3, 12, 13) == 2);
    CHECK(s.alloc(18, 30, 31) == 3);
    CHECK(s.first(3) == 1);
    CHECK(s.x[1] == 10);
    CHECK(s.total() == 4);
    f.net.map.ma[tr::MapLayers::index(30, 31)] = 0x88;
    REQUIRE(s.remove(18, 0, f.net.map));
    CHECK(f.net.map.ma[tr::MapLayers::index(30, 31)] == 0x80);  // towers: protection bit cleared
    REQUIRE(s.remove(1, 0, f.net.map));
    CHECK(s.x[0] == 10);
    CHECK(s.x[1] == 12);
    CHECK_FALSE(s.remove(1, 0, f.net.map));
    for (int i = 0; i < 510; ++i) {
        (void)s.alloc(5, 1, 1);
    }
    CHECK(s.total() == 512);
    CHECK(s.alloc(5, 1, 1) == -1);
}

TEST_CASE("building categories and size factors (table 3.2)", "[sim][city][subsidiary]") {
    CityFixture f;
    f.net.map.db[5 * 16 + 3] = 0xE9;
    f.type(40, 40, 5);
    CategoryInfo info = classify(f.c, 40, 40);
    CHECK(info.category == 8);
    CHECK(info.factor == 114);
    CHECK(classify(f.c, 41, 41).category == -1);  // bare lot
    f.net.map.db[5 * 16 + 3] = 0xAA;              // multi-cell building: only the piece 0x1F0 counts
    f.c.tables.set_u8(kDsFootprints + 0, 0x11);
    f.c.tables.set_u8(kDsFootprints + 1, 0x11);
    f.c.tables.set_u8(kDsFootprints + 2, 0x11);  // 1 x 1: the piece word after two 1-word buildings
    f.c.tables.set_u16(kDsPieces + 4, 0x1F0);
    info = classify(f.c, 40, 40);
    CHECK(info.category == 1);
    CHECK(info.factor == 100);
    f.c.tables.set_u16(kDsPieces + 4, 0x1F1);
    CHECK(classify(f.c, 40, 40).category == -1);
}

TEST_CASE("turnover: base value, category rule, factor, / 4", "[sim][city][subsidiary]") {
    CityFixture f;
    business_block(f);
    f.net.map.db[5 * 16 + 3] = 0xE8;  // category 8, factor 100
    f.type(40, 40, 5);
    // first = 20 x 16 / 4 + 6 = 86; V = 86 x 7 = 602; 602 / 6 = 100; x 50 = 5000; / 50 = 100
    // category 8: 100 x 4 / 16 = 25; T = 25 / 4 = 6
    int c = -1;
    CHECK(turnover(f.c, f.state, 40, 40, c) == 6);
    CHECK(c == 8);
    // Category 7 (0xF3) with flags 2540 (/5) and 2551 (/2): 100 / 5 = 20, x 4 / 4 = 20, / 2 = 10 -> T 2
    f.net.map.db[5 * 16 + 3] = 0xF3;
    f.c.state.news.flag[0x2540 - 0x253D] = 1;
    f.c.state.news.flag[0x2551 - 0x253D] = 1;
    CHECK(turnover(f.c, f.state, 40, 40, c) == 2);
    // Category 17 (0xE3) in June: 3 x 100 / 2 = 150, x 2 = 300 -> 75
    f.net.map.db[5 * 16 + 3] = 0xE3;
    f.state.month = 6;
    CHECK(turnover(f.c, f.state, 40, 40, c) == 75);
    f.state.month = 5;
    CHECK(turnover(f.c, f.state, 40, 40, c) == 37);
    // Category 18 (0x98, tower): complete (built = target = 2): V x c2 / (2 x (24 - 18)) = 100 / 12 = 8,
    // x (2 + 3) / 3 = 13; T = 13 / 4 = 3. Growing (built 1 < 2): 0.
    f.net.map.db[5 * 16 + 3] = 0x98;
    f.net.map.ma[tr::MapLayers::index(40, 40)] = 0xA2;
    CHECK(turnover(f.c, f.state, 40, 40, c) == 3);
    f.net.map.ma[tr::MapLayers::index(40, 40)] = 0xA1;
    CHECK(turnover(f.c, f.state, 40, 40, c) == 0);
}

TEST_CASE("value, monthly results and the phase-adjusted asset value", "[sim][city][subsidiary]") {
    CityFixture f;
    business_block(f);
    // N = counter 6: u = 10 x 11 / 5 = 22; base 11,000; g = 30 x 6 = 180; e = 16: 11,000 + 16 x 195 / 16 = 11,195
    // -> / 3 = 3,731
    CHECK(value(f.c, f.state, 8, 6, 0) == 3731);
    CHECK(value(f.c, f.state, 8, 6, 1) == (11'000 + 17 * 195 / 16) / 3);  // P > 0: e = 17
    CHECK(value(f.c, f.state, 8, 6, -3) == 3731);                         // negative P counts as 0
    CHECK(value(f.c, f.state, 8, -5, 0) == (11'000 + 16 * 45 / 16) / 3);  // negative N counts as 1: g = 30
    f.state.economy_index = 170;
    CHECK(value(f.c, f.state, 8, 6, 0) == (11'000 + 18 * 195 / 16) / 3);
    f.state.economy_index = 200;  // one step up only: +2, not +3
    CHECK(value(f.c, f.state, 8, 6, 0) == (11'000 + 18 * 195 / 16) / 3);
    f.state.economy_index = 30;
    CHECK(value(f.c, f.state, 8, 6, 0) == (11'000 + 14 * 195 / 16) / 3);
    f.state.economy_index = 100;
    CHECK(value(f.c, f.state, 16, 6, 0) == 22 * 10 * 100 / 4 / 3);
    CHECK(value(f.c, f.state, 21, 6, 0) == value(f.c, f.state, 14, 6, 0));  // c > 20 counts as 14
    f.c.tables.set_u8(kDsCategoryValue + 2 * 3, 1);                         // u = 2: base 1,000, cap 130,000
    CHECK(value(f.c, f.state, 3, 32'767, 0) == 130'000 / 3);                // capped

    f.net.map.db[5 * 16 + 3] = 0xE8;
    f.type(40, 40, 5);
    REQUIRE(f.c.state.subs.alloc(8, 40, 40) == 0);
    f.c.state.subs.counter[0] = 6;  // the value reads the counters, not the turnover
    f.state.economy_phase = 0;
    CHECK(value_total(f.c, f.state) == 25 * (3731 - 3731 / 4));
    f.state.economy_phase = 5;
    CHECK(value_total(f.c, f.state) == 25 * (3731 + 3731 / 5));

    // Monthly result with c1 = 15 and index 200: V = 200; 200 x 15 / 16 = 187; T = 46; m = 3; r = 3 x 50 / 100 = 1
    business_block(f, 15);
    f.state.economy_index = 200;
    std::vector<SubsidiaryMonth> out;
    month_results(f.c, f.state, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].m == 3);
    CHECK(out[0].r == 1);
    CHECK(f.c.state.subs.counter[0] == 6 + 4);
    fiscal_year_close(f.c);
    CHECK(f.c.state.subs.last[0] == 10);
    CHECK(f.c.state.subs.counter[0] == 0);
}

TEST_CASE("factory production: deposits next to the factory, books expense and income", "[sim][city][subsidiary]") {
    CityFixture f;
    f.net.map.db[5 * 16 + 3] = 0x38;  // small factory
    f.type(60, 60, 5);
    REQUIRE(f.c.state.subs.alloc(0, 60, 60) == 0);
    tr::Cell c = tr::neighbour(f.net.tables, 60, 60, 3);
    c = tr::neighbour(f.net.tables, c.x, c.y, 3);
    f.type(c.x, c.y, 7);           // factory yard 0x0B
    f.c.state.factory_phase = 15;  // -> 0: factory 0 is handled
    const std::int64_t cash = f.state.cash;
    factory_production(f.c, f.state);
    CHECK(f.c.state.factory_phase == 0);
    CHECK(f.units_at(c.x, c.y) == 4);
    CHECK(f.state.cash == cash - 2 + 100);
    CHECK(f.state.expense[2][0][0] == 2);
    CHECK(f.state.income[2][0][0] == 100);
    CHECK(f.c.state.subs.counter[0] == 1);
    factory_production(f.c, f.state);  // phase 1: factory 0 is not handled
    CHECK(f.state.income[2][0][0] == 100);
}

TEST_CASE("land: price class, price, valuation rows with x and y swapped", "[sim][city][land]") {
    CityFixture f;
    CHECK(price_class(f.c, 20, 10) == 1);  // all nibbles 0, land class 0
    f.net.map.mr[tr::MapLayers::index(20, 10)] |= 0x0C00;
    CHECK(price_class(f.c, 20, 10) == 2);         // 27 / 16 + 1
    CHECK(land_price(f.c, 20, 10, 1, 1) == 300);  // 2 + 1 + 1 > 3 -> min(sum, 3) x 100
    CHECK(valued_cell(f.c, 10, 20) == false);     // bare lot without a track piece
    f.type(10, 20, 1);
    f.type(12, 20, 1);
    CHECK(valued_cell(f.c, 10, 20));
    (void)f.net.map.set_track_sprite(14, 20, 3, 0x40);
    CHECK(valued_cell(f.c, 14, 20));
    f.net.map.mh[tr::MapLayers::index(12, 20)] = 13;  // not flat
    CHECK_FALSE(valued_cell(f.c, 12, 20));
    // Counted: x = 10 and 14 of row 20, each priced at (20, x): 300 + 300.
    CHECK(land_row_value(f.c, 20) == 600);
}

TEST_CASE("monthly results skip category 0 (lock-step: sim_daily tests category > 0)",
          "[sim][city][subsidiary][m7ls]") {
    // Seattle starts with 17 category-0 objects: the original gives them no result and no counter step, so the
    // counters, the subsidiary value, the wealth tax and from 2 June the cash stayed apart (long parity D3).
    CityFixture f;
    business_block(f, 15);
    f.state.economy_index = 200;
    f.net.map.db[5 * 16 + 3] = 0xE8;
    f.type(40, 40, 5);
    REQUIRE(f.c.state.subs.alloc(8, 40, 40) == 0);
    REQUIRE(f.c.state.subs.alloc(0, 40, 40) == 0);  // sorted by category: index 0
    f.c.state.subs.counter[0] = 5;
    f.c.state.subs.counter[1] = 6;
    int found = -1;
    REQUIRE(turnover(f.c, f.state, 40, 40, found) >= 0);  // the cell would earn: only the category keeps it out
    std::vector<SubsidiaryMonth> out;
    month_results(f.c, f.state, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].m == 3);
    CHECK(out[0].r == 1);
    CHECK(f.c.state.subs.counter[0] == 5);
    CHECK(f.c.state.subs.counter[1] == 6 + 4);
}

TEST_CASE("turnover of the marina and the large office tower (1bba:135e, economy.md 4.1)",
          "[sim][city][subsidiary][m7ls]") {
    // Vancouver's seven marinas made m 9, 9, 10, 7, 7, 7, 9 at the new game; the original 4, 4, 0, 0, 0, 6, 4 (the c1 /
    // 8 factor was missing; lock-step, long parity).
    CityFixture f;
    business_block(f);  // c1 4, c2 1, c5 6, size 2; weight 20
    f.state.economy_index = 200;
    // V = ((20 x 16) / 4 + 6) x 7 = 602; / 6 x 100 / 50 = 200.
    CHECK(turnover_fixed(f.c, f.state, 40, 40, 11) == 200 * 4 / 8 / 4);  // c1 / 8, factor 100 %
    business_block(f, 0);
    f.state.economy_index = 200;
    CHECK(turnover_fixed(f.c, f.state, 40, 40, 11) == 0);  // no c1, no marina turnover
    // Category 20: MA built bits == target bits, then c2 / (2 (24 - 20)), ((MA & 7) + 3) / 8, 492 %; no news flags.
    f.net.map.ma[tr::MapLayers::index(40, 40)] = 0x22;
    CHECK(turnover_fixed(f.c, f.state, 40, 40, 20) == (200 * 1 / 8) * 5 / 8 * 492 / 100 / 4);
    f.net.map.ma[tr::MapLayers::index(40, 40)] = 0x21;
    CHECK(turnover_fixed(f.c, f.state, 40, 40, 20) == 0);
}
