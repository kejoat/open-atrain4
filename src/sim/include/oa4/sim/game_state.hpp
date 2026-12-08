#pragma once
// The simulation state of the economy core: exactly the variables docs/spec/{main-loop,economy}.md name, with the
// original's fixed-width types. Money is i32 in units of 10 DM. The comments give the original's DS offset.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "oa4/sim/arith.hpp"

namespace oa4::sim {

inline constexpr unsigned kStationCount = 60;
inline constexpr unsigned kBusStopCount = 40;
inline constexpr unsigned kVehicleValuedSlots = 50;  // valuation covers 50 of the 52 slots (quirk 4)
inline constexpr unsigned kVehicleSlots = 52;
// The extra bus slots of tweak.more_buses (#377, transport 52..61): valued after the original's 50 records.
inline constexpr unsigned kExtraBusRecords = 10;
inline constexpr unsigned kCompanyCount = 36;
inline constexpr unsigned kLoanSlots = 5;
inline constexpr unsigned kLandRows = 128;
inline constexpr unsigned kTicksPerHour = 312;
inline constexpr unsigned kTicksPerDay = kTicksPerHour * 24;

// Income/expense category (index into the history arrays).
enum class Category : std::uint8_t { trains = 0, buses = 1, subsidiaries = 2 };

// 3 periods (0 day, 1 month, 2 fiscal year) x 12 ages (0 = running period, 1..11 = previous ones).
using History = std::array<std::array<std::int32_t, 12>, 3>;
// The same for the cash history, which holds cash values: 64-bit like GameState::cash (#152).
using History64 = std::array<std::array<std::int64_t, 12>, 3>;

struct Loan {  // loan slot k: 0x1B60 / 0x1BA0 / 0x1BE0
    std::int32_t amount = 0;
    std::uint32_t due = 0;  // (year << 16) | (month << 8) | day
    std::uint16_t rate = 0;
    [[nodiscard]] bool empty() const noexcept { return amount == 0; }
};

[[nodiscard]] constexpr std::uint32_t pack_date(unsigned year, unsigned month, unsigned day) noexcept {
    return (static_cast<std::uint32_t>(year) << 16U) | (static_cast<std::uint32_t>(month) << 8U) | day;
}

// Station record (5c31:0x7C08, stride 0x3C): only the fields the economy reads.
struct Station {
    bool active = false;
    std::uint8_t byte3 = 0;    // +3: bits 4..6 = size class
    std::uint16_t word3a = 0;  // +0x3A (word): bits 4-5 / 10-11 upkeep extras, bit 6 / bit 12 value multipliers
    [[nodiscard]] unsigned size_class() const noexcept { return (byte3 >> 4U) & 7U; }
};

// Bus-stop record (5c31:0x04C4, stride 0x34).
struct BusStop {
    bool active = false;
    std::uint8_t byte3 = 0;  // +3
};

struct VehicleSlot {         // 5c31:0x8A19 (+0x40 n) model, +0x2F byte b
    std::uint8_t model = 0;  // 0 = empty
    std::uint8_t b = 0;
};

// One Super Project record (super-projects.md 2): 12 saved words at DS:0x1C02 (p = 0, HGV) / DS:0x1C1A (p = 1,
// Schwebebahn). All words are i16 like the original's; the cost lines are only shown and booked by ACCEPT.
inline constexpr unsigned kSuperProjects = 2;
struct SuperProject {
    std::int16_t state = 0;   // 0 none, 1 under construction, 2 finished
    std::int16_t flag = 0;    // direction flag: 0 -> d = 3, 1 -> d = 5
    std::int16_t level = -1;  // L (3 or 4); -1 = no valid pick (new game, refused pick)
    std::int16_t px = 0;      // picked point P (column, reduced-map row): the start cell is (px, py + 6)
    std::int16_t py = 0;
    std::int16_t hx = 0;  // head cell H
    std::int16_t hy = 0;
    // right of way, research and development, foundations, infrastructure, miscellaneous (AV order differs: 2.)
    std::array<std::int16_t, 5> lines{};
    bool operator==(const SuperProject&) const = default;
};

// Port ships (transport.md 4.12): the one ship under way, 20 saved words at 6a1a:0x6420 (AV 0x198C), and the five
// ship records of the ports, 6a1a:0x6466 + 20 i (AV 0x19B4). All words are i16 like the original's.
inline constexpr unsigned kShipRecords = 5;
// Ports and records beyond the original's five (tweak.more_ports, #363): a bound for the sidecar reader.
inline constexpr unsigned kMaxShipRecords = 1000;
struct ShipCell {
    std::int16_t x = 0;
    std::int16_t y = 0;
    bool operator==(const ShipCell&) const = default;
};
struct ShipRecord {
    std::int16_t active = 0;  // +0: 1 = a port has this ship
    ShipCell dock{};          // +2: the dock cell, 2 cells below the port's reference cell
    std::int16_t dir = 0;     // +6: shore direction d (5, 3, 7, 1), from the dock out towards the entry
    ShipCell entry{};         // +8: where the ship turns from its course towards the dock
    std::int16_t in_dir = 0;  // +0x0C: course from the map edge to the entry
    ShipCell edge{};          // +0x0E: first cell beyond the map edge (start and end of a trip)
    std::int16_t cargo = 1;   // +0x12: 1 = the next trip arrives with 2 units
    bool operator==(const ShipRecord&) const = default;
};
struct Ships {
    std::int16_t phase = -1;              // 0x6420: <= 0 idle, 1 approach, 2 dock, 3 at the dock, 4 undock, 5 leave
    ShipCell mid{};                       // 0x6422: middle of the ship's three cells
    std::int16_t dir = 0;                 // 0x6426: heading (the bow points this way)
    std::int16_t cargo = 0;               // 0x6428: material units on board (0..2)
    std::int16_t hours = 0;               // 0x642A: hours at the dock
    ShipCell head{};                      // 0x642C
    ShipCell tail{};                      // 0x6430
    ShipCell prev_mid{};                  // 0x6434: the cells before the last move (cleared when left)
    ShipCell prev_head{};                 // 0x6438
    ShipCell prev_tail{};                 // 0x643C
    std::int16_t current = 0;             // 0x6440: record of the ship under way (0..4; more with tweak.more_ports)
    std::array<std::int16_t, 3> spare{};  // 0x6442..0x6447: saved, never used
    // The original's five records (AV.DAT), then those of further ports (tweak.more_ports, #363; save sidecar).
    std::vector<ShipRecord> records = std::vector<ShipRecord>(kShipRecords);
    bool operator==(const Ships&) const = default;
};

// Airport planes (transport.md 4.13): two records of 24 saved words, 5c31:0x1AAC (AV 0x192C, stepped when the
// countdown reaches 0) and 5c31:0x1A7C (AV 0x195C, stepped at 6). All words are i16 like the original's; positions
// wrap like 16-bit words (a plane that misses its turn flies on until it comes round again).
inline constexpr unsigned kPlaneRecords = 2;
// Plane records of further airports (tweak.more_airports, #363), two per airport: a bound for the sidecar reader.
inline constexpr unsigned kMaxPlaneRecords = 512;
struct PlaneCell {
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::int16_t level = 0;
    bool operator==(const PlaneCell&) const = default;
};
struct PlaneRecord {
    std::int16_t active = 0;  // +0x00: 1 while the airport stands
    std::int16_t dir = 0;     // +0x02: heading, always 7
    // +0x04: -1 none, 1 parked, 2 take-off run, 3 climb-out, 4 away, 5 cruise, 6 descent
    std::int16_t phase = 0;
    std::int16_t counter = 0;             // +0x06: parked / away countdown in steps
    PlaneCell pos{};                      // +0x08: cell and level now
    PlaneCell prev{};                     // +0x0E: before the last step (erased when it is drawn again)
    std::int16_t home_x = 0;              // +0x14: the parking cell
    std::int16_t home_y = 0;              // +0x16
    std::int16_t ground = 0;              // +0x18: ground level of the parking cell
    PlaneCell entry{};                    // +0x1A: where a landing approach enters
    std::int16_t approach = 0;            // +0x20: phase after "away": 5 (cruise first) or 6 (descend at once)
    std::int16_t liftoff_x = 0;           // +0x22: end of the take-off run (4 cells ahead of home)
    std::int16_t liftoff_y = 0;           // +0x24
    std::int16_t descent_x = 0;           // +0x26: where the descent starts (35 - 2 ground cells behind home)
    std::int16_t descent_y = 0;           // +0x28
    std::int16_t steps = 0;               // +0x2A: moves since the approach began (the descent moves on odd ones)
    std::array<std::int16_t, 2> spare{};  // +0x2C: saved, never used
    bool operator==(const PlaneRecord&) const = default;
};
struct Planes {
    // The original's two records (AV.DAT), then two per further airport (tweak.more_airports, #363; save sidecar).
    std::vector<PlaneRecord> records = std::vector<PlaneRecord>(kPlaneRecords);
    // DS:0xAE40, not saved: 11..1 while the airport stands (even records step at 0, odd ones at 6). 0 at program
    // start.
    std::int16_t countdown = 0;
    // The record the original's pointer DS:0x76E2 last named (-1 = none yet): removing the planes erases both with
    // that record's ground level (4fa9:0a02 picks DB or DR by it).
    std::int16_t last = -1;
    bool operator==(const Planes&) const = default;
};

// Game end result of check_game_end (11).
enum class Outcome : std::uint8_t { running, won, lost, invalid_state };

// Money limits of the running rule options (not saved): economy::apply_rule_limits sets them, Simulation before every
// tick and command, so the bookings that take no RuleOptions follow the rules too. The defaults are the original's.
struct MoneyLimits {
    std::int64_t cash_min = kCashMin;  // clamp of the saturating bookings (economy.cash.min)
    // economy.cash.max, kCashMax64 with tweak.cash_64bit (#152)
    std::int64_t cash_max = kCashMax;
    // The original's plain i32 money adds (purchases, sales, news cash, the balance sheet sums) saturate instead of
    // wrapping: endless play and the higher cap (RuleOptions::saturating_money, #58).
    bool saturate_all = false;
};

struct GameState {
    // --- clock (main-loop.md): 0x0FAC.. ---
    std::uint16_t year = 1;   // 1..999
    std::uint16_t month = 4;  // 1..12
    std::uint16_t day = 1;
    std::uint16_t hour = 0;
    std::uint16_t sub_tick = 0;     // 0..311
    std::uint16_t weekday = 1;      // 0 = Monday; 1 April of year 1 is a Tuesday
    std::uint16_t season = 0;       // 0..3 (Mar-Jun 0, Jul-Sep 1, Oct-Nov 2, Dec-Feb 3)
    bool year_overflow = false;     // bit 0 of 6a1a:0x61BE: year 999 rolled over -> game over
    std::uint8_t day_type = 0;      // 5c31:0xDDB4: 0 working day, 1 Sunday, 6 Saturday, 2 holiday, 4 New Year
    std::uint8_t office_hours = 2;  // 6a1a:0x619C: 0 = 9..16 h, 1 = from 17 h, 2 = before 9 h
    std::uint8_t vehicle_slot = 0;  // 0x0FA8: round-robin vehicle slot 0..51
    bool fast_forward = false;      // 0x0EC8 != 0

