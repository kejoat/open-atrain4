#include "oa4/sim/rule_set.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <format>
#include <limits>
#include <unordered_map>

#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/transport/tables.hpp"

namespace oa4::sim {
namespace {

// One family of keys: a pattern with up to two placeholders, the type, the source and the vanilla constants.
// NOLINTBEGIN(readability-redundant-member-init): GCC/Clang missing-field-initializers need them for designated init
struct Family {
    std::string_view pattern{};  // "<x>" placeholders are replaced by the index values
    std::string_view var1{};     // "" = a single key
    int first1 = 0;
    int last1 = 0;
    std::string_view var2{};  // second index ("" = none)
    int first2 = 0;
    int last2 = 0;
    RuleType type = RuleType::i32;
    RuleSource source = RuleSource::spec;
    std::uint32_t ds = 0;       // exe: offset of index (first1, first2)
    std::uint32_t stride1 = 0;  // exe: bytes per step of index 1
    std::uint32_t stride2 = 0;  // exe: bytes per step of index 2
    std::uint8_t mask = 0;      // bits
    std::int64_t min = 0;       // min == max == 0: the type's range
    std::int64_t max = 0;
    std::vector<std::int64_t> constants{};  // spec: one value per index (row-major); empty = kSpecValues
    std::string_view spec{};
    std::string_view summary{};
};
// NOLINTEND(readability-redundant-member-init)

constexpr RuleSource kSpec = RuleSource::spec;
constexpr RuleSource kExeT = RuleSource::exe_transport;
constexpr RuleSource kExeC = RuleSource::exe_city;

constexpr std::int64_t kI32Max = std::numeric_limits<std::int32_t>::max();

// Single spec constant.
Family one(std::string_view key, RuleType type, std::string_view spec, std::string_view summary, std::int64_t min = 0,
           std::int64_t max = 0) {
    return {.pattern = key,
            .type = type,
            .source = kSpec,
            .min = min,
            .max = max,
            .constants = {},
            .spec = spec,
            .summary = summary};
}

// Values of the single spec keys (families made by one()).
struct SpecValue {
    std::string_view key;
    std::int64_t value;
};

// clang-format off
const std::array kSpecValues{
    SpecValue{"economy.newgame.cash", 12'500'000},
    SpecValue{"economy.newgame.map_divisor", 4},
    SpecValue{"economy.currency", 0},
    SpecValue{"economy.cash.max", 2'000'000'000},
    SpecValue{"economy.cash.min", -1'000'000'000},
    SpecValue{"economy.win_cash", 1'900'000'000},
    SpecValue{"economy.tax.income_divisor", 2},
    SpecValue{"economy.tax.income_minimum", 10},
    SpecValue{"economy.tax.wealth_divisor", 20},
    SpecValue{"economy.upkeep.station.small", 3},
    SpecValue{"economy.upkeep.station.large", 5},
    SpecValue{"economy.upkeep.station.extra", 3},
    SpecValue{"economy.upkeep.stop.small", 1},
    SpecValue{"economy.upkeep.stop.large", 2},
    SpecValue{"economy.value.station.small", 120'000},
    SpecValue{"economy.value.station.large", 240'000},
    SpecValue{"economy.value.stop.plain", 575},
    SpecValue{"economy.value.stop.built", 2'575},
    SpecValue{"economy.value.subsidiary_factor", 25},
    SpecValue{"economy.bank.rate_factor", 7},
    SpecValue{"economy.bank.rate_min", 6},
    SpecValue{"economy.bank.rate_max", 14},
    SpecValue{"economy.bank.rate_surcharge", 5},
    SpecValue{"economy.bank.limit_numerator", 7},
    SpecValue{"economy.bank.limit_denominator", 10},
    SpecValue{"economy.bank.big_loan_numerator", 7},
    SpecValue{"economy.bank.big_loan_denominator", 10},
    SpecValue{"economy.bank.rich_cash", 1'000'000'000},
    SpecValue{"economy.bank.max_interest", 999'999'999},
    SpecValue{"economy.bank.max_term", 3},
    SpecValue{"economy.interest.divisor", 1000},
    SpecValue{"economy.dividend.base", 18},
    SpecValue{"economy.dividend.divisor", 20},
    SpecValue{"economy.dividend.rate_min", 8},
    SpecValue{"economy.dividend.rate_max", 28},
    SpecValue{"economy.dividend.per_share", 50},
    SpecValue{"economy.index.min", 5},
    SpecValue{"economy.index.max", 220},
    SpecValue{"economy.index.drift_threshold", 90},
    SpecValue{"economy.low_cash_warning", 100'000},
    SpecValue{"transport.running_cost.interval", 10},
    SpecValue{"transport.running_cost.train", 1},
    SpecValue{"transport.running_cost.bus", 4},
    SpecValue{"transport.max_passengers", 2'500},
    SpecValue{"transport.station.stat_cap", 30'000},
    SpecValue{"construction.tunnel.step_factor", 27},
    SpecValue{"construction.tunnel.value_factor", 50},
    SpecValue{"construction.bridge.step_factor", 50},
    SpecValue{"construction.monorail.drag_value", 500},
    SpecValue{"construction.remove_divisor", 5},
    SpecValue{"city.growth.budget_max", 500},
    SpecValue{"city.growth.step_cost", 50},
    SpecValue{"city.material.radius", 16},
    SpecValue{"city.tower.storey_units", 6},
    SpecValue{"city.tower.storey_radius", 32},
    SpecValue{"market.price.floor", 25},
    SpecValue{"market.price.ceiling", 1'525},
    SpecValue{"market.price.week_up", 250},
    SpecValue{"market.price.week_down", 200},
    SpecValue{"market.fee_divisor", 100},
    SpecValue{"market.sell_fee.numerator", 7},
    SpecValue{"market.sell_fee.denominator", 20},
    SpecValue{"market.takeover.warning_margin", 2'405},
};
// clang-format on

using RT = RuleType;

// The catalogue families in docs order. Spec families with one value per index list them in `constants`.
std::vector<Family> families() {
    std::vector<Family> f;
    // --- economy (economy.md) ---
    f.push_back(one("economy.newgame.cash", RT::i32, "economy.md 12", "cash of a new game on every map"));
    f.push_back(one("economy.newgame.map_divisor", RT::i16, "economy.md 12",
                    "the map's Stammkapital, profit and loans are divided by this at a new game", 1, 32767));
    f.push_back(
        one("economy.currency", RT::u8, "economy.md 17",
            "money scale and code rules of the edition: 0 DM (German CD, prices / 4), 1 dollars (US CD, / 6, no New "
            "Year rest), 2 pounds (English floppy, / 10, the win does not end the game), 3 DM in the floppy's code "
            "(German floppy, / 4, the floppy rules)",
            0, 3));
    f.push_back(one("economy.cash.max", RT::i32, "economy.md 2", "upper clamp of the saturating bookings"));
    f.push_back(one("economy.cash.min", RT::i32, "economy.md 2", "lower clamp of the saturating bookings"));
    f.push_back(one("economy.win_cash", RT::i32, "economy.md 11", "cash that wins the game"));
    f.push_back({.pattern = "economy.milestone.<n>.up",
                 .var1 = "n",
                 .first1 = 0,
                 .last1 = 4,
                 .type = RT::i32,
                 .source = kSpec,
                 .constants = {100'000'000, 500'000'000, 1'000'000'000, 1'500'000'000, 1'700'000'000},
                 .spec = "economy.md 11",
                 .summary = "cash milestone: level n goes up when cash exceeds this"});
    f.push_back({.pattern = "economy.milestone.<n>.down",
                 .var1 = "n",
                 .first1 = 1,
                 .last1 = 5,
                 .type = RT::i32,
                 .source = kSpec,
                 .constants = {90'000'000, 450'000'000, 900'000'000, 1'400'000'000, 1'600'000'000},
                 .spec = "economy.md 11",
                 .summary = "cash milestone: level n goes down when cash falls below this"});
    f.push_back({.pattern = "economy.milestone2.<n>.length",
                 .var1 = "n",
                 .first1 = 0,
                 .last1 = 3,
                 .type = RT::u16,
                 .source = kSpec,
                 .constants = {200, 500, 1000, 2000},
                 .spec = "economy.md 11",
                 .summary = "track-length milestone thresholds"});
    f.push_back({.pattern = "economy.milestone2.<n>.down",
                 .var1 = "n",
                 .first1 = 1,
                 .last1 = 4,
                 .type = RT::u16,
                 .source = kSpec,
                 .constants = {150, 400, 800, 1600},
                 .spec = "economy.md 11",
                 .summary = "track-length milestone: level n goes down when the length falls below this"});
    f.push_back(one("economy.tax.income_divisor", RT::i16, "economy.md 5, 8", "income tax = profit / this + minimum", 1,
                    32767));
    f.push_back(one("economy.tax.income_minimum", RT::i32, "economy.md 5, 8", "minimum income tax"));
    f.push_back(one("economy.tax.wealth_divisor", RT::i16, "economy.md 5, 8",
                    "wealth tax = (land + buildings + subsidiaries) / this", 1, 32767));
    f.push_back(one("economy.upkeep.station.small", RT::i16, "economy.md 4", "daily upkeep of a station, size < 4"));
    f.push_back(one("economy.upkeep.station.large", RT::i16, "economy.md 4", "daily upkeep of a station, size >= 4"));
    f.push_back(one("economy.upkeep.station.extra", RT::i16, "economy.md 4", "upkeep per station extension"));
    f.push_back(one("economy.upkeep.stop.small", RT::i16, "economy.md 4", "daily upkeep of a bus stop, size < 4"));
    f.push_back(one("economy.upkeep.stop.large", RT::i16, "economy.md 4", "daily upkeep of a bus stop, size >= 4"));
    f.push_back(one("economy.value.station.small", RT::i32, "economy.md 6", "asset value of a station, size < 4"));
    f.push_back(one("economy.value.station.large", RT::i32, "economy.md 6", "asset value of a station, size >= 4"));
    f.push_back(one("economy.value.stop.plain", RT::i32, "economy.md 6", "asset value of a plain bus stop"));
    f.push_back(one("economy.value.stop.built", RT::i32, "economy.md 6", "asset value of a bus stop with a building"));
    f.push_back(one("economy.value.subsidiary_factor", RT::i16, "economy.md 6", "subsidiary asset value = this x V"));
    f.push_back(one("economy.bank.rate_factor", RT::i16, "economy.md 9.2", "loan rate = economy index x this / 100"));
    f.push_back(one("economy.bank.rate_min", RT::i16, "economy.md 9.2", "lowest loan rate (% per year)"));
    f.push_back(one("economy.bank.rate_max", RT::i16, "economy.md 9.2", "highest loan rate (% per year)"));
    f.push_back(one("economy.bank.rate_surcharge", RT::i16, "economy.md 9.2", "rate surcharge of the news flag"));
    f.push_back(
        one("economy.bank.limit_numerator", RT::i16, "economy.md 9.2", "loan limit = AKTIVA x this / denominator"));
    f.push_back(one("economy.bank.limit_denominator", RT::i16, "economy.md 9.2", "see limit_numerator", 1, 32767));
    f.push_back(one("economy.bank.big_loan_numerator", RT::i16, "economy.md 9.3",
                    "a loan above limit x this / denominator raises the big-loan news"));
    f.push_back(
        one("economy.bank.big_loan_denominator", RT::i16, "economy.md 9.3", "see big_loan_numerator", 1, 32767));
    f.push_back(one("economy.bank.rich_cash", RT::i32, "economy.md 9.2", "no loans above this cash"));
    f.push_back(one("economy.bank.max_interest", RT::i32, "economy.md 9.3", "cap of the up-front loan interest"));
    f.push_back(one("economy.bank.max_term", RT::u16, "economy.md 9.2", "longest loan term in years", 1, 65535));
    f.push_back(
        one("economy.interest.divisor", RT::i16, "economy.md 9.5", "deposit interest = lowest cash / this", 1, 32767));
    f.push_back(one("economy.dividend.base", RT::i16, "economy.md 9.6", "dividend rate = change / divisor + base"));
    f.push_back(one("economy.dividend.divisor", RT::i16, "economy.md 9.6", "see dividend.base", 1, 32767));
    f.push_back(one("economy.dividend.rate_min", RT::i16, "economy.md 9.6", "lowest dividend rate"));
    f.push_back(one("economy.dividend.rate_max", RT::i16, "economy.md 9.6", "highest dividend rate"));
    f.push_back(one("economy.dividend.per_share", RT::i16, "economy.md 9.6", "dividend = held x this x rate / 100"));
    f.push_back(one("economy.index.min", RT::i16, "economy.md 10", "lowest economy index"));
    f.push_back(one("economy.index.max", RT::i16, "economy.md 10", "highest economy index"));
    f.push_back(one("economy.index.drift_threshold", RT::i16, "economy.md 10",
                    "the 22:00 index drift moves only when the draw 1..99 is above this"));
    f.push_back(one("economy.low_cash_warning", RT::i32, "economy.md 2",
                    "the low-cash warning (message 0x35, issue #282) comes when the cash after a tool's price would be "
                    "below this; not in the English floppy edition"));
    // --- transport (transport.md) ---
    f.push_back({.pattern = "transport.model.<m>.price",
                 .var1 = "m",
                 .first1 = 0,
                 .last1 = 54,
                 .type = RT::u16,
                 .source = kExeT,
                 .ds = 0x00EA,
                 .stride1 = 2,
                 .spec = "transport.md 2.3, 6.1",
                 .summary = "price base of the model (trains: book value formula; buses x 25 / 4)"});
    f.push_back({.pattern = "transport.model.<m>.fare",
                 .var1 = "m",
                 .first1 = 0,
                 .last1 = 54,
                 .type = RT::u16,
                 .source = kExeT,
                 .ds = 0x0158,
                 .stride1 = 2,
                 .spec = "transport.md 2.3, 4.6",
                 .summary = "fare: revenue = fare x q x load / 100"});
    f.push_back({.pattern = "transport.model.<m>.capacity",
                 .var1 = "m",
                 .first1 = 0,
                 .last1 = 54,
                 .type = RT::u8,
                 .source = kExeT,
                 .ds = 0x01C6,
                 .stride1 = 1,
                 .spec = "transport.md 2.3, 4.6",
                 .summary = "passengers per car (tens), cap = capacity x cars x 2"});
    f.push_back({.pattern = "transport.model.<m>.speed_delay",
                 .var1 = "m",
                 .first1 = 0,
                 .last1 = 54,
                 .type = RT::u8,
                 .source = kExeT,
                 .ds = 0x007A,
                 .stride1 = 1,
                 .spec = "transport.md 2.3, 4.2",
                 .summary = "turns skipped between two moves (higher = slower)"});
    f.push_back({.pattern = "transport.distance_factor.<d>",
                 .var1 = "d",
                 .first1 = 0,
                 .last1 = 24,
                 .type = RT::u8,
                 .source = kExeT,
                 .ds = 0x4B04,
                 .stride1 = 1,
                 .spec = "transport.md 4.6",
                 .summary = "distance factor of a trip of d x 4 cells (f = value / 5)"});
    f.push_back({.pattern = "transport.demand.profile_a.<h>",
                 .var1 = "h",
                 .first1 = 0,
                 .last1 = 23,
                 .type = RT::i8,
                 .source = kExeT,
                 .ds = 0x395E,
                 .stride1 = 1,
                 .spec = "transport.md 5.1",
                 .summary = "hourly passenger profile A"});
    f.push_back({.pattern = "transport.demand.profile_b.<h>",
                 .var1 = "h",
                 .first1 = 0,
                 .last1 = 23,
                 .type = RT::i8,
                 .source = kExeT,
                 .ds = 0x3976,
                 .stride1 = 1,
                 .spec = "transport.md 5.1",
                 .summary = "hourly passenger profile B"});
    f.push_back(
        one("transport.running_cost.interval", RT::u8, "transport.md 4.4", "moves per running-cost booking", 1, 255));
    f.push_back(one("transport.running_cost.train", RT::i16, "transport.md 4.4", "running cost per car (trains)"));
    f.push_back(one("transport.running_cost.bus", RT::i16, "transport.md 4.4", "running cost per bus"));
    f.push_back(
        one("transport.max_passengers", RT::u16, "transport.md 4.5, 4.6", "most passengers one boarding takes"));
    f.push_back(one("transport.station.stat_cap", RT::u16, "transport.md 4.6; city-and-market.md 1.1",
                    "cap of the station statistics, incl. the growth budget"));
    // --- construction ---
    f.push_back({.pattern = "construction.building_price.<k>",
                 .var1 = "k",
                 .first1 = 0,
                 .last1 = 80,
                 .type = RT::i16,
                 .source = kExeC,
                 .ds = 0x0F02,
                 .stride1 = 2,
                 .spec = "transport.md 3.8.5; city-and-market.md 6.3",
                 .summary = "price word of construction item k (start value; news 0x40 raises it)"});
    f.push_back({.pattern = "construction.station.tool_price.<t>",
                 .var1 = "t",
                 .first1 = 0,
                 .last1 = 7,
                 .type = RT::i16,
                 .source = kSpec,
                 .constants = {480, 480, 480, 480, 960, 960, 960, 960},
                 .spec = "transport.md 3.8.4",
                 .summary = "station tool price of type t (shown x 1000 / 4)"});
    f.push_back(one("construction.tunnel.step_factor", RT::i16, "transport.md 3.8.2", "tunnel price per step"));
    f.push_back(one("construction.tunnel.value_factor", RT::i16, "transport.md 3.8.2", "tunnel price multiplier"));
    f.push_back(one("construction.bridge.step_factor", RT::i16, "transport.md 3.8.2", "bridge price per step"));
    f.push_back(one("construction.monorail.drag_value", RT::i16, "transport.md 3.8.2, 8.12",
                    "flat monorail price value per drag (price = value x 1000 / 4)"));
    f.push_back(one("construction.remove_divisor", RT::i16, "transport.md 3.8.2",
                    "removing costs the build price / this", 1, 32767));
    // --- city (city-and-market.md 1) ---
    f.push_back({.pattern = "city.growth.type.<j>",
                 .var1 = "j",
                 .first1 = 0,
                 .last1 = 7,
                 .type = RT::u8,
                 .source = kExeC,
                 .ds = 0x3990,
                 .stride1 = 1,
                 .spec = "city-and-market.md 1.4",
                 .summary = "growth type T[j] (sprite id; 0xFE/0xFF = business)"});
    f.push_back({.pattern = "city.growth.chance.<n>.<j>",
                 .var1 = "n",
                 .first1 = 0,
                 .last1 = 7,
                 .var2 = "j",
                 .first2 = 0,
                 .last2 = 7,
                 .type = RT::i8,
                 .source = kExeC,
                 .ds = 0x3998,
                 .stride1 = 8,
                 .stride2 = 1,
                 .spec = "city-and-market.md 1.4",
                 .summary = "chance P[n][j] (tenths) of type j at growth level n"});
    f.push_back({.pattern = "city.tower.height.<k>",
                 .var1 = "k",
                 .first1 = 0,
                 .last1 = 7,
                 .type = RT::u8,
                 .source = kExeC,
                 .ds = 0x01FE,
                 .stride1 = 9,
                 .spec = "city-and-market.md 1.5",
                 .summary = "height base F[k] of tower kind k"});
    f.push_back(one("city.growth.budget_max", RT::i16, "city-and-market.md 1.3", "growth budget clamp per site"));
    f.push_back(one("city.growth.step_cost", RT::i16, "city-and-market.md 1.3", "budget spent per growth step"));
    f.push_back(one("city.material.radius", RT::u8, "city-and-market.md 1.5", "rings searched for growth material"));
    f.push_back(one("city.tower.storey_units", RT::i16, "city-and-market.md 1.6", "material units per tower storey"));
    f.push_back(one("city.tower.storey_radius", RT::u8, "city-and-market.md 1.6", "rings searched per storey"));
    // --- subsidiaries (city-and-market.md 3) ---
    f.push_back({.pattern = "subsidiary.<c>.value_byte",
                 .var1 = "c",
                 .first1 = 0,
                 .last1 = 20,
                 .type = RT::u8,
                 .source = kExeC,
                 .ds = 0x3E02,
                 .stride1 = 2,
                 .spec = "city-and-market.md 3.4",
                 .summary = "value table byte of category c"});
    f.push_back({.pattern = "subsidiary.<c>.margin_percent",
                 .var1 = "c",
                 .first1 = 0,
                 .last1 = 20,
                 .type = RT::u8,
                 .source = kExeC,
                 .ds = 0x3E03,
                 .stride1 = 2,
                 .spec = "economy.md 4",
                 .summary = "monthly margin of category c in percent of the turnover"});
    f.push_back({.pattern = "subsidiary.<c>.turnover_weight",
                 .var1 = "c",
                 .first1 = 0,
                 .last1 = 20,
                 .type = RT::u8,
                 .source = kExeC,
                 .ds = 0x1630,
                 .stride1 = 1,
                 .spec = "city-and-market.md 3.3",
                 .summary = "turnover weight w of category c"});
    // --- stock market (city-and-market.md 4) ---
    f.push_back({.pattern = "market.company.<i>.shares",
                 .var1 = "i",
                 .first1 = 0,
                 .last1 = 35,
                 .type = RT::u16,
                 .source = kExeC,
                 .ds = 0x1AC2,
                 .stride1 = 2,
                 .spec = "city-and-market.md 4.1",
                 .summary = "shares outstanding of company i"});
    f.push_back({.pattern = "market.company.<i>.volatility",
                 .var1 = "i",
                 .first1 = 0,
                 .last1 = 35,
                 .type = RT::u8,
                 .source = kSpec,
                 .constants = {30, 20, 20, 20, 30, 40, 30, 30, 20, 30, 20, 30, 20, 20, 30, 20, 20, 20,
                               20, 20, 10, 20, 20, 10, 20, 20, 20, 20, 30, 20, 40, 30, 20, 20, 40, 10},
                 .spec = "city-and-market.md 4.3",
                 .summary = "volatility v of company i"});
    f.push_back(one("market.price.floor", RT::i16, "city-and-market.md 4.3", "price floor (25 - rr(0, 20) below)"));
    f.push_back(one("market.price.ceiling", RT::i16, "city-and-market.md 4.3", "price ceiling (+ rr(0, 125) above)"));
    f.push_back(one("market.price.week_up", RT::i16, "city-and-market.md 4.3", "most a price rises over last week's"));
    f.push_back(
        one("market.price.week_down", RT::i16, "city-and-market.md 4.3", "most a price falls under last week's"));
    f.push_back(one("market.fee_divisor", RT::i16, "city-and-market.md 4.6", "trading fee = P x Q / this", 1, 32767));
    f.push_back(one("market.sell_fee.numerator", RT::i16, "city-and-market.md 4.6",
                    "fee booked on a sale = P x Q x numerator / denominator"));
    f.push_back(one("market.sell_fee.denominator", RT::i16, "city-and-market.md 4.6", "see numerator", 1, 32767));
    f.push_back({.pattern = "market.scenario.<s>.held_shares",
                 .var1 = "s",
                 .first1 = 1,
                 .last1 = 10,
                 .type = RT::u16,
                 .source = kSpec,
                 .constants = {6000, 5500, 5000, 4500, 4000, 3000, 2500, 2500, 1000, 500},
                 .spec = "city-and-market.md 4.1",
                 .summary = "A-IV shares held at the start of scenario s"});
    f.push_back({.pattern = "market.scenario.<s>.outside_holder",
                 .var1 = "s",
                 .first1 = 1,
                 .last1 = 10,
                 .type = RT::u16,
                 .source = kSpec,
                 .constants = {0, 2000, 3000, 2000, 4000, 4000, 4000, 4000, 4000, 4000},
                 .spec = "city-and-market.md 4.1",
                 .summary = "A-IV shares of the outside holder at the start"});
    f.push_back(one("market.takeover.warning_margin", RT::u16, "city-and-market.md 4.5",
                    "takeover warning above half the A-IV shares minus this"));
    // --- news (city-and-market.md 6) ---
    f.push_back({.pattern = "news.<n>.follow_up_weeks",
                 .var1 = "n",
                 .first1 = 1,
                 .last1 = 149,
                 .type = RT::bits,
                 .source = kExeC,
                 .ds = 0x54DA,
                 .stride1 = 1,
                 .mask = 0x1F,
                 .spec = "city-and-market.md 6.1",
                 .summary = "A[n] bits 0-4: weeks until a scheduled follow-up of event n"});
    f.push_back({.pattern = "news.<n>.duration_weeks",
                 .var1 = "n",
                 .first1 = 1,
                 .last1 = 149,
                 .type = RT::u8,
                 .source = kExeC,
                 .ds = 0x5570,
                 .stride1 = 1,
                 .spec = "city-and-market.md 6.1",
                 .summary = "CEinit[n]: effect duration of event n in weeks"});
    f.push_back({.pattern = "news.<n>.phase_op",
                 .var1 = "n",
                 .first1 = 1,
                 .last1 = 149,
                 .type = RT::bits,
                 .source = kExeC,
                 .ds = 0x5606,
                 .stride1 = 1,
                 .mask = 0x07,
                 .spec = "city-and-market.md 5, 6.1",
                 .summary = "CJ[n] bits 0-2: economy phase change of event n"});
    f.push_back({.pattern = "news.<n>.price_op",
                 .var1 = "n",
                 .first1 = 1,
                 .last1 = 149,
                 .type = RT::bits,
                 .source = kExeC,
                 .ds = 0x5606,
                 .stride1 = 1,
                 .mask = 0x60,
                 .spec = "city-and-market.md 6.2",
                 .summary = "CJ[n] bits 5-6: A-IV price change of event n"});
    // Pool record 62 shares its bytes with A[1..3] and is left out.
    f.push_back({.pattern = "news.pool.<k>.mask",
                 .var1 = "k",
                 .first1 = 0,
                 .last1 = 61,
                 .type = RT::u8,
                 .source = kExeC,
                 .ds = 0x5420,
                 .stride1 = 3,
                 .spec = "city-and-market.md 6.5",
                 .summary = "condition mask of random-news record k (phase, season)"});
    f.push_back({.pattern = "news.pool.<k>.event",
                 .var1 = "k",
                 .first1 = 0,
                 .last1 = 61,
                 .type = RT::u8,
                 .source = kExeC,
                 .ds = 0x5421,
                 .stride1 = 3,
                 .min = 0,
                 .max = 149,
                 .spec = "city-and-market.md 6.5",
                 .summary = "event id of random-news record k"});
    f.push_back({.pattern = "news.pool.<k>.group",
                 .var1 = "k",
                 .first1 = 0,
                 .last1 = 61,
                 .type = RT::bits,
                 .source = kExeC,
                 .ds = 0x5422,
                 .stride1 = 3,
                 .mask = 0xC0,
                 .spec = "city-and-market.md 6.5",
                 .summary = "group of random-news record k (0 = never picked)"});
    f.push_back({.pattern = "news.random.cooldown.<g>",
                 .var1 = "g",
                 .first1 = 1,
                 .last1 = 3,
                 .type = RT::u8,
                 .source = kSpec,
                 .min = 0,
                 .max = 63,
                 .constants = {13, 26, 52},
                 .spec = "city-and-market.md 6.5",
                 .summary = "weeks a fired record of group g waits (6-bit field)"});
    return f;
}

std::pair<std::int64_t, std::int64_t> type_range(RuleType t, std::uint8_t mask) {
    switch (t) {
        case RuleType::u8:
            return {0, 255};
        case RuleType::i8:
            return {-128, 127};
        case RuleType::u16:
            return {0, 65535};
        case RuleType::i16:
            return {-32768, 32767};
        case RuleType::i32:
            return {std::numeric_limits<std::int32_t>::min(), kI32Max};
        case RuleType::bits:
            return {0, mask >> std::countr_zero(mask)};
    }
    return {0, 0};
}

std::string expand(std::string_view pattern, std::string_view var, int value) {
    std::string out(pattern);
    const std::string token = std::format("<{}>", var);
    if (const auto at = out.find(token); at != std::string::npos) {
        out.replace(at, token.size(), std::to_string(value));
    }
    return out;
}

std::int64_t spec_value(std::string_view key) {
    const auto it = std::ranges::find(kSpecValues, key, &SpecValue::key);
    if (it == kSpecValues.end()) {
        OA4_LOG_ERROR("sim", "rule catalogue: no spec value for {}", key);
        return 0;
    }
    return it->value;
}

std::vector<RuleDef> build_catalogue() {
    std::vector<RuleDef> out;
    for (const Family& fam : families()) {
        const auto [tmin, tmax] = type_range(fam.type, fam.mask);
        const bool own_range = fam.min != 0 || fam.max != 0;
        const int last1 = fam.var1.empty() ? fam.first1 : fam.last1;
        const int last2 = fam.var2.empty() ? fam.first2 : fam.last2;
        std::string index;
        if (!fam.var1.empty()) {
            index = std::format("{} = {}..{}", fam.var1, fam.first1, fam.last1);
        }
        if (!fam.var2.empty()) {
            index += std::format(", {} = {}..{}", fam.var2, fam.first2, fam.last2);
        }
        std::string where = "spec constant";
        if (fam.source != RuleSource::spec) {
            where = std::format("DS:{:#06x}", fam.ds);
            if (!fam.var1.empty()) {
                where +=
                    fam.stride1 == 1 ? std::format(" + {}", fam.var1) : std::format(" + {}{}", fam.stride1, fam.var1);
            }
            if (!fam.var2.empty()) {
                where +=
                    fam.stride2 == 1 ? std::format(" + {}", fam.var2) : std::format(" + {}{}", fam.stride2, fam.var2);
            }
            if (fam.type == RuleType::bits) {
                where += std::format(", bits {:#04x}", fam.mask);
            }
        }
        std::size_t n = 0;
        for (int i = fam.first1; i <= last1; ++i) {
            for (int j = fam.first2; j <= last2; ++j, ++n) {
                RuleDef d;
                d.key = expand(expand(fam.pattern, fam.var1, i), fam.var2, j);
                d.family = std::string(fam.pattern);
                d.index = index;
                d.type = fam.type;
                d.min = own_range ? fam.min : tmin;
                d.max = own_range ? fam.max : tmax;
                d.source = fam.source;
                d.mask = fam.mask;
                d.where = where;
                if (fam.source != RuleSource::spec) {
                    d.ds = fam.ds + static_cast<std::uint32_t>(i - fam.first1) * fam.stride1 +
                           static_cast<std::uint32_t>(j - fam.first2) * fam.stride2;
                } else if (!fam.constants.empty()) {
                    d.constant = n < fam.constants.size() ? fam.constants[n] : 0;
                } else {
                    d.constant = spec_value(d.key);
                }
                d.spec = fam.spec;
                d.summary = fam.summary;
                out.push_back(std::move(d));
            }
        }
    }
    return out;
}

const std::vector<RuleDef>& catalogue_vector() {
    static const std::vector<RuleDef> kCatalogue = build_catalogue();
    return kCatalogue;
}

const std::unordered_map<std::string_view, std::size_t>& key_index() {
    static const auto kIndex = [] {
        std::unordered_map<std::string_view, std::size_t> m;
        const auto& cat = catalogue_vector();
        for (std::size_t i = 0; i < cat.size(); ++i) {
            m.emplace(cat[i].key, i);
        }
        return m;
    }();
    return kIndex;
}

std::int64_t read_exe(const RuleDef& d, const transport::Tables& tt, const city::CityTables& ct) {
    const auto u8 = [&](std::uint32_t ds) -> std::uint8_t {
        return d.source == RuleSource::exe_transport ? tt.u8(ds) : ct.u8(ds);
    };
    const auto u16 = [&](std::uint32_t ds) -> std::uint16_t {
        return d.source == RuleSource::exe_transport ? tt.u16(ds) : ct.u16(ds);
    };
    switch (d.type) {
        case RuleType::u8:
            return u8(d.ds);
        case RuleType::i8:
            return static_cast<std::int8_t>(u8(d.ds));
        case RuleType::u16:
            return u16(d.ds);
        case RuleType::i16:
            return static_cast<std::int16_t>(u16(d.ds));
        case RuleType::i32:
            return static_cast<std::int32_t>(static_cast<std::uint32_t>(u16(d.ds)) |
                                             (static_cast<std::uint32_t>(u16(d.ds + 2)) << 16U));
        case RuleType::bits:
            return (u8(d.ds) & d.mask) >> std::countr_zero(d.mask);
    }
    return 0;
}

}  // namespace

std::string_view to_string(RuleType type) noexcept {
    switch (type) {
        case RuleType::u8:
            return "u8";
        case RuleType::i8:
            return "i8";
        case RuleType::u16:
            return "u16";
        case RuleType::i16:
            return "i16";
        case RuleType::i32:
            return "i32";
        case RuleType::bits:
            return "bits";
    }
    return "?";
}

std::string_view to_string(RuleSource source) noexcept {
    switch (source) {
        case RuleSource::spec:
            return "spec";
        case RuleSource::exe_transport:
        case RuleSource::exe_city:
            return "exe";
    }
    return "?";
}

std::span<const RuleDef> RuleSet::catalogue() {
    return catalogue_vector();
}

const RuleDef* RuleSet::find(std::string_view key) {
    const auto& idx = key_index();
    const auto it = idx.find(key);
    return it == idx.end() ? nullptr : &catalogue_vector()[it->second];
}

RuleSet RuleSet::vanilla(const transport::Tables* transport, const city::CityTables* city, Currency currency) {
    const auto& cat = catalogue_vector();
    RuleSet set;
    set.exe_loaded_ = transport != nullptr && city != nullptr;
    set.values_.resize(cat.size(), 0);
    for (std::size_t i = 0; i < cat.size(); ++i) {
        const RuleDef& d = cat[i];
        if (d.source == RuleSource::spec) {
            set.values_[i] = d.constant;
        } else if (set.exe_loaded_) {
            set.values_[i] = read_exe(d, *transport, *city);
        }
    }
    // The edition's own values of the money keys (currency.hpp).
    for (const CurrencyKey& k : currency_key_values(currency)) {
        const auto it = key_index().find(k.key);
        if (it == key_index().end()) {
            OA4_LOG_ERROR("sim", "rule set: currency key {} is not in the catalogue (programming error)", k.key);
            continue;
        }
        set.values_[it->second] = k.value;
    }
    OA4_LOG_DEBUG("sim", "rule set: {} keys, EXE values {}, currency {}", cat.size(),
                  set.exe_loaded_ ? "loaded" : "unknown", to_string(currency));
    return set;
}

std::optional<std::int64_t> RuleSet::get(std::string_view key) const {
    const auto& idx = key_index();
    const auto it = idx.find(key);
    if (it == idx.end() || it->second >= values_.size()) {
        return std::nullopt;
    }
    if (catalogue_vector()[it->second].source != RuleSource::spec && !exe_loaded_) {
        return std::nullopt;
    }
    return values_[it->second];
}

bool RuleSet::set(std::string_view key, std::int64_t value, std::string* error) {
    const auto& idx = key_index();
    const auto it = idx.find(key);
    const auto report = [&](std::string text) {
        OA4_LOG_WARN("sim", "rule set: {}", text);
        if (error != nullptr) {
            *error = std::move(text);
        }
        return false;
    };
    if (it == idx.end() || it->second >= values_.size()) {
        return report(std::format("unknown rule key '{}'", key));
    }
    const RuleDef& d = catalogue_vector()[it->second];
    if (value < d.min || value > d.max) {
        return report(std::format("{} = {} is outside {}..{} ({})", key, value, d.min, d.max, to_string(d.type)));
    }
    if (d.source != RuleSource::spec && !exe_loaded_) {
        return report(std::format("{} comes from the EXE, which is not loaded", key));
    }
    values_[it->second] = value;
    return true;
}

namespace {

// Where a spec key lands in RuleParams: the first element of its family and the family's size (1 = single key).
struct ParamSlot {
    std::int32_t* (*first)(RuleParams&);
    std::size_t count;
};

const std::unordered_map<std::string_view, ParamSlot>& param_slots() {
    static const std::unordered_map<std::string_view, ParamSlot> kSlots = [] {
        std::unordered_map<std::string_view, ParamSlot> m;
#define OA4_RULE_PARAM_SLOT(field, key, vanilla) m.emplace(key, ParamSlot{[](RuleParams& p) { return &p.field; }, 1});
        OA4_RULE_PARAM_SINGLES(OA4_RULE_PARAM_SLOT)
#undef OA4_RULE_PARAM_SLOT
        const auto array = [&m](std::string_view family, std::int32_t* (*first)(RuleParams&), std::size_t count) {
            m.emplace(family, ParamSlot{first, count});
        };
        array("economy.milestone.<n>.up", [](RuleParams& p) { return p.milestone_up.data(); }, 5);
        array("economy.milestone.<n>.down", [](RuleParams& p) { return p.milestone_down.data(); }, 5);
        array("economy.milestone2.<n>.length", [](RuleParams& p) { return p.milestone2_length.data(); }, 4);
        array("economy.milestone2.<n>.down", [](RuleParams& p) { return p.milestone2_down.data(); }, 4);
        array("construction.station.tool_price.<t>", [](RuleParams& p) { return p.station_tool_price.data(); }, 8);
        array("market.company.<i>.volatility", [](RuleParams& p) { return p.volatility.data(); }, 36);
        array("market.scenario.<s>.held_shares", [](RuleParams& p) { return p.scenario_held_shares.data(); }, 10);
        array("market.scenario.<s>.outside_holder", [](RuleParams& p) { return p.scenario_outside_holder.data(); }, 10);
        array("news.random.cooldown.<g>", [](RuleParams& p) { return p.news_cooldown.data(); }, 3);
        return m;
    }();
    return kSlots;
}

template <class T>
void write_exe(const RuleDef& d, std::int64_t value, T& tables) {
    const auto v = static_cast<std::uint64_t>(value);
    switch (d.type) {
        case RuleType::u8:
        case RuleType::i8:
            tables.set_u8(d.ds, static_cast<std::uint8_t>(v & 0xFFU));
            break;
        case RuleType::u16:
        case RuleType::i16:
            tables.set_u16(d.ds, static_cast<std::uint16_t>(v & 0xFFFFU));
            break;
        case RuleType::i32:
            tables.set_u16(d.ds, static_cast<std::uint16_t>(v & 0xFFFFU));
            tables.set_u16(d.ds + 2, static_cast<std::uint16_t>((v >> 16U) & 0xFFFFU));
            break;
        case RuleType::bits: {
            const unsigned shift = static_cast<unsigned>(std::countr_zero(d.mask));
            const auto old = tables.u8(d.ds);
            tables.set_u8(d.ds, static_cast<std::uint8_t>((old & ~d.mask) | ((v << shift) & d.mask)));
            break;
        }
    }
}

}  // namespace

RuleParams RuleSet::params() const {
    RuleParams p;
    const auto& cat = catalogue_vector();
    std::string_view last_family;
    std::size_t ordinal = 0;
    for (std::size_t i = 0; i < cat.size() && i < values_.size(); ++i) {
        const RuleDef& d = cat[i];
        if (d.source != RuleSource::spec) {
            continue;
        }
        ordinal = d.family == last_family ? ordinal + 1 : 0;
        last_family = d.family;
        const auto it = param_slots().find(d.family);
        if (it == param_slots().end() || ordinal >= it->second.count) {
            OA4_LOG_ERROR("sim", "rule set: spec key {} has no RuleParams slot (programming error)", d.key);
            continue;
        }
        it->second.first(p)[ordinal] = static_cast<std::int32_t>(values_[i]);
    }
    return p;
}

void RuleSet::apply_to(transport::Tables& transport, city::CityTables& city) const {
    if (!exe_loaded_) {
        return;
    }
    const auto& cat = catalogue_vector();
    for (std::size_t i = 0; i < cat.size() && i < values_.size(); ++i) {
        const RuleDef& d = cat[i];
        if (d.source == RuleSource::exe_transport) {
            write_exe(d, values_[i], transport);
        } else if (d.source == RuleSource::exe_city) {
            write_exe(d, values_[i], city);
            // The 82 price words are read by both models (transport tool prices, city news 0x40).
            if (d.ds >= city::kDsBuildingPrices && d.ds < city::kDsBuildingPrices + 2 * city::kBuildingPriceWords) {
                write_exe(d, values_[i], transport);
            }
        }
    }
}

std::vector<std::string> RuleSet::changed_keys(const RuleSet& vanilla) const {
    std::vector<std::string> keys;
    const auto& cat = catalogue_vector();
    for (std::size_t i = 0; i < cat.size() && i < values_.size() && i < vanilla.values_.size(); ++i) {
        if (values_[i] != vanilla.values_[i]) {
            keys.push_back(cat[i].key);
        }
    }
    return keys;
}

std::string RuleSet::canonical(const RuleOptions& options) const {
    const auto& cat = catalogue_vector();
    std::string text = std::format("openA4-rules {}\nexe={}\n", kRulesCatalogueVersion, exe_loaded_ ? 1 : 0);
    text.reserve(cat.size() * 32);
    for (std::size_t i = 0; i < cat.size(); ++i) {
        text += cat[i].key;
        if (cat[i].source != RuleSource::spec && !exe_loaded_) {
            text += "=?\n";
        } else {
            text += std::format("={}\n", i < values_.size() ? values_[i] : 0);
        }
    }
    for (const std::string& option : active_options(options)) {
        text += std::format("option.{}{}\n", option, option.find('=') == std::string::npos ? "=1" : "");
    }
    return text;
}

std::string RuleSet::hash(const RuleOptions& options) const {
    return "sha256:" + sha256_hex(canonical(options));
}

std::string vanilla_rules_hash(const transport::Tables* transport, const city::CityTables* city, Currency currency) {
    return RuleSet::vanilla(transport, city, currency).hash(RuleOptions{});
}

}  // namespace oa4::sim
