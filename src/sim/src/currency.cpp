#include "oa4/sim/currency.hpp"

#include <atomic>

#include "oa4/core/log.hpp"
#include "oa4/sim/rule_params.hpp"

namespace oa4::sim {
namespace {

// Code sites per value: docs/spec/economy.md section 13 (German address; the US and floppy builds have the same
// routine at another address).
constexpr std::array<CurrencyRules, kCurrencyCount> kRules{{
    {.id = Currency::dm,
     .name = "DM (German CD)",
     .divisor = 4,
     .project_multiplier = {2'500, 3'750},
     .ship_unload = 30,
     .plane_landing = 700,
     .factory_first_fee = 2,
     .factory_fee = 25,
     .share_price_start = 500,
     .subsidiary_unit = 11,
     .subsidiary_base = 500,
     .subsidiary_growth = 30,
     .price_floor_random = 20,
     .price_ceiling_random = 125,
     .price_week_random = 25,
     .bus_revenue_divisor = 100,
     .end_code_first = 2'500'000,
     .end_code_step = 3'750'000,
     .interest_cap = true,
     .loan_slot_dialog = false},
    {.id = Currency::usd,
     .name = "dollars (US CD C.E.O.)",
     .divisor = 6,
     .project_multiplier = {1'666, 2'500},
     .ship_unload = 20,
     .plane_landing = 466,
     .factory_first_fee = 1,
     .factory_fee = 16,
     .share_price_start = 333,
     .subsidiary_unit = 22,
     .subsidiary_base = 333,
     .subsidiary_growth = 30,
     .price_floor_random = 13,
     .price_ceiling_random = 83,
     .price_week_random = 16,
     .bus_revenue_divisor = 100,
     .end_code_first = 1'666'666,
     .end_code_step = 2'500'000,
     .interest_cap = true,
     .loan_slot_dialog = false,
     .new_year_rest = false,
     .holiday_music_slow_only = true},
    {.id = Currency::gbp,
     .name = "pounds (English floppy)",
     .divisor = 10,
     .project_multiplier = {1'000, 1'500},
     .ship_unload = 12,
     .plane_landing = 280,
     .factory_first_fee = 1,
     .factory_fee = 10,
     .share_price_start = 200,
     .subsidiary_unit = 22,
     .subsidiary_base = 200,
     .subsidiary_growth = 150,
     .price_floor_random = 8,
     .price_ceiling_random = 50,
     .price_week_random = 10,
     .bus_revenue_divisor = 130,
     .end_code_first = 1'000'000,
     .end_code_step = 1'500'000,
     .interest_cap = false,
     .loan_slot_dialog = true,
     .win_ends_game = false,
     .low_cash_warning = false,
     .learning_mode = true},
    // German floppy v1.06 (#302): every money constant is the German CD's (the English floppy's code with D = 4), the
    // floppy's rules stay; the subsidiary growth term keeps the floppy's 150 N.
    {.id = Currency::dm_floppy,
     .name = "DM (German floppy)",
     .divisor = 4,
     .project_multiplier = {2'500, 3'750},
     .ship_unload = 30,
     .plane_landing = 700,
     .factory_first_fee = 2,
     .factory_fee = 25,
     .share_price_start = 500,
     .subsidiary_unit = 11,
     .subsidiary_base = 500,
     .subsidiary_growth = 150,
     .price_floor_random = 20,
     .price_ceiling_random = 125,
     .price_week_random = 25,
     .bus_revenue_divisor = 100,
     .end_code_first = 2'500'000,
     .end_code_step = 3'750'000,
     .interest_cap = false,
     .loan_slot_dialog = true,
     .win_ends_game = false,
     .low_cash_warning = false,
     .learning_mode = true,
     .learning_tool_line = 0x79},
}};

// clang-format off
constexpr std::array kUsdKeys{
    CurrencyKey{"economy.currency", 1},
    CurrencyKey{"economy.newgame.cash", 8'333'333},
    CurrencyKey{"economy.newgame.map_divisor", 6},
    CurrencyKey{"economy.value.station.small", 80'000},
    CurrencyKey{"economy.value.station.large", 160'000},
    CurrencyKey{"economy.value.stop.plain", 383},
    CurrencyKey{"economy.value.stop.built", 1'716},
    CurrencyKey{"market.price.floor", 16},
    CurrencyKey{"market.price.ceiling", 1'016},
    CurrencyKey{"market.price.week_up", 166},
    CurrencyKey{"market.price.week_down", 133},
};
constexpr std::array kGbpKeys{
    CurrencyKey{"economy.currency", 2},
    CurrencyKey{"economy.newgame.cash", 5'000'000},
    CurrencyKey{"economy.newgame.map_divisor", 10},
    CurrencyKey{"economy.value.station.small", 48'000},
    CurrencyKey{"economy.value.station.large", 96'000},
    CurrencyKey{"economy.value.stop.plain", 230},
    CurrencyKey{"economy.value.stop.built", 1'030},
    CurrencyKey{"market.price.floor", 10},
    CurrencyKey{"market.price.ceiling", 610},
    CurrencyKey{"market.price.week_up", 100},
    CurrencyKey{"market.price.week_down", 80},
};
constexpr std::array kDmFloppyKeys{
    CurrencyKey{"economy.currency", 3},
};
// clang-format on

struct EventCash {
    unsigned n;
    std::array<std::int32_t, kCurrencyCount> cash;  // DM, dollars, pounds, DM (German floppy)
};
// The US build left events 1 and 2 at the German amounts; the floppy builds divide them by 10 (English) or 4 (German:
// a quarter of the CD's), and their case of event 0x78 is empty while event 0x79 carries the cash the CDs give 0x78
// (the switch of the news handler, decoded per build, #302).
constexpr std::array<EventCash, 14> kEventCash{{
    {1, {-500'000, -500'000, -50'000, -125'000}},
    {2, {-1'000'000, -1'000'000, -100'000, -250'000}},
    {3, {-500'000, -333'333, -200'000, -500'000}},
    {4, {-500'000, -333'333, -200'000, -500'000}},
    {5, {-375'000, -250'000, -150'000, -375'000}},
    {0x28, {-25'000, -16'666, -10'000, -25'000}},
    {0x29, {-500'000, -333'333, -200'000, -500'000}},
    {0x48, {-250'000, -166'666, -100'000, -250'000}},
    {0x4F, {-50'000, -33'333, -20'000, -50'000}},
    {0x63, {2'500, 1'666, 1'000, 2'500}},
    {0x64, {12'500, 8'333, 5'000, 12'500}},
    {0x78, {-125'000, -83'333, 0, 0}},
    {0x79, {0, 0, -50'000, -125'000}},
    {0x7A, {-50'000, -33'333, -20'000, -50'000}},
}};

std::size_t index_of(std::int32_t currency) noexcept {
    if (currency >= 0 && currency < kCurrencyCount) {
        return static_cast<std::size_t>(currency);
    }
    static std::atomic<bool> warned{false};
    if (!warned.exchange(true)) {
        OA4_LOG_WARN(
            "sim", "economy.currency = {} is not 0 (DM), 1 (dollars), 2 (pounds) or 3 (DM, German floppy); DM is used",
            currency);
    }
    return 0;
}

}  // namespace

int learning_refusal_line(std::uint16_t code, int tool_line) noexcept {
    switch (code) {
        case 0x98:
        case 0xCD:
            return 0x79;
        case 0xDD:
        case 0xE2:
        case 0x106:
        case 0x107:
        case 0x108:
        case 0x109:
            return 0x78;
        case 0x114:
        case 0x115:
        case 0x118:
        case 0x119:
        case 0x11A:
            return tool_line;
        default:
            return 0;
    }
}

int learning_refusal(std::int32_t currency, unsigned scenario, std::uint16_t code) noexcept {
    const CurrencyRules& rules = currency_rules(currency);
    if (scenario != kLearningScenario || !rules.learning_mode) {
        return 0;
    }
    return learning_refusal_line(code, rules.learning_tool_line);
}

const CurrencyRules& currency_rules(Currency c) noexcept {
    return kRules[static_cast<std::size_t>(c)];
}

const CurrencyRules& currency_rules(std::int32_t currency) noexcept {
    return kRules[index_of(currency)];
}

Currency currency_of_layout(std::string_view layout_id) noexcept {
    if (layout_id == "us-cd") {
        return Currency::usd;
    }
    if (layout_id == "en-floppy") {
        return Currency::gbp;
    }
    if (layout_id == "de-floppy") {
        return Currency::dm_floppy;
    }
    return Currency::dm;
}

std::string_view to_string(Currency c) noexcept {
    return currency_rules(c).name;
}

std::int32_t news_event_cash(std::int32_t currency, unsigned n) noexcept {
    for (const EventCash& e : kEventCash) {
        if (e.n == n) {
            return e.cash[index_of(currency)];
        }
    }
    return 0;
}

std::int32_t money_divisor(const RuleParams& p) noexcept {
    return currency_rules(p.currency).divisor;
}

std::span<const CurrencyKey> currency_key_values(Currency c) noexcept {
    switch (c) {
        case Currency::usd:
            return kUsdKeys;
        case Currency::gbp:
            return kGbpKeys;
        case Currency::dm_floppy:
            return kDmFloppyKeys;
        case Currency::dm:
            break;
    }
    return {};
}

}  // namespace oa4::sim
