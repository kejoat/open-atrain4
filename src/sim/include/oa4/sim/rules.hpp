#pragma once
// Rule options of the remake (ADR 0008, design docs/design/mod-api.md section 7, roadmap M8.1). Vanilla = all off.
//
// Two kinds, each with a stable id that saves (OPENA4.JSON "options") and the Extras menu use:
// - fix.<area>.<name>: switches off one quirk from the specs' quirk lists (economy.md 14, transport.md 8,
//   city-and-market.md 1.11 / 2 / 4 / 6). Off = the original's behaviour, bit for bit.
// - tweak.<name>: the owner's comfort options (plan.md section 4); tweaks with a number carry it as a parameter
//   option "tweak.<name>.<param>" that only counts while its tweak is on.
// The catalogue (option_catalogue()) lists every option with its spec reference; docs/modding/rules.md is generated
// from it by `openA4-cli mod rules --markdown`.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/sim/rule_params.hpp"

namespace oa4::sim {

class ModHooks;  // mod_hooks.hpp

struct FixOptions {
    // --- economy.md 14 (and 6) ---
    bool saturating_cash = false;         // interest, dividends, tax, loan repayment use the clamped add (14.1)
    bool stop_upkeep_size = false;        // bus-stop upkeep reads the stop's own size class (14.3)
    bool dividend_signed_change = false;  // a falling price lowers the dividend rate (14.5)
    bool leap_day_loans = false;          // a loan due on 29 February of a non-leap year is due on 28 February (14.6)
    bool keep_tax_on_load = false;        // a load clears the tax due only outside April..June (14.7)
    bool no_milestone_marker = false;     // unpaid tax / loans do not write 0x10 / 0x11 into the milestone level (14.9)
    bool vehicle_value_sell_mode = false;  // the vehicle valuation ignores the train dialog's sell mode (6)
    bool report_after_load = false;  // a game loaded before the first new game of the run gets its annual report (7)
    // --- land valuation (city-and-market.md 2, economy.md 6) ---
    bool land_valuation_xy = false;  // the walk of a counted cell starts at the cell itself, not at (row, x)
    bool land_last_row = false;      // row 127 is valued too
    // --- transport.md 8 ---
    bool station_track_field = false;     // station track test reads the 2-bit field of the cell (8.1)
    bool schedule_12_13 = false;          // schedule nibbles 12 / 13 stop one hour like 14 (8.2)
    bool station_revenue_stat = false;    // train stations count the booked income R / 4 (8.4)
    bool boarding_cost_category = false;  // buses book the boarding cost as bus expense (8.5)
    bool freight_income = false;          // freight income with a 32-bit product (8.5)
    bool no_self_block = false;           // the collision test skips the vehicle's own cars (8.7)
    bool bus_sale = false;                // selling a bus needs no cash (8.8)
    bool removal_fee = false;             // removal fee of the removed vehicle at the placement rate (8.10)
    bool bus_on_monorail = false;         // buses can only be placed on road pieces (8.11)
    bool remove_on_slope = false;         // vehicles standing on a slope piece can be removed (8.25)
    bool reversal_sprites = false;        // a reversal computes the car sprite codes like a move (8.15)
    bool station_stat_cap = false;        // station statistics stop at 30,000 (8.16)
    bool signed_demand = false;           // negative demand boards nobody: arithmetic halving, signed caps (8.18)
    // --- construction (transport.md 8) ---
    bool drag_price_overflow = false;  // the drag price's step product is 32-bit (8.13)
    bool slope_price = false;          // the slope tool tests the full price, not a quarter (8.12)
    bool station_price = false;        // the station tool tests the full price and refunds a failed record (8.23)
    bool super_project_cost = false;   // super-project cost lines and total without the 16-bit wraps (SP 4.4, 8.2)
    // --- city-and-market.md 1.11 ---
    bool growth_period = false;            // the growth index runs over 100 slots, no idle slot (1)
    bool jitter_range_check = false;       // a candidate cell pushed off the map by the jitter is rejected (2)
    bool all_building_types = false;       // growth type 7, business base 0xF8 and variant +2 can be drawn (4)
    bool material_check = false;           // the material dry run asks for the full cost (5)
    bool growth_view_independent = false;  // the clearance test of growth ignores the map view (6)
    bool stats_start_at_zero = false;      // the hourly city statistics sums start at 0 like the load-time ones (7)
    // --- city-and-market.md 4 ---
    bool stock_base_prices = false;  // stock base prices from BASE.DAT (4.2)
    // Daily price moves with a 32-bit product, capped at 65,535 (4.3). Not the weekly volumes (4.5): their overflow
    // is what keeps the outside investor slow, so the full volumes are a gameplay tweak (full_share_volume, #51).
    bool percent_overflow = false;
    bool takeover_check = false;    // the weekly takeover check also runs when the A-IV volume is 0 (4.5)
    bool takeover_warning = false;  // the takeover warning threshold does not wrap below 4,810 shares (4.5)
    bool sell_fee = false;          // a share sale books the 1 % fee it charges, not 35 % (4.6)
    // --- city-and-market.md 6 ---
    bool price_op_overflow = false;    // the news A-IV price changes use a 32-bit product, capped at 65,535 (6.2)
    bool keep_scenario = false;        // news 0x40 raises the 81 building prices only, not the scenario number (6.3)
    bool group_counter_floor = false;  // random-news group counters do not drop below 0 (6.5)
    bool summer_mask = false;          // the season mask is not sign-extended: summer news can fire (6.5 a)
    bool pick_any_candidate = false;   // the random pick covers every candidate and never pool record 0 (6.5 b)
    bool cooldown_replace = false;     // a new cooldown replaces the running one instead of an OR (6.5 d)
    // --- user interface (ui.md) ---
    bool boerse_refresh = false;  // the stock exchange redraws its buy fields right after a buy (15.1, #49, #100)
    // An own message text of 60 bytes or more no longer runs from its buffer 6a1a:5D5A into the tool area word and the
    // subsidiary x table (3, #160).
    bool message_overflow = false;

