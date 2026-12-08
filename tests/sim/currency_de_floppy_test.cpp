// The German floppy v1.06 (issue #302): German money in the floppy's code. No game data: code constants only.
#include <catch2/catch_test_macros.hpp>

#include "oa4/sim/bank.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/transport/construction.hpp"

using namespace oa4::sim;

TEST_CASE("German floppy profile: German money, floppy rules (#302)", "[sim][currency]") {
    const CurrencyRules& de = currency_rules(Currency::dm);
    const CurrencyRules& fl = currency_rules(Currency::dm_floppy);
    CHECK(currency_of_layout("de-floppy") == Currency::dm_floppy);
    CHECK(fl.id == Currency::dm_floppy);
    // Every money constant is the German CD's.
    CHECK(fl.divisor == de.divisor);
    CHECK(fl.project_multiplier == de.project_multiplier);
    CHECK(fl.ship_unload == de.ship_unload);
    CHECK(fl.plane_landing == de.plane_landing);
    CHECK(fl.share_price_start == de.share_price_start);
    CHECK(fl.subsidiary_base == de.subsidiary_base);
    CHECK(fl.subsidiary_unit == de.subsidiary_unit);  // 11 v / 5; the US CD and English floppy use 22 v / 5 (#303)
    CHECK(currency_rules(Currency::usd).subsidiary_unit == 22);
    CHECK(currency_rules(Currency::gbp).subsidiary_unit == 22);
    CHECK(fl.price_floor_random == de.price_floor_random);
    CHECK(fl.bus_revenue_divisor == de.bus_revenue_divisor);
    CHECK(fl.end_code_first == de.end_code_first);
    CHECK(fl.end_code_step == de.end_code_step);
    // The floppy's code rules.
    const CurrencyRules& en = currency_rules(Currency::gbp);
    CHECK(fl.subsidiary_growth == en.subsidiary_growth);
    CHECK(fl.interest_cap == en.interest_cap);
    CHECK(fl.loan_slot_dialog == en.loan_slot_dialog);
    CHECK(fl.win_ends_game == en.win_ends_game);
    CHECK(fl.low_cash_warning == en.low_cash_warning);
    CHECK(fl.learning_mode == en.learning_mode);
    CHECK(fl.new_year_rest);
    CHECK_FALSE(fl.holiday_music_slow_only);
}

TEST_CASE("German floppy: rule keys, news cash and learning lines (#302)", "[sim][currency][learning]") {
    const RuleSet de = RuleSet::vanilla(nullptr, nullptr);
    const RuleSet fl = RuleSet::vanilla(nullptr, nullptr, Currency::dm_floppy);
    CHECK(fl.get("economy.currency") == 3);
    CHECK(fl.get("economy.newgame.cash") == 12'500'000);
    CHECK(fl.get("economy.newgame.map_divisor") == 4);
    CHECK(fl.get("market.price.floor") == de.get("market.price.floor"));
    CHECK(fl.changed_keys(de).size() == 1);  // only economy.currency
    const auto c = static_cast<std::int32_t>(Currency::dm_floppy);
    // Events 1 and 2 are a quarter of the CD's; 0x78 is empty and 0x79 carries its cash, like the English floppy.
    CHECK(news_event_cash(c, 1) == -125'000);
    CHECK(news_event_cash(c, 2) == -250'000);
    CHECK(news_event_cash(c, 4) == news_event_cash(0, 4));
    CHECK(news_event_cash(c, 0x78) == 0);
    CHECK(news_event_cash(c, 0x79) == -125'000);
    CHECK(news_event_cash(2, 0x79) == -50'000);
    CHECK(news_event_cash(0, 0x79) == 0);
    // The tool group gets the level-window line 0x79.
    CHECK(learning_refusal(c, 1, 0x114) == 0x79);
    CHECK(learning_refusal(c, 1, 0x98) == 0x79);
    CHECK(learning_refusal(c, 1, 0x106) == 0x78);
    CHECK(learning_refusal(c, 2, 0x114) == 0);
    CHECK(learning_refusal(static_cast<std::int32_t>(Currency::gbp), 1, 0x114) == 0x7A);
}

TEST_CASE("German floppy: prices divide by 4, loans like the floppy (#302)", "[sim][currency][bank]") {
    const RuleParams fl = RuleSet::vanilla(nullptr, nullptr, Currency::dm_floppy).params();
    const RuleParams de = RuleSet::vanilla(nullptr, nullptr).params();
    CHECK(transport::station_build_price(480, 1000, false, fl) == transport::station_build_price(480, 1000, false, de));
    GameState s;
    s.cash = 0;
    // Interest without the 999,999,999 cap (floppy code).
    CHECK(bank::loan_interest(s, 2'000'000'000, 20, 3, fl) == 1'200'000'000);
    CHECK(bank::loan_interest(s, 2'000'000'000, 20, 3, de) == 999'999'999);
}