    // --- money ---
    // Cash and the values that hold it (min_cash, cash_hist, aktiva, capital, profit) are 64-bit (#152): only
    // tweak.cash_64bit lets them leave the i32 range of their AV fields (the bookings clamp to limits), so without it
    // they hold exactly the original's i32 values. AV.DAT stores them clamped to the i32 range, the sidecar in full.
    std::int64_t cash = 12'500'000;          // 0x1178
    std::int64_t min_cash = 0;               // 0x117C: lowest cash at the daily recomputes since the last interest
    History64 cash_hist{};                   // 0x10B2
    std::array<History, 3> income{};         // 0x142C/0x14BC/0x154C by Category
    std::array<History, 3> expense{};        // 0x11C4/0x1254/0x12E4 by Category
    std::int32_t sales_gain = 0;             // 0x15DC income: subsidiary sales
    std::int32_t interest_income = 0;        // 0x15E8 income: interest and dividends
    std::int32_t expense_misc = 0;           // 0x1374 expense: construction ("various")
    std::int32_t expense_fees = 0;           // 0x1378 expense: fees and commissions
    std::int32_t expense_loan_interest = 0;  // 0x137C expense: loan interest
    // DS:0x15FC: subsidiaries sold recently; a sale is refused when economy index / 3 + 10 < this (city-and-market.md
    // 3.5); -3 on day 1 of every month (min 0), 0 at a new game.
    std::int16_t subsidiary_sales = 0;
    // The Filialen window's choices, kept and saved like the original (DS:0x15F4..0x15FA, ui.md 13): category 0..20,
    // chosen list row 0..6, list 0 owned / 1 market, site view 0 LAGE / 1 PUNKT / 2 ZU STANDORT. UI only.
    std::uint16_t subsidiary_category = 0;
    std::uint16_t subsidiary_row = 0;
    std::uint16_t subsidiary_list = 0;
    std::uint16_t subsidiary_view = 0;

