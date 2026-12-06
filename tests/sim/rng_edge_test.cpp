// Out-of-range results of random_range (rng.md "Out-of-range results"): when the 16-bit sum is -32768, rr(lo, hi)
// returns lo - 32768 mod (hi - lo). Every caller whose draw indexes memory or selects a case is forced to that edge
// through the nominal clock and must do what the original does with it. Synthetic values only.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <utility>
#include <vector>

#include "city_test_util.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/map_alias.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/city/subsidiaries.hpp"
#include "oa4/sim/city/trading.hpp"

using namespace oa4::sim;
using namespace oa4::sim::city;
using oa4::sim::test::CityFixture;
namespace tr = oa4::sim::transport;

namespace {

std::uint8_t& ma(CityFixture& f, int x, int y) {
    return f.net.map.ma[tr::MapLayers::index(x, y)];
}

}  // namespace

TEST_CASE("edge: rr(lo, hi) is lo - 32768 mod (hi - lo) for the callers' ranges", "[sim][rng][edge]") {
    struct Case {
        std::int16_t lo, hi, result;
    };
    // Powers of two stay at lo; the others leave the range downwards.
    for (const Case c : {Case{0, 7, -1}, Case{0, 100, -68}, Case{0, 127, -2}, Case{0, 60, -8}, Case{0, 20, -8},
                         Case{0, 30, -8}, Case{0, 3, -2}, Case{1, 4, -1}, Case{1, 100, -97}, Case{45, 145, -23},
                         Case{0, 8, 0}, Case{0, 4, 0}, Case{8, 12, 8}, Case{4, 10, 2}, Case{100, 110, 92}}) {
        CityFixture f;
        f.force_edge(0);
        CHECK(f.rng.random_range(c.lo, c.hi, 0) == c.result);
    }
}

TEST_CASE("edge: random news pick below the list reads the CE bytes before DS:0x57C8 (6.5)", "[sim][rng][edge]") {
    CityFixture f;
    f.state.economy_phase = 0;
    const auto pool = [&](unsigned k, std::uint8_t event, unsigned group) {
        f.c.state.news.pool(k, 0) = 0x43;
        f.c.state.news.pool(k, 1) = event;
        f.c.state.news.pool(k, 2) = static_cast<std::uint8_t>(group << 6U);
    };
    for (const auto& [k, event] :
         {std::pair{3U, 0x33}, std::pair{7U, 0x3D}, std::pair{9U, 0x3F}, std::pair{11U, 0x41}}) {
        pool(k, static_cast<std::uint8_t>(event), 1);
    }
    pool(20, 0x0E, 3);               // not a group-1 candidate
    f.c.state.news.at(0x57C7) = 20;  // list[-1]: the last CE countdown byte
    f.force_edge(1);                 // draw 1 = rr(1, 4): 1 - 32768 mod 3 = -1
    REQUIRE(news_pick(f.c, f.state, 1, 100));
    REQUIRE(f.trace.size() >= 2);
    CHECK(f.trace[1] == RngDraw{.lo = 1, .hi = 4, .result = -1});
    CHECK(f.c.state.news.pool(20, 2) == (0xC0 | 13));  // the record read there gets the group-1 cooldown
    for (const unsigned k : {3U, 7U, 9U, 11U}) {
        CHECK((f.c.state.news.pool(k, 2) & 0x3F) == 0);
    }
}

TEST_CASE("edge: tower height draw below 0 builds nothing (1bba:24ca [BP-8] = 0)", "[sim][rng][edge]") {
    CityFixture f;
    f.force_edge(1);  // draw 0 = rr(0, 8) (never out of range), draw 1 = rr(0, 4 + 3 - 4) = 0 - 32768 mod 3 = -2
    tower_start(f.c, f.state, 20, 20, 3, 3);
    REQUIRE(f.trace.size() == 2);
    CHECK(f.trace[1] == RngDraw{.lo = 0, .hi = 3, .result = -2});
    CHECK(ma(f, 20, 20) == 0);
    CHECK(f.sprite(20, 20) == 0x00);
    CHECK(f.c.state.counters.towers_started == 0);
}

