// 64-bit cash (issue #152, tweak.cash_64bit): the cap kCashMax64, saturating 64-bit adds, the balance sheet values that
// hold cash and the i32 consumers (events, hooks, bank limit). Without the tweak every value stays in the i32 range.
#include <catch2/catch_test_macros.hpp>
#include <limits>

#include "oa4/sim/bank.hpp"
#include "oa4/sim/clock.hpp"
#include "oa4/sim/economy.hpp"

using namespace oa4::sim;

namespace {

constexpr std::int64_t kI32Max = std::numeric_limits<std::int32_t>::max();

RuleOptions cash64() {
    RuleOptions r;
    r.tweak.cash_64bit = true;
    return r;
}

}  // namespace

TEST_CASE("tweak.cash_64bit: the cap and the saturating 64-bit bookings", "[sim][rules][cash64]") {
    const RuleOptions r = cash64();
    CHECK(r.cash_max() == kCashMax64);
    CHECK(r.saturating_money());
    CHECK(active_options(r) == std::vector<std::string>{"tweak.cash_64bit"});
    RuleOptions both = r;
    both.tweak.higher_cash_cap = true;  // cash_64bit overrides the i32 cap
    CHECK(both.cash_max() == kCashMax64);
    // The practical maximum stays far below the i64 limit and below 2^53 (exact in any JSON reader).
    STATIC_REQUIRE(kCashMax64 < (std::int64_t{1} << 53));

    GameState s;
    economy::apply_rule_limits(s, r);
    CHECK(s.limits.cash_max == kCashMax64);
    s.cash = kI32Max;
    economy::book_income(s, Category::trains, 100);
    CHECK(s.cash == kI32Max + 100);  // past the i32 maximum, no wrap
    CHECK(s.income[0][0][0] == 100);
    s.cash = kCashMax64 - 5;
    economy::book_income(s, Category::trains, 100);
    CHECK(s.cash == kCashMax64);  // saturates at the cap
    CHECK(economy::cash_plain(s, kI32Max) == kCashMax64);
    CHECK(economy::cash_plain(s, -kI32Max) == kCashMax64 - kI32Max);
    economy::book_expense(s, Category::buses, kI32Max);
    CHECK(s.cash == kCashMax64 - kI32Max);
    // The floor is unchanged (economy.cash.min).
    s.cash = kCashMin + 10;
    economy::book_expense(s, Category::buses, 100);
    CHECK(s.cash == kCashMin);

    // Without the tweak the cap stays the original's, and a plain add wraps like a 32-bit register.
    GameState v;
    economy::apply_rule_limits(v, RuleOptions{});
    v.cash = kCashMax - 5;
    economy::book_income(v, Category::trains, 100);
    CHECK(v.cash == kCashMax);
    v.cash = kI32Max;
    CHECK(economy::cash_plain(v, 1) == std::numeric_limits<std::int32_t>::min());
}

TEST_CASE("tweak.cash_64bit: AKTIVA, profit and KAPITAL keep 64 bits, the i32 consumers see clamps",
          "[sim][rules][cash64]") {
    const RuleOptions r = cash64();
    GameState s;
    s.month = 4;
    s.day = 2;
    economy::apply_rule_limits(s, r);
    s.cash = 5'000'000'000'000;  // 50,000 bn DM
    s.land = 100;
    s.stammkapital = 10;
    economy::balance_sheet_update(s, r);
    const std::size_t col = fiscal_column(4);
    CHECK(s.aktiva[col] == 5'000'000'000'100);
    CHECK(s.wealth_tax == 100 / r.params.tax_wealth_divisor);  // AKTIVA minus cash: unaffected by the wide cash
    CHECK(s.profit == s.aktiva[col] - s.liabilities[col] - 10);
    CHECK(s.capital[col] == s.profit + 10);
    CHECK(s.min_cash == s.cash);

    // The vanilla loan limit sees AKTIVA clamped to i32 (the loan fields are i32): the original's divide-first form.
    CHECK(bank::vanilla_loan_limit(s, RuleOptions{}) == static_cast<std::int32_t>(kI32Max / 10 * 7));

    // Deposit interest: one payment is at most the i32 maximum.
    Events ev;
    s.min_cash = kCashMax64;
    const std::int64_t before = s.cash;
    economy::deposit_interest(s, ev, r);
    CHECK(s.cash == before + kI32Max);
    CHECK(s.interest_income == kI32Max);

    // Game end events carry the cash clamped to i32.
    s.cash = kCashMax64;
    Events end;
    CHECK(economy::check_game_end(s, end, r) == Outcome::won);
    REQUIRE_FALSE(end.empty());
    CHECK(end.back().a == kI32Max);

    // Without the tweak the same sums are clamped to i32 in endless play and wrap in vanilla play.
    GameState w;
    w.month = 4;
    w.day = 2;
    w.cash = kI32Max;
    w.land = 100;
    RuleOptions endless;
    endless.tweak.no_win = true;
    economy::apply_rule_limits(w, endless);
    economy::balance_sheet_update(w, endless);
    CHECK(w.aktiva[col] == kI32Max);
}
