// Subsidiary trading of the Filialen window (city-and-market.md 3.5, ui.md 13). The oracle cases reproduce runs of the
// original's 5388:167a / 5388:18ce in Unicorn on the Como new game (economy index 131, phase 1, the category bytes of
// DS:0x3E02): the same inputs on the synthetic fixture must give the same bookings, refusals and table changes.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "city_test_util.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/subsidiaries.hpp"
#include "oa4/sim/city/trading.hpp"
#include "oa4/sim/commands/execute.hpp"

using namespace oa4::sim;
using namespace oa4::sim::city;
using oa4::sim::test::CityFixture;
namespace tr = oa4::sim::transport;

namespace {

// DS:0x3E02..0x3E2B of the German CD EXE (value byte, margin percent per category).
constexpr std::array<std::uint8_t, 42> kCategoryBytes{100, 10, 160, 36, 253, 34, 250, 33, 50,  27, 20,  24, 30,  24,
                                                      42,  19, 30,  21, 255, 33, 175, 28, 254, 34, 238, 11, 239, 12,
                                                      240, 38, 60,  36, 50,  10, 60,  10, 25,  38, 27,  41, 40,  42};

void como(CityFixture& f) {
    for (std::uint32_t i = 0; i < kCategoryBytes.size(); ++i) {
        f.c.tables.set_u8(kDsCategoryValue + i, kCategoryBytes[i]);
    }
    f.state.economy_index = 131;
    f.state.economy_phase = 1;
    f.state.cash = 12'539'156;
}

// Owned subsidiaries of category c with the given counters (cells along row 60).
void own(CityFixture& f, unsigned c, std::initializer_list<std::uint16_t> counters) {
    for (const std::uint16_t n : counters) {
        const int at = f.c.state.subs.alloc(c, static_cast<std::uint8_t>(10 + f.c.state.subs.total()), 60);
        REQUIRE(at >= 0);
        f.c.state.subs.counter[static_cast<std::size_t>(at)] = n;
    }
}

std::size_t draws(const CityFixture& f) {
    return f.trace.size();
}

}  // namespace

