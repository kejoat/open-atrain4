#include "oa4/sim/economy.hpp"

#include <algorithm>
#include <array>
#include <limits>

#include "oa4/core/log.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/bank.hpp"
#include "oa4/sim/clock.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/mod_hooks.hpp"

namespace oa4::sim::economy {

namespace {

constexpr unsigned kDay = 0;
constexpr unsigned kMonth = 1;
constexpr unsigned kYear = 2;
constexpr std::int32_t kWinClampCash = 2'000'000'000;  // check_game_end 1177:1c84 (a constant, not economy.cash.max)

std::size_t idx(Category cat) {
    return static_cast<std::size_t>(cat);
}

// Cash milestone thresholds (11): index = current level (economy.milestone.<n>.up / .down rule keys).
struct Milestone {
    std::int32_t up_above;
    std::int32_t down_below;
    std::int32_t message;  // billions of DM on the way up from this level
};
constexpr std::array<std::int32_t, 6> kMilestoneMessages{1, 5, 10, 15, 17, 0};

Milestone milestone(const RuleParams& p, unsigned level) {
    return {level < 5 ? p.milestone_up[level] : 0, level >= 1 ? p.milestone_down[level - 1] : 0,
            kMilestoneMessages[level]};
}

// Second machine (DS:0x0FBE) on the track length DS:0x16A8, one step per check (economy.md 11): level L < 4 goes up
// when the length exceeds up[L] (message); then level 1..4 goes down to L - 1 when the length is below down[L - 1],
// tested with the level the check started at. A level above 4 drops by one, a negative one (as i16) becomes 0.
void milestone2_step(GameState& s, Events& events, const RuleParams& p) {
    const auto level = static_cast<std::int16_t>(s.milestone2_level);
    const std::int32_t length = static_cast<std::int16_t>(s.track_length);
    if (level < 0 || level > 4) {
        s.milestone2_level = level < 0 ? 0 : static_cast<std::uint16_t>(level - 1);
        OA4_LOG_DEBUG("sim", "track milestone: level {} out of range -> {}", level, s.milestone2_level);
        return;
    }
    const auto l = static_cast<std::size_t>(level);
    if (l < p.milestone2_length.size() && length > p.milestone2_length[l]) {
        s.milestone2_level = static_cast<std::uint16_t>(l + 1);
        OA4_LOG_DEBUG("sim", "track milestone up: level {} (track length {})", s.milestone2_level, length);
        events.push_back({EventKind::milestone2, s.milestone2_level, length});
    }
    if (l >= 1 && length < p.milestone2_down[l - 1]) {
        s.milestone2_level = static_cast<std::uint16_t>(l - 1);
        OA4_LOG_DEBUG("sim", "track milestone down: level {} -> {} (track length {})", l, l - 1, length);
    }
}

}  // namespace

void apply_rule_limits(GameState& s, const RuleOptions& rules) noexcept {
    const std::int64_t max = rules.cash_max();
    // A rule patch with min > max would make the clamp undefined: the floor then follows the cap.
    s.limits = {.cash_min = std::min<std::int64_t>(rules.params.cash_min, max),
                .cash_max = max,
                .saturate_all = rules.saturating_money()};
}

std::int64_t cash_sat(const GameState& s, std::int64_t v) noexcept {
    // Both stay far below the i64 limit (cash <= kCashMax64, v a booking or a sum of a few i32 values): no overflow.
    return std::clamp<std::int64_t>(s.cash + v, s.limits.cash_min, s.limits.cash_max);
}

std::int64_t cash_plain(const GameState& s, std::int64_t v, bool saturate) noexcept {
    return saturate || s.limits.saturate_all ? cash_sat(s, v) : wrap32(s.cash + v);
}

std::int32_t money_add(const GameState& s, std::int32_t a, std::int64_t v) noexcept {
    const std::int64_t r = static_cast<std::int64_t>(a) + v;
    if (!s.limits.saturate_all) {
        return wrap32(r);
    }
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(r, std::numeric_limits<std::int32_t>::min(),
                                                              std::numeric_limits<std::int32_t>::max()));
}

