// Stock market (city-and-market.md 4): base-price bug, 16-bit percentage moves, the daily model's draw order,
// weekly history / volume / outside holder / takeover, buying and selling, the broker event.
#include <catch2/catch_test_macros.hpp>

#include "city_test_util.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/economy.hpp"

using namespace oa4::sim;
using namespace oa4::sim::city;
using oa4::sim::test::CityFixture;
namespace tr = oa4::sim::transport;

TEST_CASE("percentage moves keep only 16 bits of the product before / 100", "[sim][city][market]") {
    CHECK(percent16(700, 105) == 79);  // 73,500 -> 7,964 -> 79
    CHECK(percent16(400, 110) == 440);
    CHECK(percent16(624, 105) == 655);    // 65,520 still fits
    CHECK(percent16(625, 105) == 0);      // 65,625 -> 89 -> 0
    CHECK(percent16(65535, 100) == 654);  // 6,553,500 mod 65,536 = 65,436
}

TEST_CASE("base prices: far pointer, then the palette words of the current bank", "[sim][city][market]") {
    CityFixture f;
    f.c.bases.pointer_segment = 0x7629;
    for (std::size_t b = 0; b < 8; ++b) {
        for (std::size_t i = 0; i < 68; ++i) {
            f.c.bases.palette[0][b][i] = static_cast<std::uint8_t>(b * 10 + i % 7);
        }
    }
    f.c.bases.palette[2][3][0] = 0x3F;
    f.state.season = 0;
    f.state.hour = 4;
    auto b = effective_bases(f.c, f.state);
    CHECK(b[0] == 0);
    CHECK(b[1] == 0x7629);
    CHECK(b[2] == ((31 << 8) | 30));  // day/night off: bank 3
    f.c.bases.day_night = true;
    b = effective_bases(f.c, f.state);
    CHECK(b[2] == (1 << 8));  // 04:00 = bank 0
    CHECK(b[35] == (((67 % 7) << 8) | (66 % 7)));
    f.state.season = 3;
    f.c.bases.day_night = false;
    CHECK(effective_bases(f.c, f.state)[2] == 0x3F);  // winter: PLT3
    CHECK(palette_bank(0, 21) == 5);
    CHECK(palette_bank(2, 21) == 4);
    CHECK(palette_bank(3, 6) == 0);
    f.c.net->rules.fix.stock_base_prices = true;
    f.c.bases.base_dat.fill(220);
    CHECK(effective_bases(f.c, f.state)[0] == 220);
}

TEST_CASE("daily prices: trend 5 steps to 6 without a draw; company draws in order", "[sim][city][market]") {
    CityFixture f;
    f.c.state.market.trend = 5;
    f.state.share_price.fill(100);
    f.state.share_price2.fill(100);
    f.state.economy_index = 120;  // drift d = 0
    // Bases all 0 (empty palette, pointer 0:0): t = 6 test "P < 4 B" is false, P > 4 B -> rr(85, 99).
    f.c.bases.pointer_segment = 0;
    Rng rep = f.replica();
    std::vector<std::uint16_t> expect(kCompanyCount);
    for (unsigned i = 0; i < kCompanyCount; ++i) {
        (void)rep.random_range(0, 100, f.term());  // t = 6 test
        auto p = percent16(100, static_cast<std::uint32_t>(rep.random_range(85, 99, f.term())));
        (void)rep.random_range(0, 100, f.term());  // drift
        p = static_cast<std::uint16_t>(p + rep.random_range(0, 0, f.term()));
        if (p < 25) {
            p = static_cast<std::uint16_t>(25 - rep.random_range(0, 20, f.term()));
        }
        expect[i] = p;
    }
    stock_prices_daily(f.c, f.state);
    CHECK(f.c.state.market.trend == 6);
    CHECK(f.trace.size() == 4 * kCompanyCount);
    for (unsigned i = 0; i < kCompanyCount; ++i) {
        CHECK(f.state.share_price[i] == expect[i]);
    }
    CHECK(f.rng.state() == rep.state());
}

