// The rules corrected by the M7 lock-step run against the original (city-and-market.md 11, economy.md 12): aliased map
// reads off the map, the range-checked setters, the cell setter's catalogue rules, the land class past row 127,
// sector booms, the group-1 news block, the random-news list order, events 7/10, news 0x40, group-0 cooldowns, news 3,
// the factory level, the subsidiary market list and the new-game order. Synthetic values only.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <utility>
#include <vector>

#include "city_test_util.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/land.hpp"
#include "oa4/sim/city/map_alias.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/city/subsidiaries.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/construction.hpp"

using namespace oa4::sim;
using namespace oa4::sim::city;
using oa4::sim::test::CityFixture;
namespace tr = oa4::sim::transport;

namespace {

void set_a(CityFixture& f, unsigned n, std::uint8_t v) {
    f.c.state.news.at(0x54D9 + n) = v;
}
void set_ce_init(CityFixture& f, unsigned n, std::uint8_t v) {
    f.c.state.news.at(0x556F + n) = v;
}
void pool(CityFixture& f, unsigned k, std::uint8_t mask, std::uint8_t event, unsigned group) {
    f.c.state.news.pool(k, 0) = mask;
    f.c.state.news.pool(k, 1) = event;
    f.c.state.news.pool(k, 2) = static_cast<std::uint8_t>(group << 6U);
}

}  // namespace

TEST_CASE("aliased map reads: next row, other layers, beyond the frame (1.12)", "[sim][city][m7ls]") {
    CityFixture f;
    f.type(0, 6, 4);                                 // 0xBC
    f.type(127, 5, 3);                               // 0xBD
    CHECK(sprite_at(f.net.map, 128, 5, 3) == 0xBC);  // x = 128: first cell of the next row
    CHECK(sprite_at(f.net.map, -1, 6, 3) == 0xBD);   // x = -1: last cell of the row above
    // y = 128: MB offset 0x4000 + x reads MR bytes, the MR word reads MH bytes (2x, 2x + 1).
    f.net.map.mr[2] = 0x0003;  // cell (2, 0): low byte 3
    CHECK(mb_read(f.net.map, 4, 128) == 3);
    CHECK(mr_read(f.net.map, 4, 128) == 0x0C0C);  // MH 12, 12
    CHECK(sprite_at(f.net.map, 4, 128, 3) == 0xBD);
    CHECK(landclass_at(f.net.map, 4, 128) == 3);
    f.net.map.mh[8] = 0x00;
    f.net.map.mh[9] = 0x04;
    CHECK(landclass_at(f.net.map, 4, 128) == 1);
    // y = -1: MB reads the end of MH, MR lies beyond the page frame.
    f.net.map.mh[0x3F80] = 0x21;
    CHECK(mb_read(f.net.map, 0, -1) == 0x21);
    CHECK(mr_read(f.net.map, 0, -1) == 0x0000);  // F000:3F00 in DOSBox Staging: zero
    CHECK(frame_byte(f.net.map, 0x10000) == 0x00);
    CHECK(track_at(f.net.map, 5, -1, 3) == tr::kNoSprite);  // entry 0: no track, so growth may use the cell
    // Types 512..1023 read past DB into DC (little-endian words), then DR.
    f.net.map.dc[0] = 0x1234;
    CHECK(db_read(f.net.map, 512 * 16) == 0x34);
    CHECK(db_read(f.net.map, 512 * 16 + 1) == 0x12);
    f.net.map.dr[5] = 0x77;
    CHECK(db_read(f.net.map, 512 * 16 + 3072 + 5) == 0x77);
}

TEST_CASE("setters refuse cells outside 0..127 (1.12)", "[sim][city][m7ls]") {
    CityFixture f;
    const std::uint8_t before = f.sprite(0, 6);
    CHECK_FALSE(set_sprite(f.net.map, 128, 5, 3, 0xB3));
    CHECK_FALSE(set_track(f.net.map, 128, 5, 3, 0x30));
    CHECK(f.sprite(0, 6) == before);
    CHECK(f.net.map.track_sprite(0, 6, 3) == tr::kNoSprite);
    CHECK(set_sprite(f.net.map, 0, 6, 3, 0xB3));
    CHECK(f.sprite(0, 6) == 0xB3);
}