void book_income(GameState& s, Category cat, std::int32_t v) {
    OA4_LOG_TRACE("sim", "book_income cat={} v={} cash={}", idx(cat), v, s.cash);
    s.cash = cash_sat(s, v);
    for (unsigned p : {kDay, kMonth, kYear}) {
        auto& slot = s.income[idx(cat)][p][0];
        slot = sat_add(slot, v);
    }
}

void book_expense(GameState& s, Category cat, std::int32_t v) {
    OA4_LOG_TRACE("sim", "book_expense cat={} v={} cash={}", idx(cat), v, s.cash);
    s.cash = cash_sat(s, -static_cast<std::int64_t>(v));
    for (unsigned p : {kDay, kMonth, kYear}) {
        auto& slot = s.expense[idx(cat)][p][0];
        slot = sat_add(slot, v);
    }
}

void accounts_roll(GameState& s, unsigned period) {
    if (period > 2) {
        OA4_LOG_FATAL("sim", "accounts_roll: invalid period {} (year {} month {} day {})", period, s.year, s.month,
                      s.day);
        return;
    }
    OA4_LOG_TRACE("sim", "accounts_roll period={} cash={}", period, s.cash);
    const auto shift = [period](auto& h) {
        auto& row = h[period];
        for (std::size_t age = 11; age >= 1; --age) {
            row[age] = row[age - 1];
        }
    };
    shift(s.cash_hist);
    s.cash_hist[period][0] = s.cash;
    for (auto& h : s.income) {
        shift(h);
        h[period][0] = 0;
    }
    for (auto& h : s.expense) {
        shift(h);
        h[period][0] = 0;
    }
}

void station_upkeep(GameState& s, const RuleOptions& rules) {
    std::int64_t total_stations = 0;
    std::int64_t total_stops = 0;
    for (const Station& st : s.stations) {
        if (!st.active) {
            continue;
        }
        const RuleParams& p = rules.params;
        std::int32_t cost = st.size_class() < 4 ? p.upkeep_station_small : p.upkeep_station_large;
        if (((st.word3a >> 4U) & 3U) == 3U) {
            cost += p.upkeep_station_extra;
        }
        if (((st.word3a >> 10U) & 3U) == 3U) {
            cost += p.upkeep_station_extra;
        }
        book_expense(s, Category::trains, cost);
        total_stations += cost;
    }
    for (std::size_t i = 0; i < s.bus_stops.size(); ++i) {
        if (!s.bus_stops[i].active) {
            continue;
        }
        // Quirk 3: the size class comes from the station table at the stop's index.
        const unsigned size =
            rules.fix.stop_upkeep_size ? (s.bus_stops[i].byte3 >> 4U) & 7U : s.stations[i].size_class();
        const std::int32_t cost = size < 4 ? rules.params.upkeep_stop_small : rules.params.upkeep_stop_large;
        book_expense(s, Category::buses, cost);
        total_stops += cost;
    }
    OA4_LOG_DEBUG("sim", "station_upkeep stations={} stops={} cash={}", total_stations, total_stops, s.cash);
}

std::int32_t vehicle_book_value(std::uint16_t price, std::uint8_t model, std::uint8_t b, bool discount,
                                std::int32_t divisor) noexcept {
    const std::int64_t f = model < 33 ? 3 : 6;
    std::int64_t v = static_cast<std::int64_t>(price) * (static_cast<std::int64_t>(b) - 2) / f;
    v = (v + price) * 333 / divisor;
    if (discount) {
        v = v * 6 / 10;
    }
    return wrap32(v);
}