    // --- balance sheet columns by fiscal month (col 11 = April ... 0 = March) ---
    std::array<std::int64_t, 12> aktiva{};        // 0x1148 (64-bit: holds cash)
    std::array<std::int32_t, 12> expenses_col{};  // 0x1194
    std::array<std::int32_t, 12> liabilities{};   // 0x1384 VERBINDLICH
    std::array<std::int64_t, 12> capital{};       // 0x13C4 KAPITAL (64-bit: holds cash)
    std::array<std::int32_t, 12> revenue_col{};   // 0x13FC

    // --- asset values and balance scalars ---
    std::int32_t land = 0;          // 0x1180
    std::int32_t buildings = 0;     // 0x1184
    std::int32_t vehicles = 0;      // 0x1188
    std::int32_t subsidiaries = 0;  // 0x118C
    std::int32_t shares = 0;        // 0x1190
    std::int32_t ytd_profit = 0;    // 0x1380
    std::int32_t loans = 0;         // 0x13B4 (sum of the slots)
    std::int32_t income_tax = 0;    // 0x13B8 running estimate
    std::int32_t wealth_tax = 0;    // 0x13BC running estimate
    std::int32_t stammkapital = 0;  // 0x13F4
    std::int64_t profit = 0;        // 0x13F8 retained profit (64-bit: holds cash)
    std::int32_t tax_due = 0;       // 6a1a:0x64CA fixed 1 April, paid 1 June