TEST_CASE("daily prices: clamps against last week's price and the 25 / 1525 bounds", "[sim][city][market]") {
    CityFixture f;
    f.c.state.market.trend = 9;  // -> 10 without a draw
    f.c.bases.pointer_segment = 0;
    f.state.share_price.fill(3000);
    f.state.share_price2.fill(1000);
    f.state.economy_index = 120;
    stock_prices_daily(f.c, f.state);
    CHECK(f.c.state.market.trend == 10);
    for (unsigned i = 0; i < kCompanyCount; ++i) {
        // 3000 -> 16-bit percentage moves, then > 1525 -> 1525 + 0..124, then > W + 250 -> 1250..1274
        CHECK(f.state.share_price[i] >= 25);
        CHECK(f.state.share_price[i] <= 1274);
    }
}

TEST_CASE("trend: calm market with a high price average may crash, low average may boom", "[sim][city][market]") {
    CityFixture f;
    f.c.bases.pointer_segment = 0;  // Bavg = 0
    f.state.share_price.fill(500);
    f.state.share_price2.fill(500);
    f.c.state.market.trend = 0;
    Rng rep = f.replica();
    const bool crash = rep.random_range(0, 20, f.term()) == 1;
    stock_prices_daily(f.c, f.state);
    REQUIRE(f.trace.size() >= 1);
    CHECK((f.trace[0].lo == 0 && f.trace[0].hi == 20));  // S * 120 / 100 > 4 Bavg: the crash draw first
    REQUIRE(f.trace.size() >= 2);
    if (crash) {
        CHECK(f.c.state.market.trend == 8);
        CHECK((f.trace[1].lo == 90 && f.trace[1].hi == 100));  // crash: x rr(90, 100) / 100
    } else {
        CHECK(f.c.state.market.trend == 0);                   // 1.5 Bavg > S * 80 / 100 is false, ref - I = 0
        CHECK((f.trace[1].lo == 85 && f.trace[1].hi == 99));  // calm: company 0 starts with the mean reversion
    }
}

TEST_CASE("Saturday: the 13 weekly prices shift", "[sim][city][market]") {
    GameState s;
    s.share_price[3] = 777;
    s.share_price2[3] = 600;
    s.share_history[3][0] = 500;
    s.share_history[3][10] = 1;
    stock_history_shift(s);
    CHECK(s.share_price[3] == 777);
    CHECK(s.share_price2[3] == 777);
    CHECK(s.share_history[3][0] == 600);
    CHECK(s.share_history[3][1] == 500);
}