void assets_monthly_valuation(GameState& s, World& world, const RuleOptions& rules) {
    OA4_LOG_SCOPE("assets_monthly_valuation", "date={}-{}-{} cash={}", s.year, s.month, s.day, s.cash);
    std::int32_t shares = 0;
    std::uint32_t held_total = 0;
    for (std::size_t i = 0; i < kCompanyCount; ++i) {
        shares = sat_add(shares, static_cast<std::int64_t>(s.shares_held[i]) * s.share_price[i]);
        held_total += s.shares_held[i];
    }
    s.shares = shares;
    s.shares_total = static_cast<std::uint16_t>(held_total);
    s.loans = bank::loans_total(s);
    s.land = s.land_sum;

    std::int32_t buildings = 0;
    for (const Station& st : s.stations) {
        if (!st.active) {
            continue;
        }
        std::int64_t v = st.size_class() < 4 ? rules.params.value_station_small : rules.params.value_station_large;
        if ((st.word3a & (1U << 12U)) != 0) {
            v *= 3;
        } else if ((st.word3a & (1U << 6U)) != 0) {
            v *= 2;
        }
        buildings = sat_add(buildings, v);
    }
    for (const BusStop& stop : s.bus_stops) {
        if (stop.active) {
            buildings = sat_add(
                buildings, (stop.byte3 & 0x0FU) != 0 ? rules.params.value_stop_built : rules.params.value_stop_plain);
        }
    }
    s.buildings = buildings;

    std::int32_t vehicles = 0;
    const bool discount = s.vehicle_value_discount && !rules.fix.vehicle_value_sell_mode;
    for (const VehicleSlot& v : s.vehicle_records) {
        if (v.model != 0) {
            vehicles = sat_add(vehicles, vehicle_book_value(world.vehicle_price(v.model), v.model, v.b, discount,
                                                            money_divisor(rules.params)));
        }
    }
    s.vehicles = vehicles;
    s.subsidiaries = world.subsidiary_value_total();
    OA4_LOG_DEBUG("sim", "assets: land={} buildings={} vehicles={} subsidiaries={} shares={} loans={} (held {})",
                  s.land, s.buildings, s.vehicles, s.subsidiaries, s.shares, s.loans, s.shares_total);
}

void balance_sheet_update(GameState& s, const RuleOptions& rules) {
    OA4_LOG_SCOPE("balance_sheet_update", "date={}-{}-{} cash={}", s.year, s.month, s.day, s.cash);
    if (s.month < 1 || s.month > 12) {
        OA4_LOG_FATAL("sim", "balance_sheet_update: invalid month {} (year {} day {} cash {})", s.month, s.year, s.day,
                      s.cash);
        return;
    }
    const std::size_t col = fiscal_column(s.month);
    // Plain i32 like the original; in endless play (limits.saturate_all) the sums are exact in 64 bits and every stored
    // value is clamped to the i32 range, so nothing wraps (#58).
    const bool exact = s.limits.saturate_all;
    const auto fit = [exact](std::int64_t v) { return exact ? clamp_i32(v) : wrap32(v); };
    // The values that hold cash (aktiva, profit, capital) keep 64 bits with tweak.cash_64bit (#152).
    const bool wide = rules.tweak.cash_64bit;
    const auto fit_wide = [&fit, wide](std::int64_t v) -> std::int64_t { return wide ? v : fit(v); };
    std::int64_t revenue = 0;
    std::int64_t expenses = 0;
    for (std::size_t c = 0; c < 3; ++c) {
        revenue += s.income[c][kYear][0];
        expenses += s.expense[c][kYear][0];
    }
    revenue += static_cast<std::int64_t>(s.sales_gain) + s.interest_income;
    expenses += static_cast<std::int64_t>(s.expense_misc) + s.expense_fees + s.expense_loan_interest;
    s.revenue_col[col] = fit(revenue);
    s.expenses_col[col] = fit(expenses);
    // Wrapped, the original subtracts the wrapped sums; the exact form uses the 64-bit ones.
    s.ytd_profit = exact ? fit(revenue - expenses) : wrap_sub(s.revenue_col[col], s.expenses_col[col]);

    std::int64_t aktiva = s.cash;  // cash <= kCashMax64: the sum of six values cannot overflow
    for (std::int32_t part : {s.land, s.buildings, s.vehicles, s.subsidiaries, s.shares}) {
        aktiva += part;
    }
    if (!exact) {
        aktiva = wrap32(aktiva);  // i32 sum mod 2^32 like the original's adds
    }
    s.aktiva[col] = fit_wide(aktiva);
    s.income_tax = fit(static_cast<std::int64_t>(std::max(s.ytd_profit, 0) / rules.params.tax_income_divisor) +
                       rules.params.tax_income_minimum);
    s.wealth_tax = fit(fit(aktiva - s.shares - s.vehicles - s.cash) / rules.params.tax_wealth_divisor);
    const std::int64_t liabilities = static_cast<std::int64_t>(s.wealth_tax) + s.income_tax + s.loans;
    s.liabilities[col] = fit(liabilities);
    s.profit = fit_wide((exact ? aktiva - liabilities : s.aktiva[col] - s.liabilities[col]) - s.stammkapital);
    s.capital[col] = fit_wide(s.profit + s.stammkapital);
    if (s.min_cash == 0 || s.cash < s.min_cash) {
        s.min_cash = s.cash;
    }
    OA4_LOG_DEBUG("sim",
                  "balance col={} revenue={} expenses={} ytd={} aktiva={} income_tax={} wealth_tax={} "
                  "liabilities={} profit={} min_cash={}",
                  col, s.revenue_col[col], s.expenses_col[col], s.ytd_profit, s.aktiva[col], s.income_tax, s.wealth_tax,
                  s.liabilities[col], s.profit, s.min_cash);
}

