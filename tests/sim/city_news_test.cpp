// News events (city-and-market.md 6): variants, disabled ids, the used mark, phase and A-IV price ops, effects,
// weekly countdowns, the random-news pool with its quirks, calendar news and the reset on load.
#include <catch2/catch_test_macros.hpp>

#include "city_test_util.hpp"
#include "oa4/sim/city/news.hpp"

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

TEST_CASE("news variants: one draw rr(0, 10) for paired ids, none for 0x48/0x59", "[sim][city][news]") {
    CityFixture f;
    Rng rep = f.replica();
    const int r = rep.random_range(0, 10, f.term());
    CHECK(news_variant(f.c, f.state, 0x18) == (r >= 8 ? 0x12U : 0x18U));
    CHECK(f.trace.size() == 1);
    f.trace.clear();
    CHECK(news_variant(f.c, f.state, 0x48) == 0x48);
    f.c.state.subs.count[2] = 5;
    CHECK(news_variant(f.c, f.state, 0x48) == 0x59);
    CHECK(news_variant(f.c, f.state, 0x05) == 0x05);
    CHECK(f.trace.empty());
    f.c.state.news.june_year = 7;
    (void)news_variant(f.c, f.state, 0x4C);
    CHECK(f.c.state.news.june_year == 0);
}

TEST_CASE("news_event: disabled ids, scenario 5, the used mark (except news 8)", "[sim][city][news]") {
    CityFixture f;
    CHECK(news_disabled(0x4A));
    CHECK_FALSE(news_disabled(0x4C));
    CHECK(news_event(f.c, f.state, 0x4B) == 0);
    f.c.state.scenario = 5;
    CHECK(news_event(f.c, f.state, 0x22) == 0);
    f.c.state.scenario = 1;
    set_a(f, 0x20, 0x40 | 3);  // one-shot
    set_a(f, 0x12, 4);
    CHECK(news_event(f.c, f.state, 0x20) == 0x20);
    CHECK(f.state.flag_bank_closed);
    CHECK(f.c.state.news.ci(0x12) == 4);  // sched 0x12 = A[0x12] & 0x1F
    CHECK((f.c.state.news.cj(0x20) & 0x80) != 0);
    CHECK(news_event(f.c, f.state, 0x20) == 0);  // used
    set_a(f, 8, 0x40);
    CHECK(news_event(f.c, f.state, 8) == 8);
    CHECK(news_event(f.c, f.state, 8) == 8);  // news 8 ignores the mark
    CHECK(f.trace.empty());
}

TEST_CASE("news_event: phase op, then the A-IV price op with the new phase (16-bit)", "[sim][city][news]") {
    CityFixture f;
    f.c.state.news.cj(0x3F) = 0x20 | 4;  // phase +2, price op 0x20
    f.state.economy_phase = 1;
    f.state.share_price[0] = 2000;
    f.state.share_price[7] = 50;
    CHECK(news_event(f.c, f.state, 0x3F) == 0x3F);
    CHECK(f.state.economy_phase == 3);
    // 2000 x 47 = 94,000 -> 28,464 / 50 = 569, then all prices +100 (effect of 0x3F)
    CHECK(f.state.share_price[0] == 669);
    CHECK(f.state.share_price[7] == 150);
    f.c.state.news.cj(0x38) = 2;  // phase -> 5
    CHECK(news_event(f.c, f.state, 0x38) == 0x38);
    CHECK(f.state.economy_phase == 1);  // the effect sets phase 1 and price 2000 after the op
    CHECK(f.state.share_price[0] == 2000);
    f.c.state.news.cj(0x49) = 0x40 | 3;  // phase -2 (clamped 0), price x 21 / 20
    f.state.share_price[0] = 4000;
    CHECK(news_event(f.c, f.state, 0x30) != 0);  // variant 0x30 / 0x49 (one draw)
}