    // --- land valuation (day 20..25) ---
    bool land_valuation_active = false;  // 0x15EC
    std::int32_t land_sum = 0;           // 0x15EE (initialised from the map; the day-1 valuation copies it to land)
    std::uint16_t land_row = 0;          // next map row 0..127

    // --- assets of the transport network (stubs of M6) ---
    std::array<Station, kStationCount> stations{};
    std::array<BusStop, kBusStopCount> bus_stops{};
    // The 50 valued AT records, then the extra buses (#377; empty without tweak.more_buses).
    std::array<VehicleSlot, kVehicleValuedSlots + kExtraBusRecords> vehicle_records{};
    bool vehicle_value_discount = false;  // DS:0x1084 != 0 (x 6/10), meaning open

    // --- shares (M7 stock market) ---
    std::array<std::uint16_t, kCompanyCount> shares_held{};   // 0x1A76
    std::array<std::uint16_t, kCompanyCount> share_price{};   // 0x16CE + 0x1A i
    std::array<std::uint16_t, kCompanyCount> share_price2{};  // 0x16D0 + 0x1A i: last Saturday's price
    // 0x16D2 + 0x1A i + 2 k: the prices of the 11 Saturdays before that (+4 .. +0x18 of the stock record).
    std::array<std::array<std::uint16_t, 11>, kCompanyCount> share_history{};
    std::uint16_t shares_total = 0;  // 0x1ABE

    // --- bank ---
    std::array<Loan, kLoanSlots> loan_slots{};
    std::int32_t bank_rate = 0;        // 0x1B5E % per year, fixed per opening
    std::int16_t economy_index = 100;  // 0x1C00, 5..220 (initial value per map unknown)
    std::uint8_t economy_phase = 0;    // 5c31:0xDE84, 0..5
    bool flag_bank_closed = false;     // 0x253F: bank closed by a news event
    bool flag_loan_surcharge = false;  // 0x2547: loan rate +5 points

    // --- flags and levels ---
    std::uint16_t milestone_level = 0;   // 0x0FBC, 0..5 (0x10/0x11 = unpaid tax/loan marker)
    std::uint16_t milestone2_level = 0;  // 0x0FBE, second milestone machine (track length), 0..4
    std::uint16_t track_length = 0;      // 0x16A8, written by the city's track_stats (city-and-market.md 1.9)
    bool takeover = false;               // news 0x17 set the game-over bit: hostile takeover (city-and-market.md 7)
    bool new_game_setup = false;         // 0x255A: no annual report during new-game initialisation

    // --- names and city history (Wachstum, ui.md 14) ---
    std::array<std::uint8_t, 20> city_name{};     // DS:0x1648 (AV 0x20), game encoding, NUL / space padded
    std::array<std::uint8_t, 20> company_name{};  // DS:0x165E (AV 0x0E3E)
    // DS:0x1678 + 2 k (AV 0x0E52): population index of the running year (0) and of the 17 years before; the 18-year
    // graph. Index 0 is the live population (the city statistics write it), the array moves one year back every
    // 1 April, also at a new game (economy.md 7).
    std::array<std::uint16_t, 18> population_history{};

    // --- not saved: the money limits of the running rules ---
    MoneyLimits limits{};

    // --- Super Projects HGV (0) and Schwebebahn (1), super-projects.md ---
    std::array<SuperProject, kSuperProjects> super_projects{};

    // --- port ships (transport.md 4.12) ---
    Ships ships{};

    // --- airport planes (transport.md 4.13) ---
    Planes planes{};

    // Returns a description of the first violated invariant (date ranges, array indices), nullopt if consistent.
    [[nodiscard]] std::optional<std::string> validate() const;
    // True when every 64-bit money value (cash, min_cash, cash_hist, aktiva, capital, profit) fits its i32 AV field:
    // always without tweak.cash_64bit; the save then needs no "money64" object.
    [[nodiscard]] bool money_fits_i32() const noexcept;
};

// Days in a month incl. the leap rule (year & 3 == 0, no century rule); month 1..12.
[[nodiscard]] unsigned days_in_month(unsigned year, unsigned month) noexcept;

// Column of the balance-sheet series for a month: 11 - ((month + 8) mod 12), April = 11 ... March = 0.
[[nodiscard]] constexpr unsigned fiscal_column(unsigned month) noexcept {
    return 11U - ((month + 8U) % 12U);
}

}  // namespace oa4::sim