void land_valuation_start(GameState& s) {
    OA4_LOG_DEBUG("sim", "land valuation starts (day {} month {} year {})", s.day, s.month, s.year);
    s.land_valuation_active = true;
    s.land_sum = 0;
    s.land_row = 0;
}

void land_valuation_row(GameState& s, World& world, const RuleOptions& rules) {
    if (!s.land_valuation_active) {
        return;
    }
    const std::int32_t v = world.land_row_value(s.land_row);
    s.land_sum = sat_add(s.land_sum, v);
    OA4_LOG_TRACE("sim", "land row {} value {} sum {}", s.land_row, v, s.land_sum);
    // DS:0x15EC counts 1..127 and ends when it exceeds 127: rows 0..126 only, row 127 is never valued (quirk).
    const unsigned rows = rules.fix.land_last_row ? kLandRows : kLandRows - 1;
    if (++s.land_row >= rows) {
        s.land = s.land_sum;
        s.land_valuation_active = false;
        OA4_LOG_DEBUG("sim", "land valuation done: land={} ({}-{}-{} {}:00)", s.land, s.year, s.month, s.day, s.hour);
    }
}

void tax_payment_9h(GameState& s, Events& events, const RuleOptions& rules) {
    if (s.month < 4 || s.month > 6) {
        s.tax_due = 0;
        return;
    }
    if (s.month == 6 && s.day == 1) {
        const std::int32_t due = hooks::filter(rules, HookId::economy_tax_pay, s.tax_due, {s.tax_due, s.cash}, s);
        if (rules.tweak.no_tax) {
            OA4_LOG_DEBUG("sim", "tax: tweak.no_tax, due {} not paid", due);
        } else {
            if (due > s.cash && !rules.fix.no_milestone_marker) {
                s.milestone_level = 0x10;  // quirk 9: only makes the milestone machine fall back
            }
            const std::int64_t before = s.cash;
            // Plain subtraction, no clamping (fix.economy.saturating_cash: the clamped add of the bookings).
            s.cash = cash_plain(s, -static_cast<std::int64_t>(due), rules.fix.saturating_cash);
            OA4_LOG_DEBUG("sim", "tax paid: due={} cash {} -> {}", due, before, s.cash);
            hooks::post(events, rules, {EventKind::tax_paid, due, 0});
        }
        s.tax_due = 0;
    }
}

