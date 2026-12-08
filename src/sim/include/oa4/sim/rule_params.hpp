#pragma once
// RuleParams: the spec-constant rule keys (RuleSet keys whose vanilla value is a constant of the original's code, not
// a field of its EXE; rule_set.hpp) as plain numbers the simulation code reads. The defaults are the vanilla values;
// RuleSet::params() fills the struct from the effective rule set (mods, M8.6). Vanilla stays bit-exact because every
// default equals the constant the code used before (the test "params defaults equal the vanilla spec keys" compares
// the two lists).
//
// EXE keys (transport.model.*, news.*, construction.building_price.*, ...) do not appear here: they reach the
// simulation through the tables (RuleSet::apply_to).

#include <array>
#include <cstdint>

namespace oa4::sim {

// X(field, "rule key", vanilla value): one single-valued spec key.
// clang-format off
#define OA4_RULE_PARAM_SINGLES(X)                                  \
    X(newgame_cash, "economy.newgame.cash", 12'500'000)            \
    X(newgame_map_divisor, "economy.newgame.map_divisor", 4)       \
    X(currency, "economy.currency", 0)                             \
    X(cash_max, "economy.cash.max", 2'000'000'000)                 \
    X(cash_min, "economy.cash.min", -1'000'000'000)                \
    X(win_cash, "economy.win_cash", 1'900'000'000)                 \
    X(tax_income_divisor, "economy.tax.income_divisor", 2)         \
    X(tax_income_minimum, "economy.tax.income_minimum", 10)        \
    X(tax_wealth_divisor, "economy.tax.wealth_divisor", 20)        \
    X(upkeep_station_small, "economy.upkeep.station.small", 3)     \
    X(upkeep_station_large, "economy.upkeep.station.large", 5)     \
    X(upkeep_station_extra, "economy.upkeep.station.extra", 3)     \
    X(upkeep_stop_small, "economy.upkeep.stop.small", 1)           \
    X(upkeep_stop_large, "economy.upkeep.stop.large", 2)           \
    X(value_station_small, "economy.value.station.small", 120'000) \
    X(value_station_large, "economy.value.station.large", 240'000) \
    X(value_stop_plain, "economy.value.stop.plain", 575)           \
    X(value_stop_built, "economy.value.stop.built", 2'575)         \
    X(value_subsidiary_factor, "economy.value.subsidiary_factor", 25) \
    X(bank_rate_factor, "economy.bank.rate_factor", 7)             \
    X(bank_rate_min, "economy.bank.rate_min", 6)                   \
    X(bank_rate_max, "economy.bank.rate_max", 14)                  \
    X(bank_rate_surcharge, "economy.bank.rate_surcharge", 5)       \
    X(bank_limit_numerator, "economy.bank.limit_numerator", 7)     \
    X(bank_limit_denominator, "economy.bank.limit_denominator", 10) \
    X(bank_big_loan_numerator, "economy.bank.big_loan_numerator", 7) \
    X(bank_big_loan_denominator, "economy.bank.big_loan_denominator", 10) \
    X(bank_rich_cash, "economy.bank.rich_cash", 1'000'000'000)     \
    X(bank_max_interest, "economy.bank.max_interest", 999'999'999) \
    X(bank_max_term, "economy.bank.max_term", 3)                   \
    X(interest_divisor, "economy.interest.divisor", 1000)          \
    X(dividend_base, "economy.dividend.base", 18)                  \
    X(dividend_divisor, "economy.dividend.divisor", 20)            \
    X(dividend_rate_min, "economy.dividend.rate_min", 8)           \
    X(dividend_rate_max, "economy.dividend.rate_max", 28)          \
    X(dividend_per_share, "economy.dividend.per_share", 50)        \
    X(index_min, "economy.index.min", 5)                           \
    X(index_max, "economy.index.max", 220)                         \
    X(index_drift_threshold, "economy.index.drift_threshold", 90)  \
    X(low_cash_warning, "economy.low_cash_warning", 100'000)       \
    X(running_cost_interval, "transport.running_cost.interval", 10) \
    X(running_cost_train, "transport.running_cost.train", 1)       \
    X(running_cost_bus, "transport.running_cost.bus", 4)           \
    X(max_passengers, "transport.max_passengers", 2'500)           \
    X(station_stat_cap, "transport.station.stat_cap", 30'000)      \
    X(tunnel_step_factor, "construction.tunnel.step_factor", 27)   \
    X(tunnel_value_factor, "construction.tunnel.value_factor", 50) \
    X(bridge_step_factor, "construction.bridge.step_factor", 50)   \
    X(monorail_drag_value, "construction.monorail.drag_value", 500) \
    X(remove_divisor, "construction.remove_divisor", 5)            \
    X(growth_budget_max, "city.growth.budget_max", 500)            \
    X(growth_step_cost, "city.growth.step_cost", 50)               \
    X(material_radius, "city.material.radius", 16)                 \
    X(tower_storey_units, "city.tower.storey_units", 6)            \
    X(tower_storey_radius, "city.tower.storey_radius", 32)         \
    X(price_floor, "market.price.floor", 25)                       \
    X(price_ceiling, "market.price.ceiling", 1'525)                \
    X(price_week_up, "market.price.week_up", 250)                  \
    X(price_week_down, "market.price.week_down", 200)              \
    X(fee_divisor, "market.fee_divisor", 100)                      \
    X(sell_fee_numerator, "market.sell_fee.numerator", 7)          \
    X(sell_fee_denominator, "market.sell_fee.denominator", 20)     \
    X(takeover_warning_margin, "market.takeover.warning_margin", 2'405)
// clang-format on

struct RuleParams {
#define OA4_RULE_PARAM_FIELD(field, key, vanilla) std::int32_t field = vanilla;
    OA4_RULE_PARAM_SINGLES(OA4_RULE_PARAM_FIELD)
#undef OA4_RULE_PARAM_FIELD

    // Arrays: one value per index of the key family (the family's first index maps to element 0).
    std::array<std::int32_t, 5> milestone_up{100'000'000, 500'000'000, 1'000'000'000, 1'500'000'000, 1'700'000'000};
    std::array<std::int32_t, 5> milestone_down{90'000'000, 450'000'000, 900'000'000, 1'400'000'000, 1'600'000'000};
    std::array<std::int32_t, 4> milestone2_length{200, 500, 1000, 2000};
    std::array<std::int32_t, 4> milestone2_down{150, 400, 800, 1600};  // level n + 1 falls below this to n
    std::array<std::int32_t, 8> station_tool_price{480, 480, 480, 480, 960, 960, 960, 960};
    std::array<std::int32_t, 36> volatility{30, 20, 20, 20, 30, 40, 30, 30, 20, 30, 20, 30, 20, 20, 30, 20, 20, 20,
                                            20, 20, 10, 20, 20, 10, 20, 20, 20, 20, 30, 20, 40, 30, 20, 20, 40, 10};
    std::array<std::int32_t, 10> scenario_held_shares{6000, 5500, 5000, 4500, 4000, 3000, 2500, 2500, 1000, 500};
    std::array<std::int32_t, 10> scenario_outside_holder{0, 2000, 3000, 2000, 4000, 4000, 4000, 4000, 4000, 4000};
    std::array<std::int32_t, 3> news_cooldown{13, 26, 52};

    bool operator==(const RuleParams&) const = default;
};

// The money divisor of the currency (currency.hpp: 4 DM, 6 dollars, 10 pounds): where the German code divides a price
// by 4, the edition's code divides by this.
[[nodiscard]] std::int32_t money_divisor(const RuleParams& p) noexcept;

}  // namespace oa4::sim