TEST_CASE("cell setter: search also when unchanged, release keeps bytes 12..15 (1.12)", "[sim][city][m7ls]") {
    CityFixture f;
    tr::MapLayers& m = f.net.map;
    // Type 9 = a copy of type 0, used by one cell: setting an unchanged sprite moves the cell to the equal entry 0.
    std::copy_n(m.db.begin(), 16, m.db.begin() + 9 * 16);
    m.db[9 * 16 + 14] = 0x42;
    m.db[0 * 16 + 14] = 0x42;
    f.type(50, 50, 9);
    const std::uint16_t dc0 = m.dc[0];
    CHECK(m.set_cell_sprite(50, 50, 3, m.cell_sprite(50, 50, 3)));
    CHECK(m.cell_type(50, 50) == 0);
    CHECK(m.dc[9] == 0);
    CHECK(m.dc[0] == dc0 + 1);
    for (std::size_t lv = 0; lv < 12; ++lv) {
        CHECK(m.db[9 * 16 + lv] == 0xFF);
    }
    CHECK(m.db[9 * 16 + 14] == 0x42);  // bytes 12..15 keep their values
    // A new list takes the first free entry and its count is 1.
    CHECK(m.set_cell_sprite(50, 50, 5, 0x77));
    const std::uint16_t t = m.cell_type(50, 50);
    CHECK(t != 0);
    CHECK(m.dc[t] == 1);
    CHECK(m.cell_sprite(50, 50, 5) == 0x77);
}

TEST_CASE("price class past row 127 reads the c4/c5 array and the bytes after the blocks (2)", "[sim][city][m7ls]") {
    CityFixture f;
    // (16, 128): block 258 -> c0/c1 from 0x4918[2], c2/c3 from 0x4B18 + 2 (0x6A: c2 10, c3 6); land class from MH.
    f.net.city.c[2] = 0x21;
    f.net.map.mh[32] = 0;
    f.net.map.mh[33] = 0;
    CHECK(price_class(f.c, 16, 128) == (2 * 1 + 2 + 3 * 10 + 6) / 16 + 1);
    // Inside the map the walk equals the construction helper.
    f.net.map.mr[tr::MapLayers::index(20, 10)] |= 0x0C00;
    CHECK(land_price(f.c, 20, 10, 1, 1) == tr::land_price(f.net, 20, 10, 1, 1));
}

TEST_CASE("sector booms 0x85..0x95 add 200 to fixed companies (6.3)", "[sim][city][m7ls]") {
    CityFixture f;
    f.state.share_price.fill(1000);
    f.state.share_price[29] = 0xFFF0;  // 16-bit add wraps
    CHECK(news_event(f.c, f.state, 0x85) == 0x85);
    for (unsigned i = 0; i < kCompanyCount; ++i) {
        const bool boom = i == 1 || i == 12 || i == 22 || i == 32;
        if (i == 29) {
            CHECK(f.state.share_price[i] == static_cast<std::uint16_t>(0xFFF0 + 200));
        } else {
            CHECK(f.state.share_price[i] == (boom ? 1200 : 1000));
        }
    }
    f.state.share_price.fill(1000);
    CHECK(news_event(f.c, f.state, 0x95) == 0x95);
    CHECK(f.state.share_price[6] == 1200);
    CHECK(f.state.share_price[30] == 1200);
    CHECK(f.state.share_price[7] == 1000);
}

TEST_CASE("group-1 random news is blocked by any counter != 0, also -1 (6.5)", "[sim][city][m7ls]") {
    CityFixture f;
    f.state.economy_phase = 0;
    pool(f, 5, 0x43, 0x33, 1);
    pool(f, 6, 0x43, 0x3D, 1);
    f.c.state.news.group[0] = -1;
    CHECK(news_pick(f.c, f.state, 1, 100));  // "done" without a draw
    CHECK(f.trace.empty());
    // G2 at -1 or 0..5 draws; above 5 it fails without a draw.
    f.c.state.news.group[1] = -1;
    (void)news_pick(f.c, f.state, 2, 100);
    CHECK(f.trace.size() == 1);
    f.trace.clear();
    f.c.state.news.group[1] = 6;
    CHECK_FALSE(news_pick(f.c, f.state, 2, 100));
    CHECK(f.trace.empty());
}

TEST_CASE("random news: rr(1, c) never picks the first candidate (6.5)", "[sim][city][m7ls]") {
    for (int round = 0; round < 40; ++round) {
        CityFixture f;
        f.state.economy_phase = 0;
        f.state.sub_tick = static_cast<std::uint16_t>(round);
        pool(f, 3, 0x43, 0x33, 1);  // first candidate
        pool(f, 7, 0x43, 0x3D, 1);
        pool(f, 9, 0x43, 0x42, 1);
        f.c.state.subs.count[10] = 1;  // prerequisite of 0x42
        Rng rep = f.replica();
        (void)rep.random_range(0, 100, f.term());
        const int k = rep.random_range(1, 3, f.term());
        REQUIRE(news_pick(f.c, f.state, 1, 100));
        CHECK((f.c.state.news.pool(3, 2) & 0x3F) == 0);  // record 3 never gets a cooldown
        CHECK((f.c.state.news.pool(k == 1 ? 7 : 9, 2) & 0x3F) == 13);
    }
}