    bool operator==(const FixOptions&) const = default;
};

struct TweakOptions {
    bool bank_always_open = false;  // bank and stock exchange skip the day-type and office-hours refusals (9.1)
    bool no_tax = false;            // skip the 1 June tax payment (8)
    bool monthly_payment = false;   // pay monthly_payment_amount on day 1 at 0:00 (cash only, no income booking)
    std::int32_t monthly_payment_amount = 5'000'000;  // units (50 million DM)
    // A new game starts with start_capital_amount in cash instead of the original's (economy.md 12, 13.3; issue #137):
    // applied once at the start, never during play.
    bool start_capital = false;
    std::int32_t start_capital_amount = 12'500'000;  // units (125 million DM, the original's start cash)
    bool higher_loan_limit = false;                  // loan limit = AKTIVA x loan_limit_percent / 100 - loans (9.2)
    std::int32_t loan_limit_percent = 100;           // vanilla: 70
    bool real_time_rng = false;  // the original's real-time random term instead of the nominal clock (ADR 0014)
    // Weekly share volumes (and the outside investor's A-IV purchase) with a 32-bit product: 4..9 % of the shares as
    // intended, so the investor buys about 3x as fast in a slump (city-and-market.md 4.5).
    bool full_share_volume = false;
    // More than 511 cell stacks (M9.16, saves.md 13): DB grows, its counts are derived; maps and saves that use more
    // are written in the remake-only extension (the original lists them as empty slots).
    bool unlimited_catalogue = false;
    // Game end (economy.md 11, issue #58): each switch turns off one end condition of check_game_end; all four
    // together are the "Endlosspiel" preset (endless_game()). The warnings and milestone messages keep running.
    bool no_win = false;         // cash >= economy.win_cash no longer wins
    bool no_bankruptcy = false;  // cash <= 0 no longer loses: cash may stay negative (down to economy.cash.min)
    bool no_takeover = false;    // an outside majority of A-IV shares raises a warning, not news 0x17 and game over
    bool no_year_limit = false;  // the year stays 999 instead of rolling over to 1 (which ends the game)
    // 64-bit cash up to kCashMax64 units (#152): the full value in the save sidecar, AV.DAT clamped to 0x7FFFFFFF;
    // money fields abbreviate what no longer fits (12,345 MRD).
    bool cash_64bit = false;
    // Modern only (#133, transport.md 4.5a): track laid to the map edge may be opened as a map-edge portal (piece
    // 0x08) for a one-time fee of portal_base_fee + city size class x portal_class_fee units; the track tool's remove
    // mode takes a portal away. Counts only together with RuleOptions::modern_construction.
    bool player_portals = false;
    std::int32_t portal_base_fee = 500'000;   // units (5 million DM)
    std::int32_t portal_class_fee = 250'000;  // units per size class 0..4 (2.5 million DM)
    // Modern only (#190, transport.md 3.8.5f): the land tool's purchase adds a surcharge to a cell that holds a field
    // (0xB3) or a town house (0xBC / 0xBD); the original prices a cell by its district only. Counts only together with
    // RuleOptions::modern_construction.
    bool land_content_surcharge = false;
    std::int32_t land_field_surcharge = 25;  // percent of the cell's price
    std::int32_t land_house_surcharge = 50;  // percent of the cell's price
    // Modern only (#191, transport.md 3.8.5h item 2a): the demolish tool also buys out and removes what the town owns
    // and the market never sells - the town's houses 0xBC / 0xBD, fields 0xB3 and buildings of the tools' kinds nobody
    // owns (factories, the big towers) - at the land price of its cells plus the removal. Counts only together with
    // RuleOptions::modern_construction.
    bool demolish_town = false;
    // Modern only (#199, transport.md 3.8.2): the S-Bahn may start on any track of an elevated station, not only on
    // platform 5; a drag along a station row turns that row's station track into S-Bahn track. Counts only together
    // with RuleOptions::modern_construction.
    bool monorail_any_platform = false;
    // Modern only (#202, transport.md 3.8.2 "Flexible tunnels"): the tunnel tool starts outside the hill too (the drag
    // line's entry into the terrain), its extent walks run to the area's edge instead of 32 tests, and above ground it
    // takes the level a rail drag would start on. The pieces are the original's: saves stay loadable by the original.
    bool flexible_tunnels = false;
    // Modern only (#195, transport.md 3.8.5a): the building tools put multi-cell buildings (class 0) on any cell
    // instead of snapping them to the grid of their size; such a building's cells get entries in the remake-only piece
    // layer (MapLayers::pieces). Counts only together with RuleOptions::modern_construction.
    bool free_building_placement = false;
    // Modern (#200, transport.md 4.6a): each freight train's timetable chooses per station whether it may load and /
    // or unload material there (transport::FreightStops, command freight_stop); a delivery is paid by the distance
    // from the pick-up place instead of the last stop. Off: the original's automatic rule, the settings are ignored.
    bool freight_stop_control = false;
    // #220 (transport.md 3.8.4e): a small station (type 0..3, the country station) can be expanded once, to a second
    // track and a second platform (platform word 0x0035: rows 0..3 of the original's first expansion, without its
    // outer track row 4); the station window offers EXPAND / REDUCE for it. A second expansion is refused.
    bool larger_country_station = false;
    // #224 (transport.md 3.8.5d): the building tool's parks (tool 15 variants 0..3) and woods (variants 4, 5) skip
    // the material dry run and take no material units.
    bool green_without_material = false;
    // #363 (transport.md 3.8.5j): count limits of the building tools. more_ports lifts the port tool's cap of five
    // (DS:0x16A2 >= 5 -> -15); a port beyond the fifth ship record gets a record of its own (kept in the save
    // sidecar). more_airports lifts the one-airport rule (DS:0x16A0 != 0 -> -14); every further airport gets its own
    // pair of planes (sidecar) and AV.DAT keeps the flag at 1. Off only while the game keeps the original's count
    // (MidGame::unless_over_limit).
    bool more_ports = false;
    bool more_airports = false;
    // #377 (transport.md 3.8.5j): up to 30 buses instead of 20. Buses 21..30 use the remake-only slots 52..61, each
    // stepped right after slot 30..39 in the same tick, with their SB / PB fields in the save sidecar. Off only while
    // none of them is bought (MidGame::unless_over_limit).
    bool more_buses = false;