void on_game_loaded(GameState& s, const RuleOptions& rules) {
    const unsigned last = rules.fix.keep_tax_on_load ? 6 : 5;
    if (s.month < 4 || s.month > last) {
        OA4_LOG_DEBUG("sim", "game loaded in month {}: tax due {} cleared (quirk 7)", s.month, s.tax_due);
        s.tax_due = 0;
    }
}

void deposit_interest(GameState& s, Events& events, const RuleOptions& rules) {
    // One payment is at most the i32 maximum (the hook value; only reachable with tweak.cash_64bit, #152).
    const std::int32_t interest = hooks::filter(rules, HookId::economy_deposit_interest,
                                                clamp_i32(s.min_cash / rules.params.interest_divisor), {s.min_cash}, s);
    OA4_LOG_DEBUG("sim", "deposit interest: min_cash={} interest={} cash={}", s.min_cash, interest, s.cash);
    s.cash = cash_plain(s, interest, rules.fix.saturating_cash);
    if (interest < 0 && rules.tweak.no_bankruptcy) {
        // Overdraft interest (#166): only reachable with negative cash; booked as an interest expense (0x137C) so
        // the report shows it under the expenses instead of as negative income. Classic never gets here.
        OA4_LOG_DEBUG("sim", "overdraft interest: {} booked as interest expense", -static_cast<std::int64_t>(interest));
        s.expense_loan_interest = money_add(s, s.expense_loan_interest, -static_cast<std::int64_t>(interest));
    } else {
        s.interest_income = money_add(s, s.interest_income, interest);
    }
    s.min_cash = 0;
    hooks::post(events, rules, {EventKind::interest_paid, interest, 0});
}

void dividends(GameState& s, Events& events, const RuleOptions& rules) {
    std::int32_t sum = 0;
    for (std::size_t i = 0; i < kCompanyCount; ++i) {
        const std::int32_t held = s.shares_held[i];
        if (held == 0) {
            continue;
        }
        // Unsigned 16-bit difference: a falling price wraps to the maximum rate (quirk 5).
        const std::int32_t diff = rules.fix.dividend_signed_change
                                      ? static_cast<std::int32_t>(s.share_price[i]) - s.share_price2[i]
                                      : static_cast<std::uint16_t>(s.share_price[i] - s.share_price2[i]);
        const RuleParams& p = rules.params;
        const std::int32_t r = hooks::filter(rules, HookId::economy_dividend_rate,
                                             std::clamp<std::int32_t>(diff / p.dividend_divisor + p.dividend_base,
                                                                      p.dividend_rate_min, p.dividend_rate_max),
                                             {static_cast<std::int64_t>(i), s.share_price[i], s.share_price2[i]}, s);
        const std::int32_t dividend = held * p.dividend_per_share * r / 100;
        OA4_LOG_TRACE("sim", "dividend company={} held={} price={} price2={} r={} -> {}", i, held, s.share_price[i],
                      s.share_price2[i], r, dividend);
        sum = money_add(s, sum, dividend);
    }
    OA4_LOG_DEBUG("sim", "dividends total={} cash={}", sum, s.cash);
    s.cash = cash_plain(s, sum, rules.fix.saturating_cash);
    s.interest_income = money_add(s, s.interest_income, sum);
    hooks::post(events, rules, {EventKind::dividends_paid, sum, 0});
}

void economy_index_drift(GameState& s, Rng& rng, const RuleOptions& rules) {
    const std::int32_t r = rng.random_range(1, 100, Rng::game_clock_term(s.hour, s.sub_tick));
    std::int32_t index = s.economy_index;
    const RuleParams& p = rules.params;
    if (r > p.index_drift_threshold) {
        if (s.economy_phase < 2) {
            index += (r - 100) * 3;
        } else if (s.economy_phase < 4) {
            index += r - 100;
        } else {
            index += (100 - r) * 2;
        }
        index = std::clamp<std::int32_t>(index, p.index_min, p.index_max);
    }
    OA4_LOG_DEBUG("sim", "economy index drift: r={} phase={} index {} -> {}", r, s.economy_phase, s.economy_index,
                  index);
    s.economy_index = static_cast<std::int16_t>(index);
}

