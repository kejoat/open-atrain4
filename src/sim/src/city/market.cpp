#include "oa4/sim/city/market.hpp"

#include <algorithm>
#include <cstddef>

#include "detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/city/subsidiaries.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/mod_hooks.hpp"

namespace oa4::sim::city {
namespace {

using detail::rr;

// The draw as the unsigned word 2696:0040 compares it (JAE / JBE): the -32768 edge of rr(0, 100) is -68 = 0xFFBC,
// which is never below a threshold (rng.md "Out-of-range results").
std::uint16_t rr_u16(City& city, const GameState& state, int lo, int hi) {
    return static_cast<std::uint16_t>(rr(city, state, lo, hi));
}

// Bank by hour 0..23 for season 0/1, 2 and 3 (formats/palettes.md).
constexpr std::array<std::array<std::uint8_t, 24>, 3> kBankByHour{{
    {7, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 5, 6, 6},
    {7, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 5, 6},
    {7, 0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7},
}};

bool exchange_open(const City& city, const GameState& state) {
    return city.net->rules.tweak.bank_always_open || (state.day_type == 0 && state.office_hours == 0);
}

bool crash_zone(const Averages& av) {
    return static_cast<std::uint64_t>(av.price) * 120 / 100 > 4ULL * av.base;
}

void trend_step(City& city, GameState& state, const Averages& av) {
    std::uint16_t& t = city.state.market.trend;
    const int index = state.economy_index;
    const int ref = city.state.market.ref_index;
    switch (t) {
        case 4:
        case 8:
            if (rr_u16(city, state, 0, 100) < 75U) {
                ++t;
            }
            return;
        case 5:
        case 9:
            ++t;
            return;
        case 6:
        case 10:
            if (rr_u16(city, state, 0, 100) < 75U) {
                t = 0;
            }
            return;
        default:
            break;
    }
    if (crash_zone(av)) {
        if (rr(city, state, 0, 20) == 1) {
            t = 8;
            return;
        }
    } else if (index - ref > 15) {
        if (rr(city, state, 0, 4) == 1) {
            t = 4;
            return;
        }
    }
    if (static_cast<std::uint64_t>(av.base) + av.base / 2 > static_cast<std::uint64_t>(av.price) * 80 / 100) {
        if (rr(city, state, 0, 20) == 1) {
            t = 4;
        }
    } else if (ref - index > 15) {
        if (rr(city, state, 0, 4) == 1) {
            t = 8;
        }
    }
}

std::uint16_t move_company(City& city, GameState& state, unsigned i, std::uint16_t p, std::uint16_t b) {
    const RuleParams& rp = city.net->rules.params;
    const int v = rp.volatility[i];
    const auto b4 = static_cast<std::uint16_t>(4U * b);
    const auto b15 = static_cast<std::uint16_t>(b + b / 2U);
    const bool wide = city.net->rules.fix.percent_overflow;
    const auto pct = [&](int lo, int hi) {
        return percent(p, static_cast<std::uint32_t>(rr(city, state, lo, hi)), wide);
    };
    switch (city.state.market.trend) {
        case 4:
            p = pct(100, 110);
            break;
        case 5:
            if (rr_u16(city, state, 0, 100) < static_cast<std::uint16_t>(v + 30) && p < b4) {
                p = pct(120, 140);
            } else {
                p = pct(100, 110);
            }
            break;
        case 6:
            if (rr_u16(city, state, 0, 100) < static_cast<std::uint16_t>(v + 30) && p < b4) {
                p = pct(105, 130);
            }
            break;
        case 8:
            p = pct(90, 100);
            break;
        case 9:
            if (rr_u16(city, state, 0, 100) < static_cast<std::uint16_t>(v + 30) && p > (b & 0x7FFFU)) {
                p = pct(60, 80);
            } else {
                p = pct(90, 100);
            }
            break;
        case 10:
            if (rr_u16(city, state, 0, 100) < static_cast<std::uint16_t>(v + 30) && p > (b & 0x7FFFU)) {
                p = pct(70, 95);
            }
            break;
        default:
            break;
    }
    // Mean reversion (4 B and 1.5 B are 16-bit values).
    if (p > b4) {
        p = pct(85, 99);
    } else if (p < b15) {
        p = pct(101, 115);
    }
    const int index = state.economy_index;
    int d = rr(city, state, 0, 100) > v ? (index - 120) >> 4 : (index - 120) >> 3;
    d = std::min(d, 30);
    const int noise = rr(city, state, 0, b / 10);
    p = static_cast<std::uint16_t>(p + noise - b / 20 + d);
    // Clamps (32-bit compares against last week's price W).
    const std::int32_t w = state.share_price2[i];
    // The random spreads of the editions (20 / 125 / 25 in DM; #274).
    const CurrencyRules& cur = currency_rules(rp.currency);
    const auto clamp_floor_ceiling = [&] {
        if (p < rp.price_floor) {
            p = static_cast<std::uint16_t>(rp.price_floor - rr(city, state, 0, cur.price_floor_random));
        }
        if (p > rp.price_ceiling) {
            p = static_cast<std::uint16_t>(rp.price_ceiling + rr(city, state, 0, cur.price_ceiling_random));
        }
    };
    clamp_floor_ceiling();
    if (p > w + rp.price_week_up) {
        p = static_cast<std::uint16_t>(w + rp.price_week_up + rr(city, state, 0, cur.price_week_random));
    }
    if (p + rp.price_week_down < w) {
        p = static_cast<std::uint16_t>(w - rp.price_week_down + rr(city, state, 0, cur.price_week_random));
    }
    clamp_floor_ceiling();
    return p;
}

}  // namespace

unsigned palette_bank(unsigned season, unsigned hour) noexcept {
    const std::size_t row = season <= 1 ? 0 : (season == 2 ? 1 : 2);
    return kBankByHour[row][hour % 24];
}

unsigned set_base_inputs(BasePriceSource& bases, const std::array<std::span<const std::uint8_t>, 3>& palettes,
                         std::span<const std::uint8_t> base_dat) noexcept {
    constexpr std::size_t kBankBytes = 768;
    unsigned used = 0;
    for (std::size_t file = 0; file < palettes.size(); ++file) {
        const std::span<const std::uint8_t> bytes = palettes[file];
        auto& banks = bases.palette[file];
        if (bytes.size() != banks.size() * kBankBytes) {
            for (auto& bank : banks) {
                bank.fill(0);
            }
            continue;
        }
        for (std::size_t bank = 0; bank < banks.size(); ++bank) {
            std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(bank * kBankBytes), banks[bank].size(),
                        banks[bank].begin());
        }
        ++used;
    }
    bases.base_dat.fill(0);
    for (std::size_t i = 0; i < kCompanyCount && 2 * i + 1 < base_dat.size(); ++i) {
        bases.base_dat[i] = static_cast<std::uint16_t>(base_dat[2 * i] | (base_dat[2 * i + 1] << 8U));
    }
    return used;
}