    bool operator==(const TweakOptions&) const = default;
};

struct RuleOptions {
    FixOptions fix{};
    TweakOptions tweak{};
    // Spec-constant rule values (RuleSet keys, M8.6): vanilla defaults; a mod patch changes them. Not an option: never
    // listed by active_options(); the effective rules hash covers them through the RuleSet.
    RuleParams params{};
    // Mod hooks of the running game (mod_hooks.hpp; not owned, may be null). Not an option: not compared, not saved,
    // not part of the rules hash. Rides along here so every rule that reads the options (economy, bank, transport
    // and city through Network::rules) reaches its call points without another parameter.
    ModHooks* hooks = nullptr;
    // The Modern run's construction rules (the remake's own, not the original's): a station EXPAND refuses new rows
    // over water or off the map (transport.md 3.8.4a, #141), Super Project pillars give way to the port ships' lanes
    // (super-projects.md 13, #142), and stations keep and accept S-Bahn track (transport.md 3.8.4a, #203). Not an
    // option: the game sets it for every Modern run (off in Classic, the editor, the CLI and the oracle tools); not
    // compared, not saved, not part of the rules hash.
    bool modern_construction = false;

    // True when every switch is off (parameters of tweaks that are off do not count).
    [[nodiscard]] bool vanilla() const noexcept;
    // True when a tweak lets money reach the i32 limits (a game-end switch or cash_64bit): then every
    // plain i32 money add of the original saturates instead of wrapping (economy::apply_rule_limits).
    [[nodiscard]] bool saturating_money() const noexcept;
    // Upper clamp of the saturating cash bookings: economy.cash.max, kCashMax64 with tweak.cash_64bit.
    [[nodiscard]] std::int64_t cash_max() const noexcept;
    bool operator==(const RuleOptions& other) const {
        return fix == other.fix && tweak == other.tweak && params == other.params;
    }
};

// --- catalogue ---

enum class OptionKind : std::uint8_t { fix, tweak };

struct OptionInfo {
    std::string_view id;  // stable id, e.g. "fix.economy.saturating_cash", "tweak.monthly_payment.amount"
    OptionKind kind = OptionKind::fix;
    std::string_view parent;                // integer parameters: id of the switch they belong to; "" for switches
    std::string_view spec;                  // spec reference, e.g. "economy.md 14.1"
    std::string_view summary;               // what "on" does (switches) or what the number means (parameters)
    bool& (*flag)(RuleOptions&) = nullptr;  // switches
    std::int32_t& (*number)(RuleOptions&) = nullptr;  // parameters
    std::int32_t min = 0;                             // parameters: allowed range
    std::int32_t max = 0;

