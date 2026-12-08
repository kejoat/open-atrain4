#include "oa4/sim/city/trading.hpp"

#include <array>
#include <cstddef>

#include "detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/city/subsidiaries.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::city {
namespace {

constexpr std::int32_t kGrowthNone = 999;  // DS strings "---%" above 998
constexpr std::uint8_t kFactorySprite = 0x38;
// Footprints of a sold factory (DS:0x5966, 2 x 10 signed bytes): neighbour steps from the subsidiary's cell, -1 =
// stay, 0 = end. Row 0 for the sprite 0x38 at the ground level, row 1 for the other factory sprite.
constexpr std::array<std::array<std::int8_t, 10>, 2> kFactoryCells{{
    {-1, 3, 3, 5, 7, 7, 0, 0, 0, 0},
    {-1, 3, 3, 5, 7, 7, 5, 3, 3, 0},
}};

// Phase adjustment of the value (as in the monthly valuation, economy.md 6).
std::int32_t phase_adjusted(const GameState& state, std::int32_t v) {
    if (state.economy_phase < 2) {
        return v - v / 4;
    }
    if (state.economy_phase < 4) {
        return v + v / -10;
    }
    return v + v / 5;
}

// The MA byte of a subsidiary's cell bytes as 5388:167a / 5388:18ce address it: both bytes sign-extended, then
// 5c31:971C + y * 128 + x unchecked, so 0xFE / 0xFF (an edge-origin market list, city-and-market.md 3.5) reach the
// previous row or the bytes before MA (1.12).
int cell_coord(std::uint8_t b) noexcept {
    return static_cast<std::int8_t>(b);
}

// 5388:18ce for category 0: the factory's cells lose their sprite and track piece at the ground level.
void demolish_factory(City& city, int x, int y) {
    transport::MapLayers& map = city.net->map;
    const int level = detail::ground_level(map, x, y);
    const std::size_t row = sprite_at(map, x, y, level) == kFactorySprite ? 0 : 1;
    OA4_LOG_DEBUG("city", "sold factory at ({}, {}) level {}: footprint {}", x, y, level, row);
    transport::Cell c{x, y};
    for (const std::int8_t d : kFactoryCells[row]) {
        if (d == 0) {
            break;
        }
        if (d > 0) {
            c = transport::neighbour(city.net->tables, c.x, c.y, d);
        }
        (void)set_sprite(map, c.x, c.y, level, 0);
        (void)set_track(map, c.x, c.y, level, 0xFF);
    }
}

// 5388:13d2 from the raw counter word and last year's counter of a row.
OfferFigures figures(const City& city, const GameState& state, unsigned c, std::int16_t raw, std::int16_t last) {
    OfferFigures out;
    if (raw == 0) {
        raw = 1;
    }
    const std::int16_t n = raw < 1 ? std::int16_t{1} : raw;
    if (last < 1) {
        last = 1;
    }
    const std::int32_t d = money_divisor(city.net->rules.params);  // / 4 in DM, / 6 dollars, / 10 pounds (#274)
    out.turnover = n / d;
    // 2142:1340: margin % x counter / 100 (32-bit), its low word x 10 (16 x 16 -> 32 bit), then / 4.
    const auto margin = static_cast<std::int16_t>(static_cast<std::int32_t>(city.tables.margin_percent(c)) *
                                                  static_cast<std::int32_t>(raw) / 100);
    out.profit = static_cast<std::int32_t>(margin) * 10 / d;
    // 16-bit product, divided by the word `last` (both >= 1 here).
    const auto product = static_cast<std::int16_t>(static_cast<std::int32_t>(n) * 100);
    out.growth = static_cast<std::int32_t>(product) / static_cast<std::int32_t>(last);
    if (out.growth > kGrowthNone) {
        out.growth = kGrowthNone;
    }
    const std::int32_t v = phase_adjusted(state, value(city, state, static_cast<int>(c), n, last));
    out.commission = v / 20 / d;
    out.value = v / d;
    return out;
}

}  // namespace

