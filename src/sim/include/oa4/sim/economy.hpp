#pragma once
// Money, balance sheet, taxes, fiscal year, deposit interest, dividends, economy index and game end
// (docs/spec/economy.md). All functions work on a GameState; world-dependent inputs come through World.

#include <array>
#include <cstdint>
#include <optional>

#include "oa4/sim/game_state.hpp"
#include "oa4/sim/rng.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim::economy {

// --- money adds under the running rules' limits (GameState::limits, issues #57 and #58) ---
// Copies the money limits of `rules` into state.limits (Simulation does so before every tick and command).
void apply_rule_limits(GameState& state, const RuleOptions& rules) noexcept;
// cash + v with the clamp of the saturating bookings (1177:2e92), to [limits.cash_min, limits.cash_max].
[[nodiscard]] std::int64_t cash_sat(const GameState& state, std::int64_t v) noexcept;
// cash + v where the original adds plain i32 (wraps): clamped like cash_sat when `saturate` (a fix) or in endless
// play (limits.saturate_all).
[[nodiscard]] std::int64_t cash_plain(const GameState& state, std::int64_t v, bool saturate = false) noexcept;
// a + v for the other money sums (fees, interest income, balance sheet): plain i32, or clamped to the i32 range when
// limits.saturate_all.
[[nodiscard]] std::int32_t money_add(const GameState& state, std::int32_t a, std::int64_t v) noexcept;

// --- bookings (section 4): cash and the day/month/year history of the category, all saturating ---
void book_income(GameState& state, Category cat, std::int32_t value);
void book_expense(GameState& state, Category cat, std::int32_t value);

// accounts_roll(period): shifts ages 0..10 to 1..11, clears age 0 of the income/expense arrays, sets age 0 of the
// cash history to the current cash. Period 0 day, 1 month, 2 fiscal year.
void accounts_roll(GameState& state, unsigned period);

// Daily upkeep of stations (category 0) and bus stops (category 1), including the original's size-class quirk
// (fix.economy.stop_upkeep_size).
void station_upkeep(GameState& state, const RuleOptions& rules = {});

// assets_monthly_valuation (6): shares, loans, land, buildings, vehicles, subsidiaries.
void assets_monthly_valuation(GameState& state, World& world, const RuleOptions& rules = {});
// `divisor`: the money divisor of the currency (rule_params.hpp money_divisor; 4 in DM).
[[nodiscard]] std::int32_t vehicle_book_value(std::uint16_t price, std::uint8_t model, std::uint8_t b, bool discount,
                                              std::int32_t divisor = 4) noexcept;

// balance_sheet_update (5): the nine steps, plain i32 arithmetic.
void balance_sheet_update(GameState& state, const RuleOptions& rules = {});

// Land valuation (6): start on day 20, one row per hour afterwards.
void land_valuation_start(GameState& state);
void land_valuation_row(GameState& state, World& world, const RuleOptions& rules = {});

// Taxes (8). The amount due is fixed on 1 April (inside daily()) and paid at 09:00 on 1 June.
void tax_payment_9h(GameState& state, Events& events, const RuleOptions& rules);
// Quirk 7: loading a game outside April-May clears the amount due (fix.economy.keep_tax_on_load: outside April-June).
void on_game_loaded(GameState& state, const RuleOptions& rules = {});

// Deposit interest (9.5, day 24 11:00) and dividends (9.6, 1 July 10:00).
void deposit_interest(GameState& state, Events& events, const RuleOptions& rules = {});
void dividends(GameState& state, Events& events, const RuleOptions& rules = {});

// Economy index random walk (10, 22:00).
void economy_index_drift(GameState& state, Rng& rng, const RuleOptions& rules = {});

// Hour jobs of sim_hourly (hour-specific job, land row, world hook); the clock has already advanced.
void hourly(GameState& state, World& world, Rng& rng, Events& events, const RuleOptions& rules);
// sim_daily at hour 0 (day-1 jobs, fiscal year end on 1 April, rolls, upkeep, balance sheet).
// tweak.monthly_payment pays its amount at the start of day 1.
void daily(GameState& state, World& world, Events& events, const RuleOptions& rules = {});

// check_game_end (11): win >= 1.9e9, lose cash <= 0 or year overflow (or the takeover's game-over bit), else the cash
// milestones. tweak.no_win / no_bankruptcy / no_takeover / no_year_limit each skip one end condition (#58).
// English floppy (CurrencyRules::win_ends_game false, #280): the win cash only fires World::on_win_news (news 0x3A,
// once) and the game goes on with cash clamped to 2,000,000,000; `world` may be null (no news then).
[[nodiscard]] Outcome check_game_end(GameState& state, Events& events, const RuleOptions& rules = {},
                                     World* world = nullptr);

// New game (12) after the map's AV values are in `state` (A-IV price, phase, held shares, weekday and the clock as
// the loader leaves it): cash 12.5 million units and the map values divided by 4, World::on_new_game_list, the date
// 1 April year 1 0:00 (the weekday stays), World::on_new_game_prices, the valuation and one daily run with
// new_game_setup set, then the scenario's A-IV holding (scenario 1..10; 0 keeps the AV value),
// World::on_new_game_shares and the recomputed tax due.
struct NewGameMapValues {
    std::int32_t stammkapital = 0;
    std::int32_t profit = 0;
    std::int32_t loans = 0;
    unsigned scenario = 0;
    // Remake-only start values (map-editor.md E6); unset = the original's: cash 12.5 million units, 1 April year 1.
    std::optional<std::int32_t> start_cash{};
    std::optional<std::array<unsigned, 3>> start_date{};  // year, month, day
};
// A-IV shares held at the start of scenario 1..10 (DS:0x1A76, city-and-market.md 4.1); 0 outside 1..10.
[[nodiscard]] std::uint16_t scenario_share_count(unsigned scenario, const RuleParams& params = {}) noexcept;
void start_new_game(GameState& state, World& world, Events& events, const NewGameMapValues& map,
                    const RuleOptions& rules = {});

}  // namespace oa4::sim::economy
