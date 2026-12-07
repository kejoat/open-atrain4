#include "oa4/sim/bank.hpp"

#include <catch2/catch_test_macros.hpp>
#include <climits>
#include <utility>

using namespace oa4::sim;

namespace {

GameState bank_state() {
    GameState s;
    s.year = 3;
    s.month = 4;
    s.day = 10;
    s.hour = 10;
    s.office_hours = 0;
    s.day_type = 0;
    s.cash = 1000;
    s.aktiva[fiscal_column(4)] = 10'000'000;  // limit 7,000,000
    s.bank_rate = 9;
    return s;
}

}  // namespace

TEST_CASE("loan rate: clamp(index * 7 / 100, 6, 14), +5 with the event flag", "[sim][bank]") {
    GameState s;
    s.economy_index = 131;  // 917 / 100 = 9
    CHECK(bank::loan_rate(s) == 9);
    s.economy_index = 50;  // 3 -> 6
    CHECK(bank::loan_rate(s) == 6);
    s.economy_index = 220;  // 15 -> 14
    CHECK(bank::loan_rate(s) == 14);
    s.flag_loan_surcharge = true;
    CHECK(bank::loan_rate(s) == 19);  // +5 after the clamp
    s.economy_index = 131;
    CHECK(bank::loan_rate(s) == 14);
}

TEST_CASE("bank opening hours and refusals", "[sim][bank]") {
    GameState s = bank_state();
    s.economy_index = 131;
    auto o = bank::open(s);
    CHECK(o.refusal == bank::Refusal::none);
    CHECK(o.rate == 9);
    CHECK(s.bank_rate == 9);

    s.office_hours = 2;  // before 9:00
    o = bank::open(s);
    CHECK(o.refusal == bank::Refusal::before_hours);
    CHECK(o.text == 8);
    s.office_hours = 1;  // from 17:00
    o = bank::open(s);
    CHECK(o.refusal == bank::Refusal::after_hours);
    CHECK(o.text == 7);

    s.office_hours = 0;
    s.day_type = 6;  // Saturday
    o = bank::open(s);
    CHECK(o.refusal == bank::Refusal::day_type);
    CHECK(o.text == 6);

    s.day_type = 0;
    s.flag_bank_closed = true;
    o = bank::open(s);
    CHECK(o.refusal == bank::Refusal::event_closed);
}

TEST_CASE("rule option bank_always_open skips hours and day type but not the news event", "[sim][bank]") {
    GameState s = bank_state();
    s.office_hours = 1;
    s.day_type = 1;
    CHECK(bank::open(s, {.tweak = {.bank_always_open = true}}).refusal == bank::Refusal::none);
    s.flag_bank_closed = true;
    CHECK(bank::open(s, {.tweak = {.bank_always_open = true}}).refusal == bank::Refusal::event_closed);
}

