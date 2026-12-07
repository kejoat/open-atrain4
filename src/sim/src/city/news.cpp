#include "oa4/sim/city/news.hpp"

#include <algorithm>
#include <array>
#include <vector>

#include "detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/mod_hooks.hpp"

namespace oa4::sim::city {
namespace {

using detail::rr;

constexpr std::array<std::uint8_t, 26> kDisabled{0x0C, 0x1E, 0x23, 0x24, 0x25, 0x2F, 0x34, 0x35, 0x3B,
                                                 0x4A, 0x4B, 0x4E, 0x56, 0x65, 0x68, 0x6B, 0x6C, 0x6D,
                                                 0x6E, 0x6F, 0x70, 0x76, 0x7B, 0x7E, 0x81, 0x82};

// The event flag an id sets (6.3); 0 = none.
std::uint32_t flag_of(unsigned n) noexcept {
    switch (n) {
        case 0x0B:
            return 0x253D;
        case 0x0D:
            return 0x253E;
        case 0x22:
            return 0x2540;
        case 0x20:
            return 0x253F;
        case 0x19:
        case 0x21:
            return 0x2556;
        case 0x2B:
            return 0x2557;
        case 0x13:
        case 0x72:
            return 0x2558;
        case 0x12:
        case 0x71:
            return 0x2559;
        case 0x28:
            return 0x2544;
        case 0x33:
            return 0x2545;
        case 0x3D:
            return 0x2546;
        case 0x41:
            return 0x2547;
        case 0x42:
            return 0x2548;
        case 0x43:
            return 0x2549;
        case 0x44:
            return 0x254A;
        case 0x48:
            return 0x254B;
        case 0x4C:
            return 0x254C;
        case 0x57:
            return 0x254D;
        case 0x59:
            return 0x254E;
        case 0x5A:
            return 0x254F;
        case 0x5B:
            return 0x2550;
        case 0x5C:
            return 0x2551;
        case 0x5D:
            return 0x2552;
        case 0x5E:
            return 0x2553;
        case 0x5F:
            return 0x2554;
        case 0x60:
            return 0x2555;
        default:
            return 0;
    }
}

// 4d31:04c8 clears the flag of these ids only (verified: oracle, every id): the message-portrait flags 0x2556..0x2559
// (0x12, 0x13, 0x19, 0x21, 0x2B, 0x71, 0x72), 0x2546 (0x3D) and 0x2547 (0x41) stay set until the next load.
bool clears_flag_at_end(unsigned n) noexcept {
    switch (n) {
        case 0x0B:
        case 0x0D:
        case 0x20:
        case 0x22:
        case 0x28:
        case 0x33:
        case 0x42:
        case 0x43:
        case 0x44:
        case 0x48:
        case 0x4C:
        case 0x57:
        case 0x59:
        case 0x5A:
        case 0x5B:
        case 0x5C:
        case 0x5D:
        case 0x5E:
        case 0x5F:
        case 0x60:
            return true;
        default:
            return false;
    }
}

// Follow-up news an id schedules (6.3 "sched m"); 0 = none.
unsigned follow_up(unsigned n) noexcept {
    switch (n) {
        case 3:
            return 0x50;
        case 4:
            return 0x51;
        case 5:
            return 0x69;
        case 7:
            return 0x7A;
        case 0x0E:
            return 0x10;
        case 0x0F:
            return 0x19;
        case 0x10:
            return 0x16;
        case 0x11:
            return 0x20;
        case 0x14:
            return 0x1C;
        case 0x1B:
            return 0x11;
        case 0x1C:
            return 0x13;
        case 0x1D:
            return 0x0F;
        case 0x20:
            return 0x12;
        case 0x2C:
            return 0x48;
        case 0x43:
            return 0x5B;
        case 0x50:
            return 0x78;
        case 0x51:
            return 0x2E;
        case 0x57:
            return 0x5C;
        case 0x5B:
            return 0x46;
        case 0x5C:
            return 0x54;
        case 0x63:
            return 0x7C;
        case 0x69:
            return 0x6A;
        case 0x7C:
            return 0x7D;
        default:
            return 0;
    }
}

// Plain 32-bit cash change of an event (6.3).
std::int32_t cash_of(unsigned n) noexcept {
    switch (n) {
        case 1:
        case 3:
        case 4:
        case 0x29:
            return -500'000;
        case 2:
            return -1'000'000;
        case 5:
            return -375'000;
        case 0x28:
            return -25'000;
        case 0x48:
            return -250'000;
        case 0x63:
            return 2'500;
        case 0x64:
            return 12'500;
        case 0x78:
            return -125'000;
        case 0x4F:
        case 0x7A:
            return -50'000;
        default:
            return 0;
    }
}

void phase_op(GameState& s, unsigned op) {
    int p = s.economy_phase;
    switch (op & 7U) {
        case 1:
            p = 0;
            break;
        case 2:
            p = 5;
            break;
        case 3:
            p -= 2;
            break;
        case 4:
            p += 2;
            break;
        case 5:
            p -= 1;
            break;
        case 6:
            p += 1;
            break;
        default:
            return;
    }
    s.economy_phase = static_cast<std::uint8_t>(std::clamp(p, 0, 5));
}

// A-IV price op (4d31:0004) with the current phase; ((P k) mod 65,536) / d (quirk), or with `wide`
// (fix.news.price_op_overflow) P k / d from the 32-bit product, capped at 65,535.
void price_op(GameState& s, unsigned op, bool wide) {
    if (op == 0) {
        return;
    }
    const unsigned ph = s.economy_phase;
    std::uint32_t k = 0;
    std::uint32_t d = 1;
    if (op == 0x20) {
        k = ph < 2 ? 4 : (ph < 4 ? 47 : 24);
        d = ph < 2 ? 5 : (ph < 4 ? 50 : 25);
    } else {
        k = ph < 2 ? 21 : (ph < 4 ? 6 : 7);
        d = ph < 2 ? 20 : 5;
    }
    if (wide) {
        s.share_price[0] = static_cast<std::uint16_t>(std::min<std::uint32_t>(s.share_price[0] * k / d, 0xFFFFU));
    } else {
        s.share_price[0] = static_cast<std::uint16_t>(((s.share_price[0] * k) & 0xFFFFU) / d);
    }
}

void add_price(GameState& s, unsigned company, int delta) {
    s.share_price[company] = static_cast<std::uint16_t>(s.share_price[company] + delta);
}

// Sector booms 0x85..0x95 (6.3): the companies whose price `+0` rises by 200, terminated by 0xFF.
constexpr std::array<std::array<std::uint8_t, 7>, 17> kBooms{{
    {1, 12, 22, 29, 32, 0xFF},      // 0x85
    {4, 18, 19, 26, 33, 0xFF},      // 0x86
    {8, 10, 28, 35, 0xFF},          // 0x87
    {24, 29, 0xFF},                 // 0x88
    {8, 10, 13, 24, 28, 35, 0xFF},  // 0x89
    {8, 27, 32, 35, 0xFF},          // 0x8A
    {12, 32, 0xFF},                 // 0x8B
    {30, 34, 0xFF},                 // 0x8C
    {3, 31, 34, 0xFF},              // 0x8D
    {11, 14, 17, 21, 24, 0xFF},     // 0x8E
    {7, 9, 27, 0xFF},               // 0x8F
    {5, 23, 0xFF},                  // 0x90
    {8, 14, 16, 20, 22, 35, 0xFF},  // 0x91
    {14, 35, 0xFF},                 // 0x92
    {15, 16, 20, 0xFF},             // 0x93
    {2, 3, 21, 31, 0xFF},           // 0x94
    {6, 15, 16, 20, 30, 0xFF},      // 0x95
}};

// 4d31:045e while an effect runs: events 7 and 10 divide the day-history train income entry of age 0 by 5 thirty
// times (signed 32-bit), which leaves 0. At Monday 0:00 that entry is the finished Sunday (the day roll comes later in
// the tick), so only the day graph changes: no cash, month or year figure.
void effect_running(GameState& s, unsigned n) {
    if (n == 7 || n == 10) {
        std::int32_t& v = s.income[static_cast<std::size_t>(Category::trains)][0][0];
        for (int k = 0; k < 30; ++k) {
            v /= 5;
        }
    }
}

void effect(City& c, GameState& s, unsigned n) {
    News& nw = c.state.news;
    if (const std::uint32_t f = flag_of(n); f != 0) {
        detail::set_flag(c, s, f, true);
    }
    if (const std::int32_t v = cash_of(n); v != 0) {
        s.cash = economy::cash_plain(s, v);  // plain add, no saturation (saturating in endless play)
    }
    if (const unsigned m = follow_up(n); m != 0 && nw.ci(m) == 0) {
        nw.ci(m) = static_cast<std::uint8_t>(nw.a(m) & 0x1FU);
    }
    switch (n) {
        case 7:
        case 10:
            effect_running(s, n);  // news_event itself calls 4d31:045e once: today's train income so far is cleared
            break;
        case 0x17:
            if (c.net->rules.tweak.no_takeover) {  // #58: the news shows, the game goes on
                OA4_LOG_INFO("city", "news 0x17 with tweak.no_takeover: no game-over bit");
                break;
            }
            // Takeover: the ending sets the game-over bit; check_game_end ends the game.
            s.year_overflow = true;
            s.takeover = true;
            OA4_LOG_INFO("city", "news 0x17: hostile takeover, game over");
            break;
        case 0x27:
            nw.june_year = static_cast<std::uint16_t>(s.year + 1);
            break;
        case 0x29:
            price_op(s, 0x20, c.net->rules.fix.price_op_overflow);
            break;
        case 0x30:
            for (const unsigned i : {9U, 23U, 27U}) {
                add_price(s, i, 500);
            }
            break;
        case 0x38:
            s.share_price[0] = 2000;
            s.economy_phase = 1;
            break;
        case 0x3F:
            for (unsigned i = 0; i < kCompanyCount; ++i) {
                add_price(s, i, 100);
            }
            break;
        case 0x40: {
            // The 82 words DS:0x0F02..0x0FA5 each += word / 10 (signed 16-bit): 81 construction prices, and the 82nd
            // word is the scenario number DS:0x0FA4 (quirk: 1..9 stay, 10 becomes 11).
            const auto raise = [](std::int16_t w) { return static_cast<std::int16_t>(w + w / 10); };
            for (std::size_t i = 0; i + 1 < c.state.building_prices.size(); ++i) {
                c.state.building_prices[i] = raise(c.state.building_prices[i]);
            }
            if (!c.net->rules.fix.keep_scenario) {
                c.state.scenario = static_cast<std::uint16_t>(raise(static_cast<std::int16_t>(c.state.scenario)));
                c.state.building_prices.back() = static_cast<std::int16_t>(c.state.scenario);
            }
            break;
        }
        case 0x49:
            s.share_price[23] = 30;
            s.share_price[27] = 60;
            s.share_price[9] = 20;
            break;
        default:
            if (n >= 0x85 && n <= 0x95) {
                for (const std::uint8_t i : kBooms[n - 0x85]) {
                    if (i == 0xFF) {
                        break;
                    }
                    add_price(s, i, 200);
                }
            }
            break;
    }
}

// 4d31:04c8: the effect ends.
void effect_end(City& c, GameState& s, unsigned n) {
    News& nw = c.state.news;
    if (const std::uint32_t f = flag_of(n); f != 0 && clears_flag_at_end(n)) {
        detail::set_flag(c, s, f, false);
    }
    // The CJ mark stays while n occurs in the pool: the original compares n with the 63 raw bytes DS:0x5420..0x545E
    // (masks, event ids and cooldown bytes of records 0..20 alike, quirk); the pool cooldown clears it later (6.4).
    bool in_pool = false;
    for (std::uint32_t ds = kDsNewsBegin; ds < kDsNewsBegin + 63U; ++ds) {
        in_pool = in_pool || nw.at(ds) == n;
    }
    if (!in_pool && (nw.a(n) & 0x40U) == 0) {
        nw.cj(n) = static_cast<std::uint8_t>(nw.cj(n) & 0x7FU);
    }
}

bool prerequisite(const City& c, unsigned ev) {
    if (ev == 0x04) {
        return c.state.stats.airport != 0;
    }
    int cat = -1;
    switch (ev) {
        case 0x57:
            cat = 1;
            break;
        case 0x2C:
        case 0x44:
            cat = 2;
            break;
        case 0x43:
        case 0x5A:
            cat = 3;
            break;
        case 0x5D:
            cat = 6;
            break;
        case 0x5E:
            cat = 9;
            break;
        case 0x42:
        case 0x5F:
            cat = 10;
            break;
        case 0x52:
            cat = 11;
            break;
        case 0x67:
            cat = 13;
            break;
        case 0x66:
            cat = 14;
            break;
        default:
            return true;
    }
    return c.state.subs.count[static_cast<std::size_t>(cat)] != 0;
}

}  // namespace

std::uint32_t news_portrait_flags(const City& city) noexcept {
    const News& nw = city.state.news;
    std::uint32_t out = 0;
    for (std::uint32_t i = 0; i < 4; ++i) {
        out |= nw.flag[0x2556 - 0x253D + i] != 0 ? 1U << i : 0U;
    }
    return out;
}

bool news_disabled(unsigned n) noexcept {
    return n != 0 && std::ranges::find(kDisabled, n) != kDisabled.end();
}

unsigned news_variant(City& city, GameState& state, unsigned n) {
    const auto pick = [&](int threshold, unsigned high, unsigned low) {
        return rr(city, state, 0, 10) >= threshold ? high : low;
    };
    switch (n) {
        case 0x12:
        case 0x18:
            return pick(8, 0x12, 0x18);
        case 0x13:
        case 0x1A:
            return pick(8, 0x13, 0x1A);
        case 0x28:
        case 0x4C:
            city.state.news.june_year = 0;
            return pick(7, 0x28, 0x4C);
        case 0x29:
        case 0x2E:
            return pick(7, 0x29, 0x2E);
        case 0x30:
        case 0x49:
            return pick(7, 0x49, 0x30);
        case 0x46:
        case 0x77:
            return pick(8, 0x77, 0x46);
        case 0x4F:
        case 0x54:
            return pick(6, 0x4F, 0x54);
        case 0x78:
        case 0x79:
            return pick(8, 0x79, 0x78);
        case 0x69:
            return pick(8, 0x69, 0);
        case 0x48:
        case 0x59:
            return static_cast<std::int16_t>(city.state.subs.count[2]) >= 5 ? 0x59U : 0x48U;
        default:
            return n;
    }
}

unsigned news_event(City& city, GameState& state, unsigned n) {
    if (n == 0 || n > kNewsIds) {
        OA4_LOG_ERROR("city", "news_event: id {} outside 1..149", n);
        return 0;
    }
    if ((n == 10 || n == 0x22) && city.state.scenario == 5) {
        return 0;
    }
    if (news_disabled(n)) {
        return 0;
    }
    n = news_variant(city, state, n);
    if (n == 0) {
        return 0;
    }
    // news.fire may only cancel (0): another id would skip that news' own variant draw (RNG order).
    if (const RuleOptions& rules = city.net->rules; hooks::active(rules, HookId::news_fire)) {
        const auto filtered =
            static_cast<unsigned>(hooks::filter(rules, HookId::news_fire, static_cast<std::int32_t>(n), {n}, state));
        if (filtered == 0) {
            OA4_LOG_DEBUG("city", "news {:#04x} cancelled by news.fire", n);
            return 0;
        }
        if (filtered != n) {
            OA4_LOG_ERROR("mods",
                          "news.fire returned {} for news {}: only 0 (cancel) or the id itself are allowed; "
                          "the news fires",
                          filtered, n);
        }
    }
    News& nw = city.state.news;
    if (n != 8 && (nw.cj(n) & 0x80U) != 0) {
        return 0;  // already used
    }
    if ((nw.a(n) & 0x40U) != 0 || nw.ce_init(n) != 0) {
        nw.cj(n) = static_cast<std::uint8_t>(nw.cj(n) | 0x80U);
    }
    phase_op(state, nw.cj(n) & 7U);
    price_op(state, nw.cj(n) & 0x60U, city.net->rules.fix.price_op_overflow);
    nw.ce(n) = nw.ce_init(n);
    ++city.state.counters.news;
    // The picture show and the message come before the effect (step 4/5): b carries the portrait flags then.
    hooks::post(city.events, city.net->rules,
                {EventKind::news, static_cast<std::int32_t>(n), static_cast<std::int32_t>(news_portrait_flags(city))});
    OA4_LOG_DEBUG("city", "news {:#04x} ({}-{}-{} {}:00): phase {} A-IV price {} cash {}", n, state.year, state.month,
                  state.day, state.hour, state.economy_phase, state.share_price[0], state.cash);
    effect(city, state, n);
    return n;
}

void news_countdown(City& city, GameState& state) {
    News& nw = city.state.news;
    for (unsigned n = 1; n <= kNewsIds; ++n) {
        if (nw.ci(n) != 0) {
            --nw.ci(n);
            if (nw.ci(n) == 0) {
                (void)news_event(city, state, n);
            }
        }
        if (nw.ce(n) != 0) {
            --nw.ce(n);
            if (nw.ce(n) == 0) {
                effect_end(city, state, n);
            } else {
                effect_running(state, n);
            }
        }
    }
    for (unsigned k = 0; k < kPoolRecords; ++k) {
        const std::uint8_t b2 = nw.pool(k, 2);
        const unsigned cd = b2 & 0x3FU;
        if (cd == 0) {
            continue;
        }
        nw.pool(k, 2) = static_cast<std::uint8_t>((b2 & 0xC0U) | (cd - 1U));
        if (cd - 1U != 0) {
            continue;
        }
        const unsigned g = b2 >> 6U;
        if (g >= 1) {
            std::int8_t& counter = nw.group[g - 1];
            if (!city.net->rules.fix.group_counter_floor || counter > 0) {
                counter = static_cast<std::int8_t>(counter - 1);  // byte, wraps below 0
            }
        }
        const unsigned ev = nw.pool(k, 1);
        if (ev >= 1 && ev <= kNewsIds && (nw.a(ev) & 0x40U) == 0) {
            nw.cj(ev) = static_cast<std::uint8_t>(nw.cj(ev) & 0x7FU);
        }
    }
}

std::uint8_t news_mask(const GameState& state) noexcept {
    std::uint8_t m = state.economy_phase < 2 ? 3 : (state.economy_phase < 4 ? 5 : 9);
    switch (state.season) {
        case 0:
            m |= 0x40;
            break;
        case 1:
            m |= 0x80;
            break;
        case 2:
            m |= 0x10;
            break;
        case 3:
            m |= 0x20;
            break;
        default:
            break;
    }
    return m;
}

bool news_pick(City& city, GameState& state, unsigned group, int percent) {
    if (group < 1 || group > 3) {
        OA4_LOG_ERROR("city", "news_pick: group {} outside 1..3", group);
        return false;
    }
    News& nw = city.state.news;
    std::int8_t& counter = nw.group[group - 1];
    // Blocked without a draw: G1 while its counter is not 0 (also -1 after a reset, quirk: then until the next
    // reset), G2 above 5, G3 above 2. A blocked G1 reports "done", G2/G3 "failed" (the chain goes on).
    if (group == 1 && counter != 0) {
        return true;
    }
    if ((group == 2 && counter > 5) || (group == 3 && counter > 2)) {
        return false;
    }
    if (rr(city, state, 0, 100) > percent) {
        return false;
    }
    // The mask byte is sign-extended before the 16-bit compare: with the summer bit nothing matches (quirk a).
    const auto mask =
        city.net->rules.fix.summer_mask
            ? static_cast<std::uint16_t>(news_mask(state))
            : static_cast<std::uint16_t>(static_cast<std::int16_t>(static_cast<std::int8_t>(news_mask(state))));
    std::vector<unsigned> list;
    for (unsigned k = 0; k < kPoolRecords; ++k) {
        const unsigned ev = nw.pool(k, 1);
        if (ev < 1 || ev > kNewsIds || (nw.cj(ev) & 0x80U) != 0 ||
            static_cast<unsigned>(nw.pool(k, 2) >> 6U) != group) {
            continue;
        }
        const std::uint16_t rec = nw.pool(k, 0);
        if ((rec & mask) != mask || !prerequisite(city, ev)) {
            continue;
        }
        list.push_back(k);
    }
    const auto c = static_cast<int>(list.size());
    if (c == 0) {
        return false;
    }
    counter = static_cast<std::int8_t>(counter + 1);
    // Candidates sit in ascending pool order from list[0], then a 0 terminator: k = rr(1, c) never picks the first
    // candidate, and one candidate picks the terminator, pool record 0 (quirk b).
    list.push_back(0);
    int k = 0;
    if (city.net->rules.fix.pick_any_candidate) {
        k = c < 2 ? 0 : rr(city, state, 0, c);  // any of list[0..c-1]
    } else {
        k = c < 2 ? 1 : rr(city, state, 1, c);
    }
    // rr(1, c) is 1 - 32768 mod (c - 1) <= 0 when its 16-bit sum is -32768 (rng.md "Out-of-range results"). The
    // list is the byte array DS:0x57C8, so k < 0 reads the bytes before it: the CE countdowns 0x578C..0x57C7, i.e. a
    // pool record 0..52 (CE starts at most at 52). fix.news.pick_any_candidate keeps the pick inside the list.
    unsigned idx = 0;
    if (k < 0 && !city.net->rules.fix.pick_any_candidate) {
        idx = nw.at(static_cast<std::uint32_t>(static_cast<int>(kDsNewsList) + k));
        OA4_LOG_DEBUG("city", "random news: pick index {} reads DS:{:#06x} = pool record {}", k,
                      static_cast<int>(kDsNewsList) + k, idx);
    } else {
        idx = list[static_cast<std::size_t>(std::clamp(k, 0, c))];
    }
    const std::uint8_t b2 = nw.pool(idx, 2);
    const auto cooldown = static_cast<std::uint8_t>(city.net->rules.params.news_cooldown[group - 1]);
    nw.pool(idx, 2) = city.net->rules.fix.cooldown_replace
                          ? static_cast<std::uint8_t>((b2 & 0xC0U) | cooldown)
                          : static_cast<std::uint8_t>(b2 | cooldown);  // ORed (quirk d)
    OA4_LOG_DEBUG("city", "random news: group {} candidates {} -> pool record {} (event {:#04x})", group, c, idx,
                  nw.pool(idx, 1));
    (void)news_event(city, state, nw.pool(idx, 1));
    return true;
}

void news_random(City& city, GameState& state) {
    if (state.cash <= 100'000'000) {
        (void)news_pick(city, state, 1, 30);
    } else if (state.cash <= 1'000'000'000) {
        (void)(news_pick(city, state, 3, 2) || news_pick(city, state, 2, 5) || news_pick(city, state, 3, 30));
    } else {
        (void)(news_pick(city, state, 3, 5) || news_pick(city, state, 2, 10) || news_pick(city, state, 1, 30));
    }
    if (state.economy_phase > 3) {
        state.flag_loan_surcharge = false;
        if (state.cash > 100'000'000 && city.state.subs.count[9] == 0) {
            (void)news_event(city, state, 0x47);
        }
    }
}

void news_hourly(City& city, GameState& state) {
    if (state.hour != 8) {
        return;
    }
    // 1177:19b1: the secretary's greeting follows the news whether it fired or not (403b:04d6, ui.md 3.4); the
    // portrait flags are read after the news effect, when show_message runs.
    const auto greeting = [&](std::int32_t dialog) {
        city.events.push_back(
            {EventKind::holiday_greeting, dialog, static_cast<std::int32_t>(news_portrait_flags(city))});
        OA4_LOG_INFO("city", "{} greeting ({}-{}-{} 8:00)", dialog == 2 ? "Christmas" : "New Year", state.year,
                     state.month, state.day);
    };
    if (state.month == 12 && state.day == 25) {
        (void)news_event(city, state, 0x37);
        greeting(2);
    }
    // 1177:1a25: weekday word DS:0x0FB6 == 1, the first Tuesday of October (0 = Monday), not the first Monday.
    if (state.month == 10 && state.weekday == 1 && state.day <= 7 && detail::flag(city, state, 0x2546)) {
        (void)news_event(city, state, 0x63);
    }
    if (state.month == 1 && state.day == 1) {
        city.state.news.group.fill(0);  // 1177:1a8f clears the group counters before the news
        (void)news_event(city, state, 0x73);
        greeting(3);
    }
}

void news_new_month(City& city, GameState& state) {
    switch (state.month) {
        case 6:
            if (detail::flag(city, state, 0x2546)) {
                (void)news_event(city, state, 0x64);
            }
            if (state.year == city.state.news.june_year) {
                (void)news_event(city, state, 0x28);
            }
            break;
        case 7:
            city.state.news.group.fill(0);
            break;
        case 10:
            (void)news_event(city, state, 0x58);
            break;
        case 12:
            (void)news_event(city, state, 6);
            break;
        default:
            break;
    }
}

void news_reset(City& city, GameState& state) {
    News& nw = city.state.news;
    for (unsigned n = 1; n <= kNewsIds; ++n) {
        nw.ce(n) = 0;
        nw.ci(n) = 0;
        nw.cj(n) = static_cast<std::uint8_t>(nw.cj(n) & 0x7FU);
    }
    for (unsigned k = 0; k < kPoolRecords; ++k) {
        nw.pool(k, 2) = static_cast<std::uint8_t>(nw.pool(k, 2) & 0xC0U);
    }
    nw.group.fill(0);
    nw.flag.fill(0);
    nw.june_year = 0;
    state.flag_bank_closed = false;
    state.flag_loan_surcharge = false;
    state.economy_phase = 1;
    state.share_price[0] = 500;
}

}  // namespace oa4::sim::city
