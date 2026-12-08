// The low-cash warning (issue #282) and the English floppy's learning mode (issue #281). No game data: the numbers are
// code constants of the builds (docs/spec/economy.md 2, 17.1).
#include <array>
#include <catch2/catch_test_macros.hpp>

#include "city_test_util.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/city_world.hpp"
#include "oa4/sim/city/subsidiaries.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/rule_set.hpp"

using namespace oa4::sim;
using oa4::sim::test::CityFixture;
namespace tr = oa4::sim::transport;
namespace ct = oa4::sim::city;

namespace {

void use_currency(CityFixture& f, Currency c) {
    f.net.rules.params = RuleSet::vanilla(nullptr, nullptr, c).params();
}

// Tool 10 has three price words (480, 960, 1440: mean 960), tool 11 none, tool 12 one (100).
void price_words(CityFixture& f) {
    constexpr std::array<std::pair<int, int>, 3> kCounts{{{10, 3}, {11, 0}, {12, 1}}};
    for (const auto& [tool, count] : kCounts) {
        f.net.tables.set_u16(tr::kDsToolPriceCounts + 2U * static_cast<std::uint32_t>(tool),
                             static_cast<std::uint16_t>(count));
    }
    // Words before tool 10 do not exist here: the counts of tools 0..9 are 0, so tool 10 starts at word 0.
    constexpr std::array<int, 4> kWords{480, 960, 1440, 100};
    for (std::size_t i = 0; i < kWords.size(); ++i) {
        f.c.tables.set_u16(ct::kDsBuildingPrices + 2U * static_cast<std::uint32_t>(i),
                           static_cast<std::uint16_t>(kWords[i]));
        f.net.tables.set_u16(tr::kDsToolPrices + 2U * static_cast<std::uint32_t>(i),
                             static_cast<std::uint16_t>(kWords[i]));
    }
    f.c.init_from_tables();
}

}  // namespace