TEST_CASE("Filialen buy: oracle case Como, hotel offer 0 (5388:167a)", "[sim][city][subsidiary][oracle]") {
    CityFixture f;
    como(f);
    SubsidiaryMarket& m = f.c.state.offers;
    m.count[4] = 3;
    m.offers[4][0] = {.counter = 76, .last = 22718, .x = 105, .y = 50, .rating = 13};
    m.offers[4][1] = {.counter = 76, .last = 17192, .x = 106, .y = 41, .rating = 2};
    m.offers[4][2] = {.counter = 99, .last = -16459, .x = 107, .y = 54, .rating = 11};

    // Figures of the row: value 14,395 (phase-adjusted) -> 3,598 and commission 179 (x 100 in the window).
    const OfferFigures fig = offer_figures(f.c, f.state, TradeList::market, 4, 0);
    CHECK(fig.value == 3598);
    CHECK(fig.commission == 179);
    CHECK(fig.turnover == 19);
    CHECK(fig.growth == 999);  // 7600 % (the divisor is 1) is above 999

    // The check is against (value + commission) x 100 = 377,700; the oracle refuses 377,699 with (0x1F, 0x0C).
    f.state.cash = 377'699;
    const std::size_t d0 = draws(f);
    SubsidiaryDeal no = buy_subsidiary(f.c, f.state, 4, 0);
    CHECK(no.outcome == TradeOutcome::no_cash);
    CHECK(trade_message(no.outcome).a == 0x1F);
    CHECK(trade_message(no.outcome).b == 0x0C);
    CHECK(draws(f) == d0);
    CHECK(m.count[4] == 3);

    // 377,700: cash -> 17,900 (value x 100 paid), fees +17,900, subsidiary expense +341,900, one rr(0, 20) draw.
    f.state.cash = 377'700;
    const SubsidiaryDeal ok = buy_subsidiary(f.c, f.state, 4, 0);
    REQUIRE(ok.outcome == TradeOutcome::ok);
    CHECK(f.state.cash == 17'900);
    CHECK(f.state.expense_fees == 17'900);
    CHECK(f.state.expense[2][0][0] == 341'900);
    CHECK(f.state.expense[2][1][0] == 341'900);
    CHECK(f.state.expense[2][2][0] == 341'900);
    CHECK(ok.amount == 359'800);
    REQUIRE(draws(f) == d0 + 1);
    CHECK(f.trace.back().lo == 0);
    CHECK(f.trace.back().hi == 20);
    // The new entry carries the offer's counters, cell and rating byte; the offer is gone.
    const auto i = static_cast<std::size_t>(ok.index);
    CHECK(f.c.state.subs.count[4] == 1);
    CHECK(f.c.state.subs.x[i] == 105);
    CHECK(f.c.state.subs.y[i] == 50);
    CHECK(f.c.state.subs.counter[i] == 76);
    CHECK(static_cast<std::int16_t>(f.c.state.subs.last[i]) == 22718);
    CHECK(m.owned_rating[i] == 13);
    CHECK(m.count[4] == 2);
    CHECK(m.offers[4][0].last == 17192);
    CHECK(m.offers[4][1].last == -16459);
}

TEST_CASE("Filialen buy: refused rows, empty offers, a tower's MA bit, a full table", "[sim][city][subsidiary]") {
    CityFixture f;
    como(f);
    CHECK(buy_subsidiary(f.c, f.state, 11, 0).outcome == TradeOutcome::category_refused);
    CHECK(buy_subsidiary(f.c, f.state, 20, 0).outcome == TradeOutcome::category_refused);
    CHECK(buy_subsidiary(f.c, f.state, 4, 0).outcome == TradeOutcome::no_entry);
    // A counter of 0 is written back as 1 before the cash check (5388:13d2), even when the buy is refused.
    SubsidiaryMarket& m = f.c.state.offers;
    m.count[19] = 1;
    m.offers[19][0] = {.counter = 0, .last = 5, .x = 30, .y = 31, .rating = 7};
    f.state.cash = 0;
    CHECK(buy_subsidiary(f.c, f.state, 19, 0).outcome == TradeOutcome::no_cash);
    CHECK(m.offers[19][0].counter == 1);
    f.state.cash = 100'000'000;
    REQUIRE(buy_subsidiary(f.c, f.state, 19, 0).outcome == TradeOutcome::ok);
    CHECK((f.net.map.ma[tr::MapLayers::index(30, 31)] & 0x08U) != 0);
    // 512 subsidiaries: (0x1F, 0x0F).
    f.c.state.subs.count[0] = 512;
    m.count[4] = 1;
    m.offers[4][0] = {.counter = 10, .last = 1, .x = 1, .y = 2, .rating = 0};
    const SubsidiaryDeal full = buy_subsidiary(f.c, f.state, 4, 0);
    CHECK(full.outcome == TradeOutcome::table_full);
    CHECK(trade_message(full.outcome).b == 0x0F);
}

TEST_CASE("Filialen sell: oracle cases Como (5388:18ce)", "[sim][city][subsidiary][oracle]") {
    CityFixture f;
    como(f);
    own(f, 4, {120, 136, 105});
    own(f, 7, {476, 454});
    // Hotel 2 (counter 105): sales gains +366,000, fees +18,300, cash +347,700, DS:0x15FC 0 -> 1, no draw.
    const std::size_t d0 = draws(f);
    const SubsidiaryDeal s1 = sell_subsidiary(f.c, f.state, 4, 2);
    REQUIRE(s1.outcome == TradeOutcome::ok);
    CHECK(f.state.cash == 12'539'156 + 347'700);
    CHECK(f.state.sales_gain == 366'000);
    CHECK(f.state.expense_fees == 18'300);
    CHECK(f.state.subsidiary_sales == 1);
    CHECK(draws(f) == d0);
    CHECK(f.c.state.subs.count[4] == 2);
    // Store 1 (counter 454): +383,300 gains, +19,100 fees, cash +364,200.
    f.state.sales_gain = 0;
    f.state.expense_fees = 0;
    f.state.cash = 12'539'156;
    REQUIRE(sell_subsidiary(f.c, f.state, 7, 1).outcome == TradeOutcome::ok);
    CHECK(f.state.sales_gain == 383'300);
    CHECK(f.state.expense_fees == 19'100);
    CHECK(f.state.cash == 12'539'156 + 364'200);
}

TEST_CASE("Filialen sell: sales limit, construction quirk, none owned", "[sim][city][subsidiary][oracle]") {
    CityFixture f;
    como(f);
    CHECK(sell_subsidiary(f.c, f.state, 0, 0).outcome == TradeOutcome::none_owned);
    own(f, 4, {120, 136});
    own(f, 7, {476, 454});
    CHECK(sell_subsidiary(f.c, f.state, 4, 2).outcome == TradeOutcome::no_entry);
    // Index 131: 131 / 3 + 10 = 53 sales; 54 refuses with (0x23, 0x13), 53 sells and counts 54.
    f.state.subsidiary_sales = 54;
    const SubsidiaryDeal limit = sell_subsidiary(f.c, f.state, 7, 1);
    CHECK(limit.outcome == TradeOutcome::sales_limit);
    CHECK(trade_message(limit.outcome).a == 0x23);
    CHECK(trade_message(limit.outcome).b == 0x13);
    f.state.subsidiary_sales = 53;
    REQUIRE(sell_subsidiary(f.c, f.state, 7, 1).outcome == TradeOutcome::ok);
    CHECK(f.state.subsidiary_sales == 54);
}

TEST_CASE("Filialen sell: the construction check reads table entry k (quirk)", "[sim][city][subsidiary][oracle]") {
    CityFixture f;
    como(f);
    own(f, 4, {120, 136});
    own(f, 7, {476, 454});
    // Quirk (oracle): the construction check reads table entry k, not first(c) + k. Entry 1 is a hotel; MA 0x12
    // (built 2, target 1) at its cell refuses selling store 1 with (0x23, 0xCE), 0x22 lets it pass.
    auto& ma = f.net.map.ma[tr::MapLayers::index(f.c.state.subs.x[1], f.c.state.subs.y[1])];
    ma = 0x12;
    const SubsidiaryDeal building = sell_subsidiary(f.c, f.state, 7, 1);
    CHECK(building.outcome == TradeOutcome::under_construction);
    CHECK(trade_message(building.outcome).b == 0xCE);
    ma = 0x22;
    CHECK(sell_subsidiary(f.c, f.state, 7, 1).outcome == TradeOutcome::ok);
}

TEST_CASE("Filialen list figures: owned rows (oracle render of 5388:06ca)", "[sim][city][subsidiary][oracle]") {
    CityFixture f;
    como(f);
    own(f, 4, {120, 2500, static_cast<std::uint16_t>(-5)});
    f.c.state.subs.last[0] = 100;
    f.c.state.subs.last[2] = 300;
    // Window: 30,000 / 8,000 / 120 %; 625,000 / 168,700 / 144 (16-bit product, cut to 3 cells); 0 / -200 / 0 %.
    const OfferFigures a = offer_figures(f.c, f.state, TradeList::owned, 4, 0);
    CHECK(a.turnover * 100 == 3000);
    CHECK(a.profit * 10 == 800);
    CHECK(a.growth == 120);
    const OfferFigures b = offer_figures(f.c, f.state, TradeList::owned, 4, 1);
    CHECK(b.turnover == 625);
    CHECK(b.profit * 10 == 16870);
    CHECK(b.growth == -12144);
    const OfferFigures c = offer_figures(f.c, f.state, TradeList::owned, 4, 2);
    CHECK(c.turnover == 0);
    CHECK(c.profit * 10 == -20);
    CHECK(c.growth == 0);
}

TEST_CASE("market list: every listed offer is stored", "[sim][city][subsidiary]") {
    CityFixture f;
    como(f);
    const unsigned n = subsidiary_market_list(f.c, f.state);
    unsigned stored = 0;
    for (unsigned c = 0; c < kCategories; ++c) {
        stored += f.c.state.offers.count[c];
        CHECK(f.c.state.offers.count[c] <= kMarketOffers);
    }
    CHECK(stored == n);
}

// Issue #160: the own message text buffer 6a1a:5D5A holds 60 bytes; the tool area word 6a1a:5D96 and the subsidiary x
// table 6a1a:5D98 follow. The Moskau case: the German start greeting (76 bytes, ending in "PRESSE GELESEN ?") moves
// the two factories from x 86 / 118 to 69 / 83 ('E', 'S'), in memory and so in the next save.
TEST_CASE("message buffer: a long text overwrites the tool area and the subsidiary x (issue 160)",
          "[sim][city][subsidiary][quirk]") {
    const std::string greeting = std::string(60, 'X') + "PRESSE GELESEN ?";
    REQUIRE(greeting.size() == 76);
    const auto factories = [](CityFixture& f) {
        REQUIRE(f.c.state.subs.alloc(0, 86, 103) == 0);
        REQUIRE(f.c.state.subs.alloc(0, 118, 48) == 1);
        f.c.state.subs.x[15] = 77;  // an unused entry past the closing zero
    };

    SECTION("vanilla: the original's bytes") {
        CityFixture f;
        factories(f);
        CHECK(write_message_buffer(f.c, greeting, RuleOptions{}) == 17);  // 16 bytes + the zero
        CHECK(f.c.state.tool_area_h == static_cast<std::int16_t>('P' | ('R' << 8)));
        CHECK(f.c.state.subs.x[0] == 69);
        CHECK(f.c.state.subs.x[1] == 83);
        CHECK(f.c.state.subs.x[2] == 'S');
        CHECK(f.c.state.subs.x[13] == '?');
        CHECK(f.c.state.subs.x[14] == 0);
        CHECK(f.c.state.subs.x[15] == 77);
        CHECK(f.c.state.subs.y[0] == 103);  // the y table lies elsewhere
        CHECK(f.c.state.subs.y[1] == 48);
    }
    SECTION("fix.ui.message_overflow keeps the table") {
        CityFixture f;
        factories(f);
        RuleOptions rules;
        rules.fix.message_overflow = true;
        CHECK(write_message_buffer(f.c, greeting, rules) == 0);
        CHECK(f.c.state.tool_area_h == 1);
        CHECK(f.c.state.subs.x[0] == 86);
        CHECK(f.c.state.subs.x[1] == 118);
    }
    SECTION("short texts stay in the buffer; 60 and 61 bytes reach only the tool area") {
        CityFixture f;
        factories(f);
        f.c.state.tool_area_h = 0x0302;
        CHECK(write_message_buffer(f.c, std::string(59, 'A'), RuleOptions{}) == 0);
        CHECK(f.c.state.tool_area_h == 0x0302);
        CHECK(write_message_buffer(f.c, std::string(60, 'A'), RuleOptions{}) == 1);  // the zero: low byte only
        CHECK(f.c.state.tool_area_h == 0x0300);
        CHECK(write_message_buffer(f.c, std::string(61, 'A'), RuleOptions{}) == 2);
        CHECK(f.c.state.tool_area_h == 0x0041);
        CHECK(f.c.state.subs.x[0] == 86);
        CHECK(write_message_buffer(f.c, std::string(62, 'A'), RuleOptions{}) == 3);  // the zero lands in x[0]
        CHECK(f.c.state.subs.x[0] == 0);
        CHECK(f.c.state.subs.x[1] == 118);
    }
}
