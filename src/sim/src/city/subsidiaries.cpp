#include "oa4/sim/city/subsidiaries.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <string>

#include "detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/piece_layer.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/currency.hpp"

namespace oa4::sim::city {
namespace {

using Nibbles = std::array<std::int32_t, 6>;  // c0..c5 of the block

Nibbles block_nibbles(const City& city, int x, int y) {
    const int cx = std::clamp(x, 0, 127);
    const int cy = std::clamp(y, 0, 127);
    const auto b = static_cast<std::size_t>((cy / 8) * 16 + cx / 8);
    const transport::CityInputs& in = city.net->city;
    return {in.a[b] & 15, in.a[b] >> 4U, in.b[b] & 15, in.b[b] >> 4U, in.c[b] & 15, in.c[b] >> 4U};
}

// 32-bit multiply / divide steps of the original (products wrap like a 32-bit register).
std::int32_t mul(std::int32_t v, std::int64_t k) {
    return wrap32(static_cast<std::int64_t>(v) * k);
}

// The monthly valuation's subsidiary term (408a:0b64): factor x V as a 64-bit product in the German code; the US
// code takes the low 32 bits of V x 4 factor and divides by 6, the floppy code a 32-bit V x 4 factor / 10 (#274), the
// German floppy the low 32 bits of factor x V (#302).
std::int64_t subsidiary_asset(const RuleParams& p, std::int32_t v) {
    const std::int64_t f = p.value_subsidiary_factor;
    switch (currency_rules(p.currency).id) {
        case Currency::usd:
            return wrap32(4 * f * v) / 6;
        case Currency::gbp:
            return wrap32(4 * f * v / 10);
        case Currency::dm_floppy:
            return wrap32(f * v);
        case Currency::dm:
            break;
    }
    return f * v;
}

// Base V of 1bba:0a3a: ((w (c5 + 10)) / 4 + c5) as a 16-bit factor x (S + 5), then / 6 x (I / 2) / 50.
std::int32_t base_value(const City& city, const GameState& state, unsigned category, const Nibbles& n,
                        bool learning = false) {
    const std::int32_t w = city.tables.turnover_weight(category);
    const auto first = static_cast<std::int16_t>((w * (n[5] + 10)) / 4 + n[5]);
    const std::int32_t s = city.net->city.size_class;
    std::int32_t v = mul(first, s + 5);
    // The floppy's learning mode in 1bba:135e: x 12 / 10 instead of the price-index term (#281).
    v = learning ? mul(v / 6, 12) / 10 : mul(v / 6, state.economy_index / 2) / 50;
    return v;
}

// Categories 18..20: offices / towers (the tower-complete term of 3.3).
std::int32_t tower_term(const City& city, const GameState& state, std::int32_t v, unsigned category, int x, int y,
                        const Nibbles& n) {
    if (detail::flag(city, state, 0x253D) || detail::flag(city, state, 0x253E)) {
        v /= 5;
    }
    const unsigned ma = ma_read(city, x, y);  // unchecked offset, as the original (1.12)
    if ((ma & 7U) == ((ma >> 4U) & 7U)) {
        v = mul(v, n[2]) / (2 * (24 - static_cast<std::int32_t>(category)));
        v = mul(v, static_cast<std::int32_t>(ma & 7U) + 3) / 3;
    } else {
        v = 0;
    }
    if (detail::flag(city, state, 0x2545)) {
        v /= 10;
    }
    return v;
}

std::int32_t adjust(const City& city, const GameState& state, std::int32_t v, unsigned category, int x, int y,
                    const Nibbles& n) {
    const auto f = [&](std::uint32_t ds) { return detail::flag(city, state, ds); };
    const int month = state.month;
    const std::int32_t c0 = n[0];
    const std::int32_t c1 = n[1];
    const std::int32_t c2 = n[2];
    switch (category) {
        case 0:
            return 0;
        case 1:
            v = mul(v, c1) / 8;
            if (f(0x254D)) {
                v /= 3;
            }
            return v;
        case 2:
            v = mul(v, c1) / 4;
            if (f(0x2544)) {
                v /= 4;
            }
            if (f(0x254A)) {
                v /= 2;
            }
            if (f(0x254B)) {
                v = wrap_sub(v, 100'000);
            }
            if (f(0x254C)) {
                v = mul(v, 3);
            }
            return v;
        case 3:
            v = mul(v, c1) / 4;
            if (f(0x2549)) {
                v /= 2;
            }
            if (f(0x254F)) {
                v = mul(v, 2);
            }
            if (f(0x2550)) {
                v = mul(v, 3) / 4;
            }
            return v;
        case 4:
            v = mul(v, c1) / 8;
            return f(0x2552) ? mul(v, 2) : v;
        case 5:
            return mul(v, c1) / 12;
        case 6:
            if (f(0x253E)) {
                v /= 5;
            }
            v = mul(v, c1) / 7;
            return f(0x2552) ? mul(v, 2) : v;
        case 7:
            if (f(0x2540)) {
                v /= 5;
            }
            if (f(0x253E)) {
                v /= 5;
            }
            v = mul(v, c1) / 4;
            return f(0x2551) ? v / 2 : v;
        case 8:
            return mul(v, c1) / 16;
        case 12:
        case 13:
            return mul(v, c1) / 8;
        case 9:
            v = (month >= 3 && month <= 11) ? mul(v, c1) / 4 : v / 20;
            return f(0x2553) ? mul(v, 2) : v;
        case 10:
            v = (month == 1 || month == 2) ? mul(v, c1) : v / 20;
            if (f(0x2548)) {
                v /= 20;
            }
            if (f(0x2554)) {
                v = mul(v, 2);
            }
            return v / 2;
        case 11:
            return (month >= 6 && month <= 8) ? mul(v, c1) / 4 : mul(v, c1) / 12;
        case 14:
            if (f(0x253E)) {
                v /= 5;
            }
            if (f(0x2540)) {
                v /= 5;
            }
            return mul(v, c1 * c2) / 16;
        case 15:
            v = mul(v, c0) / 8;
            return f(0x2545) ? v / 5 : v;
        case 16:
            return f(0x2545) ? v / 5 : v;
        case 17:
            v = mul(v, 3) / 2;
            if (f(0x2545)) {
                v /= 5;
            }
            return (month == 6 || month == 7) ? mul(v, 2) : v;
        case 18:
        case 19:
        case 20:
            return tower_term(city, state, v, category, x, y, n);
        default:
            return 0;
    }
}

struct SpriteCategory {
    std::uint8_t first = 0;
    std::uint8_t last = 0;
    std::int8_t category = -1;
    std::array<std::uint8_t, 5> factor{};
    std::uint16_t piece = 0;  // 0: no footprint test, else the piece 152e:2b36 must return
};

// Table 3.2 (rule constants of the code).
constexpr std::array<SpriteCategory, 20> kSpriteCategories{{
    {.first = 0x0D, .last = 0x0D, .category = 3, .factor = {100}, .piece = 0},
    {.first = 0x21, .last = 0x21, .category = 10, .factor = {100}, .piece = 0},
    {.first = 0x26, .last = 0x26, .category = 10, .factor = {100}, .piece = 0},
    {.first = 0x93, .last = 0x95, .category = 16, .factor = {100, 108, 116}, .piece = 0},
    {.first = 0x96, .last = 0x96, .category = 12, .factor = {100}, .piece = 0},
    {.first = 0x97, .last = 0x97, .category = 13, .factor = {100}, .piece = 0},
    {.first = 0x98, .last = 0x9C, .category = 18, .factor = {100, 104, 107, 109, 112}, .piece = 0},
    {.first = 0x9D, .last = 0xA1, .category = 19, .factor = {115, 118, 121, 125, 129}, .piece = 0},
    {.first = 0xAA, .last = 0xAB, .category = 1, .factor = {100, 150}, .piece = 0x1F0},
    {.first = 0xAC, .last = 0xAC, .category = 2, .factor = {100}, .piece = 0x1EC},
    {.first = 0xAE, .last = 0xAF, .category = 9, .factor = {100, 100}, .piece = 0x1D9},
    {.first = 0xB2, .last = 0xB2, .category = 14, .factor = {100}, .piece = 0x12C},
    {.first = 0xE0, .last = 0xE2, .category = 6, .factor = {100, 118, 136}, .piece = 0},
    {.first = 0xE3, .last = 0xE5, .category = 17, .factor = {100, 104, 108}, .piece = 0},
    {.first = 0xE8, .last = 0xEA, .category = 8, .factor = {100, 114, 128}, .piece = 0},
    {.first = 0xEB, .last = 0xED, .category = 5, .factor = {100, 112, 124}, .piece = 0},
    {.first = 0xF0, .last = 0xF2, .category = 4, .factor = {100, 115, 130}, .piece = 0},
    {.first = 0xF3, .last = 0xF5, .category = 7, .factor = {100, 121, 142}, .piece = 0},
    {.first = 0xF8, .last = 0xFA, .category = 15, .factor = {100, 111, 122}, .piece = 0},
    {.first = 0xFF, .last = 0xFF, .category = -1, .factor = {}, .piece = 0},
}};

}  // namespace

CategoryInfo classify(const City& city, int x, int y) {
    const transport::MapLayers& map = city.net->map;
    const int l = std::max(detail::ground_level(map, x, y), 3);
    const std::uint8_t sp = detail::sprite_at(map, x, y, l);
    if (sp <= 0x0A || sp >= 0xFB) {
        return {};
    }
    for (const SpriteCategory& e : kSpriteCategories) {
        if (e.category < 0 || sp < e.first || sp > e.last) {
            continue;
        }
        if (e.piece != 0) {
            // #195: a freely placed building's piece comes from the cell its piece entry names (no entry: the cell).
            const core::pieces::MapCell r = core::pieces::rule_cell(x, y, l, map.piece_entry(x, y, l));
            if (city.tables.building_piece(sp - 0xA8U, r.x, r.y, l) != e.piece) {
                return {};
            }
        }
        return {.category = e.category, .factor = e.factor[static_cast<std::size_t>(sp - e.first)]};
    }
    return {};
}

std::int32_t turnover(const City& city, const GameState& state, int x, int y, int& category) {
    const CategoryInfo info = classify(city, x, y);
    category = info.category;
    if (info.category < 0) {
        return 0;
    }
    const auto c = static_cast<unsigned>(info.category);
    const Nibbles n = block_nibbles(city, x, y);
    std::int32_t v = base_value(city, state, c, n);
    v = adjust(city, state, v, c, x, y, n);
    v = mul(v, info.factor) / 100;
    const std::int32_t d = money_divisor(city.net->rules.params);  // / 4 in DM, / 6 dollars, / 10 pounds (#274)
    OA4_LOG_TRACE("city", "turnover ({}, {}): category {} factor {} -> {}", x, y, c, info.factor, v / d);
    return v / d;
}

// 1bba:135e (economy.md 4.1): no month, news-flag or size factor. The marina scales with c1 / 8; the large office
// tower needs its MA built bits equal to the target bits, then c2 / (2 (24 - c)) and ((MA & 7) + 3) / 8, at 492 %.
bool learning_mode(const City& city) noexcept {
    return currency_rules(city.net->rules.params.currency).learning_mode && city.state.scenario == kLearningScenario;
}

std::int32_t turnover_fixed(const City& city, const GameState& state, int x, int y, unsigned category) {
    const Nibbles n = block_nibbles(city, x, y);
    std::int32_t v = base_value(city, state, category, n, learning_mode(city));
    std::int32_t factor = 100;
    if (category == 11) {
        v = mul(v, n[1]) / 8;
    } else {
        const unsigned ma = ma_read(city, x, y);
        v = (ma & 7U) == ((ma >> 4U) & 7U) ? mul(v, n[2]) / (2 * (24 - static_cast<std::int32_t>(category))) : 0;
        v = mul(v, static_cast<std::int32_t>(ma & 7U) + 3) / 8;
        factor = 492;
    }
    return mul(v, factor) / 100 / money_divisor(city.net->rules.params);
}

std::int32_t value(const City& city, const GameState& state, int category, std::int16_t counter,
                   std::int16_t last_counter) {
    if (category > 20) {
        category = 14;  // only the trade window passes other categories (3.4)
    }
    if (category < 0) {
        OA4_LOG_ERROR("city", "subsidiary value: category {} is negative; value 0", category);
        return 0;
    }
    const std::int32_t n = counter < 0 ? 1 : counter;
    const std::int32_t p = last_counter < 0 ? 0 : last_counter;
    // The editions' own factors (#274): / 4 -> / 6, / 10; base 500 -> 333, 200; the floppy's g uses 150; the US CD and
    // English floppy use u = 22 v / 5 (#303).
    const CurrencyRules& cur = currency_rules(city.net->rules.params.currency);
    const std::int32_t u = city.tables.category_value(static_cast<unsigned>(category)) * cur.subsidiary_unit / 5;
    const std::int32_t index = state.economy_index;
    std::int32_t v = 0;
    if (category == 16 || category == 17) {
        v = mul(u * 10, index) / cur.divisor;
    } else {
        const std::int32_t base = cur.subsidiary_base * u;
        const std::int32_t cap = mul(base, 130);
        const std::int32_t g = mul(n, cur.subsidiary_growth);
        std::int32_t e = p > 0 ? 17 : 16;
        // One step up and one step down, each with two alternatives (not cumulative).
        if (index > 160) {
            e += 2;
        } else if (index > 120) {
            e += 1;
        }
        if (index < 40) {
            e -= 2;
        } else if (index < 80) {
            e -= 1;
        }
        v = std::min(wrap_add(base, mul(wrap_add(g, 15), e) / 16), cap);
    }
    return v / 3;
}

void month_results(City& city, const GameState& state, std::vector<SubsidiaryMonth>& out) {
    out.clear();
    Subsidiaries& subs = city.state.subs;
    // Category 0 earns nothing: sim_daily's loop tests "first index >= 0 and category > 0" (economy.md 4), so its
    // objects get no result, no counter step and no turnover call (verified: lock-step, Seattle and Vancouver).
    for (unsigned c = 1; c < kCategories; ++c) {
        const unsigned first = subs.first(c);
        for (unsigned k = 0; k < subs.count[c]; ++k) {
            const unsigned i = first + k;
            int found = -1;
            // sim_daily (408a:0120) sign-extends the cell bytes (CBW): 0xFE / 0xFF from an edge-origin market list
            // (3.5) are x = -2 / -1.
            const int x = static_cast<std::int8_t>(subs.x[i]);
            const int y = static_cast<std::int8_t>(subs.y[i]);
            const std::int32_t t =
                (c == 11 || c == 20) ? turnover_fixed(city, state, x, y, c) : turnover(city, state, x, y, found);
            if (t < 0) {
                continue;
            }
            const std::int32_t m = t / 12;
            subs.counter[i] = static_cast<std::uint16_t>(subs.counter[i] + m + 1);
            const std::int32_t r = mul(m, city.tables.margin_percent(c)) / 100;
            out.push_back({.m = m, .r = r});
            OA4_LOG_TRACE("city", "subsidiary {} (category {}): T {} m {} r {}", i, c, t, m, r);
        }
    }
}

std::int32_t value_total(const City& city, const GameState& state) {
    const Subsidiaries& subs = city.state.subs;
    std::int32_t sum = 0;
    for (unsigned c = 0; c < kCategories; ++c) {
        const unsigned first = subs.first(c);
        for (unsigned k = 0; k < subs.count[c]; ++k) {
            const unsigned i = first + k;
            // The counters of this and last fiscal year, read as signed words - not the turnover (3.4).
            std::int32_t v = value(city, state, static_cast<int>(c), static_cast<std::int16_t>(subs.counter[i]),
                                   static_cast<std::int16_t>(subs.last[i]));
            if (state.economy_phase < 2) {
                v -= v / 4;
            } else if (state.economy_phase < 4) {
                v -= v / 10;
            } else {
                v += v / 5;
            }
            sum = sat_add(sum, subsidiary_asset(city.net->rules.params, v));
        }
    }
    return sum;
}

void fiscal_year_close(City& city) {
    Subsidiaries& subs = city.state.subs;
    subs.last = subs.counter;
    subs.counter.fill(0);
}

std::size_t write_message_buffer(City& city, std::string_view text, const RuleOptions& rules) {
    if (text.size() < kMessageBufferBytes) {
        return 0;
    }
    if (rules.fix.message_overflow) {
        OA4_LOG_DEBUG("city", "fix.ui.message_overflow: message text of {} bytes kept inside its buffer", text.size());
        return 0;
    }
    CityState& cs = city.state;
    std::string tail{text.substr(kMessageBufferBytes)};
    tail.push_back('\0');  // strcpy copies the closing zero too
    auto area = static_cast<std::uint16_t>(cs.tool_area_h);
    const std::int16_t area_before = cs.tool_area_h;
    std::string changes;
    std::size_t written = 0;
    for (; written < tail.size(); ++written) {
        const auto b = static_cast<std::uint8_t>(tail[written]);
        if (written < 2) {  // 6a1a:5D96, low byte first
            const unsigned shift = 8U * static_cast<unsigned>(written);
            area = static_cast<std::uint16_t>((area & ~(0xFFU << shift)) | (static_cast<unsigned>(b) << shift));
            continue;
        }
        const std::size_t k = written - 2;
        if (k >= kSubsidiaries) {
            OA4_LOG_WARN("city",
                         "message text of {} bytes reaches past the subsidiary x table; the rest is not modelled",
                         text.size());
            break;
        }
        changes += std::format(" x[{}] {}->{}", k, cs.subs.x[k], b);
        cs.subs.x[k] = b;
    }
    cs.tool_area_h = static_cast<std::int16_t>(area);
    OA4_LOG_INFO("city", "message text of {} bytes overran 6a1a:5D5A by {} byte(s): tool area h {}->{}{}", text.size(),
                 written, area_before, cs.tool_area_h, changes);
    return written;
}

}  // namespace oa4::sim::city
