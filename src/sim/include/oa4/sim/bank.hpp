#pragma once
// The bank (economy.md section 9): opening hours, rate, limit, discount loans, reminder and repayment.

#include <cstdint>

#include "oa4/sim/game_state.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim::bank {

inline constexpr std::int32_t kRichCash = 1'000'000'000;  // no loans (and no interest) above this cash

enum class Refusal : std::uint8_t { none, day_type, before_hours, after_hours, event_closed };

struct Opening {
    Refusal refusal = Refusal::none;
    int text = 0;           // banker text: day type (1, 2, 4, 6), 8 before 9:00, 7 from 17:00; 0 if open
    std::int32_t rate = 0;  // % per year, valid when refusal == none
};

// Rate on opening: clamp(economy index * 7 / 100, 6, 14), +5 if the loan-surcharge event flag is set.
[[nodiscard]] std::int32_t loan_rate(const GameState& state, const RuleParams& params = {}) noexcept;

// Opening check (9.1). When open, fixes state.bank_rate for this visit.
[[nodiscard]] Opening open(GameState& state, const RuleOptions& rules = {});

// Sum of the loan slots.
[[nodiscard]] std::int32_t loans_total(const GameState& state) noexcept;

// Loan limit: AKTIVA[current column] * 7 / 10 - loans (AKTIVA / 10 * 7 above 306,783,377). May be negative.
// tweak.higher_loan_limit: AKTIVA * percent / 100 - loans (64-bit product, clamped to i32).
// The economy.bank.limit filter runs on the result.
[[nodiscard]] std::int32_t loan_limit(const GameState& state, const RuleOptions& rules = {});
[[nodiscard]] std::int32_t vanilla_loan_limit(const GameState& state, const RuleOptions& rules = {}) noexcept;

// Discount interest paid up front: amount / 100 * rate * term (0 if cash > 1e9; at most 999,999,999).
[[nodiscard]] std::int32_t loan_interest(const GameState& state, std::int32_t amount, std::int32_t rate, unsigned term,
                                         const RuleParams& params = {}) noexcept;

enum class LoanResult : std::uint8_t { ok, amount_zero, rich, no_slot, over_limit };

struct LoanOutcome {
    LoanResult result = LoanResult::ok;
    int slot = -1;
    std::int32_t interest = 0;
    bool big_loan_news = false;  // amount > limit * 7 / 10 (news 0x32, no refusal)
};

// Takes a loan of `amount` units for `term` years (1..3) at state.bank_rate. Call open() first.
[[nodiscard]] LoanOutcome take_loan(GameState& state, std::int32_t amount, unsigned term,
                                    const RuleOptions& rules = {});

// Moves later slots up over empty ones and recomputes state.loans (the window redraw 58ff:031c).
void compact_loans(GameState& state) noexcept;

// Packed date minus 14 days (month lengths by the leap rule of the year the date falls in).
[[nodiscard]] std::uint32_t date_sub_14_days(std::uint32_t packed) noexcept;

// Daily 11:00 job (the loan part of 4178:039e): reminder 14 days before maturity, repayment on the due date.
// fix.economy.leap_day_loans treats a due date 29 February of a non-leap year as 28 February; fix.economy.
// saturating_cash and fix.economy.no_milestone_marker change the repayment as in economy::tax_payment_9h.
void process_loans_11h(GameState& state, Events& events, const RuleOptions& rules = {});
// The due date the 11:00 job compares with (the stored one unless fix.economy.leap_day_loans moves 29 February).
[[nodiscard]] std::uint32_t effective_due(std::uint32_t due, const RuleOptions& rules = {}) noexcept;

}  // namespace oa4::sim::bank