void hourly(GameState& s, World& world, Rng& rng, Events& events, const RuleOptions& rules) {
    OA4_LOG_SCOPE("sim_hourly", "date={}-{}-{} hour={} cash={}", s.year, s.month, s.day, s.hour, s.cash);
    switch (s.hour) {
        case 0:
            s.day_type = clock::calendar_day_type(s, rules);
            break;
        case 9:
            tax_payment_9h(s, events, rules);
            break;
        case 10:
            if (s.weekday == 1) {
                world.on_market_event(s);
            }
            if (s.month == 7 && s.day == 1) {
                dividends(s, events, rules);
            }
            break;
        case 11:
            if (s.day == 24) {
                deposit_interest(s, events, rules);
            }
            bank::process_loans_11h(s, events, rules);
            break;
        case 22:
            economy_index_drift(s, rng, rules);
            break;
        default:
            break;
    }
    land_valuation_row(s, world, rules);
    world.on_hour(s);
}

void daily(GameState& s, World& world, Events& events, const RuleOptions& rules) {
    OA4_LOG_SCOPE("sim_daily", "date={}-{}-{} cash={}", s.year, s.month, s.day, s.cash);
    const bool first_of_month = s.day == 1;
    const bool april_first = first_of_month && s.month == 4;

    if (first_of_month && rules.tweak.monthly_payment && !s.new_game_setup) {
        // Comfort option: plain cash, not booked as income (so not taxed).
        const std::int64_t before = s.cash;
        s.cash = cash_sat(s, rules.tweak.monthly_payment_amount);
        OA4_LOG_DEBUG("sim", "tweak.monthly_payment: cash {} -> {}", before, s.cash);
    }
    if (first_of_month) {
        std::vector<SubsidiaryMonth> results;
        world.subsidiary_month_results(results);
        for (std::size_t k = 0; k < results.size(); ++k) {
            const SubsidiaryMonth& r = results[k];
            const std::int32_t margin =
                hooks::filter(rules, HookId::economy_monthly_result, r.r, {static_cast<std::int64_t>(k), r.m}, s);
            book_income(s, Category::subsidiaries, wrap32(100 * static_cast<std::int64_t>(r.m)));
            book_expense(s, Category::subsidiaries, wrap32(100 * (static_cast<std::int64_t>(r.m) - margin)));
        }
        assets_monthly_valuation(s, world, rules);
    }
    if (april_first && !s.new_game_setup) {
        // Close the fiscal year: column 11 now holds the finished year.
        balance_sheet_update(s, rules);
        const std::int32_t profit = wrap_sub(s.revenue_col[11], s.expenses_col[11]);
        std::int32_t text = 0x6F;
        if (profit < 0) {
            text = 0x6D;
        } else if (profit >= s.expenses_col[11] / 10) {
            text = 0x6E;
        }
        OA4_LOG_DEBUG("sim", "annual report: profit={} expenses={} text={:#x}", profit, s.expenses_col[11], text);
        hooks::post(events, rules, {EventKind::annual_report, profit, text});
        world.on_fiscal_year_close(s);
    }
    world.on_daily_start(s);
    accounts_roll(s, kDay);
    if (s.weekday == 5) {
        world.on_weekday5(s);
    }
    if (s.day == 20) {
        land_valuation_start(s);
    }
    if (first_of_month) {
        world.on_month_start(s);
        // DS:0x15FC, the subsidiary sales counter: -3, not below 0 (main-loop.md step 6); the same in every edition
        // (verified in the floppy build, #280); its learning mode on map 1 takes one more (verified 10 -> 6, #281).
        s.subsidiary_sales =
            static_cast<std::int16_t>(std::max(0, s.subsidiary_sales - (world.learning_mode() ? 4 : 3)));
        accounts_roll(s, kMonth);
        if (april_first) {
            accounts_roll(s, kYear);
            s.tax_due = hooks::filter(rules, HookId::economy_tax_due, wrap_sub(s.liabilities[11], s.loans),
                                      {s.liabilities[11], s.loans}, s);
            OA4_LOG_DEBUG("sim", "tax due fixed: {} (liabilities {} - loans {})", s.tax_due, s.liabilities[11],
                          s.loans);
            // The city statistics move one year back, the live population (index 0) included; also at a new game,
            // this part is not gated by DS:0x255A (economy.md 7 step 4).
            std::copy_backward(s.population_history.begin(), s.population_history.end() - 1,
                               s.population_history.end());
            for (std::size_t c = 0; c < 11; ++c) {
                s.expenses_col[c] = s.liabilities[c] = s.revenue_col[c] = 0;
                s.aktiva[c] = s.capital[c] = 0;
            }
            s.sales_gain = s.interest_income = 0;
            s.expense_misc = s.expense_fees = s.expense_loan_interest = 0;
        }
    }
    station_upkeep(s, rules);
    balance_sheet_update(s, rules);
}