TEST_CASE("edge: the stock trend draws compare as unsigned words (2696:0040)", "[sim][rng][edge]") {
    for (const std::uint16_t trend : {std::uint16_t{4}, std::uint16_t{6}}) {
        CityFixture f;
        f.c.bases.pointer_segment = 0;
        f.state.share_price.fill(500);
        f.state.share_price2.fill(500);
        f.c.state.market.trend = trend;
        f.force_edge(0);
        stock_prices_daily(f.c, f.state);
        REQUIRE_FALSE(f.trace.empty());
        CHECK(f.trace[0] == RngDraw{.lo = 0, .hi = 100, .result = -68});
        CHECK(f.c.state.market.trend == trend);  // 0xFFBC is not below 75: no step (signed, -68 would step)
    }
}

TEST_CASE("edge: market list origin -2 lists aliased cells as x = 0xFE (5388:1002)", "[sim][rng][edge]") {
    CityFixture f;
    for (int y = 0; y < 127; ++y) {
        f.type(126, y, 5);  // 0xE8 (category 8); (-2, y + 1) aliases to (126, y)
    }
    f.force_edge(0);
    (void)subsidiary_market_list(f.c, f.state);
    REQUIRE(f.trace.size() > 2);
    REQUIRE(f.trace[0].result == -2);
    REQUIRE(f.trace[1].result >= 0);
    const SubsidiaryMarket& m = f.c.state.offers;
    REQUIRE(m.count[8] > 0);
    for (unsigned k = 0; k < m.count[8]; ++k) {
        CHECK(m.offers[8][k].x == 0xFE);  // the real column 126 lies beyond x = -2 + 15 + 16 x 7 = 125
    }
}

TEST_CASE("edge: subsidiary cell bytes 0xFE are x = -2 for the MA marker, the sale and the turnover",
          "[sim][rng][edge]") {
    CityFixture f;
    f.state.cash = 100'000'000;
    SubsidiaryMarket& m = f.c.state.offers;
    m.count[18] = 1;
    m.offers[18][0] = {.counter = 10, .last = 1, .x = 0xFE, .y = 31, .rating = 0};
    REQUIRE(buy_subsidiary(f.c, f.state, 18, 0).outcome == TradeOutcome::ok);
    CHECK((ma(f, 126, 30) & 0x08U) != 0);  // y * 128 - 2: the previous row (5388:167a)
    CHECK(ma(f, 126, 31) == 0);
    REQUIRE(sell_subsidiary(f.c, f.state, 18, 0).outcome == TradeOutcome::ok);
    CHECK(ma(f, 126, 30) == 0);  // 1177:28da clears the same byte

    // sim_daily sign-extends the bytes: the turnover of (-2, 10) is that of the business at (126, 9).
    CityFixture g;
    g.type(126, 9, 5);
    g.c.tables.set_u8(kDsTurnoverWeight + 8, 100);
    g.net.city.a.fill(0xF0);  // c1 = 15
    g.state.economy_index = 100;
    const int at = g.c.state.subs.alloc(8, 0xFE, 10);
    REQUIRE(at >= 0);
    std::vector<SubsidiaryMonth> out;
    month_results(g.c, g.state, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].m > 0);
}

TEST_CASE("row 128: MA writes land in the far variables after MA (1.12)", "[sim][city][edge]") {
    CityFixture f;
    // MB / MH far pointers E000:0000 / EC00:0000 at 5c31:D71C: read as the reference bytes, writes skipped.
    CHECK(ma_read(f.net, 3, 128) == 0xE0);
    CHECK(ma_read(f.net, 7, 128) == 0xEC);
    tower_remove(f.c, 3, 128, 3);
    CHECK(ma_read(f.net, 3, 128) == 0xE0);
    // x = 12 / 13: the outside A-IV holder 5c31:D728 (bit 3 of its byte reads as "protected").
    f.c.state.market.outside_holder = 0x1234;
    CHECK(ma_read(f.c, 12, 128) == 0x34);
    CHECK(ma_read(f.c, 13, 128) == 0x12);
    tower_remove(f.c, 12, 128, 3);
    CHECK(f.c.state.market.outside_holder == 0x1200);
    f.c.state.market.outside_holder = 0x0834;
    tower_remove(f.c, 13, 128, 3);
    CHECK(f.c.state.market.outside_holder == 0x0834);
    ma_write(f.c, 13, 128, 0x90);  // tower_start's 0x80 | h << 4
    CHECK(f.c.state.market.outside_holder == 0x9034);
    // x = -2 of row 128 is still inside MA: the last cells of row 127.
    ma_write(f.c, -2, 128, 0x21);
    CHECK(ma(f, 126, 127) == 0x21);
}
