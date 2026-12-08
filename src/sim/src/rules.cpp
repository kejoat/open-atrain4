#include "oa4/sim/rules.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/sim/arith.hpp"

namespace oa4::sim {
namespace {

// One catalogue row. FIX/TWEAK take the member name; PARAM the parameter member, its parent id and its range.
#define OA4_FIX(member, id_, spec_, summary_)                                \
    OptionInfo{.id = id_,                                                    \
               .kind = OptionKind::fix,                                      \
               .parent = "",                                                 \
               .spec = spec_,                                                \
               .summary = summary_,                                          \
               .flag = [](RuleOptions& r) -> bool& { return r.fix.member; }, \
               .number = nullptr,                                            \
               .min = 0,                                                     \
               .max = 0}
#define OA4_TWEAK(member, id_, spec_, summary_)                                \
    OptionInfo{.id = id_,                                                      \
               .kind = OptionKind::tweak,                                      \
               .parent = "",                                                   \
               .spec = spec_,                                                  \
               .summary = summary_,                                            \
               .flag = [](RuleOptions& r) -> bool& { return r.tweak.member; }, \
               .number = nullptr,                                              \
               .min = 0,                                                       \
               .max = 0}
#define OA4_PARAM(member, id_, parent_, spec_, summary_, lo, hi)                                                      \
    OptionInfo {                                                                                                      \
        .id = id_, .kind = OptionKind::tweak, .parent = parent_, .spec = spec_, .summary = summary_, .flag = nullptr, \
        .number = [](RuleOptions& r) -> std::int32_t& { return r.tweak.member; }, .min = lo, .max = hi                \
    }

// clang-format off
const std::array kCatalogue{
    // economy.md 14 and 6
    OA4_FIX(saturating_cash, "fix.economy.saturating_cash", "economy.md 2, 14.1",
            "deposit interest, dividends, the June tax and loan repayments use the clamped cash add of the bookings"),
    OA4_FIX(stop_upkeep_size, "fix.economy.stop_upkeep_size", "economy.md 4, 14.3",
            "bus-stop upkeep uses the size class of the stop itself, not of the station with the same index"),
    OA4_FIX(dividend_signed_change, "fix.economy.dividend_signed_change", "economy.md 9.6, 14.5",
            "a share price below last Saturday's lowers the dividend rate (signed difference, rate 8..28)"),
    OA4_FIX(leap_day_loans, "fix.economy.leap_day_loans", "economy.md 9.4, 14.6",
            "a loan due on 29 February of a year without that day is reminded and repaid as due on 28 February"),
    OA4_FIX(keep_tax_on_load, "fix.economy.keep_tax_on_load", "economy.md 8, 14.7",
            "loading a game clears the tax due only outside April..June and pays it when the load lands on 1 June 9:00, "
            "so a save from 1 June before 9:00 still pays"),
    OA4_FIX(no_milestone_marker, "fix.economy.no_milestone_marker", "economy.md 8, 11, 14.9",
            "unpaid tax or loan repayments leave the cash milestone level alone (no 0x10 / 0x11 marker)"),
    OA4_FIX(vehicle_value_sell_mode, "fix.economy.vehicle_value_sell_mode", "economy.md 6; transport.md 8.8",
            "the monthly vehicle valuation ignores the train dialog's sell mode (no x 6/10)"),
    OA4_FIX(report_after_load, "fix.economy.report_after_load", "economy.md 7, 12",
            "a game loaded before the first new game of the program run still gets its 1 April annual report"),
    OA4_FIX(land_valuation_xy, "fix.land.valuation_xy", "city-and-market.md 2; economy.md 6",
            "the land valuation prices a counted cell from the cell itself, not from (row, column) swapped"),
    OA4_FIX(land_last_row, "fix.land.last_row", "city-and-market.md 2; economy.md 6",
            "the land valuation covers map row 127 too"),
    // transport.md 8
    OA4_FIX(station_track_field, "fix.transport.station_track_field", "transport.md 4.6, 8.1",
            "the station stop test reads the 2-bit track field of each cell (shift 2 x (j mod 4), masked)"),
    OA4_FIX(schedule_12_13, "fix.transport.schedule_12_13", "transport.md 4.6, 8.2",
            "schedule nibbles 12 and 13 stop one hour like the default 14"),
    OA4_FIX(station_revenue_stat, "fix.transport.station_revenue_stat", "transport.md 4.6, 8.4",
            "train stations add the booked income (R / 4) to their revenue statistic, not R"),
    OA4_FIX(boarding_cost_category, "fix.transport.boarding_cost_category", "transport.md 4.6, 8.5",
            "buses book their boarding cost as bus expense (category 1)"),
    OA4_FIX(freight_income, "fix.transport.freight_income", "transport.md 4.6, 8.5",
            "freight income fare x delta x f / 150 / 4 without the two 16-bit products"),
    OA4_FIX(no_self_block, "fix.transport.no_self_block", "transport.md 4.3, 8.7",
            "a moving vehicle is not blocked by its own cars"),
    OA4_FIX(bus_sale, "fix.transport.bus_sale", "transport.md 6.1, 8.8",
            "selling a bus needs no cash"),
    OA4_FIX(removal_fee, "fix.transport.removal_fee", "transport.md 6.2, 8.10",
            "removing a vehicle costs the placement fee of the removed vehicle (not the selected one's, not doubled)"),
    OA4_FIX(bus_on_monorail, "fix.transport.bus_on_monorail", "transport.md 6.2, 8.11",
            "buses can be placed on road pieces only, not on monorail track"),
    OA4_FIX(remove_on_slope, "fix.transport.remove_on_slope", "transport.md 6.2, 8.25",
            "a vehicle standing on a slope piece can be removed (the original refuses with message 0x39)"),
    OA4_FIX(reversal_sprites, "fix.transport.reversal_sprites", "transport.md 4.4, 8.15",
            "a reversal computes the car sprite codes like a move (masked level, slope fix-up)"),
    OA4_FIX(station_stat_cap, "fix.transport.station_stat_cap", "transport.md 4.6, 8.16",
            "station statistics stop at 30,000 (no escape past 32,767, no creep)"),
    OA4_FIX(signed_demand, "fix.transport.signed_demand", "transport.md 4.5, 4.6, 8.18",
            "a negative demand boards nobody: arithmetic halving for buses, signed portal caps"),
    OA4_FIX(drag_price_overflow, "fix.construction.drag_price_overflow", "transport.md 3.8.2, 8.13",
            "the track drag price multiplies the steps in 32 bits (no 16-bit wrap on very long drags)"),
    OA4_FIX(slope_price, "fix.construction.slope_price", "transport.md 3.8.3, 8.12",
            "the slope tool tests the full price for affordability, not a quarter of it"),
    OA4_FIX(station_price, "fix.construction.station_price", "transport.md 3.8.4b, 8.23",
            "the station / bus-stop tool tests the full price and refunds it when the record cannot be created"),
    OA4_FIX(super_project_cost, "fix.construction.super_project_cost", "super-projects.md 4.4, 8.2",
            "the Super Project cost lines and their sum are not cut to 16 bits: ACCEPT charges the real (positive) "
            "price instead of crediting a wrapped negative total"),
    // city-and-market.md 1.11
    OA4_FIX(growth_period, "fix.city.growth_period", "city-and-market.md 1.2, 1.11.1",
            "the growth site index runs 0..99 without the idle slot 100"),
    OA4_FIX(jitter_range_check, "fix.city.jitter_range_check", "city-and-market.md 1.3, 1.11.2",
            "a growth candidate pushed off the map by the jitter is rejected"),
    OA4_FIX(all_building_types, "fix.city.all_building_types", "city-and-market.md 1.3, 1.4, 1.11.4",
            "growth can draw type entry 7, the 0xF8 business buildings and the +2 variants"),
    OA4_FIX(material_check, "fix.city.material_check", "city-and-market.md 1.5, 1.11.5",
            "the growth material test asks for the full cost, not for 1 unit"),
    OA4_FIX(growth_view_independent, "fix.city.growth_view_independent", "city-and-market.md 1.11.6",
            "town growth's clearance test ignores the view mode of the map window"),
    OA4_FIX(stats_start_at_zero, "fix.city.stats_start_at_zero", "city-and-market.md 1.9, 1.11.7",
            "the hourly city size and population sums start at 0 like the load-time ones"),
    // city-and-market.md 4
    OA4_FIX(stock_base_prices, "fix.market.stock_base_prices", "city-and-market.md 4.2",
            "stock base prices come from BASE.DAT, not from the pointer and palette words"),
    OA4_FIX(percent_overflow, "fix.market.percent_overflow", "city-and-market.md 4.3",
            "daily stock price percentages use a 32-bit product (capped at 65,535); the weekly volumes stay as in "
            "the original (see tweak.full_share_volume)"),
    OA4_FIX(takeover_check, "fix.market.takeover_check", "city-and-market.md 4.5",
            "the weekly takeover check runs also when the A-IV volume is 0"),
    OA4_FIX(takeover_warning, "fix.market.takeover_warning", "city-and-market.md 4.5",
            "the takeover warning threshold (half - 2,405) does not wrap when fewer than 4,810 shares exist"),
    OA4_FIX(sell_fee, "fix.market.sell_fee", "city-and-market.md 4.6",
            "a share sale books the 1 % fee it charges as expense, not 35 %"),
    // city-and-market.md 6
    OA4_FIX(price_op_overflow, "fix.news.price_op_overflow", "city-and-market.md 6.2",
            "the A-IV price changes of news events use a 32-bit product (capped at 65,535)"),
    OA4_FIX(keep_scenario, "fix.news.keep_scenario", "city-and-market.md 6.3",
            "news 0x40 raises the 81 building prices only, not the scenario number after them"),
    OA4_FIX(group_counter_floor, "fix.news.group_counter_floor", "city-and-market.md 6.4, 6.5",
            "a random-news group counter does not drop below 0 (group 1 is not blocked until the next reset)"),
    OA4_FIX(summer_mask, "fix.news.summer_mask", "city-and-market.md 6.5 (a)",
            "the season mask is compared without sign extension, so summer news can fire"),
    OA4_FIX(pick_any_candidate, "fix.news.pick_any_candidate", "city-and-market.md 6.5 (b)",
            "the random news pick covers every candidate and never fires pool record 0 instead"),
    OA4_FIX(cooldown_replace, "fix.news.cooldown_replace", "city-and-market.md 6.5 (d)",
            "a fired pool record's cooldown is set, not ORed into a running one"),
    // ui.md (display only, no effect on the simulation)
    OA4_FIX(boerse_refresh, "fix.ui.boerse_refresh", "ui.md 15.1",
            "after a buy the stock exchange window redraws the offered quantity, value and fee at once, not only "
            "after another share was chosen"),
    // ui.md 3 (changes the game: the bytes a long message text writes past its buffer)
    OA4_FIX(message_overflow, "fix.ui.message_overflow", "ui.md 3",
            "an own message text of 60 characters or more no longer overwrites the building tool's area and the map "
            "position (x) of the first subsidiaries"),
    // tweaks (plan.md section 4, economy.md 13.3)
    OA4_TWEAK(bank_always_open, "tweak.bank_always_open", "economy.md 9.1, 13.3",
              "bank and stock exchange are open every day at every hour (a news closure still applies)"),
    OA4_TWEAK(no_tax, "tweak.no_tax", "economy.md 8, 13.3", "the 1 June tax payment is skipped"),
    OA4_TWEAK(monthly_payment, "tweak.monthly_payment", "economy.md 13.3",
              "a fixed amount is added to cash on day 1 of every month at 0:00 (no income booking, not taxed)"),
    OA4_PARAM(monthly_payment_amount, "tweak.monthly_payment.amount", "tweak.monthly_payment", "economy.md 13.3",
              "amount in units of 10 DM", 1, 100'000'000),
    OA4_TWEAK(start_capital, "tweak.start_capital", "economy.md 12, 13.3",
              "a new game starts with this cash instead of the original's start cash (applied once at the start, "
              "never during play)"),
    OA4_PARAM(start_capital_amount, "tweak.start_capital.amount", "tweak.start_capital", "economy.md 12, 13.3",
              "start cash in units of 10 DM", 1, 1'000'000'000),
    OA4_TWEAK(higher_loan_limit, "tweak.higher_loan_limit", "economy.md 9.2, 13.3",
              "the loan limit is AKTIVA x percent / 100 - loans instead of x 7 / 10"),
    OA4_PARAM(loan_limit_percent, "tweak.higher_loan_limit.percent", "tweak.higher_loan_limit", "economy.md 9.2",
              "percent of AKTIVA", 1, 1000),
    OA4_TWEAK(real_time_rng, "tweak.real_time_rng", "rng.md; ADR 0014",
              "random numbers use the original's real-time term (BIOS clock) instead of the nominal clock: runs "
              "are not reproducible"),
    OA4_TWEAK(full_share_volume, "tweak.full_share_volume", "city-and-market.md 4.5",
              "weekly share volumes are 4-9 % of the shares (32-bit product); in a slump the outside investor then "
              "buys about three times as many A-IV shares: buy A-IV shares regularly, otherwise a hostile "
              "takeover threatens"),
    OA4_TWEAK(unlimited_catalogue, "tweak.unlimited_catalogue", "saves.md 8, 13; map-editor.md E7",
              "the cell catalogue grows beyond 511 stacks and its counts are recounted; a map or save that uses more "
              "is written in the remake-only extension, which the original lists as an empty slot"),
    // game end (economy.md 11, issues #57 and #58)
    OA4_TWEAK(no_win, "tweak.no_win", "economy.md 11",
              "reaching economy.win_cash (19 bn DM) no longer wins the game; the cash milestones still run; money "
              "adds saturate"),
    OA4_TWEAK(no_bankruptcy, "tweak.no_bankruptcy", "economy.md 11",
              "cash <= 0 no longer loses the game: cash may stay negative down to economy.cash.min (-10 bn DM); the "
              "bank and the affordability tests still refuse; on day 24 negative cash costs overdraft interest (lowest "
              "cash / economy.interest.divisor), booked as interest expense; money adds saturate"),
    OA4_TWEAK(no_takeover, "tweak.no_takeover", "economy.md 11; city-and-market.md 4.5, 7",
              "an outside majority of A-IV shares shows the takeover warning instead of news 0x17 and no longer "
              "loses the game; money adds saturate"),
    OA4_TWEAK(no_year_limit, "tweak.no_year_limit", "economy.md 11; main-loop.md",
              "the calendar stays at year 999 instead of rolling over to year 1 (which loses the game); months and "
              "seasons go on and dates after 999 (loan due dates) move one year closer every new year; money adds "
              "saturate"),
    OA4_TWEAK(cash_64bit, "tweak.cash_64bit", "economy.md 2, 11; saves.md 14",
              "cash is 64-bit and capped at 999,999,999,999,999 units (about 10,000 trillion DM): the full value is kept in "
              "the save's OPENA4.JSON, AV.DAT holds it clamped to 2,147,483,647; money fields abbreviate what does not "
              "fit (12,345 MRD / 12,345 BN); money adds saturate"),
    OA4_TWEAK(player_portals, "tweak.player_portals", "transport.md 4.5a",
              "Modern only: rail track laid to the map edge can be opened as a map-edge portal for a one-time fee "
              "(base fee + city size class x class fee); the rail tool's remove mode takes a portal away. A game that "
              "built one is marked remake-only"),
    OA4_PARAM(portal_base_fee, "tweak.player_portals.amount", "tweak.player_portals", "transport.md 4.5a",
              "fixed part of the one-time fee in units of 10 DM", 0, 100'000'000),
    OA4_PARAM(portal_class_fee, "tweak.player_portals.class.amount", "tweak.player_portals", "transport.md 4.5a",
              "fee per city size class (DS:0x1674, 0..4) in units of 10 DM", 0, 100'000'000),
    OA4_TWEAK(land_content_surcharge, "tweak.land_content_surcharge", "transport.md 3.8.5f; economy.md 13.3",
              "Modern only: buying a cell that holds a field or a town house costs a surcharge on top of the land "
              "price (the original charges the same for empty land, fields and houses)"),
    OA4_PARAM(land_field_surcharge, "tweak.land_content_surcharge.field.percent", "tweak.land_content_surcharge",
              "transport.md 3.8.5f", "surcharge on a field cell in percent of its price", 0, 1000),
    OA4_PARAM(land_house_surcharge, "tweak.land_content_surcharge.house.percent", "tweak.land_content_surcharge",
              "transport.md 3.8.5f", "surcharge on a town house cell in percent of its price", 0, 1000),
    OA4_TWEAK(demolish_town, "tweak.demolish_town", "transport.md 3.8.5h",
              "Modern only: the demolish tool also takes away the town's houses, its fields and buildings nobody owns "
              "that the market never sells (factories, the big towers): the player pays the land price of the cells "
              "(land tool rule) plus the removal, the cells become own land. A game that did is marked remake-only"),
    OA4_TWEAK(monorail_any_platform, "tweak.monorail_any_platform", "transport.md 3.8.2, 3.8.4a",
              "Modern only: an S-Bahn (monorail) line may start on any track of an elevated station at level 4 or "
              "higher, not only on platform 5 of a station expanded twice; a drag along the station's rows turns that "
              "track into S-Bahn track (trains can no longer use it). A game that did so is marked remake-only"),
    OA4_TWEAK(flexible_tunnels, "tweak.flexible_tunnels", "transport.md 3.8.2",
              "Modern only: a tunnel drag may start outside the hill (the tunnel begins where the drag line enters the "
              "terrain), tunnels are no longer limited to 31 cells either side of that point, and above ground the "
              "tool builds on the ground level where the drag starts"),
    OA4_TWEAK(free_building_placement, "tweak.free_building_placement", "transport.md 3.8.5a; saves.md 15",
              "Modern only: the building tools put multi-cell buildings (amusement parks, stadium, leisure buildings, "
              "trade fair hall, parks) on any cell instead of every second / third / fourth one; the piece each cell "
              "shows is kept in a remake-only layer of the save. A game with such a building is marked remake-only "
              "and the switch stays on while one stands"),
    OA4_TWEAK(freight_stop_control, "tweak.freight_stop_control", "transport.md 4.6a",
              "the timetable of a freight train chooses per stop whether it loads (L) and / or unloads (A / U) material "
              "there (default both = the original's automatic rule; load-only tops up a partial load); a delivery is "
              "paid by the distance from the stop where the material was picked up, not from the last stop. The "
              "settings are kept in the save's OPENA4.JSON and ignored while the switch is off"),
    OA4_TWEAK(larger_country_station, "tweak.larger_country_station", "transport.md 3.8.4e",
              "a small station (type 0..3) can be expanded once: a second track and a second platform (the rows 0..3 "
              "of the original's first expansion, without its outer track); price, upkeep and pieces as the "
              "original's; no third track, no second expansion"),
    OA4_TWEAK(green_without_material, "tweak.green_without_material", "transport.md 3.8.5d",
              "parks and woods (building tool 15 variants 0..5) need no building material: no dry run, no units "
              "taken; every other building still needs its material"),
    OA4_TWEAK(more_ports, "tweak.more_ports", "transport.md 3.8.5j; saves.md 14d",
              "the port tool builds more than five ports; a port beyond the fifth ship record gets a ship of its own "
              "(kept in the save's OPENA4.JSON). A game with more than five ports is marked remake-only and the switch "
              "stays on while it has them"),
    OA4_TWEAK(more_airports, "tweak.more_airports", "transport.md 3.8.5j; saves.md 14d",
              "more than one airport: every airport gets its own two planes (the further ones kept in the save's "
              "OPENA4.JSON, AV.DAT keeps the airport flag at 1). A game with more than one airport is marked "
              "remake-only and the switch stays on while it has them"),
    OA4_TWEAK(more_buses, "tweak.more_buses", "transport.md 3.8.5j; saves.md 14d",
              "up to 30 buses instead of 20: buses 21..30 run in remake-only slots, each right after bus 1..10 in "
              "the same tick (the first 20 keep their timing); they and their timetables live in the save's "
              "OPENA4.JSON. A game with more than 20 buses is marked remake-only and the switch stays on while it has "
              "them"),
};
// clang-format on

#undef OA4_FIX
#undef OA4_TWEAK
#undef OA4_PARAM

std::string lower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

void fail(std::string* error, std::string text) {
    if (error != nullptr) {
        *error = std::move(text);
    }
}

bool endless_game_any(const RuleOptions& options) noexcept {
    const TweakOptions& t = options.tweak;
    return t.no_win || t.no_bankruptcy || t.no_takeover || t.no_year_limit;
}

}  // namespace

bool RuleOptions::vanilla() const noexcept {
    return active_options(*this).empty();
}

bool RuleOptions::saturating_money() const noexcept {
    return endless_game_any(*this) || tweak.cash_64bit;
}

std::int64_t RuleOptions::cash_max() const noexcept {
    return tweak.cash_64bit ? kCashMax64 : params.cash_max;
}

bool endless_game(const RuleOptions& options) noexcept {
    const TweakOptions& t = options.tweak;
    return t.no_win && t.no_bankruptcy && t.no_takeover && t.no_year_limit;
}

void set_endless_game(RuleOptions& options, bool on) noexcept {
    TweakOptions& t = options.tweak;
    t.no_win = t.no_bankruptcy = t.no_takeover = t.no_year_limit = on;
}

std::span<const OptionInfo> option_catalogue() noexcept {
    return kCatalogue;
}

const OptionInfo* find_option(std::string_view id) noexcept {
    const auto it = std::ranges::find(kCatalogue, id, &OptionInfo::id);
    return it == kCatalogue.end() ? nullptr : &*it;
}

MidGame option_mid_game(std::string_view id) noexcept {
    if (const OptionInfo* info = find_option(id); info != nullptr && !info->is_switch()) {
        id = info->parent;  // a number follows its switch
    }
    // Decided from the code (issue #148): every other option is read each time it acts and leaves no state behind.
    if (id == "tweak.start_capital") {
        return MidGame::new_game_only;  // read only by economy::start_new_game
    }
    if (id == "tweak.real_time_rng") {
        return MidGame::random_source;  // Simulation's constructor picks the random source once
    }
    if (id == "fix.market.stock_base_prices") {
        return MidGame::price_base;  // the daily prices move around the base it picks: a switch makes them jump
    }
    if (id == "tweak.unlimited_catalogue") {
        return MidGame::unless_extended;  // off with more than 511 stacks would leave a map DB.DAT cannot hold
    }
    if (id == "fix.construction.super_project_cost") {
        return MidGame::unless_planned;  // project_pick stores cost lines in its width, ACCEPT charges in its own
    }
    if (id == "tweak.cash_64bit") {
        return MidGame::unless_over_cap;  // off lowers the cash cap: money above it would be cut
    }
    if (id == "tweak.free_building_placement") {
        return MidGame::unless_free_placed;  // off would leave buildings whose pieces only the layer knows (#195)
    }
    if (id == "tweak.more_ports" || id == "tweak.more_airports" || id == "tweak.more_buses") {
        return MidGame::unless_over_limit;  // off with more than the original's count would strand ships / planes
    }
    return MidGame::allowed;
}

bool mid_game_locked(MidGame m) noexcept {
    return m == MidGame::new_game_only || m == MidGame::random_source || m == MidGame::price_base;
}

std::string_view mid_game_note(MidGame m) noexcept {
    switch (m) {
        case MidGame::allowed:
            return "yes";
        case MidGame::new_game_only:
            return "no: acts only when a new game starts";
        case MidGame::random_source:
            return "no: the random source is fixed for the whole run";
        case MidGame::price_base:
            return "no: the share prices would jump to the other base prices";
        case MidGame::unless_extended:
            return "yes; off only while the catalogue fits 511 stacks";
        case MidGame::unless_planned:
            return "yes, unless a Super Project is picked but not accepted";
        case MidGame::unless_over_cap:
            return "yes; off only while the money fits the lower cap";
        case MidGame::unless_free_placed:
            return "yes; off only while no freely placed building exists";
        case MidGame::unless_over_limit:
            return "yes; off only while the game holds no more than the original's count";
    }
    return "no";
}

std::int32_t option_key(std::string_view id) noexcept {
    std::uint32_t h = 2'166'136'261U;  // FNV-1a, 32 bits
    for (const char c : id) {
        h ^= static_cast<std::uint8_t>(c);
        h *= 16'777'619U;
    }
    return static_cast<std::int32_t>(h);
}

const OptionInfo* find_option_key(std::int32_t key) noexcept {
    const auto it = std::ranges::find_if(kCatalogue, [key](const OptionInfo& o) { return option_key(o.id) == key; });
    return it == kCatalogue.end() ? nullptr : &*it;
}

bool option_flag(const RuleOptions& options, const OptionInfo& info) {
    // The accessors take a mutable reference; nothing is written through it here.
    return info.flag != nullptr && info.flag(const_cast<RuleOptions&>(options));  // NOLINT(*-const-cast)
}

std::int32_t option_number(const RuleOptions& options, const OptionInfo& info) {
    return info.number != nullptr ? info.number(const_cast<RuleOptions&>(options)) : 0;  // NOLINT(*-const-cast)
}

bool set_option(RuleOptions& options, std::string_view id, bool on, std::string* error) {
    const OptionInfo* info = find_option(id);
    if (info == nullptr) {
        fail(error, std::format("unknown rule option '{}'", id));
        return false;
    }
    if (!info->is_switch()) {
        fail(error, std::format("rule option '{}' takes a number ({}..{})", id, info->min, info->max));
        return false;
    }
    info->flag(options) = on;
    return true;
}

bool set_option_number(RuleOptions& options, std::string_view id, std::int64_t value, std::string* error) {
    const OptionInfo* info = find_option(id);
    if (info == nullptr) {
        fail(error, std::format("unknown rule option '{}'", id));
        return false;
    }
    if (info->is_switch()) {
        fail(error, std::format("rule option '{}' is a switch (on/off), not a number", id));
        return false;
    }
    if (value < info->min || value > info->max) {
        fail(error, std::format("rule option '{}' = {} is outside {}..{}", id, value, info->min, info->max));
        return false;
    }
    info->number(options) = static_cast<std::int32_t>(value);
    return true;
}

bool parse_option(RuleOptions& options, std::string_view text, std::string* error) {
    const auto eq = text.find('=');
    const std::string_view id = text.substr(0, eq);
    if (eq == std::string_view::npos) {
        return set_option(options, id, true, error);
    }
    const std::string value = lower(text.substr(eq + 1));
    const OptionInfo* info = find_option(id);
    if (info != nullptr && info->is_switch()) {
        if (value == "on" || value == "true" || value == "1") {
            return set_option(options, id, true, error);
        }
        if (value == "off" || value == "false" || value == "0") {
            return set_option(options, id, false, error);
        }
        fail(error, std::format("rule option '{}': '{}' is not on/off", id, text.substr(eq + 1)));
        return false;
    }
    std::int64_t number = 0;
    const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), number);
    if (info != nullptr && (ec != std::errc{} || end != value.data() + value.size())) {
        fail(error, std::format("rule option '{}': '{}' is not a whole number", id, text.substr(eq + 1)));
        return false;
    }
    return set_option_number(options, id, number, error);
}

std::vector<std::string> active_options(const RuleOptions& options) {
    std::vector<std::string> out;
    bool parent_on = false;
    for (const OptionInfo& info : kCatalogue) {
        if (info.is_switch()) {
            parent_on = option_flag(options, info);
            if (parent_on) {
                out.emplace_back(info.id);
            }
        } else if (parent_on) {
            out.push_back(std::format("{}={}", info.id, option_number(options, info)));
        }
    }
    return out;
}

}  // namespace oa4::sim
