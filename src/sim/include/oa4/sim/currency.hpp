#pragma once
// Money scale of the editions (issue #274, docs/spec/economy.md section 17). The German CD (the reference) counts in
// units of 10 DM. The US CD (C.E.O., dollars) and the English floppy (pounds) keep the same price tables but scale
// money in their code: where the German code divides a price by 4, the US code divides by 6 and the floppy code by
// 10, and most money constants v became about v x 4 / D. A few constants were changed in another way (or not at all);
// they are listed per currency here. The rule key economy.currency (RuleParams::currency) selects the profile; the
// keys whose vanilla value depends on the edition (start cash, asset values, share price limits) get the edition's
// value from RuleSet::vanilla. The profile also carries the edition's few code rules that are not money (#280). All
// values were read from the code of each build (static, see the spec), the important ones checked in the running
// original.

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace oa4::sim {

// dm_floppy: the German floppy v1.06 (#302): German money (prices / 4, the German constants) in the floppy's code,
// so the floppy rules apply (learning mode, win without end, no low-cash warning, loans, subsidiary growth 150 N).
enum class Currency : std::uint8_t { dm = 0, usd = 1, gbp = 2, dm_floppy = 3 };
inline constexpr std::int32_t kCurrencyCount = 4;

struct CurrencyRules {
    Currency id = Currency::dm;
    std::string_view name;     // for logs: "DM (German CD)", ...
    std::int32_t divisor = 4;  // price-table value -> money: x ... / divisor (station, track, vehicles, fees, fares)
    std::array<std::int32_t, 2> project_multiplier{};  // super-project price per cost point (2,500 / 3,750 in DM)
    std::int32_t ship_unload = 30;                     // expense per unit a ship brings (city ships)
    std::int32_t plane_landing = 700;                  // income of a landing plane
    std::int32_t factory_first_fee = 2;                // the factory's first expense of a production step
    std::int32_t factory_fee = 25;                     // the second one
    std::int32_t share_price_start = 500;              // A IV's share price set on every load (events reset)
    std::int32_t subsidiary_unit = 11;                 // subsidiary value: u = category value x this / 5 (#303)
    std::int32_t subsidiary_base = 500;                // subsidiary value: base = this x u
    std::int32_t subsidiary_growth = 30;               // subsidiary value: g = this x N
    std::int32_t price_floor_random = 20;              // a share price below the floor: floor - random(0..this)
    std::int32_t price_ceiling_random = 125;           // above the ceiling: ceiling + random(0..this)
    std::int32_t price_week_random = 25;               // the weekly change limits add random(0..this)
    std::int32_t bus_revenue_divisor = 100;            // bus fare income = fare x q x load / this
    std::int32_t end_code_first = 2'500'000;           // end code: profit band 1 below this
    std::int32_t end_code_step = 3'750'000;            // then band i up to i x this
    bool interest_cap = true;       // loan interest: 0 above the rich cash, capped at economy.bank.max_interest
    bool loan_slot_dialog = false;  // a sixth loan is refused with dialogue line 0x5A (no own text in the build)
    // Code rules of the edition that are not money (issue #280, economy.md 17.1).
    bool new_year_rest = true;             // calendar_day_type: day type 4 from 1 to 3 January and 26 to 31 December
    bool holiday_music_slow_only = false;  // the holiday tune is only requested at speed <= 61 (US CD)
    bool win_ends_game = true;  // cash >= economy.win_cash ends the game; the floppy shows news 0x3A and goes on
    // The low-cash warning 1177:2f1a after a tool's price (#282); the floppy's routine is an empty stub.
    bool low_cash_warning = true;
    // The floppy's learning mode on map 1 (scenario word = 1, #281): refused events, tower turnover x 12 / 10 and one
    // more sales-counter step a month.
    bool learning_mode = false;
    // Dialogue line of the learning mode's refusal of the tunnel, bridge, S-Bahn, HGV and Maglev tools (the German
    // floppy shows the level-window line 0x79 there too).
    int learning_tool_line = 0x7A;
};

// Speaker (PNAME record) of the learning-mode refusals and of the low-cash warning.
inline constexpr int kLearningSpeaker = 0x23;
inline constexpr int kLowCashSpeaker = 0x21;
inline constexpr int kLowCashLine = 0x35;
// The scenario number that switches the learning mode on (map 1).
inline constexpr unsigned kLearningScenario = 1;

// Dialogue line (speaker kLearningSpeaker) the floppy's main loop refuses map-screen event `code` with while the
// learning mode is on: 0x98 / 0xCD (level window of window 0 / 1) 0x79, the bus tools 0x106..0x109 and the satellite
// bus buttons 0xDD / 0xE2 0x78, tunnel, bridge, S-Bahn, HGV and Maglev tools `tool_line` (0x7A in the English floppy,
// 0x79 in the German one). 0 = not refused.
[[nodiscard]] int learning_refusal_line(std::uint16_t code, int tool_line = 0x7A) noexcept;
// The same for a running game: 0 unless the currency (economy.currency) has the learning mode and `scenario` is
// kLearningScenario.
[[nodiscard]] int learning_refusal(std::int32_t currency, unsigned scenario, std::uint16_t code) noexcept;

[[nodiscard]] const CurrencyRules& currency_rules(Currency c) noexcept;
// The profile of a rule value (economy.currency); values outside 0..3 fall back to DM (logged once at WARN).
[[nodiscard]] const CurrencyRules& currency_rules(std::int32_t currency) noexcept;
// The currency of an EXE layout id (formats::ExeLayout::id: "de-cd", "us-cd", "en-floppy", "de-floppy"); DM for any
// other.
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
