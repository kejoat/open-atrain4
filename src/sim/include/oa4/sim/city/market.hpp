#pragma once
// Stock market (docs/spec/city-and-market.md section 4): base prices with the original's pointer bug, the 04:00 price
// model, weekly history / volume / outside-holder trading and the takeover check, buying and selling, the Tuesday
// broker event.

#include <array>
#include <cstdint>
#include <span>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/rule_params.hpp"

namespace oa4::sim::city {

// Volatility byte v[i] per company (4.3; built on the stack by the code).
inline constexpr std::array<std::uint8_t, kCompanyCount> kVolatility{30, 20, 20, 20, 30, 40, 30, 30, 20, 30, 20, 30,
                                                                     20, 20, 30, 20, 20, 20, 20, 20, 10, 20, 20, 10,
                                                                     20, 20, 20, 20, 30, 20, 40, 30, 20, 20, 40, 10};

// Palette bank of the map screen at `hour` in `season` (formats/palettes.md "Bank by hour").
[[nodiscard]] unsigned palette_bank(unsigned season, unsigned hour) noexcept;
// The base-price inputs of 4.2 from the player's files: the first 68 bytes of each of the 8 banks of PLT1/PLT2/PLT3.COL
// (`palettes`, 6,144 bytes each; a file of another size leaves its words 0) and BASE.DAT (up to 36 words). Returns the
// number of palette files used. The day/night option (DS:0x0EEC) is left as it is.
unsigned set_base_inputs(BasePriceSource& bases, const std::array<std::span<const std::uint8_t>, 3>& palettes,
                         std::span<const std::uint8_t> base_dat) noexcept;
// The 36 base prices the stock routines read (4.2): vanilla = far pointer + palette words; with the rule option
// fix.market.stock_base_prices = BASE.DAT.
[[nodiscard]] std::array<std::uint16_t, kCompanyCount> effective_bases(const City& city, const GameState& state);

struct Averages {
    std::uint32_t price = 0;  // S = sum of prices / 36
    std::uint32_t base = 0;   // Bavg = sum of bases / 36
};
// 2696:06d2.
[[nodiscard]] Averages averages(const GameState& state, const std::array<std::uint16_t, kCompanyCount>& bases);
// ((k x P) mod 65,536) / 100: every percentage move of the market (16-bit product, quirk).
[[nodiscard]] constexpr std::uint16_t percent16(std::uint32_t price, std::uint32_t k) noexcept {
    return static_cast<std::uint16_t>(((k * price) & 0xFFFFU) / 100U);
}
// percent16, or with `wide` (fix.market.percent_overflow) k x P / 100 from the 32-bit product, capped at 65,535.
[[nodiscard]] constexpr std::uint16_t percent(std::uint32_t price, std::uint32_t k, bool wide) noexcept {
    if (!wide) {
        return percent16(price, k);
    }
    const std::uint64_t v = static_cast<std::uint64_t>(k) * price / 100U;
    return static_cast<std::uint16_t>(v > 0xFFFFU ? 0xFFFFU : v);
}

// stock_prices_daily (2696:0040): 04:00 on working days and once at new game.
void stock_prices_daily(City& city, GameState& state);
// Saturday 0:00 (2696:0002): shift the 13 weekly prices.
void stock_history_shift(GameState& state);
// Monday 0:00: stock_weekly_volume (518d:00f6), the outside holder's trading (518d:0062) and the takeover check
// (518d:0002), the last two only while A-IV's volume is not 0.
void stock_weekly(City& city, GameState& state);
// Tuesday 10:00 broker event (2696:0602).
void stock_broker_event(City& city, GameState& state);
// Outside A-IV holder 5c31:D728 at a new game: 0 / 2000 / 3000 / 2000 for scenarios 1..4, else 4000 (4.1).
[[nodiscard]] std::uint16_t scenario_outside_holder(unsigned scenario, const RuleParams& params = {}) noexcept;
// Load and new game: the volumes (not saved) are divided by the scenario divisor (saves.md 2.6, economy.md 12 step 8).
void stock_on_load(City& city);
// Subsidiary market list builder 5388:1002 (3.5), run once by a new game (economy.md 12 step 4). Only its random
// draws matter for the simulation; the list itself belongs to the trade window (not modelled). Returns the number of
// list entries.
unsigned subsidiary_market_list(City& city, GameState& state);

enum class TradeResult : std::uint8_t { ok, closed, invalid, over_volume, no_cash, over_held };

// Buy / sell Q shares of company i (518d:0f24 / 518d:11ee, 4.6). The exchange is open like the bank (day type and
// office hours, unless tweak.bank_always_open).
TradeResult buy_shares(City& city, GameState& state, unsigned company, std::uint16_t quantity);
TradeResult sell_shares(City& city, GameState& state, unsigned company, std::uint16_t quantity);
// 518d:088c: share value and total held after a trade.
void shares_value_update(GameState& state);

}  // namespace oa4::sim::city