TEST_CASE("tool selection price 2142:0a9c: mean of the tool's words x 1000, 1 without words (#282)",
          "[sim][city][lowcash]") {
    CityFixture f;
    price_words(f);
    CHECK(ct::tool_selection_price(f.c, 10) == 960'000);  // (480 + 960 + 1440) / 3 x 1000
    CHECK(ct::tool_selection_price(f.c, 11) == 1);        // count 0
    CHECK(ct::tool_selection_price(f.c, 12) == 100'000);  // starts after tool 10's three words
    // News 0x40 raises the live words: 10 % dearer.
    f.c.state.building_prices[0] = 528;
    CHECK(ct::tool_selection_price(f.c, 10) == (528 + 960 + 1440) / 3 * 1000);
}

TEST_CASE("low-cash warning 1177:2f1a: below 100,000 after the price, never for the schedules (#282)",
          "[sim][city][lowcash]") {
    CityFixture f;
    price_words(f);
    f.state.cash = 1'060'000;  // 1,060,000 - 960,000 = 100,000: not below
    CHECK_FALSE(ct::low_cash_warning_due(f.c, f.state, 10));
    f.state.cash = 1'059'999;
    CHECK(ct::low_cash_warning_due(f.c, f.state, 10));
    f.state.cash = 100'000;  // tool 11 costs 1: 99,999 left
    CHECK(ct::low_cash_warning_due(f.c, f.state, 11));
    f.state.cash = 100'001;
    CHECK_FALSE(ct::low_cash_warning_due(f.c, f.state, 11));
    f.state.cash = -5;  // a negative remainder is below as well (signed compare)
    CHECK(ct::low_cash_warning_due(f.c, f.state, 12));
    // The train and bus schedule tools (4, 9) and tools past 0x1A never test the price.
    f.state.cash = 0;
    CHECK_FALSE(ct::low_cash_warning_due(f.c, f.state, 4));
    CHECK_FALSE(ct::low_cash_warning_due(f.c, f.state, 9));
    CHECK_FALSE(ct::low_cash_warning_due(f.c, f.state, 27));
    CHECK(ct::low_cash_warning_due(f.c, f.state, 10));
    // The limit is the rule economy.low_cash_warning.
    f.state.cash = 1'060'000;
    f.net.rules.params.low_cash_warning = 200'000;
    CHECK(ct::low_cash_warning_due(f.c, f.state, 10));
}

TEST_CASE("low-cash warning per edition: the English floppy's routine is empty (#282)", "[sim][city][lowcash]") {
    CHECK(currency_rules(Currency::dm).low_cash_warning);
    CHECK(currency_rules(Currency::usd).low_cash_warning);
    CHECK_FALSE(currency_rules(Currency::gbp).low_cash_warning);
    CityFixture f;
    price_words(f);
    f.state.cash = 0;
    use_currency(f, Currency::usd);
    CHECK(ct::low_cash_warning_due(f.c, f.state, 10));
    use_currency(f, Currency::gbp);
    CHECK_FALSE(ct::low_cash_warning_due(f.c, f.state, 10));
}

TEST_CASE("learning mode: refused events and lines (#281, floppy main loop 0x2000)", "[sim][currency][learning]") {
    CHECK(learning_refusal_line(0x98) == 0x79);
    CHECK(learning_refusal_line(0xCD) == 0x79);
    for (const int c : {0x106, 0x107, 0x108, 0x109, 0xDD, 0xE2}) {
        CHECK(learning_refusal_line(static_cast<std::uint16_t>(c)) == 0x78);
    }
    for (const int c : {0x114, 0x115, 0x118, 0x119, 0x11A}) {
        CHECK(learning_refusal_line(static_cast<std::uint16_t>(c)) == 0x7A);
    }
    // Not refused: the train tools, the other building tools, the demolish tool, the other satellite buttons.
    for (const int c : {0x100, 0x105, 0x10A, 0x113, 0x116, 0x117, 0x11B, 0xDC, 0xE1, 0x97, 0x99, 0}) {
        CHECK(learning_refusal_line(static_cast<std::uint16_t>(c)) == 0);
    }
    CHECK_FALSE(currency_rules(Currency::dm).learning_mode);
    CHECK_FALSE(currency_rules(Currency::usd).learning_mode);
    CHECK(currency_rules(Currency::gbp).learning_mode);
}

TEST_CASE("learning mode: the refusal needs the floppy's currency and scenario 1 (#281)", "[sim][currency][learning]") {
    const auto gbp = static_cast<std::int32_t>(Currency::gbp);
    CHECK(learning_refusal(gbp, 1, 0x106) == 0x78);
    CHECK(learning_refusal(gbp, 1, 0x98) == 0x79);
    CHECK(learning_refusal(gbp, 2, 0x106) == 0);  // another map
    CHECK(learning_refusal(gbp, 0, 0x106) == 0);
    CHECK(learning_refusal(static_cast<std::int32_t>(Currency::dm), 1, 0x106) == 0);  // German CD
    CHECK(learning_refusal(static_cast<std::int32_t>(Currency::usd), 1, 0x98) == 0);
    CHECK(learning_refusal(gbp, 1, 0x10A) == 0);  // a tool the learning mode allows
}

TEST_CASE("learning mode: only the floppy on scenario 1 (#281)", "[sim][city][learning]") {
    CityFixture f;
    CHECK_FALSE(ct::learning_mode(f.c));  // German rules
    use_currency(f, Currency::gbp);
    f.c.state.scenario = 1;
    CHECK(ct::learning_mode(f.c));
    f.c.state.scenario = 2;
    CHECK_FALSE(ct::learning_mode(f.c));
    use_currency(f, Currency::usd);
    f.c.state.scenario = 1;
    CHECK_FALSE(ct::learning_mode(f.c));
    // The world reports it to the economy.
    use_currency(f, Currency::gbp);
    ct::CityWorld world{f.c};
    CHECK(world.learning_mode());
    CHECK_FALSE(null_world().learning_mode());
}

TEST_CASE("learning mode: tower turnover x 12 / 10 instead of the price index (1bba:135e, #281)",
          "[sim][city][learning][subsidiary]") {
    // The marina of city_business_test: V = ((20 x 16) / 4 + 6) x 7 = 602; normal V / 6 x (200 / 2) / 50 = 200.
    CityFixture f;
    f.net.city.a[85] = static_cast<std::uint8_t>((4 << 4) | 2);
    f.net.city.b[85] = 0x31;
    f.net.city.c[85] = 0x60;
    f.net.city.size_class = 2;
    f.state.economy_index = 200;
    for (std::uint32_t c = 0; c < ct::kCategories; ++c) {
        f.c.tables.set_u8(ct::kDsTurnoverWeight + c, 20);
    }
    use_currency(f, Currency::gbp);
    f.c.state.scenario = 2;
    CHECK(ct::turnover_fixed(f.c, f.state, 40, 40, 11) == 200 * 4 / 8 / 10);  // plain floppy rule
    f.c.state.scenario = 1;
    // learning: 602 / 6 = 100, x 12 / 10 = 120, x c1 4 / 8 = 60, / 10 pounds divisor
    CHECK(ct::turnover_fixed(f.c, f.state, 40, 40, 11) == 120 * 4 / 8 / 10);
    use_currency(f, Currency::dm);
    CHECK(ct::turnover_fixed(f.c, f.state, 40, 40, 11) == 200 * 4 / 8 / 4);  // German rules, scenario 1: no change
}

namespace {

struct LearningWorld final : World {
    bool learning = false;
    [[nodiscard]] bool learning_mode() const noexcept override { return learning; }
};

}  // namespace

TEST_CASE("learning mode: the monthly sales counter drops by 4 instead of 3 (verified headless 10 -> 6, #281)",
          "[sim][economy][learning]") {
    LearningWorld world;
    Events ev;
    RuleOptions rules;
    const auto month = [&](std::int16_t before) {
        GameState s;
        s.year = 2;
        s.month = 5;
        s.day = 1;
        s.subsidiary_sales = before;
        economy::daily(s, world, ev, rules);
        return s.subsidiary_sales;
    };
    world.learning = false;
    CHECK(month(10) == 7);
    CHECK(month(2) == 0);
    world.learning = true;
    CHECK(month(10) == 6);
    CHECK(month(3) == 0);
    CHECK(month(0) == 0);
}