TEST_CASE("events 7 and 10 zero only the day-history train income while they run (6.3)", "[sim][city][m7ls]") {
    CityFixture f;
    set_ce_init(f, 7, 3);
    REQUIRE(news_event(f.c, f.state, 7) == 7);
    f.state.income[0][0][0] = 123'456;
    f.state.income[0][1][0] = 999;
    f.state.income[0][2][0] = 888;
    const std::int32_t cash = f.state.cash;
    news_countdown(f.c, f.state);  // CE 3 -> 2: still running
    CHECK(f.state.income[0][0][0] == 0);
    CHECK(f.state.income[0][1][0] == 999);
    CHECK(f.state.income[0][2][0] == 888);
    CHECK(f.state.cash == cash);
}

TEST_CASE("news 0x40 raises the construction prices and the scenario word by a tenth (6.3)", "[sim][city][m7ls]") {
    CityFixture f;
    f.c.state.building_prices[0] = 480;
    f.c.state.building_prices[4] = -960;
    f.c.state.scenario = 10;
    REQUIRE(news_event(f.c, f.state, 0x40) == 0x40);
    CHECK(f.c.state.building_prices[0] == 528);
    CHECK(f.c.state.building_prices[4] == -1056);  // signed division
    CHECK(f.c.state.scenario == 11);
    CityFixture g;
    g.c.state.scenario = 9;
    REQUIRE(news_event(g.c, g.state, 0x40) == 0x40);
    CHECK(g.c.state.scenario == 9);
}