std::array<std::uint16_t, kCompanyCount> effective_bases(const City& city, const GameState& state) {
    const BasePriceSource& src = city.bases;
    if (city.net->rules.fix.stock_base_prices) {
        return src.base_dat;
    }
    std::array<std::uint16_t, kCompanyCount> b{};
    b[0] = src.pointer_offset;
    b[1] = src.pointer_segment;
    const std::size_t file = state.season <= 1 ? 0 : (state.season == 2 ? 1 : 2);
    const unsigned bank = src.day_night ? palette_bank(state.season, state.hour) : 3U;
    const auto& pal = src.palette[file][bank];
    for (std::size_t i = 2; i < kCompanyCount; ++i) {
        b[i] = static_cast<std::uint16_t>(pal[2 * (i - 2)] | (pal[2 * (i - 2) + 1] << 8U));
    }
    return b;
}

Averages averages(const GameState& state, const std::array<std::uint16_t, kCompanyCount>& bases) {
    std::uint32_t sp = 0;
    std::uint32_t sb = 0;
    for (std::size_t i = 0; i < kCompanyCount; ++i) {
        sp += state.share_price[i];
        sb += bases[i];
    }
    return {.price = sp / kCompanyCount, .base = sb / kCompanyCount};
}

void stock_prices_daily(City& city, GameState& state) {
    const auto bases = effective_bases(city, state);
    const Averages av = averages(state, bases);
    const std::uint16_t before = city.state.market.trend;
    trend_step(city, state, av);
    for (unsigned i = 0; i < kCompanyCount; ++i) {
        const std::uint16_t old = state.share_price[i];
        state.share_price[i] = move_company(city, state, i, old, bases[i]);
        if (hooks::active(city.net->rules, HookId::market_prices)) {
            state.share_price[i] = static_cast<std::uint16_t>(
                hooks::filter(city.net->rules, HookId::market_prices, state.share_price[i], {i, old}, state));
        }
    }
    OA4_LOG_DEBUG("city", "stock prices {}-{}-{}: trend {} -> {}, S {} Bavg {}, A-IV {}", state.year, state.month,
                  state.day, before, city.state.market.trend, av.price, av.base, state.share_price[0]);
}