Outcome check_game_end(GameState& s, Events& events, const RuleOptions& rules, World* world) {
    OA4_LOG_SCOPE("check_game_end", "cash={} level={} year_overflow={} takeover={}", s.cash, s.milestone_level,
                  s.year_overflow, s.takeover);
    const TweakOptions& t = rules.tweak;
    const bool win_ends_game = currency_rules(rules.params.currency).win_ends_game;
    if (s.cash >= rules.params.win_cash && !t.no_win) {
        if (win_ends_game) {
            OA4_LOG_INFO("sim", "game won: cash {} units", s.cash);
            events.push_back({EventKind::game_won, clamp_i32(s.cash), 0});
            return Outcome::won;
        }
        // English floppy (#280, verified headless): news 0x3A (shown once, its used bit), no ending.
        OA4_LOG_DEBUG("sim", "win cash reached ({} units): news 0x3A, the floppy edition plays on", s.cash);
        if (world != nullptr) {
            world->on_win_news(s);
        }
    }
    // The takeover (news 0x17) sets the same game-over bit as the year overflow (city-and-market.md 7). Each end
    // condition can be switched off on its own (#58); the bits stay as the original sets them.
    const bool takeover = s.takeover && !t.no_takeover;
    const bool year_over = s.year_overflow && !s.takeover && !t.no_year_limit;
    const bool bankrupt = s.cash <= 0 && !t.no_bankruptcy;
    if (bankrupt || takeover || year_over) {
        s.fast_forward = false;
        const std::int32_t reason = takeover ? 2 : (year_over ? 1 : 0);
        const char* const why = takeover    ? "hostile takeover (news 0x17 set the game-over bit)"
                                : year_over ? "year 999 rolled over (game-over bit)"
                                            : "bankrupt (cash <= 0)";
        OA4_LOG_INFO("sim", "game lost, reason {} = {}: cash {} units, A-IV shares held {}, {:03}-{:02}-{:02} {:02}:00",
                     reason, why, s.cash, s.shares_held[0], s.year, s.month, s.day, s.hour);
        events.push_back({EventKind::game_lost, clamp_i32(s.cash), reason});
        return Outcome::lost;
    }
    // The 2,000,000,000 clamp of check_game_end, unreachable where the win ends the game (economy.md 2); 1177:1c74,
    // before the fast-forward test).
    if (!win_ends_game && !t.cash_64bit && s.cash >= kWinClampCash) {
        s.cash = kWinClampCash;
    }
    if (s.fast_forward) {
        return Outcome::running;
    }
    if (s.milestone_level > 5) {
        s.milestone_level = 5;
        --s.milestone_level;  // 0x10/0x11 markers fall back to level 4
    }
    const Milestone m = milestone(rules.params, s.milestone_level);
    if (s.milestone_level < 5 && s.cash > m.up_above) {
        OA4_LOG_DEBUG("sim", "milestone up: level {} -> {} (cash {}, {} billion)", s.milestone_level,
                      s.milestone_level + 1, s.cash, m.message);
        hooks::post(events, rules, {EventKind::milestone, m.message, 0});
        ++s.milestone_level;
    } else if (s.milestone_level > 0 && s.cash < m.down_below) {
        OA4_LOG_DEBUG("sim", "milestone down: level {} -> {} (cash {})", s.milestone_level, s.milestone_level - 1,
                      s.cash);
        --s.milestone_level;
    }
    milestone2_step(s, events, rules.params);
    return Outcome::running;
}