TEST_CASE("news effects: cash (plain adds), follow-ups, prices, flags", "[sim][city][news]") {
    CityFixture f;
    f.state.cash = 100;
    set_a(f, 0x51, 2);
    CHECK(news_event(f.c, f.state, 4) == 4);
    CHECK(f.state.cash == 100 - 500'000);  // no saturation, may go negative
    CHECK(f.c.state.news.ci(0x51) == 2);
    f.c.state.news.ci(0x51) = 9;  // a running countdown is not replaced
    f.c.state.news.cj(4) = 0;
    (void)news_event(f.c, f.state, 4);
    CHECK(f.c.state.news.ci(0x51) == 9);
    (void)news_event(f.c, f.state, 0x0D);
    CHECK(f.c.state.news.flag[0x253E - 0x253D] == 1);
    f.state.year = 5;
    (void)news_event(f.c, f.state, 0x27);
    CHECK(f.c.state.news.june_year == 6);
    f.c.state.building_prices[0] = 1000;
    (void)news_event(f.c, f.state, 0x40);
    CHECK(f.c.state.building_prices[0] == 1100);
    f.state.share_price[23] = 999;
    f.c.state.news.cj(0x49) = 0;
    (void)news_event(f.c, f.state, 0x41);
    CHECK(f.state.flag_loan_surcharge);
}

TEST_CASE("weekly countdown: CI fires, CE runs and ends (flag and mark cleared)", "[sim][city][news]") {
    CityFixture f;
    set_ce_init(f, 0x0B, 2);
    f.c.state.news.ci(0x0B) = 1;
    news_countdown(f.c, f.state);
    // Fired in this pass: CE = 2, then decremented once in the same pass.
    CHECK(f.c.state.news.ce(0x0B) == 1);
    CHECK(f.c.state.news.flag[0] == 1);
    CHECK((f.c.state.news.cj(0x0B) & 0x80) != 0);
    news_countdown(f.c, f.state);
    CHECK(f.c.state.news.ce(0x0B) == 0);
    CHECK(f.c.state.news.flag[0] == 0);
    CHECK((f.c.state.news.cj(0x0B) & 0x80) == 0);
    // 0x41 (loan surcharge) has no end handler for its flag.
    set_ce_init(f, 0x41, 1);
    (void)news_event(f.c, f.state, 0x41);
    news_countdown(f.c, f.state);
    CHECK(f.state.flag_loan_surcharge);
    // Events 7 / 10 clear today's train income while they run.
    set_ce_init(f, 7, 3);
    (void)news_event(f.c, f.state, 7);
    f.state.income[0][0][0] = 1234;
    news_countdown(f.c, f.state);
    CHECK(f.state.income[0][0][0] == 0);
}

TEST_CASE("effect end keeps the portrait flags and 0x2546 (4d31:04c8, lock-step #55)", "[sim][city][news]") {
    CityFixture f;
    // Ids whose flag 4d31:04c8 does not clear: they stay set until the next load (news_reset).
    for (const unsigned n : {0x19U, 0x21U, 0x2BU, 0x3DU, 0x71U, 0x72U}) {
        set_ce_init(f, n, 1);
        REQUIRE(news_event(f.c, f.state, n) == n);
    }
    news_countdown(f.c, f.state);
    for (const std::uint32_t ds : {0x2556U, 0x2557U, 0x2558U, 0x2559U, 0x2546U}) {
        CHECK(f.c.state.news.flag[ds - 0x253D] == 1);
    }
    CHECK(news_portrait_flags(f.c) == 0xFU);
    // The ids with an end handler still clear theirs.
    set_ce_init(f, 0x5D, 1);
    (void)news_event(f.c, f.state, 0x5D);
    CHECK(f.c.state.news.flag[0x2552 - 0x253D] == 1);
    news_countdown(f.c, f.state);
    CHECK(f.c.state.news.flag[0x2552 - 0x253D] == 0);
    news_reset(f.c, f.state);
    CHECK(news_portrait_flags(f.c) == 0U);
}

TEST_CASE("news 7 / 10 clear today's train income at once (4d31:045e from news_event)", "[sim][city][news]") {
    CityFixture f;
    for (const unsigned n : {7U, 10U}) {
        f.state.income[0][0][0] = 403;  // the train income booked so far today
        f.state.income[0][0][1] = 2'000;
        REQUIRE(news_event(f.c, f.state, n) == n);
        CHECK(f.state.income[0][0][0] == 0);
        CHECK(f.state.income[0][0][1] == 2'000);
    }
    f.state.income[0][0][0] = 403;
    (void)news_event(f.c, f.state, 3);
    CHECK(f.state.income[0][0][0] == 403);
}

TEST_CASE("October news 0x63 on the first Tuesday at 8:00 when 0x2546 is set (1177:1a25)", "[sim][city][news]") {
    CityFixture f;
    f.c.state.news.flag[0x2546 - 0x253D] = 1;
    f.state.month = 10;
    f.state.hour = 8;
    f.state.day = 3;
    f.state.weekday = 0;  // Monday
    news_hourly(f.c, f.state);
    CHECK(f.c.events.empty());
    f.state.day = 4;
    f.state.weekday = 1;  // Tuesday
    news_hourly(f.c, f.state);
    REQUIRE(f.c.events.size() == 1);
    CHECK(f.c.events[0].a == 0x63);
    f.c.events.clear();
    f.state.day = 8;  // the second Tuesday
    news_hourly(f.c, f.state);
    CHECK(f.c.events.empty());
}

// Issue #173 (ui.md 3.4, sim_hourly 1177:19b1): the secretary's Christmas / New Year greeting follows news 0x37 / 0x73
// at 8:00 on 25 December / 1 January, every year, and only then; it comes even when the news itself is cancelled.
TEST_CASE("Christmas and New Year greetings: 8:00 on 25 December and 1 January, after the news", "[sim][city][news]") {
    const auto greetings = [](const Events& ev) {
        std::vector<std::int32_t> out;
        for (const Event& e : ev) {
            if (e.kind == EventKind::holiday_greeting) {
                out.push_back(e.a);
            }
        }
        return out;
    };
    CityFixture f;
    f.state.year = 3;
    struct When {
        std::uint16_t month, day, hour;
        std::int32_t greeting;  // 0 = none
    };
    for (const When w : {When{12, 25, 8, 2}, When{1, 1, 8, 3}, When{12, 25, 7, 0}, When{12, 25, 9, 0},
                         When{12, 24, 8, 0}, When{12, 26, 8, 0}, When{12, 31, 8, 0}, When{1, 1, 7, 0}, When{1, 1, 9, 0},
                         When{1, 2, 8, 0}, When{2, 1, 8, 0}, When{11, 25, 8, 0}}) {
        CAPTURE(w.month, w.day, w.hour);
        f.c.events.clear();
        f.state.month = w.month;
        f.state.day = w.day;
        f.state.hour = w.hour;
        news_hourly(f.c, f.state);
        const std::vector<std::int32_t> g = greetings(f.c.events);
        if (w.greeting == 0) {
            CHECK(g.empty());
            continue;
        }
        REQUIRE(g == std::vector<std::int32_t>{w.greeting});
        // The news first (its picture show), then the greeting: 1177:19d7 / 1177:1aab before 403b:04d6.
        REQUIRE(f.c.events.size() >= 2);
        CHECK(f.c.events[f.c.events.size() - 2].kind == EventKind::news);
        CHECK(f.c.events[f.c.events.size() - 2].a == (w.greeting == 2 ? 0x37 : 0x73));
        CHECK(f.c.events.back().kind == EventKind::holiday_greeting);
    }
    // The next year again: the trigger is the date, not a once-only mark.
    f.c.events.clear();
    f.state.year = 4;
    f.state.month = 12;
    f.state.day = 25;
    f.state.hour = 8;
    news_hourly(f.c, f.state);
    CHECK(greetings(f.c.events) == std::vector<std::int32_t>{2});
    // A used one-shot news 0x37 is cancelled; the greeting still comes, with the portrait flags of that moment.
    f.c.events.clear();
    set_a(f, 0x37, 0x40);
    f.c.state.news.cj(0x37) = 0x80;
    f.c.state.news.flag[0x2556 - 0x253D] = 1;
    news_hourly(f.c, f.state);
    REQUIRE(f.c.events.size() == 1);
    CHECK(f.c.events[0].kind == EventKind::holiday_greeting);
    CHECK(f.c.events[0].b == static_cast<std::int32_t>(news_portrait_flags(f.c)));
    CHECK(f.c.events[0].b != 0);
}

TEST_CASE("pool cooldowns: group counter and the event's mark", "[sim][city][news]") {
    CityFixture f;
    pool(f, 4, 0xFF, 0x33, 2);
    f.c.state.news.pool(4, 2) |= 1;
    f.c.state.news.group[1] = 3;
    f.c.state.news.cj(0x33) = 0x80;
    news_countdown(f.c, f.state);
    CHECK((f.c.state.news.pool(4, 2) & 0x3F) == 0);
    CHECK(f.c.state.news.group[1] == 2);
    CHECK((f.c.state.news.cj(0x33) & 0x80) == 0);
}

TEST_CASE("random news pick: candidates, terminator quirk, sign-extended mask", "[sim][city][news]") {
    CityFixture f;
    f.state.economy_phase = 0;
    f.state.season = 0;
    CHECK(news_mask(f.state) == 0x43);
    pool(f, 0, 0xFF, 1, 1);
    pool(f, 5, 0x43, 0x33, 1);
    pool(f, 6, 0x41, 0x2B, 1);  // only phase bit 0 of the phase bits: never matches (quirk c)
    // One candidate (record 0 is used by its group too: two candidates 0 and 5).
    REQUIRE(news_pick(f.c, f.state, 1, 100));
    // Two candidates: rr(1, 2) = 1 -> list[1] = record 5.
    CHECK(f.trace.size() == 2);
    CHECK(f.c.state.news.flag[0x2545 - 0x253D] == 1);
    CHECK((f.c.state.news.pool(5, 2) & 0x3F) == 13);
    CHECK(f.c.state.news.group[0] == 1);
    CHECK(news_pick(f.c, f.state, 1, 100));  // group 1 blocked (counter != 0): no draw, reports "done"
    CHECK(f.trace.size() == 2);

    // Exactly one candidate: list[1] is the terminator 0, so pool record 0 (event 1) fires (quirk b).
    CityFixture g;
    g.state.cash = 1'000'000;
    pool(g, 0, 0x00, 1, 0);
    pool(g, 5, 0x43, 0x33, 3);
    REQUIRE(news_pick(g.c, g.state, 3, 100));
    CHECK(g.trace.size() == 1);  // c < 2: no second draw
    CHECK(g.state.cash == 500'000);
    CHECK((g.c.state.news.pool(0, 2) & 0x3F) == 52);
    CHECK(g.c.state.news.flag[0x2545 - 0x253D] == 0);

    // Summer: the mask byte 0x83 is sign-extended to 0xFF83 and no record matches (quirk a).
    CityFixture h;
    h.state.season = 1;
    pool(h, 5, 0xFF, 0x33, 1);
    CHECK_FALSE(news_pick(h.c, h.state, 1, 100));
    CHECK(h.trace.size() == 1);
}

TEST_CASE("random news: wealth levels and the phase > 3 rule", "[sim][city][news]") {
    CityFixture f;
    f.state.economy_phase = 4;
    f.state.cash = 200'000'000;
    f.state.flag_loan_surcharge = true;
    news_random(f.c, f.state);
    CHECK_FALSE(f.state.flag_loan_surcharge);
    // cash > 100 million and no category-9 subsidiary: news 0x47 (after the pickers' draws)
    bool fired = false;
    for (const Event& e : f.c.events) {
        fired = fired || (e.kind == EventKind::news && e.a == 0x47);
    }
    CHECK(fired);
    CHECK(f.trace.size() >= 1);
}

TEST_CASE("calendar news and the reset on load", "[sim][city][news]") {
    CityFixture f;
    f.state.month = 12;
    f.state.day = 25;
    f.state.hour = 8;
    news_hourly(f.c, f.state);
    REQUIRE(f.c.events.size() == 2);
    CHECK(f.c.events[0].a == 0x37);
    CHECK(f.c.events[1].kind == EventKind::holiday_greeting);
    f.state.month = 1;
    f.state.day = 1;
    f.c.state.news.group = {1, 2, 3};
    news_hourly(f.c, f.state);
    CHECK(f.c.events.back().kind == EventKind::holiday_greeting);
    CHECK(f.c.state.news.group == std::array<std::int8_t, 3>{0, 0, 0});
    f.c.events.clear();
    f.state.month = 6;
    f.state.year = 3;
    f.c.state.news.june_year = 3;
    f.c.state.news.flag[0x2546 - 0x253D] = 1;
    news_new_month(f.c, f.state);
    REQUIRE(f.c.events.size() == 2);
    CHECK(f.c.events[0].a == 0x64);
    CHECK((f.c.events[1].a == 0x28 || f.c.events[1].a == 0x4C));
    f.state.month = 12;
    news_new_month(f.c, f.state);
    CHECK(f.c.events.back().a == 6);

    f.c.state.news.ci(5) = 3;
    f.c.state.news.cj(5) = 0x85;
    f.c.state.news.pool(2, 2) = 0x45;
    f.state.flag_bank_closed = true;
    news_reset(f.c, f.state);
    CHECK(f.c.state.news.ci(5) == 0);
    CHECK(f.c.state.news.cj(5) == 0x05);
    CHECK(f.c.state.news.pool(2, 2) == 0x40);
    CHECK_FALSE(f.state.flag_bank_closed);
    CHECK(f.state.economy_phase == 1);
    CHECK(f.state.share_price[0] == 500);
}