void stock_history_shift(GameState& state) {
    for (std::size_t i = 0; i < kCompanyCount; ++i) {
        auto& h = state.share_history[i];
        for (std::size_t k = h.size() - 1; k >= 1; --k) {
            h[k] = h[k - 1];
        }
        h[0] = state.share_price2[i];
        state.share_price2[i] = state.share_price[i];
    }
}

void stock_weekly(City& city, GameState& state) {
    Market& m = city.state.market;
    // Not fix.market.percent_overflow: the 16-bit volumes keep the investor slow (#51); the full ones are a tweak.
    const bool wide = city.net->rules.tweak.full_share_volume;
    for (unsigned i = 0; i < kCompanyCount; ++i) {
        const std::uint16_t out = city.tables.outstanding(i);
        auto free = static_cast<std::uint16_t>(out - state.shares_held[i]);
        if (i == 0) {
            if (m.outside_holder >= free) {
                m.outside_holder = free;
                free = 0;
            } else {
                free = static_cast<std::uint16_t>(free - m.outside_holder);
            }
        }
        if (free == 0) {
            m.volume[i] = 0;
        } else {
            const auto k = static_cast<std::uint32_t>(rr(city, state, 4, 10));
            m.volume[i] = std::min(percent(out, k, wide), free);
        }
    }
    std::uint16_t& vol0 = m.volume[0];
    if (vol0 == 0 && !city.net->rules.fix.takeover_check) {
        return;  // 518d:0062 returns at once; the takeover check is skipped too (quirk)
    }
    const auto phase = static_cast<std::int8_t>(state.economy_phase);
    if (vol0 == 0) {
        // fix.market.takeover_check: nothing to move, only the check below.
    } else if (phase >= 0 && phase <= 3) {
        const int k = phase <= 1 ? rr(city, state, 30, 55) : rr(city, state, 0, 30);
        const std::uint16_t moved = percent(vol0, static_cast<std::uint32_t>(k), wide);
        vol0 = static_cast<std::uint16_t>(vol0 - moved);
        m.outside_holder = static_cast<std::uint16_t>(m.outside_holder + moved);
    } else if (phase == 4 || phase == 5) {
        const auto moved = static_cast<std::uint16_t>(((5U * m.outside_holder) & 0xFFFFU) / 100U);
        vol0 = static_cast<std::uint16_t>(vol0 + moved);
        m.outside_holder = static_cast<std::uint16_t>(m.outside_holder - moved);
    }
    const auto half = static_cast<std::uint16_t>(city.tables.outstanding(0) / 2U);
    OA4_LOG_DEBUG(
        "city", "weekly stock volume {}-{:02}-{:02}: phase {} A-IV volume {} outside holder {} (half {}) held {}",
        state.year, state.month, state.day, state.economy_phase, vol0, m.outside_holder, half, state.shares_held[0]);
    if (m.outside_holder > half && city.net->rules.tweak.no_takeover) {
        // tweak.no_takeover (#58): no news 0x17 and no game over; the warning shows the majority instead.
        OA4_LOG_INFO(
            "city",
            "takeover off (tweak.no_takeover): outside holder {} > half {} of the {} A-IV shares (player holds "
            "{}) -> warning only",
            m.outside_holder, half, city.tables.outstanding(0), state.shares_held[0]);
        city.events.push_back({EventKind::takeover_warning, m.outside_holder, half});
    } else if (m.outside_holder > half) {
        OA4_LOG_INFO("city",
                     "takeover: outside holder {} > half {} of the {} A-IV shares (player holds {}, phase {}, "
                     "A-IV volume left {}) -> news 0x17, game over",
                     m.outside_holder, half, city.tables.outstanding(0), state.shares_held[0], static_cast<int>(phase),
                     vol0);
        (void)news_event(city, state, 0x17);
    } else if (state.shares_held[0] < half &&
               (city.net->rules.fix.takeover_warning
                    ? static_cast<int>(m.outside_holder) >
                          static_cast<int>(half) - city.net->rules.params.takeover_warning_margin
                    : m.outside_holder >
                          static_cast<std::uint16_t>(
                              half - static_cast<std::uint32_t>(
                                         city.net->rules.params.takeover_warning_margin)))) {  // u16 wrap (quirk)
        OA4_LOG_INFO("city",
                     "takeover warning: outside holder {} of {} A-IV shares (takeover above {}; player holds {})",
                     m.outside_holder, city.tables.outstanding(0), half, state.shares_held[0]);
        city.events.push_back({EventKind::takeover_warning, m.outside_holder, half});
    }
}

