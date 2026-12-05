#pragma once
// Subsidiary trading of the Filialen window (docs/spec/city-and-market.md 3.5, ui.md 13): the market list, the figures
// of one list row (5388:13d2), buying an offered business (5388:167a) and selling an owned one (5388:18ce).

#include <array>
#include <cstdint>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"

namespace oa4::sim::city {

// The two lists of the window: the owned subsidiaries (VERK, DS:0x15F8 = 0) and the market list (KAUF, 1).
enum class TradeList : std::uint8_t { owned, market };

// One row of the list (5388:13d2), in the units the window prints them.
struct OfferFigures {
    std::int32_t turnover = 0;    // GESAMT-UMSATZ: counter / 4, printed x 100 (money field)
    std::int32_t profit = 0;      // JAHRES GEWINN: ((margin % x counter / 100) low word x 10) / 4, printed x 10
    std::int32_t growth = 0;      // WECHSEL PROV.: counter x 100 (16-bit product) / last; 999 when not computable
    std::int32_t value = 0;       // GESCHÄTZ. WERT: phase-adjusted value / 4, printed x 100
    std::int32_t commission = 0;  // MAKLER PROV.: phase-adjusted value / 20 / 4, printed x 100
    friend bool operator==(const OfferFigures&, const OfferFigures&) = default;
};

// Entry k of category c of `list` (k < the list's count of c). The owned list reads the counters of the subsidiary
// table; a counter of 0 counts as 1 (the original writes the 1 back; the buy below does, the display does not). The
// market list's "last year" divisor is 1: the original divides by an uninitialised stack word there, which is 1 on
// every row but the first of a redraw (quirk, ui.md 13).
[[nodiscard]] OfferFigures offer_figures(const City& city, const GameState& state, TradeList list, unsigned c,
                                         unsigned k);

// The figures of a market offer for the building on map cell (x, y) of category c, as the market list builder would
// make it (city-and-market.md 3.5): counter = low word of T x fiscal month / 12 from the cell's yearly turnover T (0
// when the cell gives another category or a negative T), 0 -> 1, last year 1. For the remake extra build_over
// (transport.md 3.8.5g), which prices a building that is not on the list.
[[nodiscard]] OfferFigures cell_offer_figures(const City& city, const GameState& state, int x, int y, unsigned c);

enum class TradeOutcome : std::uint8_t {
    ok,
    no_entry,            // k beyond the list (silent)
    no_cash,             // buy: message (0x1F, 0x0C)
    table_full,          // buy: 512 subsidiaries, message (0x1F, 0x0F)
    category_refused,    // buy of category 11 or 20: message (0x23, 0xCF) (the window refuses the row)
    none_owned,          // sell: no subsidiary of the category, message (0x1F, 0x10)
    sales_limit,         // sell: economy index / 3 + 10 < DS:0x15FC, message (0x23, 0x13)
    under_construction,  // sell: MA built != target at the checked cell, message (0x23, 0xCE)
};
struct TradeMessage {
    std::int32_t a = 0;
    std::int32_t b = 0;
};
[[nodiscard]] TradeMessage trade_message(TradeOutcome outcome) noexcept;

struct SubsidiaryDeal {
    TradeOutcome outcome = TradeOutcome::ok;
    std::int32_t amount = 0;  // money moved: cash paid (buy) or received (sell)
    int index = -1;           // subsidiary table entry that was created / removed
};

// Buys offer k of category c of the market list (5388:167a): checks cash >= (value + commission) x 100, takes a table
// entry, moves the offer's counters, cell and rating byte to it (one rr(0, 20) draw on the way), marks a tower's cell
// (MA bit 3, categories 18..20), removes the offer, books commission x 100 to fees and cash, and (value - commission)
// x 100 as a subsidiary expense: the price paid is value x 100.
SubsidiaryDeal buy_subsidiary(City& city, GameState& state, unsigned c, unsigned k);

// Sells owned subsidiary k of category c (5388:18ce): the sales limit, the construction check, DS:0x15FC + 1, a
// factory (category 0) is demolished, the entry is removed, value x 100 to the sales gains, commission x 100 to fees,
// (value - commission) x 100 to cash. Quirk: the construction check and the factory demolition use the cell of table
// entry k itself, not of entry first(c) + k (the same cell only for the first category with subsidiaries).
SubsidiaryDeal sell_subsidiary(City& city, GameState& state, unsigned c, unsigned k);

// The LAND panel of the window (1177:3630, DS:0x1628): cells per class 0 STRAS/SCHI (track piece or sprite 1 / 5),
// 1 FREILAND (sprite 0, 4, 0xB8, or 0xE0..0xF8 with sprite % 8 > 5), 2 GEBIRGE (not flat; 0 in scenario 5),
// 3 AGRAR (0xB3). Other buildings and missing sprites count in the class of the cell before (quirk: the class
// variable is not reset).
[[nodiscard]] std::array<std::int32_t, 4> land_counts(const City& city);

}  // namespace oa4::sim::city