OfferFigures offer_figures(const City& city, const GameState& state, TradeList list, unsigned c, unsigned k) {
    if (c >= kCategories || k >= kMarketSlots) {
        OA4_LOG_ERROR("city", "offer_figures: category {} entry {} out of range", c, k);
        return {};
    }
    std::int16_t raw = 0;   // the counter word (0 becomes 1 in figures())
    std::int16_t last = 1;  // the divisor of the growth
    if (list == TradeList::owned) {
        const Subsidiaries& subs = city.state.subs;
        const unsigned i = subs.first(c) + k;
        if (i >= kSubsidiaries) {
            OA4_LOG_ERROR("city", "offer_figures: owned entry {} of category {} beyond the table", k, c);
            return {};
        }
        raw = static_cast<std::int16_t>(subs.counter[i]);
        last = static_cast<std::int16_t>(subs.last[i]);
    } else {
        raw = city.state.offers.offers[c][k].counter;
    }
    return figures(city, state, c, raw, last);
}

OfferFigures cell_offer_figures(const City& city, const GameState& state, int x, int y, unsigned c) {
    if (c >= kCategories) {
        OA4_LOG_ERROR("city", "cell_offer_figures: category {} out of range", c);
        return {};
    }
    int got = -1;
    std::int32_t t = turnover(city, state, x, y, got);
    if (got != static_cast<int>(c) || t < 0) {
        OA4_LOG_DEBUG("city", "cell_offer_figures ({}, {}): turnover {} of category {}, wanted {}; counted as 0", x, y,
                      t, got, c);
        t = 0;
    }
    const std::int32_t fiscal_month = (state.month + 8) % 12 + 1;  // 1177:2a3e: April = 1
    const auto raw = static_cast<std::int16_t>(wrap32(static_cast<std::int64_t>(fiscal_month) * t) / 12);
    return figures(city, state, c, raw, 1);
}

TradeMessage trade_message(TradeOutcome outcome) noexcept {
    switch (outcome) {
        case TradeOutcome::no_cash:
            return {0x1F, 0x0C};
        case TradeOutcome::table_full:
            return {0x1F, 0x0F};
        case TradeOutcome::category_refused:
            return {0x23, 0xCF};
        case TradeOutcome::none_owned:
            return {0x1F, 0x10};
        case TradeOutcome::sales_limit:
            return {0x23, 0x13};
        case TradeOutcome::under_construction:
            return {0x23, 0xCE};
        default:
            return {};
    }
}

SubsidiaryDeal buy_subsidiary(City& city, GameState& state, unsigned c, unsigned k) {
    OA4_LOG_SCOPE("buy_subsidiary", "category={} entry={} cash={}", c, k, state.cash);
    SubsidiaryMarket& market = city.state.offers;
    if (c == 11 || c == 20) {
        return {.outcome = TradeOutcome::category_refused};
    }
    if (c >= kCategories || k >= market.count[c] || k >= kMarketOffers) {
        return {.outcome = TradeOutcome::no_entry};
    }
    MarketOffer& offer = market.offers[c][k];
    if (offer.counter == 0) {
        offer.counter = 1;  // written back by 5388:13d2
    }
    const OfferFigures f = offer_figures(city, state, TradeList::market, c, k);
    const std::int32_t cost = wrap32(static_cast<std::int64_t>(f.value + f.commission) * 100);
    if (cost > state.cash) {
        return {.outcome = TradeOutcome::no_cash};
    }
    Subsidiaries& subs = city.state.subs;
    const int at = subs.alloc(c, offer.x, offer.y);
    if (at < 0) {
        return {.outcome = TradeOutcome::table_full};
    }
    const auto i = static_cast<unsigned>(at);
    // The owned rating bytes move up from the new entry; a draw is made for the new byte and then overwritten.
    for (unsigned j = kSubsidiaries - 1; j > i; --j) {
        market.owned_rating[j] = market.owned_rating[j - 1];
    }
    (void)detail::rr(city, state, 0, 20);
    market.owned_rating[i] = offer.rating;
    subs.counter[i] = static_cast<std::uint16_t>(offer.counter);
    subs.last[i] = static_cast<std::uint16_t>(offer.last);
    if (c >= 18) {
        // Tower marker; the map is redrawn (6a1a:A280).
        const int ox = cell_coord(offer.x);
        const int oy = cell_coord(offer.y);
        ma_write(city, ox, oy, static_cast<std::uint8_t>(ma_read(city, ox, oy) | 0x08U));
    }
    auto& row = market.offers[c];
    for (unsigned j = k + 1; j < kMarketOffers; ++j) {
        row[j - 1] = row[j];
    }
    --market.count[c];
    const std::int32_t fee = wrap32(static_cast<std::int64_t>(f.commission) * 100);
    state.expense_fees = economy::money_add(state, state.expense_fees, fee);
    state.cash = economy::cash_plain(state, -static_cast<std::int64_t>(fee));
    economy::book_expense(state, Category::subsidiaries,
                          wrap32(static_cast<std::int64_t>(f.value - f.commission) * 100));
    OA4_LOG_DEBUG("city", "bought subsidiary: category {} at ({}, {}) -> entry {}, value {} commission {}", c,
                  subs.x[i], subs.y[i], i, f.value, f.commission);
    return {.outcome = TradeOutcome::ok, .amount = wrap32(static_cast<std::int64_t>(f.value) * 100), .index = at};
}

