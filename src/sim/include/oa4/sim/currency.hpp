#pragma once
// Money scale of the editions (issue #274, docs/spec/economy.md section 17). The German CD (the reference) counts in
// units of 10 DM. The US CD (C.E.O., dollars) and the English floppy (pounds) keep the same price tables but scale
// money in their code: where the German code divides a price by 4, the US code divides by 6 and the floppy code by
// 10, and most money constants v became about v x 4 / D. A few constants were changed in another way (or not at all);
// they are listed per currency here. The rule key economy.currency (RuleParams::currency) selects the profile; the
// keys whose vanilla value depends on the edition (start cash, asset values, share price limits) get the edition's
// value from RuleSet::vanilla. The profile also carries the edition's few code rules that are not money (#280). All values were read from the code of each build (static, see the spec), the important
// ones checked in the running original.

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace oa4::sim {

enum class Currency : std::uint8_t { dm = 0, usd = 1, gbp = 2 };
inline constexpr std::int32_t kCurrencyCount = 3;

struct CurrencyRules {
    Currency id = Currency::dm;
    std::string_view name;           // for logs: "DM (German CD)", ...
    std::int32_t divisor = 4;        // price-table value -> money: x ... / divisor (station, track, vehicles, fees, fares)
    std::array<std::int32_t, 2> project_multiplier{};  // super-project price per cost point (2,500 / 3,750 in DM)
    std::int32_t ship_unload = 30;   // expense per unit a ship brings (city ships)
    std::int32_t plane_landing = 700;  // income of a landing plane
    std::int32_t factory_first_fee = 2;  // the factory's first expense of a production step
    std::int32_t factory_fee = 25;       // the second one
    std::int32_t share_price_start = 500;  // A IV's share price set on every load (events reset)
    std::int32_t subsidiary_base = 500;    // subsidiary value: base = this x u
    std::int32_t subsidiary_growth = 30;   // subsidiary value: g = this x N
    std::int32_t price_floor_random = 20;    // a share price below the floor: floor - random(0..this)
    std::int32_t price_ceiling_random = 125;  // above the ceiling: ceiling + random(0..this)
    std::int32_t price_week_random = 25;      // the weekly change limits add random(0..this)
    std::int32_t bus_revenue_divisor = 100;   // bus fare income = fare x q x load / this
    std::int32_t end_code_first = 2'500'000;  // end code: profit band 1 below this
    std::int32_t end_code_step = 3'750'000;   // then band i up to i x this
    bool interest_cap = true;     // loan interest: 0 above the rich cash, capped at economy.bank.max_interest
    bool loan_slot_dialog = false;  // a sixth loan is refused with dialogue line 0x5A (no own text in the build)
    // Code rules of the edition that are not money (issue #280, economy.md 17.1).
    bool new_year_rest = true;      // calendar_day_type: day type 4 from 1 to 3 January and 26 to 31 December
    bool holiday_music_slow_only = false;  // the holiday tune is only requested at speed <= 61 (US CD)
    bool win_ends_game = true;      // cash >= economy.win_cash ends the game; the floppy shows news 0x3A and goes on
};

[[nodiscard]] const CurrencyRules& currency_rules(Currency c) noexcept;
// The profile of a rule value (economy.currency); values outside 0..2 fall back to DM (logged once at WARN).
[[nodiscard]] const CurrencyRules& currency_rules(std::int32_t currency) noexcept;
// The currency of an EXE layout id (formats::ExeLayout::id: "de-cd", "us-cd", "en-floppy"); DM for any other.
[[nodiscard]] Currency currency_of_layout(std::string_view layout_id) noexcept;
[[nodiscard]] std::string_view to_string(Currency c) noexcept;

// Plain cash change of news event n (city-and-market.md 6.3) in this currency; 0 for an event without one.
[[nodiscard]] std::int32_t news_event_cash(std::int32_t currency, unsigned n) noexcept;

// A rule key whose vanilla value differs from the German CD in this currency.
struct CurrencyKey {
    std::string_view key;
    std::int64_t value;
};
// The keys RuleSet::vanilla sets for the currency (empty for DM).
[[nodiscard]] std::span<const CurrencyKey> currency_key_values(Currency c) noexcept;

}  // namespace oa4::sim
