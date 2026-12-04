#include "oa4/sim/bank.hpp"

#include <algorithm>
#include <cstddef>

#include "oa4/core/log.hpp"
#include "oa4/sim/arith.hpp"

namespace oa4::sim::bank {

std::int32_t loan_rate(const GameState& s) noexcept {
    std::int32_t rate = std::clamp<std::int32_t>(s.economy_index * 7 / 100, 6, 14);
    if (s.flag_loan_surcharge) {
        rate += 5;
    }
    return rate;
}

Opening open(GameState& s, const RuleOptions& rules) {
    OA4_LOG_SCOPE("bank::open", "weekday={} hour={} day_type={} office_hours={}", s.weekday, s.hour, s.day_type,
                  s.office_hours);
    Opening result;
    if (s.flag_bank_closed) {
        result.refusal = Refusal::event_closed;
    } else if (!rules.bank_always_open) {
        if (s.day_type != 0) {
            result.refusal = Refusal::day_type;
            result.text = s.day_type;
        } else if (s.office_hours != 0) {
            result.refusal = s.office_hours == 1 ? Refusal::after_hours : Refusal::before_hours;
            result.text = s.office_hours == 1 ? 7 : 8;
        }
    }
    if (result.refusal == Refusal::none) {
        result.rate = loan_rate(s);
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

std::int32_t loan_limit(const GameState& s) noexcept {
    const std::int32_t aktiva = s.aktiva[fiscal_column(s.month)];
    const std::int32_t base =
        aktiva > 306'783'377 ? aktiva / 10 * 7 : wrap32(static_cast<std::int64_t>(aktiva) * 7) / 10;
    return wrap_sub(base, loans_total(s));
}

std::int32_t loan_interest(const GameState& s, std::int32_t amount, std::int32_t rate, unsigned term) noexcept {
    if (s.cash > kRichCash) {
        return 0;
    }
    const std::int64_t v = static_cast<std::int64_t>(amount / 100) * rate * static_cast<std::int64_t>(term);
    return static_cast<std::int32_t>(std::min<std::int64_t>(v, 999'999'999));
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

LoanOutcome take_loan(GameState& s, std::int32_t amount, unsigned term) {
    OA4_LOG_SCOPE("bank::take_loan", "amount={} term={} rate={} cash={}", amount, term, s.bank_rate, s.cash);
    LoanOutcome out;
    if (s.cash > kRichCash) {
        out.result = LoanResult::rich;
    } else if (amount == 0) {
        out.result = LoanResult::amount_zero;
    } else {
        const auto free_slot =
            std::find_if(s.loan_slots.begin(), s.loan_slots.end(), [](const Loan& l) { return l.empty(); });
        const std::int32_t limit = loan_limit(s);
        if (free_slot == s.loan_slots.end()) {
            out.result = LoanResult::no_slot;
        } else if (amount > limit) {
            out.result = LoanResult::over_limit;
        } else {
            out.big_loan_news = static_cast<std::int64_t>(amount) > static_cast<std::int64_t>(limit) * 7 / 10;
            out.interest = loan_interest(s, amount, s.bank_rate, term);
            free_slot->amount = amount;
            free_slot->due = pack_date(s.year + term, s.month, s.day);
            free_slot->rate = static_cast<std::uint16_t>(s.bank_rate);
            out.slot = static_cast<int>(free_slot - s.loan_slots.begin());
            // Discount loan: the whole interest is paid up front and booked as this year's loan-interest expense.
            s.cash = sat_add(s.cash, static_cast<std::int64_t>(amount) - out.interest);
            s.expense_loan_interest = wrap_add(s.expense_loan_interest, out.interest);
            s.loans = loans_total(s);
        }
    }
    OA4_LOG_DEBUG("sim", "bank::take_loan result={} slot={} interest={} big_news={} limit={} cash={} loans={}",
                  static_cast<int>(out.result), out.slot, out.interest, out.big_loan_news, loan_limit(s), s.cash,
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

void process_loans_11h(GameState& s, Events& events) {
    OA4_LOG_SCOPE("bank::process_loans_11h", "date={}-{}-{} cash={} loans={}", s.year, s.month, s.day, s.cash, s.loans);
    const std::uint32_t today = pack_date(s.year, s.month, s.day);
    for (std::size_t k = 0; k < s.loan_slots.size(); ++k) {
        Loan& loan = s.loan_slots[k];
        if (loan.empty()) {
            continue;
        }
        if (today == date_sub_14_days(loan.due)) {
            OA4_LOG_DEBUG("sim", "loan {} due {:#x}: 14-day reminder (amount {})", k, loan.due, loan.amount);
            events.push_back(
                {EventKind::loan_reminder, static_cast<std::int32_t>(k), static_cast<std::int32_t>(loan.due)});
        }
        if (today == loan.due) {
            if (loan.amount > s.cash) {
                s.milestone_level = 0x11;  // marker that only makes the milestone machine fall back (quirk 9)
            }
            OA4_LOG_DEBUG("sim", "loan {} repaid: amount {} cash {} -> {}", k, loan.amount, s.cash,
                          wrap_sub(s.cash, loan.amount));
            s.cash = wrap_sub(s.cash, loan.amount);  // plain subtraction, no clamping
            s.loans = wrap_sub(s.loans, loan.amount);
            events.push_back({EventKind::loan_repaid, loan.amount, static_cast<std::int32_t>(k)});
            loan = Loan{};
        }
    }
}

}  // namespace oa4::sim::bank