TEST_CASE("news 3 costs 500,000 and schedules 0x50 (6.3, transport.md 4.7)", "[sim][city][m7ls]") {
    CityFixture f;
    set_a(f, 0x50, 2);
    f.state.cash = 1'000'000;
    REQUIRE(news_event(f.c, f.state, 3) == 3);
    CHECK(f.state.cash == 500'000);
    CHECK(f.c.state.news.ci(0x50) == 2);
}

TEST_CASE("choose_type indexes with j = -1 when rr(0, 7) hits the -32768 sum (1.4)", "[sim][city][m7ls]") {
    // Wien lock-step, nominal clock, 24 June year 2, 09:00: T = 32,714; rand() 5,354 gives 0 + 54 + 32,714 = 32,768,
    // i.e. -32,768 as a 16-bit sum, and rr(0, 7) = -1. The original reads P[n][-1] (row n - 1, entry 7) and T[-1]
    // (DS:0x398F, the high byte of the growth index word).
    CityFixture f;
    f.rng.set_source(TermSource::nominal_clock);
    f.rng.set_session_ticks(3'364'869);
    REQUIRE(f.rng.term(0) == 32714);
    f.rng.set_state(3'063'823'100U);
    f.set_prob(0);
    f.c.tables.set_u8(kDsGrowthProb + 8 * 3 - 1, 7);  // P[2][7] = P[3][-1]
    f.c.state.growth_index = 5;
    Rng rep = f.replica();
    rep.set_source(TermSource::nominal_clock);
    rep.set_session_ticks(3'364'869);
    REQUIRE(rep.random_range(0, 7, 0) == -1);
    REQUIRE(rep.random_range(0, 99, 0) / 10 < 7);
    CHECK(choose_type(f.c, f.state, 3) == 0);  // T[-1] = growth index 5 >> 8
    CHECK(f.trace.size() == 2);
}

TEST_CASE("off-map tower cells address the bytes next to MA: AT records and the MR pointer (1.12)",
          "[sim][city][m7ls]") {
    // Vancouver lock-step (nominal clock, 3 July year 1): growth removed a tower at (19, -1); the original's MA write
    // (1bba:25a0) landed on 5c31:96AF = byte 0x17 (car count) of vehicle slot 50.
    CityFixture f;
    f.net.vehicles[50].model = 0x35;
    f.net.vehicles[50].cars_n = 5;
    f.net.vehicles[50].load = 0x0C;  // (20, -1): bit 3 set reads as "protected"
    CHECK(ma_read(f.net, 19, -1) == 5);
    tower_remove(f.c, 19, -1, 3);
    CHECK(f.net.vehicles[50].cars_n == 0);
    tower_remove(f.c, 20, -1, 3);
    CHECK(f.net.vehicles[50].load == 0x0C);
    // tower_start writes 0x80 | h << 4 the same way: (3, -2) is offset -253 = 5c31:961F, slot 48 byte 0x07.
    ma_write(f.net, 3, -2, 0x90);
    CHECK(f.net.vehicles[48].to_bytes()[7] == 0x90);
    // x = -1 of row 0 reads the MR far pointer's segment byte (E400:0000); the write is skipped.
    CHECK(ma_read(f.net, -1, 0) == 0xE4);
    CHECK(ma_read(f.net, -4, 0) == 0x00);
    ma_write(f.net, -1, 0, 0);
    CHECK(ma_read(f.net, -1, 0) == 0xE4);
}

TEST_CASE("an effect end keeps the mark of an id found in the pool bytes 0x5420..0x545E (6.4)", "[sim][city][m7ls]") {
    // Washington lock-step: news 0x40 (pool record 20, A 0x80, CE 1) fired by the pool; at the next Monday the
    // original's 4d31:04c8 found 0x40 among the first 63 pool bytes and kept CJ bit 7 until the pool cooldown ended.
    CityFixture f;
    set_a(f, 0x40, 0x80);
    set_ce_init(f, 0x40, 1);
    pool(f, 20, 0x0F, 0x40, 1);
    f.c.state.news.cj(0x40) = 3;
    REQUIRE(news_event(f.c, f.state, 0x40) == 0x40);
    f.c.state.news.pool(20, 2) |= 13;
    news_countdown(f.c, f.state);
    CHECK(f.c.state.news.ce(0x40) == 0);
    CHECK(f.c.state.news.cj(0x40) == 0x83);
    CHECK(f.c.state.news.pool(20, 2) == 0x4C);
    // Outside the scanned bytes (record 21 starts at 0x545F) the effect end clears the mark.
    CityFixture g;
    set_a(g, 0x40, 0x80);
    set_ce_init(g, 0x40, 1);
    pool(g, 21, 0x0F, 0x40, 1);
    REQUIRE(news_event(g.c, g.state, 0x40) == 0x40);
    news_countdown(g.c, g.state);
    CHECK(g.c.state.news.cj(0x40) == 0);
    // The scan compares raw bytes: a mask byte equal to the id keeps the mark too.
    CityFixture h;
    set_ce_init(h, 0x0B, 1);
    pool(h, 2, 0x0B, 0x33, 1);
    REQUIRE(news_event(h.c, h.state, 0x0B) == 0x0B);
    news_countdown(h.c, h.state);
    CHECK((h.c.state.news.cj(0x0B) & 0x80) != 0);
}

TEST_CASE("group-0 pool cooldowns count down without a group counter (6.4)", "[sim][city][m7ls]") {
    CityFixture f;
    pool(f, 4, 0x43, 0x33, 0);
    f.c.state.news.pool(4, 2) = 1;  // group 0, cooldown 1
    f.c.state.news.cj(0x33) = 0x80;
    f.c.state.news.group = {2, 2, 2};
    news_countdown(f.c, f.state);
    CHECK((f.c.state.news.pool(4, 2) & 0x3F) == 0);
    CHECK(f.c.state.news.group == std::array<std::int8_t, 3>{2, 2, 2});
    CHECK((f.c.state.news.cj(0x33) & 0x80) == 0);
}

TEST_CASE("factory production reads the factory sprite at its ground level L0 (1.8)", "[sim][city][m7ls]") {
    CityFixture f;
    // Type 5 with the small factory at level 2 and nothing at 3; the factory's cell and its corner cells sit at
    // level 2.
    f.net.map.db[5 * 16 + 2] = 0x38;
    f.net.map.db[5 * 16 + 3] = 0x00;
    f.type(60, 60, 5);
    constexpr std::array<std::pair<int, int>, 4> kCorners{{{60, 59}, {60, 60}, {61, 60}, {60, 61}}};
    for (const auto& [cx, cy] : kCorners) {
        f.net.map.mh[tr::MapLayers::index(cx, cy)] = 8;
    }
    REQUIRE(f.c.state.subs.alloc(0, 60, 60) == 0);
    f.c.state.factory_phase = 15;
    const std::int32_t cash = f.state.cash;
    factory_production(f.c, f.state);
    CHECK(f.state.cash == cash - 2);  // the small factory ran (expense 2) though nothing was placed
    CHECK(f.state.expense[2][0][0] == 2);
}

TEST_CASE("subsidiary market list: draws of 5388:1002 (3.5)", "[sim][city][m7ls]") {
    CityFixture f;
    f.state.hour = 3;
    // A business building (0xE8, category 8) at (40, 40) and one already owned at (41, 40).
    f.net.map.db[5 * 16 + 3] = 0xE8;
    f.type(40, 40, 5);
    f.type(41, 40, 5);
    f.net.city.size_class = 2;
    f.state.economy_index = 100;
    REQUIRE(f.c.state.subs.alloc(8, 41, 40) == 0);
    Rng rep = f.replica();
    const unsigned entries = subsidiary_market_list(f.c, f.state);
    // Expected: origin x, origin y, then per cell rr(0, 60) and for a listed cell rr(45, 145); then 1,856 rr(0, 20).
    std::vector<RngDraw> want;
    const auto draw = [&](int lo, int hi) {
        const auto r = rep.random_range(static_cast<std::int16_t>(lo), static_cast<std::int16_t>(hi), f.term());
        want.push_back({.lo = static_cast<std::int16_t>(lo), .hi = static_cast<std::int16_t>(hi), .result = r});
        return static_cast<int>(r);
    };
    const int ox = draw(0, 127);
    const int oy = draw(0, 127);
    unsigned listed = 0;
    for (int a = 0; a < 16; ++a) {
        for (int b = 0; b < 16; ++b) {
            for (int k = 0; k < 8; ++k) {
                for (int mm = 0; mm < 8; ++mm) {
                    const int x = (ox + a + 16 * k) % 128;
                    const int y = (oy + b + 16 * mm) % 128;
                    if (draw(0, 60) > 1 && x == 40 && y == 40) {
                        (void)draw(45, 145);
                        ++listed;
                    }
                }
            }
        }
    }
    for (int i = 0; i < 1856; ++i) {
        (void)draw(0, 20);
    }
    CHECK(entries == listed);
    CHECK(f.trace == want);
    CHECK(f.trace.size() == 2 + 16384 + listed + 1856);
}

namespace {

// Records the order of the new-game hooks and the state each one sees.
class OrderWorld final : public World {
public:
    std::vector<std::string> calls;
    std::uint16_t weekday_at_prices = 99;
    std::uint16_t held_at_shares = 0;
    std::uint16_t hour_at_list = 99;
    void on_new_game_list(GameState& s) override {
        calls.emplace_back("list");
        hour_at_list = s.hour;
    }
    void on_new_game_prices(GameState& s) override {
        calls.emplace_back("prices");
        weekday_at_prices = s.weekday;
    }
    void on_new_game_shares(GameState& s) override {
        calls.emplace_back("shares");
        held_at_shares = s.shares_held[0];
    }
    void subsidiary_month_results(std::vector<SubsidiaryMonth>& out) override {
        calls.emplace_back("month");
        out.clear();
    }
};

}  // namespace

TEST_CASE("new game order: list, date reset keeping the weekday, prices, daily, held shares, volume", "[sim][m7ls]") {
    GameState s;
    s.year = 3;
    s.month = 6;
    s.day = 7;
    s.hour = 3;  // the loader's clock (next full hour)
    s.weekday = 4;
    s.shares_held[0] = 1234;  // the map's own holding
    s.share_price[0] = 2000;
    OrderWorld w;
    Events ev;
    economy::start_new_game(s, w, ev, {.stammkapital = 400, .scenario = 2});
    CHECK(w.calls == std::vector<std::string>{"list", "prices", "month", "shares"});
    CHECK(w.hour_at_list == 3);
    CHECK(w.weekday_at_prices == 4);
    CHECK(s.weekday == 4);
    CHECK(s.month == 4);
    CHECK(s.day == 1);
    CHECK(s.year == 1);
    CHECK(s.shares == 1234 * 2000);   // the valuation used the map's holding
    CHECK(w.held_at_shares == 5500);  // scenario 2, set after the daily run
    CHECK(s.shares_held[0] == 5500);
    CHECK(s.tax_due == s.liabilities[fiscal_column(4)] - s.loans);
}

TEST_CASE("land class sum skips neighbours outside 0..127 (1.9)", "[sim][city][m7ls]") {
    CityFixture f;
    f.c.tables.set_u8(kDsSpriteKind + 0x36, static_cast<std::uint8_t>(-16));  // soil: +5 per level 0..2
    // Column 127: x - 1..127 only (2 columns x 5 rows x 3 levels x 5); x = 128 would alias to the next row's x = 0.
    CHECK(landclass_sum(f.c, 127, 50) == 2 * 5 * 3 * 5);
    // Row 0: rows 0..2 only.
    CHECK(landclass_sum(f.c, 50, 0) == 3 * 3 * 3 * 5);
}