void stock_broker_event(City& city, GameState& state) {
    int text = 0;
    switch (city.state.market.trend) {
        case 4:
            text = 0x15;
            break;
        case 5:
            text = 0x1B;
            break;
        case 6:
            text = 0x17;
            break;
        case 8:
            text = 0x18;
            break;
        case 9:
            text = 0x1D;
            break;
        case 10:
            text = 0x1A;
            break;
        default:
            break;
    }
    if (text == 0) {
        if (rr(city, state, 0, 3) != 1) {
            return;
        }
        if (state.economy_index < 70) {
            text = 0x19;
        } else if (crash_zone(averages(state, effective_bases(city, state)))) {
            text = 0x1C;
        } else if (state.economy_index > 130) {
            (void)news_event(city, state, 9);
            return;
        } else {
            return;
        }
    }
    hooks::post(city.events, city.net->rules, {EventKind::market_message, text, 0x1F});
    OA4_LOG_DEBUG("city", "broker message {:#04x} (trend {})", text, city.state.market.trend);
}

std::uint16_t scenario_outside_holder(unsigned scenario, const RuleParams& params) noexcept {
    const auto& holders = params.scenario_outside_holder;
    return scenario >= 1 && scenario <= holders.size() ? static_cast<std::uint16_t>(holders[scenario - 1]) : 4000;
}

void stock_on_load(City& city) {
    unsigned divisor = 5;
    switch (city.state.scenario) {
        case 2:
        case 3:
            divisor = 2;
            break;
        case 4:
            divisor = 3;
            break;
        case 5:
            divisor = 7;
            break;
        default:
            break;
    }
    for (std::uint16_t& v : city.state.market.volume) {
        v = static_cast<std::uint16_t>(v / divisor);
    }
}

