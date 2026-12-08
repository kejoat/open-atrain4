// Money scale of the editions (issue #274): the German CD divides prices by 4, the US CD by 6, the English floppy by
// 10, and a few constants differ per edition (currency.hpp). No game data: the numbers are code constants.
#include "oa4/sim/currency.hpp"

#include <catch2/catch_test_macros.hpp>

#include "oa4/sim/bank.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/transport/construction.hpp"

using namespace oa4::sim;

namespace {

RuleParams params_of(Currency c) {
    return RuleSet::vanilla(nullptr, nullptr, c).params();
}

}  // namespace

TEST_CASE("currency profiles: divisor and layout ids", "[sim][currency]") {
    CHECK(currency_rules(Currency::dm).divisor == 4);
    CHECK(currency_rules(Currency::usd).divisor == 6);
    CHECK(currency_rules(Currency::gbp).divisor == 10);
    CHECK(currency_of_layout("de-cd") == Currency::dm);
    CHECK(currency_of_layout("us-cd") == Currency::usd);
    CHECK(currency_of_layout("en-floppy") == Currency::gbp);
    CHECK(currency_of_layout("fr-cd") == Currency::dm);         // not mapped: the reference
    CHECK(currency_rules(std::int32_t{7}).id == Currency::dm);  // out of range: DM (logged)
    CHECK(money_divisor(RuleParams{}) == 4);
}

TEST_CASE("vanilla rules per edition: the money keys", "[sim][currency]") {
    const RuleSet de = RuleSet::vanilla(nullptr, nullptr);
    const RuleSet us = RuleSet::vanilla(nullptr, nullptr, Currency::usd);
    const RuleSet en = RuleSet::vanilla(nullptr, nullptr, Currency::gbp);
    CHECK(de.params() == RuleParams{});
    CHECK(de.get("economy.currency") == 0);
    CHECK(us.get("economy.currency") == 1);
    CHECK(en.get("economy.currency") == 2);
    // Verified in the running original (new game on Goteborg): start cash and the map's Stammkapital / D.
    CHECK(us.get("economy.newgame.cash") == 8'333'333);
    CHECK(en.get("economy.newgame.cash") == 5'000'000);
    CHECK(us.get("economy.newgame.map_divisor") == 6);
    CHECK(en.get("economy.newgame.map_divisor") == 10);
    CHECK(us.get("market.price.floor") == 16);
    CHECK(us.get("market.price.ceiling") == 1'016);
    CHECK(en.get("market.price.floor") == 10);
    CHECK(en.get("market.price.ceiling") == 610);
    CHECK(us.get("economy.value.stop.built") == 1'716);
    CHECK(en.get("economy.value.station.large") == 96'000);
    // Not scaled in any edition: the cash limits and the milestones.
    for (const RuleSet* s : {&us, &en}) {
        CHECK(s->get("economy.cash.max") == 2'000'000'000);
        CHECK(s->get("economy.win_cash") == 1'900'000'000);
        CHECK(s->get("economy.milestone.1.up") == de.get("economy.milestone.1.up"));
    }
    // Every edition has its own rules hash; the German one is the reference.
    CHECK(us.hash({}) != de.hash({}));
    CHECK(en.hash({}) != us.hash({}));
    CHECK(us.changed_keys(de).size() == currency_key_values(Currency::usd).size());
}

TEST_CASE("prices divide by the edition's divisor", "[sim][currency]") {
    const RuleParams de = params_of(Currency::dm);
    const RuleParams us = params_of(Currency::usd);
    const RuleParams en = params_of(Currency::gbp);
    // Station price (3c1f:0ab8): tool price x 1000 / D (+ land / D).
    CHECK(transport::station_build_price(480, 1000, false, de) == 120'000 + 250);
    CHECK(transport::station_build_price(480, 1000, false, us) == 80'000 + 166);
    CHECK(transport::station_build_price(480, 1000, false, en) == 48'000 + 100);
    CHECK(transport::station_build_price(480, 1000, true, us) == 80'000 / 5);
    // Slope piece: c x 1000 / D; the affordability amount cost / D.
    CHECK(transport::slope_price(3, false, de) == 10'000);
    CHECK(transport::slope_price(3, false, us) == 6'666);
    CHECK(transport::slope_price(3, false, en) == 4'000);
    CHECK(transport::slope_afford_amount(6'666, us) == 1'111);
    // Track drag: v x 1000 / D.
    const transport::DragPrice d = transport::drag_price(transport::TrackTool::rail, false, 10, 0, 3, false, false, en);
    CHECK(d.cost == 10 * 1000 / 10);
}

TEST_CASE("super projects, news events and the end code bands per edition", "[sim][currency]") {
    CHECK(currency_rules(Currency::usd).project_multiplier == std::array<std::int32_t, 2>{1'666, 2'500});
    CHECK(currency_rules(Currency::gbp).project_multiplier == std::array<std::int32_t, 2>{1'000, 1'500});
    CHECK(transport::super_project_cost(0, 10, 20, 5).total ==
          transport::super_project_cost(0, 10, 20, 5, false, Currency::dm).total);
    CHECK(transport::super_project_cost(1, 10, 20, 5, false, Currency::usd).total ==
          transport::super_project_cost(1, 10, 20, 5).total / 3'750 * 2'500);
    // Events 1 and 2 keep the German amounts in the US build and are a tenth on the floppy; 0x78 costs nothing there.
    CHECK(news_event_cash(0, 1) == -500'000);
    CHECK(news_event_cash(1, 1) == -500'000);
    CHECK(news_event_cash(2, 1) == -50'000);
    CHECK(news_event_cash(1, 3) == -333'333);
    CHECK(news_event_cash(2, 3) == -200'000);
    CHECK(news_event_cash(1, 0x64) == 8'333);
    CHECK(news_event_cash(2, 0x78) == 0);
    CHECK(news_event_cash(0, 0x30) == 0);  // an event without a cash effect
}

TEST_CASE("English floppy bank: dialogue line for the sixth loan, no interest cap", "[sim][currency][bank]") {
    RuleOptions rules;
    rules.params = params_of(Currency::gbp);
    GameState s;
    s.year = 3;
    s.month = 4;
    s.day = 10;
    s.cash = 1'500'000'000;  // rich: the German order refuses that first
    s.aktiva[fiscal_column(4)] = 10'000'000;
    s.bank_rate = 9;
    for (Loan& l : s.loan_slots) {
        l.amount = 1;
    }
    CHECK(bank::take_loan(s, 1000, 1, rules).result == bank::LoanResult::no_slot);
    RuleOptions de;
    CHECK(bank::take_loan(s, 1000, 1, de).result == bank::LoanResult::rich);
    // Interest: amount / 100 x rate x term without the rich test and without the 999,999,999 cap.
    CHECK(bank::loan_interest(s, 1'000'000, 9, 3, rules.params) == 270'000);
    CHECK(bank::loan_interest(s, 1'000'000, 9, 3, de.params) == 0);  // German: 0 above the rich cash
    s.cash = 0;
    CHECK(bank::loan_interest(s, 2'000'000'000, 20, 3, rules.params) == 1'200'000'000);
    CHECK(bank::loan_interest(s, 2'000'000'000, 20, 3, de.params) == 999'999'999);
}