SubsidiaryDeal sell_subsidiary(City& city, GameState& state, unsigned c, unsigned k) {
    OA4_LOG_SCOPE("sell_subsidiary", "category={} entry={} cash={} sales={}", c, k, state.cash, state.subsidiary_sales);
    Subsidiaries& subs = city.state.subs;
    if (c >= kCategories) {
        return {.outcome = TradeOutcome::no_entry};
    }
    if (subs.count[c] == 0) {
        return {.outcome = TradeOutcome::none_owned};
    }
    if (k >= subs.count[c]) {
        return {.outcome = TradeOutcome::no_entry};
    }
    if (state.economy_index / 3 + 10 < state.subsidiary_sales) {
        return {.outcome = TradeOutcome::sales_limit};
    }
    // Quirk: entry k of the whole table, not first(c) + k.
    const unsigned qx = subs.x[k];
    const unsigned qy = subs.y[k];
    const std::uint8_t ma =
        ma_read(city, cell_coord(static_cast<std::uint8_t>(qx)), cell_coord(static_cast<std::uint8_t>(qy)));
    if ((ma & 7U) != ((ma >> 4U) & 7U)) {
        return {.outcome = TradeOutcome::under_construction};
    }
    state.subsidiary_sales = static_cast<std::int16_t>(state.subsidiary_sales + 1);
    if (c == 0) {
        demolish_factory(city, static_cast<int>(qx & 127U), static_cast<int>(qy & 127U));
    }
    const OfferFigures f = offer_figures(city, state, TradeList::owned, c, k);
    const auto at = static_cast<int>(subs.first(c) + k);
    if (!subs.remove(c, k, city.net->map)) {
        return {.outcome = TradeOutcome::no_entry};  // not reached: k < count was checked
    }
    SubsidiaryMarket& market = city.state.offers;
    for (auto j = static_cast<unsigned>(at); j < kSubsidiaries - 2; ++j) {
        market.owned_rating[j] = market.owned_rating[j + 1];
    }
    const std::int32_t gain = wrap32(static_cast<std::int64_t>(f.value) * 100);
    state.sales_gain = economy::money_add(state, state.sales_gain, gain);
    state.expense_fees =
        economy::money_add(state, state.expense_fees, wrap32(static_cast<std::int64_t>(f.commission) * 100));
    const std::int32_t paid = wrap32(static_cast<std::int64_t>(f.value - f.commission) * 100);
    state.cash = economy::cash_sat(state, paid);
    OA4_LOG_DEBUG("city", "sold subsidiary: category {} entry {}, value {} commission {}, sales counter {}", c, at,
                  f.value, f.commission, state.subsidiary_sales);
    return {.outcome = TradeOutcome::ok, .amount = paid, .index = at};
}

std::array<std::int32_t, 4> land_counts(const City& city) {
    const transport::MapLayers& map = city.net->map;
    std::array<std::int32_t, 4> out{};
    int cls = 0;
    for (int y = 0; y < transport::kMapSize; ++y) {
        for (int x = 0; x < transport::kMapSize; ++x) {
            if (!detail::flat(map, x, y)) {
                cls = 2;
            } else {
                const int level = detail::ground_level(map, x, y);
                const std::uint8_t s = sprite_at(map, x, y, level);
                if (s != 0xFF) {
                    if (track_at(map, x, y, level) != 0xFF || s == 1 || s == 5) {
                        cls = 0;
                    } else if (s == 0xB3) {
                        cls = 3;
                    } else if (s == 0 || s == 4 || s == 0xB8 || (s > 0xDF && s < 0xF9 && s % 8 > 5)) {
                        cls = 1;
                    }
                }
            }
            ++out[static_cast<std::size_t>(cls)];
        }
    }
    if (city.state.scenario == 5) {
        out[2] = 0;
    }
    return out;
}

}  // namespace oa4::sim::city