TEST_CASE("loan limit: 0.7 x assets - loans, overflow-safe above 306,783,377", "[sim][bank]") {
    GameState s;
    s.month = 4;
    s.aktiva[11] = 1'000'000;
    CHECK(bank::loan_limit(s) == 700'000);
    s.loan_slots[0].amount = 100'000;
    s.loan_slots[4].amount = 50'000;
    CHECK(bank::loan_limit(s) == 550'000);
    s.loan_slots[0].amount = 0;
    s.loan_slots[4].amount = 0;

    s.aktiva[11] = 306'783'377;  // last value computed as * 7 / 10: 2,147,483,639 / 10
    CHECK(bank::loan_limit(s) == 214'748'363);
    s.aktiva[11] = 306'783'378;  // first value computed as / 10 * 7: 30,678,337 * 7
    CHECK(bank::loan_limit(s) == 214'748'359);
    s.aktiva[11] = 400'000'000;
    CHECK(bank::loan_limit(s) == 280'000'000);

    s.aktiva[11] = 100;
    s.loan_slots[0].amount = 500;  // loans above 70 % of the assets: negative limit
    CHECK(bank::loan_limit(s) == 70 - 500);

    s.month = 5;  // uses the column of the current month
    s.aktiva[10] = 2000;
    s.loan_slots[0].amount = 0;
    CHECK(bank::loan_limit(s) == 1400);
}

TEST_CASE("discount loan interest: amount / 100 * rate * term", "[sim][bank]") {
    GameState s;
    s.cash = 1000;
    CHECK(bank::loan_interest(s, 1'000'000, 9, 2) == 180'000);
    CHECK(bank::loan_interest(s, 12'345, 8, 1) == 984);  // 12345 / 100 = 123 first
    CHECK(bank::loan_interest(s, 99, 14, 3) == 0);
    s.cash = 1'000'000'001;  // rich: no interest
    CHECK(bank::loan_interest(s, 1'000'000, 9, 2) == 0);
}

TEST_CASE("taking loans", "[sim][bank]") {
    GameState s = bank_state();
    auto r = bank::take_loan(s, 1'000'000, 2);
    CHECK(r.result == bank::LoanResult::ok);
    CHECK(r.slot == 0);
    CHECK(r.interest == 180'000);
    CHECK_FALSE(r.big_loan_news);
    CHECK(s.cash == 1000 + 820'000);
    CHECK(s.loan_slots[0].amount == 1'000'000);
    CHECK(s.loan_slots[0].due == pack_date(5, 4, 10));
    CHECK(s.loan_slots[0].rate == 9);
    CHECK(s.loans == 1'000'000);
    CHECK(s.expense_loan_interest == 180'000);

    // limit is now 7,000,000 - 1,000,000 = 6,000,000
    r = bank::take_loan(s, 2'000'000, 1);
    CHECK(r.result == bank::LoanResult::ok);
    CHECK(r.slot == 1);
    CHECK_FALSE(r.big_loan_news);  // 2,000,000 <= 4,200,000
    CHECK(s.loans == 3'000'000);

    // limit 4,000,000: 5,000,000 refused, 3,000,000 allowed with big-loan news (> 2,800,000)
    r = bank::take_loan(s, 5'000'000, 1);
    CHECK(r.result == bank::LoanResult::over_limit);
    CHECK(s.loans == 3'000'000);
    r = bank::take_loan(s, 3'000'000, 1);
    CHECK(r.result == bank::LoanResult::ok);
    CHECK(r.big_loan_news);

    r = bank::take_loan(s, 0, 1);
    CHECK(r.result == bank::LoanResult::amount_zero);
}

TEST_CASE("loan refusals: no free slot, rich company", "[sim][bank]") {
    GameState s = bank_state();
    for (int i = 0; i < 5; ++i) {
        CHECK(bank::take_loan(s, 10'000, 1).result == bank::LoanResult::ok);
    }
    CHECK(bank::take_loan(s, 10'000, 1).result == bank::LoanResult::no_slot);

    GameState rich = bank_state();
    rich.cash = 1'000'000'001;
    CHECK(bank::take_loan(rich, 10'000, 1).result == bank::LoanResult::rich);
    rich.cash = 1'000'000'000;  // exactly 10 billion DM is still allowed
    CHECK(bank::take_loan(rich, 10'000, 1).result == bank::LoanResult::ok);
}

TEST_CASE("compact_loans moves slots up", "[sim][bank]") {
    GameState s;
    s.loan_slots[1] = {.amount = 5, .due = 1, .rate = 7};
    s.loan_slots[3] = {.amount = 9, .due = 2, .rate = 8};
    bank::compact_loans(s);
    CHECK(s.loan_slots[0].amount == 5);
    CHECK(s.loan_slots[1].amount == 9);
    CHECK(s.loan_slots[1].due == 2);
    CHECK(s.loan_slots[2].empty());
    CHECK(s.loan_slots[3].empty());
    CHECK(s.loans == 14);
}

TEST_CASE("date minus 14 days", "[sim][bank]") {
    CHECK(bank::date_sub_14_days(pack_date(5, 3, 1)) == pack_date(5, 2, 15));  // non-leap
    CHECK(bank::date_sub_14_days(pack_date(4, 3, 1)) == pack_date(4, 2, 16));  // leap year
    CHECK(bank::date_sub_14_days(pack_date(5, 1, 10)) == pack_date(4, 12, 27));
    CHECK(bank::date_sub_14_days(pack_date(5, 5, 14)) == pack_date(5, 4, 30));
    CHECK(bank::date_sub_14_days(pack_date(5, 5, 15)) == pack_date(5, 5, 1));
    CHECK(bank::date_sub_14_days(pack_date(5, 8, 20)) == pack_date(5, 8, 6));
}

TEST_CASE("reminder 14 days before maturity, repayment in full on the due date", "[sim][bank]") {
    GameState s;
    s.year = 3;
    s.month = 6;
    s.day = 1;
    s.cash = 5000;
    s.loan_slots[2] = {.amount = 2000, .due = pack_date(3, 6, 15), .rate = 9};
    s.loans = 2000;
    Events ev;
    bank::process_loans_11h(s, ev);
    REQUIRE(ev.size() == 1);
    CHECK(ev[0].kind == EventKind::loan_reminder);
    CHECK(ev[0].a == 2);
    CHECK(s.cash == 5000);

    ev.clear();
    s.day = 14;
    bank::process_loans_11h(s, ev);
    CHECK(ev.empty());

    s.day = 15;
    bank::process_loans_11h(s, ev);
    REQUIRE(ev.size() == 1);
    CHECK(ev[0].kind == EventKind::loan_repaid);
    CHECK(ev[0].a == 2000);
    CHECK(s.cash == 3000);
    CHECK(s.loans == 0);
    CHECK(s.loan_slots[2].empty());
    CHECK(s.milestone_level == 0);
}

TEST_CASE("repayment is unclamped: cash can go negative or wrap, marker 0x11 is set", "[sim][bank]") {
    GameState s;
    s.year = 3;
    s.month = 6;
    s.day = 15;
    s.cash = 100;
    s.loan_slots[0] = {.amount = 500, .due = pack_date(3, 6, 15), .rate = 9};
    s.loans = 500;
    Events ev;
    bank::process_loans_11h(s, ev);
    CHECK(s.cash == -400);
    CHECK(s.milestone_level == 0x11);

    GameState w;
    w.year = 3;
    w.month = 6;
    w.day = 15;
    w.cash = INT32_MIN + 10;
    w.loan_slots[0] = {.amount = 100, .due = pack_date(3, 6, 15), .rate = 9};
    bank::process_loans_11h(w, ev);
    CHECK(w.cash == INT32_MAX - 89);
}

TEST_CASE("a loan taken on 29 February is never repaid", "[sim][bank]") {
    GameState s;
    s.year = 4;  // leap year
    s.month = 2;
    s.day = 29;
    s.cash = 5000;
    s.aktiva[fiscal_column(2)] = 1'000'000;
    s.bank_rate = 9;
    REQUIRE(bank::take_loan(s, 1000, 1).result == bank::LoanResult::ok);
    CHECK(s.loan_slots[0].due == pack_date(5, 2, 29));  // year 5 has no 29 February

    Events ev;
    const std::int64_t cash = s.cash;
    for (const auto& [month, day] : {std::pair{2U, 28U}, std::pair{3U, 1U}, std::pair{3U, 29U}}) {
        s.year = 5;
        s.month = static_cast<std::uint16_t>(month);
        s.day = static_cast<std::uint16_t>(day);
        bank::process_loans_11h(s, ev);
    }
    CHECK(s.cash == cash);
    CHECK(s.loans == 1000);
    CHECK_FALSE(s.loan_slots[0].empty());
}
