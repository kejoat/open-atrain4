#include "oa4/sim/bank.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>

#include "oa4/core/log.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/mod_hooks.hpp"

namespace oa4::sim::bank {

std::int32_t loan_rate(const GameState& s, const RuleParams& p) noexcept {
    std::int32_t rate =
        std::clamp<std::int32_t>(s.economy_index * p.bank_rate_factor / 100, p.bank_rate_min, p.bank_rate_max);
    if (s.flag_loan_surcharge) {
        rate += p.bank_rate_surcharge;
    }
    return rate;
}

Opening open(GameState& s, const RuleOptions& rules) {
    OA4_LOG_SCOPE("bank::open", "weekday={} hour={} day_type={} office_hours={}", s.weekday, s.hour, s.day_type,
                  s.office_hours);
    Opening result;
    if (s.flag_bank_closed) {
        result.refusal = Refusal::event_closed;
    } else if (!rules.tweak.bank_always_open) {
        if (s.day_type != 0) {
            result.refusal = Refusal::day_type;
            result.text = s.day_type;
        } else if (s.office_hours != 0) {
            result.refusal = s.office_hours == 1 ? Refusal::after_hours : Refusal::before_hours;
            result.text = s.office_hours == 1 ? 7 : 8;
        }
    }
    if (hooks::active(rules, HookId::economy_bank_open)) {
        const bool vanilla_open = result.refusal == Refusal::none;
        const bool open_now =
            hooks::filter(rules, HookId::economy_bank_open, vanilla_open ? 1 : 0,
                          {s.day_type, s.office_hours, static_cast<std::int64_t>(result.refusal)}, s) != 0;
        if (open_now && !vanilla_open) {
            result = {};
        } else if (!open_now && vanilla_open) {
            result.refusal = Refusal::event_closed;  // a mod closed it: the news-event message
        }
    }
    if (result.refusal == Refusal::none) {
        result.rate = hooks::filter(rules, HookId::economy_bank_rate, loan_rate(s, rules.params),
                                    {s.economy_index, s.flag_loan_surcharge ? 1 : 0}, s);
        s.bank_rate = result.rate;
    }
    OA4_LOG_DEBUG("sim", "bank::open refusal={} text={} rate={} (index {} surcharge {})",
                  static_cast<int>(result.refusal), result.text, result.rate, s.economy_index, s.flag_loan_surcharge);
    return result;
}

std::int32_t loans_total(const GameState& s) noexcept {
    std::int32_t sum = 0;
    for (const Loan& l : s.loan_slots) {
        sum = wrap_add(sum, l.amount);
    }
    return sum;
}

std::int32_t loan_limit(const GameState& s, const RuleOptions& rules) {
    const std::int32_t limit = vanilla_loan_limit(s, rules);
    return hooks::filter(rules, HookId::economy_bank_limit, limit, {s.aktiva[fiscal_column(s.month)], loans_total(s)},
                         s);
}

std::int32_t vanilla_loan_limit(const GameState& s, const RuleOptions& rules) noexcept {
    // AKTIVA is 64-bit with tweak.cash_64bit (#152); the loan fields stay i32, so the limit is clamped to i32 and the
    // original's formula sees AKTIVA clamped (identical without the tweak).
    const std::int64_t wide = s.aktiva[fiscal_column(s.month)];
    const std::int32_t aktiva = clamp_i32(wide);
    if (rules.tweak.higher_loan_limit) {
        const std::int64_t base =
            wide * rules.tweak.loan_limit_percent / 100 - static_cast<std::int64_t>(loans_total(s));
        return static_cast<std::int32_t>(std::clamp<std::int64_t>(base, std::numeric_limits<std::int32_t>::min(),
                                                                  std::numeric_limits<std::int32_t>::max()));
    }
    const RuleParams& p = rules.params;
    // The original divides first when aktiva x 7 would overflow i32 (above 306,783,377 = (2^31 - 1) / 7 - 1).
    const std::int32_t threshold = std::numeric_limits<std::int32_t>::max() / std::max(p.bank_limit_numerator, 1) - 1;
    const std::int32_t base = aktiva > threshold ? aktiva / p.bank_limit_denominator * p.bank_limit_numerator
                                                 : wrap32(static_cast<std::int64_t>(aktiva) * p.bank_limit_numerator) /
                                                       p.bank_limit_denominator;
    return wrap_sub(base, loans_total(s));
}

std::int32_t loan_interest(const GameState& s, std::int32_t amount, std::int32_t rate, unsigned term,
                           const RuleParams& p) noexcept {
    const std::int64_t v = static_cast<std::int64_t>(amount / 100) * rate * static_cast<std::int64_t>(term);
    if (!currency_rules(p.currency).interest_cap) {
        return wrap32(v);  // English floppy: a plain 32-bit product, no rich-cash test, no cap (#274)
    }
    if (s.cash > p.bank_rich_cash) {
        return 0;
    }
    return static_cast<std::int32_t>(std::min<std::int64_t>(v, p.bank_max_interest));
}

void compact_loans(GameState& s) noexcept {
    std::size_t out = 0;
    for (std::size_t in = 0; in < s.loan_slots.size(); ++in) {
        if (!s.loan_slots[in].empty()) {
            if (out != in) {
                s.loan_slots[out] = s.loan_slots[in];
                s.loan_slots[in] = Loan{};
            }
            ++out;
        }
    }
    s.loans = loans_total(s);
}

LoanOutcome take_loan(GameState& s, std::int32_t amount, unsigned term, const RuleOptions& rules) {
    OA4_LOG_SCOPE("bank::take_loan", "amount={} term={} rate={} cash={}", amount, term, s.bank_rate, s.cash);
    LoanOutcome out;
    const bool rich = s.cash > rules.params.bank_rich_cash;
    // The English floppy's loan_take tests the amount and the free slot before the rich cash (#274).
    const bool floppy_order = currency_rules(rules.params.currency).loan_slot_dialog;
    const bool slots_full = std::ranges::none_of(s.loan_slots, [](const Loan& l) { return l.empty(); });
    if (floppy_order && amount == 0) {
        out.result = LoanResult::amount_zero;
    } else if (floppy_order && slots_full) {
        out.result = LoanResult::no_slot;
    } else if (rich) {
        out.result = LoanResult::rich;
    } else if (amount == 0) {
        out.result = LoanResult::amount_zero;
    } else {
        const auto free_slot =
            std::find_if(s.loan_slots.begin(), s.loan_slots.end(), [](const Loan& l) { return l.empty(); });
        const std::int32_t limit = loan_limit(s, rules);
        if (free_slot == s.loan_slots.end()) {
            out.result = LoanResult::no_slot;
        } else if (amount > limit) {
            out.result = LoanResult::over_limit;
        } else {
            out.big_loan_news = static_cast<std::int64_t>(amount) > static_cast<std::int64_t>(limit) *
                                                                        rules.params.bank_big_loan_numerator /
                                                                        rules.params.bank_big_loan_denominator;
            out.interest = loan_interest(s, amount, s.bank_rate, term, rules.params);
            free_slot->amount = amount;
            free_slot->due = pack_date(s.year + term, s.month, s.day);
            free_slot->rate = static_cast<std::uint16_t>(s.bank_rate);
            out.slot = static_cast<int>(free_slot - s.loan_slots.begin());
            // Discount loan: the whole interest is paid up front and booked as this year's loan-interest expense.
            s.cash = economy::cash_sat(s, static_cast<std::int64_t>(amount) - out.interest);
            s.expense_loan_interest = economy::money_add(s, s.expense_loan_interest, out.interest);
            s.loans = loans_total(s);
        }
    }
    OA4_LOG_DEBUG("sim", "bank::take_loan result={} slot={} interest={} big_news={} limit={} cash={} loans={}",
                  static_cast<int>(out.result), out.slot, out.interest, out.big_loan_news, loan_limit(s, rules), s.cash,
                  s.loans);
    return out;
}

std::uint32_t date_sub_14_days(std::uint32_t packed) noexcept {
    unsigned year = packed >> 16U;
    unsigned month = (packed >> 8U) & 0xFFU;
    int day = static_cast<int>(packed & 0xFFU) - 14;
    if (day < 1) {
        if (month <= 1) {
            month = 12;
            year = year > 0 ? year - 1 : 0;
        } else {
            --month;
        }
        day += static_cast<int>(days_in_month(year, month));
    }
    return pack_date(year, month, static_cast<unsigned>(day));
}

std::uint32_t effective_due(std::uint32_t due, const RuleOptions& rules) noexcept {
    const unsigned year = due >> 16U;
    if (rules.fix.leap_day_loans && ((due >> 8U) & 0xFFU) == 2 && (due & 0xFFU) == 29 && days_in_month(year, 2) < 29) {
        return pack_date(year, 2, 28);
    }
    return due;
}

void process_loans_11h(GameState& s, Events& events, const RuleOptions& rules) {
    OA4_LOG_SCOPE("bank::process_loans_11h", "date={}-{}-{} cash={} loans={}", s.year, s.month, s.day, s.cash, s.loans);
    const std::uint32_t today = pack_date(s.year, s.month, s.day);
    for (std::size_t k = 0; k < s.loan_slots.size(); ++k) {
        Loan& loan = s.loan_slots[k];
        if (loan.empty()) {
            continue;
        }
        const std::uint32_t due = effective_due(loan.due, rules);
        if (today == date_sub_14_days(due)) {
            OA4_LOG_DEBUG("sim", "loan {} due {:#x}: 14-day reminder (amount {})", k, loan.due, loan.amount);
            hooks::post(events, rules,
                        {EventKind::loan_reminder, static_cast<std::int32_t>(k), static_cast<std::int32_t>(loan.due)});
        }
        if (today == due) {
            if (loan.amount > s.cash && !rules.fix.no_milestone_marker) {
                s.milestone_level = 0x11;  // marker that only makes the milestone machine fall back (quirk 9)
            }
            const std::int64_t before = s.cash;
            // Plain subtraction, no clamping (fix.economy.saturating_cash: the clamped add of the bookings).
            s.cash = economy::cash_plain(s, -static_cast<std::int64_t>(loan.amount), rules.fix.saturating_cash);
            OA4_LOG_DEBUG("sim", "loan {} repaid: amount {} cash {} -> {}", k, loan.amount, before, s.cash);
            s.loans = wrap_sub(s.loans, loan.amount);
            hooks::post(events, rules, {EventKind::loan_repaid, loan.amount, static_cast<std::int32_t>(k)});
            loan = Loan{};
        }
    }
}

}  // namespace oa4::sim::bank