unsigned subsidiary_market_list(City& city, GameState& state) {
    OA4_LOG_SCOPE("subsidiary_market_list", "date={}-{}-{} {}:{}", state.year, state.month, state.day, state.hour,
                  state.sub_tick);
    const Subsidiaries& subs = city.state.subs;
    SubsidiaryMarket& market = city.state.offers;
    // The builder clears the counts and the first 8 offers of each category; the rest keeps its old contents.
    market.count.fill(0);
    for (auto& row : market.offers) {
        for (std::size_t k = 0; k < 8; ++k) {
            const std::uint8_t rating = row[k].rating;
            row[k] = MarketOffer{};
            row[k].rating = rating;
        }
    }
    const std::int32_t fiscal_month = (state.month + 8) % 12 + 1;  // 1177:2a3e: April = 1
    // rr(0, 127) is -2 at its -32768 edge (rng.md): the scan then starts at x or y = -2 / -1 (C remainder), reads
    // those cells through the aliased layers and lists them with the byte 0xFE / 0xFF, like the original.
    const int ox = rr(city, state, 0, 127);
    const int oy = rr(city, state, 0, 127);
    unsigned entries = 0;
    for (int a = 0; a < 16; ++a) {
        for (int b = 0; b < 16; ++b) {
            for (int k = 0; k < 8; ++k) {
                const int x = (ox + a + 16 * k) % 128;
                for (int m = 0; m < 8; ++m) {
                    const int y = (oy + b + 16 * m) % 128;
                    if (rr(city, state, 0, 60) <= 1) {
                        continue;
                    }
                    int c = -1;
                    const std::int32_t t = turnover(city, state, x, y, c);
                    if (c < 0 || c >= static_cast<int>(kCategories) || t < 0) {
                        continue;
                    }
                    const auto cat = static_cast<std::size_t>(c);
                    if (market.count[cat] >= kMarketOffers) {
                        continue;
                    }
                    const unsigned first = subs.first(static_cast<unsigned>(c));
                    bool owned = false;
                    for (unsigned i = first; i < first + subs.count[cat]; ++i) {
                        // Signed bytes (5388:1002), so an owned cell at x = 0xFE matches the edge origin's -2.
                        if (static_cast<std::int8_t>(subs.x[i]) == x && static_cast<std::int8_t>(subs.y[i]) == y) {
                            owned = true;
                            break;
                        }
                    }
                    if (owned) {
                        continue;
                    }
                    MarketOffer& o = market.offers[cat][market.count[cat]];
                    o.x = static_cast<std::uint8_t>(x);
                    o.y = static_cast<std::uint8_t>(y);
                    // Low words of 32-bit products: T x fiscal month / 12 and T x the offer factor.
                    o.counter = static_cast<std::int16_t>(wrap32(static_cast<std::int64_t>(fiscal_month) * t) / 12);
                    const int factor = rr(city, state, 45, 145);
                    o.last = static_cast<std::int16_t>(wrap32(static_cast<std::int64_t>(factor) * t));
                    ++market.count[cat];
                    ++entries;
                }
            }
        }
    }
    for (auto& row : market.offers) {
        for (MarketOffer& o : row) {
            o.rating = static_cast<std::uint8_t>(rr(city, state, 0, 20));
        }
    }
    for (std::uint8_t& r : market.owned_rating) {
        r = static_cast<std::uint8_t>(rr(city, state, 0, 20));
    }
    OA4_LOG_DEBUG("city", "subsidiary market list: origin ({}, {}), {} entries", ox, oy, entries);
    return entries;
}

void shares_value_update(GameState& state) {
    std::int32_t value = 0;
    std::uint32_t held = 0;
    for (std::size_t i = 0; i < kCompanyCount; ++i) {
        value = sat_add(value, static_cast<std::int64_t>(state.shares_held[i]) * state.share_price[i]);
        held += state.shares_held[i];
    }
    state.shares = value;
    state.shares_total = static_cast<std::uint16_t>(held);
}

TradeResult buy_shares(City& city, GameState& state, unsigned company, std::uint16_t quantity) {
    OA4_LOG_SCOPE("buy_shares", "company={} quantity={} cash={}", company, quantity, state.cash);
    if (!exchange_open(city, state)) {
        return TradeResult::closed;
    }
    if (company >= kCompanyCount || quantity == 0) {
        OA4_LOG_ERROR("city", "buy_shares: company {} / quantity {} invalid", company, quantity);
        return TradeResult::invalid;
    }
    Market& m = city.state.market;
    if (quantity > m.volume[company]) {
        return TradeResult::over_volume;
    }
    // Signed 32-bit like the original (CRT mul/div): P x Q above 2^31 wraps negative. tweak.cash_64bit (Modern) lifts
    // the cash limit, so there P x Q, the fee and the cost are 64-bit and never wrap.
    const bool wide = city.net->rules.tweak.cash_64bit;
    const std::int64_t fee_div = city.net->rules.params.fee_divisor;
    std::int64_t buy_fee = 0;
    std::int64_t cost_signed = 0;
    bool affordable = false;
    if (wide) {
        const auto pq = static_cast<std::int64_t>(state.share_price[company]) * quantity;
        buy_fee = fee_div != 0 ? pq / fee_div : 0;
        cost_signed = pq + buy_fee;
        affordable = cost_signed <= state.cash;
    } else {
        const auto pq_signed =
            static_cast<std::int32_t>(static_cast<std::uint32_t>(state.share_price[company]) * quantity);
        buy_fee = fee_div != 0 ? pq_signed / static_cast<std::int32_t>(fee_div) : 0;
        const std::uint32_t cost = static_cast<std::uint32_t>(pq_signed) + static_cast<std::uint32_t>(buy_fee);
        cost_signed = static_cast<std::int32_t>(cost);
        // Unsigned compare like the original (a negative balance passes); signed in endless play, where cash may stay
        // negative without the game ending (#58).
        affordable = state.limits.saturate_all ? static_cast<std::int64_t>(cost) <= state.cash
                                               : cost <= static_cast<std::uint32_t>(state.cash);
    }
    if (!affordable) {
        return TradeResult::no_cash;
    }
    state.cash = economy::cash_plain(state, -cost_signed);
    state.expense_fees = economy::money_add(state, state.expense_fees, buy_fee);
    const bool was_majority = state.shares_held[company] <= city.tables.outstanding(company) / 2U;
    state.shares_held[company] = static_cast<std::uint16_t>(state.shares_held[company] + quantity);
    m.volume[company] = static_cast<std::uint16_t>(m.volume[company] - quantity);
    if (company != 0 && was_majority && state.shares_held[company] > city.tables.outstanding(company) / 2U) {
        bool already = false;
        if (company < 16) {
            already = (m.majority_a & (1U << company)) != 0;
            m.majority_a = static_cast<std::uint16_t>(m.majority_a | (1U << company));
        } else if (company < 32) {
            already = (m.majority_b & (1U << (company - 16))) != 0;
            m.majority_b = static_cast<std::uint16_t>(m.majority_b | (1U << (company - 16)));
        }  // companies 32..35: the bit is lost, so the news repeats (quirk)
        if (!already) {
            (void)news_event(city, state, 8);
        }
    }
    shares_value_update(state);
    OA4_LOG_DEBUG("city", "bought {} shares of company {} for {} (held {})", quantity, company, cost_signed,
                  state.shares_held[company]);
    return TradeResult::ok;
}