    [[nodiscard]] bool is_switch() const noexcept { return flag != nullptr; }
};

// Every option in a fixed order (fixes by area, then tweaks; a parameter right after its switch).
[[nodiscard]] std::span<const OptionInfo> option_catalogue() noexcept;
[[nodiscard]] const OptionInfo* find_option(std::string_view id) noexcept;

// Whether an option may change while a game runs (issue #148, decided from the code; docs/modding/rules.md "Changing
// rules in a running game"). A number follows its switch. A running Modern game changes options only through the
// player command set_rule (commands/command.hpp), whose refusals (cmd::rule_lock) also check the `unless_*` states.
enum class MidGame : std::uint8_t {
    allowed,          // read each time it acts, nothing derived from it is kept
    new_game_only,    // acts only when a new game starts (tweak.start_capital)
    random_source,    // the random source is fixed for the whole run, a replay needs it from the start (real_time_rng)
    price_base,       // the share prices move around the base prices it picks (fix.market.stock_base_prices)
    unless_extended,  // tweak.unlimited_catalogue: on at any time, off only while the catalogue fits DB.DAT
    unless_planned,   // fix.construction.super_project_cost: not while a Super Project is picked but not accepted
    unless_over_cap,  // tweak.cash_64bit: off only while the money fits the lower cap
    unless_free_placed,  // tweak.free_building_placement: off only while no freely placed building stands (#195)
    unless_over_limit,   // tweak.more_ports / more_airports / more_buses: off only while the original's count is kept
                         // (#363, #377)
};
[[nodiscard]] MidGame option_mid_game(std::string_view id) noexcept;
// True for the options a running game never changes (new_game_only, random_source, price_base).
[[nodiscard]] bool mid_game_locked(MidGame m) noexcept;
// One line for the generated catalogue: "yes", "yes, unless <state>" or "no: <reason>".
[[nodiscard]] std::string_view mid_game_note(MidGame m) noexcept;
// Stable 32-bit key of an option id (FNV-1a of the id): the set_rule command carries it, so a command stays
// integer-only and its meaning does not depend on the catalogue's order. find_option_key: nullptr for a key no option
// has.
[[nodiscard]] std::int32_t option_key(std::string_view id) noexcept;
[[nodiscard]] const OptionInfo* find_option_key(std::int32_t key) noexcept;

[[nodiscard]] bool option_flag(const RuleOptions& options, const OptionInfo& info);
[[nodiscard]] std::int32_t option_number(const RuleOptions& options, const OptionInfo& info);
// Sets option `id`; false (and `error` filled) for an unknown id, a wrong kind of value or a number out of range.
bool set_option(RuleOptions& options, std::string_view id, bool on, std::string* error = nullptr);
bool set_option_number(RuleOptions& options, std::string_view id, std::int64_t value, std::string* error = nullptr);
// Parses "id" (switch on), "id=on|off|true|false|1|0" or "id=<number>" (parameter); false + error otherwise.
bool parse_option(RuleOptions& options, std::string_view text, std::string* error = nullptr);

// The "Endlosspiel" preset (#58): true when all four game-end switches are on; set_endless_game switches all four.
[[nodiscard]] bool endless_game(const RuleOptions& options) noexcept;
void set_endless_game(RuleOptions& options, bool on) noexcept;

// Ids of the switches that are on, in catalogue order, each followed by its parameters ("id=value").
[[nodiscard]] std::vector<std::string> active_options(const RuleOptions& options);

}  // namespace oa4::sim