std::uint16_t scenario_share_count(unsigned scenario, const RuleParams& params) noexcept {
    const auto& shares = params.scenario_held_shares;
    return scenario >= 1 && scenario <= shares.size() ? static_cast<std::uint16_t>(shares[scenario - 1]) : 0;
}

void start_new_game(GameState& s, World& world, Events& events, const NewGameMapValues& map, const RuleOptions& rules) {
    OA4_LOG_SCOPE("start_new_game", "stammkapital={} profit={} loans={} scenario={} weekday={}", map.stammkapital,
                  map.profit, map.loans, map.scenario, s.weekday);
    const std::int32_t divisor = rules.params.newgame_map_divisor;
    // Step 2 (5051:000c): a project still in state 0 has no valid pick (super-projects.md 2).
    for (SuperProject& p : s.super_projects) {
        if (p.state == 0) {
            p.level = -1;
        }
    }
    s.cash = map.start_cash.value_or(rules.params.newgame_cash);
    if (rules.tweak.start_capital) {  // once, at the start only (issue #137)
        OA4_LOG_INFO("sim", "tweak.start_capital: start cash {} units instead of {}", rules.tweak.start_capital_amount,
                     s.cash);
        s.cash = rules.tweak.start_capital_amount;
    }
    s.stammkapital = map.stammkapital / divisor;
    s.profit = map.profit / divisor;
    s.loans = map.loans / divisor;
    for (Loan& l : s.loan_slots) {
        l.amount /= divisor;
    }
    s.sales_gain = 0;
    // Step 4 draws with the clock the loader left (the map's time, moved to the next full hour).
    world.on_new_game_list(s);
    const std::array<unsigned, 3> start = map.start_date.value_or(std::array<unsigned, 3>{1, 4, 1});
    s.year = static_cast<std::uint16_t>(start[0]);
    s.month = static_cast<std::uint16_t>(start[1]);
    s.day = static_cast<std::uint16_t>(start[2]);
    s.hour = 0;
    s.sub_tick = 0;
    s.season = 0;            // the weekday is not reset: it stays the map's value (12 step 5)
    s.subsidiary_sales = 0;  // DS:0x15FC (step 5), before the daily run's monthly -3
    world.on_new_game_prices(s);
    assets_monthly_valuation(s, world, rules);
    s.new_game_setup = true;
    daily(s, world, events, rules);
    s.new_game_setup = false;
    s.milestone_level = 0;
    s.year_overflow = false;
    s.takeover = false;
    // After the valuation and the daily run, which still used the held shares of the map (step 7).
    if (const std::uint16_t held = scenario_share_count(map.scenario, rules.params); held != 0) {
        s.shares_held[0] = held;
    }
    world.on_new_game_shares(s);
    // Step 10: the April block of the daily run fixed the due amount from the stored column; recompute it.
    s.tax_due = s.month >= 4 && s.month <= 5 ? wrap_sub(s.liabilities[fiscal_column(s.month)], s.loans) : 0;
    OA4_LOG_DEBUG("sim", "new game: cash {} tax due {} weekday {} held A-IV {}", s.cash, s.tax_due, s.weekday,
                  s.shares_held[0]);
}

}  // namespace oa4::sim::economy