TradeResult sell_shares(City& city, GameState& state, unsigned company, std::uint16_t quantity) {
    OA4_LOG_SCOPE("sell_shares", "company={} quantity={} cash={}", company, quantity, state.cash);
    if (!exchange_open(city, state)) {
        return TradeResult::closed;
    }
    if (company >= kCompanyCount || quantity == 0) {
        OA4_LOG_ERROR("city", "sell_shares: company {} / quantity {} invalid", company, quantity);
        return TradeResult::invalid;
    }
    if (quantity > state.shares_held[company]) {
        return TradeResult::over_held;
    }
    // Signed 32-bit like the original: P x Q, the 1 % fee and 7 x P x Q / 20 wrap (Classic; the fix books 1 %).
    // tweak.cash_64bit (Modern) computes all of it in 64 bits without wrapping.
    const RuleParams& rp = city.net->rules.params;
    const std::int64_t fee_div = rp.fee_divisor;
    std::int64_t proceeds = 0;
    std::int64_t fee = 0;
    if (city.net->rules.tweak.cash_64bit) {
        const auto pq = static_cast<std::int64_t>(state.share_price[company]) * quantity;
        const std::int64_t net_fee = fee_div != 0 ? pq / fee_div : 0;
        proceeds = pq - net_fee;
        fee = net_fee;
        if (!city.net->rules.fix.sell_fee && rp.sell_fee_denominator != 0) {
            fee = static_cast<std::int64_t>(rp.sell_fee_numerator) * pq / rp.sell_fee_denominator;
        }
    } else {
        const auto pq = static_cast<std::int32_t>(static_cast<std::uint32_t>(state.share_price[company]) * quantity);
        const std::int32_t net_fee = fee_div != 0 ? pq / static_cast<std::int32_t>(fee_div) : 0;
        proceeds = static_cast<std::int32_t>(static_cast<std::uint32_t>(pq) - static_cast<std::uint32_t>(net_fee));
        fee = net_fee;
        if (!city.net->rules.fix.sell_fee && rp.sell_fee_denominator != 0) {
            const auto scaled = static_cast<std::int32_t>(static_cast<std::uint32_t>(rp.sell_fee_numerator) *
                                                          static_cast<std::uint32_t>(pq));
            fee = scaled / static_cast<std::int32_t>(rp.sell_fee_denominator);
        }
    }
    state.cash = economy::cash_plain(state, proceeds);
    // 35 % booked as expense (quirk); fix.market.sell_fee books the 1 % that is charged.
    state.expense_fees = economy::money_add(state, state.expense_fees, fee);
    state.shares_held[company] = static_cast<std::uint16_t>(state.shares_held[company] - quantity);
    shares_value_update(state);
    OA4_LOG_DEBUG("city", "sold {} shares of company {} for {} (held {})", quantity, company, proceeds,
                  state.shares_held[company]);
    return TradeResult::ok;
}

}  // namespace oa4::sim::city