TEST_CASE("weekly volume, outside holder and takeover check", "[sim][city][market]") {
    CityFixture f;
    f.state.economy_phase = 4;  // outside holder sells 5 %
    f.state.shares_held[0] = 6000;
    f.c.state.market.outside_holder = 2000;
    f.c.tables.set_u16(kDsOutstanding + 2 * 5, 7000);
    f.state.shares_held[5] = 7000;  // nothing free: volume 0 without a draw
    Rng rep = f.replica();
    stock_weekly(f.c, f.state);
    // free[0] = 10,000 - 6,000 - 2,000 = 2,000; volume = min(10,000 k / 100 (16-bit), 2,000)
    const int k0 = rep.random_range(4, 10, f.term());
    CHECK(f.trace.size() == kCompanyCount - 1);
    const std::uint16_t v0 = std::min<std::uint16_t>(percent16(10'000, static_cast<std::uint32_t>(k0)), 2000);
    // phase 4: m = (5 x 2,000 mod 65,536) / 100 = 100 back to the volume
    CHECK(f.c.state.market.volume[0] == v0 + 100);
    CHECK(f.c.state.market.outside_holder == 1900);
    CHECK(f.c.state.market.volume[5] == 0);
    CHECK_FALSE(f.state.takeover);

    // Takeover: the holder already owns more than half after phase 0 trading.
    CityFixture g;
    g.state.economy_phase = 0;
    g.state.shares_held[0] = 0;
    g.c.state.market.outside_holder = 5000;
    stock_weekly(g.c, g.state);
    CHECK(g.state.takeover);
    CHECK(g.state.year_overflow);
    Events ev;
    CHECK(economy::check_game_end(g.state, ev) == Outcome::lost);
    REQUIRE_FALSE(ev.empty());
    CHECK(ev.back().b == 2);
    // Issue #35: own A-IV shares protect only when the player holds half of them. Holding half (5,000 of 10,000)
    // caps the holder at the 5,000 the player does not hold: never a takeover. With 4,000 held, the 1,010 free shares
    // limit the weekly volume, and in phase 0 the holder takes 30-54 % of that volume: takeover in one week.
    CityFixture p;
    p.state.economy_phase = 0;
    p.state.shares_held[0] = 5000;
    p.c.state.market.outside_holder = 4900;
    for (int week = 0; week < 10; ++week) {
        stock_weekly(p.c, p.state);
        CHECK(p.c.state.market.outside_holder <= 5000);
    }
    CHECK_FALSE(p.state.takeover);
    CityFixture q;
    q.state.economy_phase = 0;
    q.state.shares_held[0] = 4000;
    q.c.state.market.outside_holder = 4990;  // the smallest weekly volume (44) still moves 13 shares
    stock_weekly(q.c, q.state);
    CHECK(q.c.state.market.outside_holder > 5000);
    CHECK(q.state.takeover);

    // Quirk: a holder of all free shares makes the A-IV volume 0, so the check is skipped.
    CityFixture h;
    h.state.shares_held[0] = 4000;
    h.c.state.market.outside_holder = 7000;
    stock_weekly(h.c, h.state);
    CHECK(h.c.state.market.outside_holder == 6000);
    CHECK(h.c.state.market.volume[0] == 0);
    CHECK_FALSE(h.state.takeover);
}

TEST_CASE("takeover warning only above half - 2405 (u16 wrap below 4,810 shares)", "[sim][city][market]") {
    CityFixture f;
    f.state.economy_phase = 6;  // no outside trading
    f.state.shares_held[0] = 1000;
    f.c.state.market.outside_holder = 2700;  // half = 5000; 5000 - 2405 = 2595 < 2700
    stock_weekly(f.c, f.state);
    REQUIRE_FALSE(f.c.events.empty());
    CHECK(f.c.events.back().kind == EventKind::takeover_warning);
    CityFixture g;
    g.c.tables.set_u16(kDsOutstanding, 4000);  // half 2000: 2000 - 2405 wraps to 65,131
    g.state.economy_phase = 6;
    g.c.state.market.outside_holder = 1900;
    stock_weekly(g.c, g.state);
    CHECK(g.c.events.empty());
}

TEST_CASE("buying and selling shares: fees, majority news 8, the 35 % sale fee", "[sim][city][market]") {
    CityFixture f;
    f.state.day_type = 0;
    f.state.office_hours = 0;
    f.state.cash = 10'000'000;
    f.state.share_price[3] = 400;
    f.c.state.market.volume[3] = 6000;
    CHECK(buy_shares(f.c, f.state, 3, 6001) == TradeResult::over_volume);
    REQUIRE(buy_shares(f.c, f.state, 3, 5001) == TradeResult::ok);
    // 400 x 5001 = 2,000,400 + 20,004
    CHECK(f.state.cash == 10'000'000 - 2'020'404);
    CHECK(f.state.expense_fees == 20'004);
    CHECK(f.state.shares_held[3] == 5001);
    CHECK(f.c.state.market.volume[3] == 999);
    CHECK((f.c.state.market.majority_a & (1U << 3)) != 0);
    CHECK(f.c.state.counters.news == 1);  // news 8
    CHECK(f.state.shares == 2'000'400);
    REQUIRE(buy_shares(f.c, f.state, 3, 1) == TradeResult::ok);
    CHECK(f.c.state.counters.news == 1);  // only the first time
    REQUIRE(sell_shares(f.c, f.state, 3, 1000) == TradeResult::ok);
    // + 400,000 - 4,000; fees + 7 x 400,000 / 20 = 140,000
    CHECK(f.state.expense_fees == 20'004 + 4 + 140'000);
    CHECK(sell_shares(f.c, f.state, 3, 9999) == TradeResult::over_held);
    // Company 33: the flag bit is lost, so the news repeats (quirk).
    f.c.state.market.volume[33] = 9000;
    f.state.share_price[33] = 1;
    REQUIRE(buy_shares(f.c, f.state, 33, 5001) == TradeResult::ok);
    CHECK(f.c.state.counters.news == 2);
    REQUIRE(buy_shares(f.c, f.state, 33, 1) == TradeResult::ok);
    CHECK(f.c.state.counters.news == 2);  // already above half: no crossing, no news (#277)
    REQUIRE(sell_shares(f.c, f.state, 33, 5002) == TradeResult::ok);
    f.c.state.market.volume[33] = 9000;
    REQUIRE(buy_shares(f.c, f.state, 33, 5001) == TradeResult::ok);  // crosses again, the bit is lost
    CHECK(f.c.state.counters.news == 3);
    f.state.office_hours = 1;
    CHECK(buy_shares(f.c, f.state, 33, 1) == TradeResult::closed);
    f.c.net->rules.tweak.bank_always_open = true;
    CHECK(buy_shares(f.c, f.state, 33, 1) == TradeResult::ok);
}

TEST_CASE("share trades: fees in signed 32-bit arithmetic like the original (#277)", "[sim][city][market]") {
    CityFixture f;
    f.state.day_type = 0;
    f.state.office_hours = 0;
    f.state.cash = 2'000'000'000;
    f.state.share_price[3] = 50'000;
    f.state.shares_held[3] = 10'000;
    // P x Q = 500,000,000 > 306,783,378: 7 x P x Q wraps in 32 bits before the division by 20.
    REQUIRE(sell_shares(f.c, f.state, 3, 10'000) == TradeResult::ok);
    const auto wrapped = static_cast<std::int32_t>(7U * 500'000'000U) / 20;
    CHECK(f.state.expense_fees == wrapped);
    CHECK(wrapped != 175'000'000);
}

TEST_CASE("share trades: Modern (cash_64bit) computes fees in 64 bits without wrapping (#277)", "[sim][city][market]") {
    CityFixture f;
    f.c.net->rules.tweak.cash_64bit = true;
    economy::apply_rule_limits(f.state, f.c.net->rules);
    f.state.day_type = 0;
    f.state.office_hours = 0;
    f.state.cash = 1'000'000'000;
    f.state.share_price[3] = 50'000;
    f.state.shares_held[3] = 10'000;
    // P x Q = 500,000,000: 7 x P x Q / 20 = 175,000,000 exactly, no wrap.
    REQUIRE(sell_shares(f.c, f.state, 3, 10'000) == TradeResult::ok);
    CHECK(f.state.expense_fees == 175'000'000);
    CHECK(f.state.cash == 1'000'000'000 + 500'000'000 - 5'000'000);
    // P x Q = 4,294,836,225 (65535 x 65535) is far above 2^31: bought at full price, nothing wraps.
    f.state.cash = 9'000'000'000;
    f.state.share_price[4] = 65'535;
    f.c.state.market.volume[4] = 65'535;
    f.state.office_hours = 0;
    const std::int64_t pq = 65'535LL * 65'535LL;
    REQUIRE(buy_shares(f.c, f.state, 4, 65'535) == TradeResult::ok);
    CHECK(f.state.cash == 9'000'000'000 - (pq + pq / f.c.net->rules.params.fee_divisor));
}

TEST_CASE("Tuesday broker: trend messages without a draw, calm market one draw", "[sim][city][market]") {
    CityFixture f;
    f.c.state.market.trend = 9;
    stock_broker_event(f.c, f.state);
    CHECK(f.trace.empty());
    REQUIRE(f.c.events.size() == 1);
    CHECK(f.c.events[0].a == 0x1D);
    f.c.events.clear();
    f.c.state.market.trend = 0;
    f.state.economy_index = 60;
    Rng rep = f.replica();
    const bool hit = rep.random_range(0, 3, f.term()) == 1;
    stock_broker_event(f.c, f.state);
    CHECK(f.trace.size() == 1);
    CHECK(f.c.events.size() == (hit ? 1U : 0U));
    if (hit) {
        CHECK(f.c.events[0].a == 0x19);
    }
}

TEST_CASE("volumes are divided by the scenario divisor on load", "[sim][city][market]") {
    CityFixture f;
    f.c.state.market.volume.fill(700);
    f.c.state.scenario = 5;
    stock_on_load(f.c);
    CHECK(f.c.state.market.volume[0] == 100);
    f.c.state.scenario = 3;
    stock_on_load(f.c);
    CHECK(f.c.state.market.volume[0] == 50);
}
