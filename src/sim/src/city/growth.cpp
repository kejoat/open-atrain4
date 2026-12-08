#include "oa4/sim/city/growth.hpp"

#include <algorithm>
#include <optional>

#include "../transport/build_detail.hpp"
#include "detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/land.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/mod_hooks.hpp"
#include "oa4/sim/transport/construction.hpp"

namespace oa4::sim::city {
namespace {

using detail::rr;
using transport::kMapSize;
using transport::kNoSprite;
using transport::MapLayers;

constexpr std::uint8_t kPassage = 0x30;  // underground shopping passage (track sprite, guess)
constexpr std::uint8_t kSoil = 0x36;
constexpr std::uint8_t kFallow = 0xB3;
constexpr std::uint8_t kHouses = 0xBD;
constexpr std::uint8_t kBigBuilding = 0xBC;
constexpr std::uint8_t kTargetAny = 0xFF;  // take mode: piles on 0x01 and 0x0B cells (target 0xFFFF)

struct Candidate {
    int x = 0;
    int y = 0;
};

bool is_business(std::uint8_t s) noexcept {
    return (s >= 0xE8 && s <= 0xED) || (s >= 0xF0 && s <= 0xF5) || (s >= 0xF8 && s <= 0xFA);
}

bool is_tower(int s) noexcept {
    return s >= 0x98 && s <= 0xA1;
}

// Candidate cell of try i with window d (1.3): 1 draw if x is off the map, 2 if y is, else 4.
std::optional<Candidate> candidate(City& c, GameState& s, int x0, int y0, int d) {
    int x = x0 - 100 + rr(c, s, 95 - d, 105 + d);
    if (x < 0 || x > 127) {
        return std::nullopt;
    }
    int y = y0 - 100 + rr(c, s, 90 - 2 * d, 110 + 2 * d);
    if (y < 0 || y > 127) {
        return std::nullopt;
    }
    y += rr(c, s, 8, 12) - 10;  // jitter: no new range check (quirk 2)
    x += rr(c, s, 8, 12) - 10;
    if (c.net->rules.fix.jitter_range_check && !MapLayers::inside(x, y)) {
        return std::nullopt;
    }
    if (reserved(c, x, y)) {
        return std::nullopt;  // a reserved site (3.8.5i): the town leaves it alone (own land is not built on anyway)
    }
    return Candidate{.x = x, .y = y};
}

// Loop A (underground sites): passages under the station.
void loop_passage(City& c, GameState& s, int x0, int y0, int lv, int& e) {
    MapLayers& map = c.net->map;
    for (int i = 0; i <= 30; ++i) {
        const auto cand = candidate(c, s, x0, y0, i / 10);
        if (!cand) {
            continue;
        }
        const int x = cand->x;
        const int y = cand->y;
        std::uint8_t t = detail::track_at(map, x, y, lv);
        if (t != kNoSprite && t != kPassage) {
            continue;
        }
        std::uint8_t sp = detail::sprite_at(map, x, y, lv);
        const int a = e >= c.net->rules.params.growth_step_cost ? detail::landclass_at(map, x, y) : 0;
        if (sp >= 0x30 && sp <= 0x32) {
            (void)detail::set_sprite(map, x, y, lv, kSoil);
            (void)detail::set_track(map, x, y, lv, kPassage);
            sp = kSoil;
            t = kPassage;
        }
        int new_track = -1;
        if (e == 0 && t == kPassage) {
            new_track = kNoSprite;
            ++c.state.counters.passages_filled;
        } else if (e > 0 && a > 0 && sp == kSoil && t == kNoSprite) {
            new_track = kPassage;
            e -= c.net->rules.params.growth_step_cost;
            ++c.state.counters.passages;
        }
        if (new_track >= 0) {
            (void)detail::set_track(map, x, y, lv, static_cast<std::uint8_t>(new_track));
            OA4_LOG_DEBUG("city", "growth: passage at ({}, {}) L{} -> track {:#04x} (budget {})", x, y, lv, new_track,
                          e);
            return;
        }
    }
}

// Loops B (underground site, 21 tries, no clearance) and C (surface site, 61 tries, clearance test).
void loop_buildings(City& c, GameState& s, int x0, int y0, int& e, int tries, bool clearance) {
    MapLayers& map = c.net->map;
    for (int i = 0; i < tries; ++i) {
        const int d = i / 7;
        const auto cand = candidate(c, s, x0, y0, d);
        if (!cand) {
            continue;
        }
        const int x = cand->x;
        const int y = cand->y;
        const int l = detail::ground_level(map, x, y);
        if (!detail::flat(map, x, y) || detail::track_at(map, x, y, l) != kNoSprite) {
            continue;
        }
        const std::uint8_t sp = detail::sprite_at(map, x, y, l);
        const int a = e >= c.net->rules.params.growth_step_cost ? detail::landclass_at(map, x, y) : 0;

        if (e == 0) {  // decline
            if (sp == 0) {
                (void)detail::set_sprite(map, x, y, l, kFallow);
                ++c.state.counters.declines;
            } else if (sp == kBigBuilding || sp == kHouses) {
                (void)detail::set_sprite(map, x, y, l, 0);
                ++c.state.counters.declines;
            }
            if (is_business(sp)) {
                continue;  // the category lookup of the original never changes the outcome (quirk 3)
            }
            if (is_tower(sp)) {
                tower_remove(c, x, y, l);
            }
            return;
        }

        if (clearance) {
            for (int v = l; v <= 15; ++v) {
                if (growth_cell_free(c, x, y, v, v < 12 ? 1U : 0U) == 0) {
                    OA4_LOG_TRACE("city", "growth: ({}, {}) not free at level {}", x, y, v);
                    return;
                }
            }
        }
        int step = 0;
        switch (sp) {
            case 0:
                step = 1;
                break;
            case kFallow:
                step = 0;
                break;
            case kHouses:
                step = 2;
                break;
            case kBigBuilding:
                step = 3;
                break;
            default:
                return;
        }
        const int n = e / c.net->rules.params.growth_step_cost - d / 5 + a + step;
        int nw = choose_type(c, s, n);
        if (nw == -1 || nw == sp) {
            return;
        }
        if (sp != kBigBuilding) {
            const bool match = (sp == kFallow && (nw == 0 || nw == kHouses || nw == kBigBuilding)) ||
                               (sp == 0 && (nw == kHouses || nw == kBigBuilding)) ||
                               (sp == kHouses && nw == kBigBuilding);
            if (match) {
                if (material_check(c, x, y, l, nw) != 0) {
                    ++c.state.counters.material_failures;
                    continue;
                }
                (void)detail::set_sprite(map, x, y, l, static_cast<std::uint8_t>(nw));
                e -= c.net->rules.params.growth_step_cost;
                ++c.state.counters.growth_steps;
                hooks::emit(c.net->rules, HookId::city_grew, {x, y, l, nw});
                OA4_LOG_DEBUG("city", "growth: ({}, {}) L{} {:#04x} -> {:#04x} (budget {})", x, y, l, sp, nw, e);
            }
            return;
        }
        if (is_tower(nw)) {
            if (material_check(c, x, y, l, nw) != 0) {
                ++c.state.counters.material_failures;
                continue;
            }
            tower_start(c, s, x, y, l, a);
            e -= c.net->rules.params.growth_step_cost;
            return;
        }
        if (nw == 0xFE || nw == 0xFF) {
            static constexpr std::array<int, 5> kBase{0xE8, 0xEB, 0xF0, 0xF3, 0xF8};  // 0xF8 unreachable (quirk 4)
            // r = 4 (base 0xF8) and the variant +2 are never drawn (quirk 4). The original switches on r with 0xF8 as
            // the default case; only fix.city.all_building_types draws ranges whose -32768 edge (rng.md) leaves them
            // (rr(0, 5) = -3, rr(0, 3) = -2): those take the default case and variant 0.
            const bool all = c.net->rules.fix.all_building_types;
            const int r = rr(c, s, 0, all ? 5 : 4);
            const int variant = rr(c, s, 0, all ? 3 : 2);
            nw = kBase[static_cast<std::size_t>(r >= 0 && r <= 3 ? r : 4)] + std::max(variant, 0);
            if (material_check(c, x, y, l, nw) != 0) {
                ++c.state.counters.material_failures;
                continue;
            }
            (void)detail::set_sprite(map, x, y, l, static_cast<std::uint8_t>(nw));
            e -= c.net->rules.params.growth_step_cost;
            ++c.state.counters.business;
            hooks::emit(c.net->rules, HookId::city_grew, {x, y, l, nw});
            OA4_LOG_DEBUG("city", "growth: business building {:#04x} at ({}, {}) L{} (budget {})", nw, x, y, l, e);
        }
        return;
    }
}

std::array<std::uint8_t, 256> weights_of(const CityTables& t) {
    std::array<std::uint8_t, 256> w{};
    for (unsigned v = 0; v < 256; ++v) {
        w[v] = t.block_weight(static_cast<std::uint8_t>(v));
    }
    return w;
}

void store_block(transport::CityInputs& in, int b, const std::array<unsigned, 6>& c) {
    const auto ub = static_cast<std::size_t>(b);
    in.a[ub] = static_cast<std::uint8_t>((c[1] << 4U) | c[0]);
    in.b[ub] = static_cast<std::uint8_t>((c[3] << 4U) | c[2]);
    in.c[ub] = static_cast<std::uint8_t>((c[5] << 4U) | c[4]);
}

std::array<unsigned, 6> nibbles(const transport::CityInputs& in, std::size_t b) {
    const auto hi = [](std::uint8_t v) { return static_cast<unsigned>(v >> 4U); };
    return {in.a[b] & 15U, hi(in.a[b]), in.b[b] & 15U, hi(in.b[b]), in.c[b] & 15U, hi(in.c[b])};
}

}  // namespace

int growth_cell_free(const City& city, int x, int y, int level, unsigned flags) {
    const int view = city.net->rules.fix.growth_view_independent ? 3 : city.view_level;
    if (MapLayers::inside(x, y)) {
        return transport::cell_free(*city.net, x, y, level, 1, 1, flags, view);
    }
    // A jittered candidate off the map (1.3): cell_free has no range check, so the same tests run on the aliased
    // reads (1.12); the corner heights are clamped like every corner read.
    const MapLayers& map = city.net->map;
    const std::uint8_t sprite = detail::sprite_at(map, x, y, level);
    const std::uint8_t track = detail::track_at(map, x, y, level);
    if (map.max_corner(x, y) > 4 * level && sprite != kSoil && sprite != 0 && sprite != 1) {
        return 0;
    }
    if ((view < 3 && sprite == kNoSprite) || (level > 2 && sprite == kSoil)) {
        return 0;
    }
    const int cls = transport::detail::buildable_class((flags & 2U) != 0 ? track : sprite);
    if (cls == 0) {
        return 0;
    }
    if (cls == 5) {
        const int g = detail::ground_level(map, x, y);
        const std::uint8_t below = detail::sprite_at(map, x, y, g);
        const int storeys = (ma_read(city, x, y) >> 4U) & 7;
        if (g < level && ((flags & 0x100U) != 0 || (below >= 0x96 && below <= 0xA7 && level <= g + 1 + storeys))) {
            return 0;
        }
    }
    if (((flags & 1U) != 0 && track != kNoSprite) || ((flags & 4U) != 0 && track == kNoSprite)) {
        return 0;
    }
    OA4_LOG_TRACE("city", "growth cell_free: off-map cell ({}, {}) level {} read through the aliased layers", x, y,
                  level);
    return 1 + price_class(city, x, y);
}

void town_growth_tick(City& city, GameState& state) {
    int g = city.state.growth_index + 1;
    // Index 100 is an idle slot (quirk 1); fix.city.growth_period wraps after 99.
    if (g < 0 || g > (city.net->rules.fix.growth_period ? 99 : 100)) {
        g = 0;
    }
    city.state.growth_index = static_cast<std::int16_t>(g);
    if (g < 100) {
        town_growth_site(city, state, g);
    }
}

void town_growth_site(City& city, GameState& state, int k) {
    if (k < 0 || k >= static_cast<int>(kGrowthSites)) {
        OA4_LOG_ERROR("city", "town_growth_site: site {} outside 0..99", k);
        return;
    }
    transport::StopTable& tab = k < 60 ? city.net->stations : city.net->bus_stops;
    const auto idx = static_cast<std::size_t>(k < 60 ? k : k - 60);
    if (tab.byte(idx, transport::kStopX) == 0) {
        return;
    }
    const int x0 = tab.byte(idx, transport::kStopX);
    const int y0 = tab.byte(idx, transport::kStopY);
    const int lv = tab.byte(idx, transport::kStopLevel);
    int e = std::clamp(static_cast<int>(tab.stat(idx, transport::kStatGrowth)) - 1, 0,
                       city.net->rules.params.growth_budget_max);
    tab.set_stat(idx, transport::kStatGrowth, static_cast<std::uint16_t>(e));
    if (e > 0 && e < 100) {
        return;
    }
    OA4_LOG_SCOPE("town_growth_site", "site={} cell=({}, {}) level={} budget={}", k, x0, y0, lv, e);
    ++city.state.counters.sites;
    if (lv < 3) {
        loop_passage(city, state, x0, y0, lv, e);
        loop_buildings(city, state, x0, y0, e, 21, false);
    } else {
        loop_buildings(city, state, x0, y0, e, 61, true);
    }
    tab.set_stat(idx, transport::kStatGrowth, static_cast<std::uint16_t>(std::max(e, 0)));
}

int choose_type(City& city, GameState& state, int n) {
    n = std::clamp(n, 0, 7);
    for (int round = 0; round < 10; ++round) {
        const int j = rr(city, state, 0, city.net->rules.fix.all_building_types ? 8 : 7);  // entry 7 (quirk 4)
        const int r = rr(city, state, 0, 99);
        // rr(0, 7) is -1 when its 16-bit sum is -32768 (rng.md; T near 32,768 with the nominal clock). The original
        // indexes with it unchecked: P[n][-1] is the byte before row n (row n - 1 entry 7, for n = 0 T[7] = 0xFF) and
        // T[-1] is DS:0x398F, the high byte of the growth index word DS:0x398E (verified: Wien lock-step, 2-06-24).
        const int jj = std::clamp(j, -1, 7);
        const int prob = city.tables.i8(static_cast<std::uint32_t>(static_cast<int>(kDsGrowthProb) + 8 * n + jj));
        if (r / 10 < prob) {
            return jj >= 0 ? city.tables.growth_type(static_cast<unsigned>(jj))
                           : static_cast<int>(static_cast<std::uint16_t>(city.state.growth_index) >> 8U);
        }
    }
    return -1;
}

int material_cost(int type) noexcept {
    if (type >= 0x98 && type <= 0x9C) {
        return 6;
    }
    if (type >= 0x9D && type <= 0xA1) {
        return 10;
    }
    if (type == 0xBD) {
        return 1;
    }
    if (type == 0xBC || (type >= 0xE8 && type <= 0xED)) {
        return 3;
    }
    if ((type >= 0xF0 && type <= 0xF5) || (type >= 0xF8 && type <= 0xFA)) {
        return 4;
    }
    return 0;
}

int material_check(City& city, int x, int y, int level, int type) {
    // Dry run for one unit only, then the full cost (the result of the second call is ignored, quirk 5).
    const int dry = city.net->rules.fix.material_check ? std::max(material_cost(type), 1) : 1;
    if (detail::material_ring(city, x, y, level, -dry, true, city.net->rules.params.material_radius, kTargetAny) > 0) {
        return -1;
    }
    (void)detail::material_ring(city, x, y, level, material_cost(type), true, city.net->rules.params.material_radius,
                                kTargetAny);
    return 0;
}

void tower_start(City& city, GameState& state, int x, int y, int level, int landclass) {
    MapLayers& map = city.net->map;
    const int k = rr(city, state, 0, 8);
    const int f = city.tables.tower_flag(static_cast<unsigned>(std::clamp(k, 0, 7)));
    const int h = rr(city, state, 0, f + landclass - 4);
    if (h < 0) {
        // The -32768 edge of the draw (rng.md): the original's clearance loop does not run, and its result word
        // [BP-8] is never written. It then holds the low word of the dword 0 that material_check (1bba:22fa) pushed
        // last for material_ring at the same stack address, so the test "free" fails and nothing is built; the
        // caller still pays the step.
        OA4_LOG_DEBUG("city", "tower_start: ({}, {}) L{} height draw {} < 0, nothing built", x, y, level, h);
        return;
    }
    for (int v = level; v <= level + h; ++v) {
        if (growth_cell_free(city, x, y, v, 1) == 0) {
            OA4_LOG_TRACE("city", "tower_start: ({}, {}) level {} not free (height {})", x, y, v, h);
            return;
        }
    }
    ma_write(city, x, y, static_cast<std::uint8_t>(0x80U | (static_cast<unsigned>(h) << 4U)));
    (void)detail::set_sprite(map, x, y, level, static_cast<std::uint8_t>(0x98 + k));
    ++city.state.counters.towers_started;
    hooks::emit(city.net->rules, HookId::city_grew, {x, y, level, 0x98 + k});
    OA4_LOG_DEBUG("city", "tower_start: ({}, {}) L{} sprite {:#04x} target {} storeys", x, y, level, 0x98 + k, h);
}

void tower_remove(City& city, int x, int y, int level) {
    MapLayers& map = city.net->map;
    if ((ma_read(city, x, y) & 0x08U) != 0) {
        return;  // protected (subsidiary or player building)
    }
    ma_write(city, x, y, 0);  // off the map: no range check, the byte lands next to MA (1.12)
    (void)detail::set_sprite(map, x, y, level, 0);
    ++city.state.counters.towers_removed;
    OA4_LOG_DEBUG("city", "tower_remove: ({}, {}) L{}", x, y, level);
}

transport::Cell scan_cell(unsigned index) noexcept {
    const int q = static_cast<int>(index / 128);
    const int r = static_cast<int>(index % 128);
    return {.x = ((r - q) & 127) ^ 0x14, .y = ((r - 2 * q) & 127) ^ 0x28};
}

void tower_storeys_hourly(City& city) {
    MapLayers& map = city.net->map;
    unsigned p = city.state.scan_index + 50U;
    if (p >= 16384) {
        p = 0;
    }
    city.state.scan_index = static_cast<std::uint16_t>(p);
    for (unsigned i = p; i < p + 50 && i < 16384; ++i) {
        const transport::Cell cell = scan_cell(i);
        const int l = detail::ground_level(map, cell.x, cell.y);
        const std::uint8_t sp = map.cell_sprite(cell.x, cell.y, l);
        if (sp < 0x96 || sp > 0xA7) {
            continue;
        }
        std::uint8_t& a = map.ma[MapLayers::index(cell.x, cell.y)];
        const unsigned built = a & 7U;
        const unsigned target = (a >> 4U) & 7U;
        if (built >= target) {
            continue;
        }
        if (detail::material_ring(city, cell.x, cell.y, l, -city.net->rules.params.tower_storey_units, true,
                                  city.net->rules.params.tower_storey_radius, kTargetAny) != 0) {
            continue;
        }
        (void)detail::material_ring(city, cell.x, cell.y, l, city.net->rules.params.tower_storey_units, true,
                                    city.net->rules.params.tower_storey_radius, kTargetAny);
        a = static_cast<std::uint8_t>((a & 0x88U) | (target << 4U) | (built + 1U));
        ++city.state.counters.storeys;
        OA4_LOG_DEBUG("city", "tower storey: ({}, {}) {} of {}", cell.x, cell.y, built + 1, target);
    }
}

void stage_odd_hour(City& city) {
    MapLayers& map = city.net->map;
    unsigned idx = city.state.stage_index + 1U;
    if (idx >= 16384) {
        idx = 0;
    }
    city.state.stage_index = static_cast<std::uint16_t>(idx);
    const transport::Cell cell = scan_cell(idx);
    if (map.cell_sprite(cell.x, cell.y, detail::ground_level(map, cell.x, cell.y)) != 0xB8) {
        return;
    }
    std::uint16_t& mr = map.mr[MapLayers::index(cell.x, cell.y)];
    const unsigned stage = mr >> 14U;
    if (stage < 3) {
        mr = static_cast<std::uint16_t>((mr & 0x3FFFU) | ((stage + 1U) << 14U));
        ++city.state.counters.stage_ups;
    }
}

void factory_production(City& city, GameState& state) {
    const Subsidiaries& subs = city.state.subs;
    if (subs.count[0] == 0) {
        return;
    }
    unsigned phase = city.state.factory_phase + 1U;
    if (phase > 15) {
        phase = 0;
    }
    city.state.factory_phase = static_cast<std::uint16_t>(phase);
    MapLayers& map = city.net->map;
    const transport::Tables& tt = city.net->tables;
    // The editions' own amounts (#274): fees 2 / 25 in DM, 1 / 16 dollars, 1 / 10 pounds; income and counter / D.
    const CurrencyRules& cur = currency_rules(city.net->rules.params.currency);
    constexpr std::uint8_t kYard =
        0x0B;  // factories set the deposit flag 5c31:DE8C = 1: piles go onto 0x0B cells (1.8)
    for (unsigned i = 0; i < 32; ++i) {
        const unsigned j = 16 * i + phase;
        if (j >= subs.count[0]) {
            continue;
        }
        const int fx = subs.x[j];
        const int fy = subs.y[j];
        // The factory cell's own sprite at its ground level L0 (1.8 step 1; L0, not max(L0, 3)).
        const int l = detail::ground_level(map, fx, fy);
        const std::uint8_t sp = detail::sprite_at(map, fx, fy, l);
        if (sp != 0x38 && sp != 0x3B) {
            continue;
        }
        transport::Cell c = transport::neighbour(tt, fx, fy, 3);
        c = transport::neighbour(tt, c.x, c.y, 3);
        int remaining = 4;
        remaining -= detail::material_cell(city, c.x, c.y, l, remaining, false, kYard, false);
        if (sp == 0x38) {
            if (remaining > 0) {
                c = transport::neighbour(tt, c.x, c.y, 5);
                remaining -= detail::material_cell(city, c.x, c.y, l, remaining, false, kYard, false);
            }
            economy::book_expense(state, Category::subsidiaries, cur.factory_first_fee);
        } else {
            for (const int dir : {5, 5, 7, 7}) {
                if (remaining == 0) {
                    break;
                }
                c = transport::neighbour(tt, c.x, c.y, dir);
                remaining -= detail::material_cell(city, c.x, c.y, l, remaining, false, kYard, false);
            }
            economy::book_expense(state, Category::subsidiaries, cur.factory_fee);
        }
        const int placed = 4 - remaining;
        if (placed > 0) {
            economy::book_income(state, Category::subsidiaries, 100 * placed / cur.divisor);
            city.state.subs.counter[j] = static_cast<std::uint16_t>(city.state.subs.counter[j] + placed / cur.divisor);
            city.state.counters.factory_units += static_cast<std::uint64_t>(placed);
        }
        OA4_LOG_TRACE("city", "factory {} at ({}, {}) sprite {:#04x}: placed {}", j, fx, fy, sp, placed);
    }
}

std::array<unsigned, 6> block_sums(const MapLayers& map, const std::array<std::uint8_t, 256>& weights, int b) {
    std::array<unsigned, 6> c{};
    if (b < 0 || b > 255) {
        return c;
    }
    const int bx = b % 16;
    const int by = b / 16;
    for (int y = 8 * by - 4; y <= 8 * by + 11; ++y) {
        if (y > 127) {
            break;  // a row past the map ends the scan
        }
        if (y < 0) {
            continue;
        }
        for (int x = 8 * bx - 2; x <= 8 * bx + 9; ++x) {
            if (x > 127) {
                break;  // a column past the map ends the row
            }
            if (x < 0) {
                continue;
            }
            const int l0 = detail::ground_level(map, x, y);
            std::uint8_t v = map.track_sprite(x, y, l0);
            if (v != kPassage) {
                v = map.cell_sprite(x, y, l0);
            }
            if (v == kNoSprite) {
                continue;
            }
            const unsigned w = weights[v];
            if (w >= 80) {
                c[4] += w - 80;
            } else if (w >= 60) {
                c[3] += w - 60;
            } else if (w >= 40) {
                c[2] += w - 40;
            } else if (w >= 20) {
                c[1] += w - 20;
            } else if (w >= 1) {
                c[0] += w;
            }
        }
    }
    for (std::size_t i = 0; i < 5; ++i) {
        c[i] = std::min(c[i] / 6, 15U);
    }
    c[5] = std::min((c[0] + c[1] + c[2] + c[3]) / 2, 15U);
    return c;
}

void block_update(City& city, int b) {
    if (b < 0 || b > 255) {
        return;
    }
    store_block(city.net->city, b, block_sums(city.net->map, weights_of(city.tables), b));
}

int landclass_sum(const City& city, int x, int y) {
    const MapLayers& map = city.net->map;
    const transport::Tables& tt = city.net->tables;
    const int l0 = detail::ground_level(map, x, y);  // the centre cell's level for all neighbours
    int s = 0;
    for (int ny = y - 2; ny <= y + 2; ++ny) {
        for (int nx = x - 1; nx <= x + 1; ++nx) {
            if (!MapLayers::inside(nx, ny)) {
                continue;  // 1bba:07fe skips neighbours with x or y outside 0..127 (1.9)
            }
            for (int lv = 0; lv <= l0; ++lv) {
                const std::uint8_t sp = detail::sprite_at(map, nx, ny, lv);
                const int kind = city.tables.sprite_kind(sp);
                if (kind == -16) {
                    s += 5;
                } else if (kind == -15) {
                    s += 4;
                } else if (kind == -3 || (sp >= 0x30 && sp <= 0x32)) {
                    s += 3;
                }
                const std::uint8_t t = detail::track_at(map, nx, ny, lv);
                if (t == 0x8E) {
                    s += 4;
                } else if (tt.track_kind(t) == transport::kKindRoad) {
                    s += 2;
                } else if (t == kPassage) {
                    s += 3;
                }
            }
        }
    }
    return s;
}

void landclass_update(City& city, int b) {
    if (b < 0 || b > 255) {
        return;
    }
    MapLayers& map = city.net->map;
    const int bx = (b % 16) * 8;
    const int by = (b / 16) * 8;
    for (int y = by; y < by + 8; ++y) {
        for (int x = bx; x < bx + 8; ++x) {
            const int lc = std::min(landclass_sum(city, x, y) / 16, 3);
            std::uint16_t& mr = map.mr[MapLayers::index(x, y)];
            mr = static_cast<std::uint16_t>((mr & ~0x0C00U) | (static_cast<unsigned>(lc) << 10U));
        }
    }
}

void city_block_update_hourly(City& city, GameState& state) {
    int b = city.state.block_index + 1;
    if (b > 255) {
        b = 0;
        track_stats(city, state);
        // Statistics over all blocks; every sum starts at 1 here (0 at load, quirk 7).
        const unsigned start = city.net->rules.fix.stats_start_at_zero ? 0 : 1;
        std::array<unsigned, 6> sum{start, start, start, start, start, start};
        for (std::size_t k = 0; k < 256; ++k) {
            const auto n = nibbles(city.net->city, k);
            for (std::size_t i = 0; i < 6; ++i) {
                sum[i] += n[i];
            }
        }
        city.net->city.size_class = static_cast<std::uint16_t>(std::min(sum[5] / 300, 4U));
        city.state.stats.population = static_cast<std::uint16_t>(((sum[3] + sum[2] + sum[1]) / 2 + sum[0]) / 2);
        state.population_history[0] = city.state.stats.population;  // the same word DS:0x1678
        OA4_LOG_DEBUG("city", "city statistics: size {} population {} track length {}", city.net->city.size_class,
                      city.state.stats.population, state.track_length);
    }
    city.state.block_index = static_cast<std::int16_t>(b);
    block_update(city, b);
    landclass_update(city, b);
}

void track_stats(City& city, GameState& state) {
    const MapLayers& map = city.net->map;
    const transport::Tables& tt = city.net->tables;
    std::uint16_t sum_a = 0;
    std::uint16_t sum_b = 0;
    std::uint16_t sum_c = 0;
    for (std::size_t k = 0; k < transport::kTrackEntries; ++k) {
        const auto n = static_cast<std::int16_t>(map.dc[transport::kCellTypes + k]);
        if (n <= 0) {
            continue;
        }
        const std::size_t base = k * transport::kDrLevels;
        const std::uint8_t level2 = map.dr[base + 2];
        unsigned a = 0;
        unsigned b = 0;
        unsigned c = 0;
        for (std::size_t lv = 0; lv < transport::kDrLevels; ++lv) {
            const int kind = tt.track_kind(map.dr[base + lv]);
            if (kind == 5 || kind == 7) {
                ++a;
            } else if (kind == 1 || kind == 2 || kind == 4 || (kind >= 9 && kind <= 13)) {
                ++c;
                if (lv > 3 && (level2 == kNoSprite || level2 == 0x3D)) {
                    ++b;  // counts in both sums
                }
            }
        }
        const auto un = static_cast<unsigned>(n);
        sum_a = static_cast<std::uint16_t>(sum_a + un * a);
        sum_b = static_cast<std::uint16_t>(sum_b + un * b);
        sum_c = static_cast<std::uint16_t>(sum_c + un * c);
    }
    city.state.stats.tunnels = sum_a;
    city.state.stats.bridges = sum_b;
    state.track_length = sum_c;
}

void rebuild_on_load(City& city, GameState& state) {
    OA4_LOG_SCOPE("city_blocks_rebuild");
    const auto weights = weights_of(city.tables);
    std::array<unsigned, 6> sum{};
    for (int b = 0; b < 256; ++b) {
        const auto c = block_sums(city.net->map, weights, b);
        store_block(city.net->city, b, c);
        for (std::size_t i = 0; i < 6; ++i) {
            sum[i] += c[i];
        }
    }
    CityStats& st = city.state.stats;
    city.net->city.size_class = static_cast<std::uint16_t>(std::min(sum[5] / 300, 4U));
    st.population = static_cast<std::uint16_t>(((sum[3] + sum[2] + sum[1]) / 2 + sum[0]) / 2);
    state.population_history[0] = st.population;  // the same word DS:0x1678
    st.type = 4;
    unsigned best = 0;
    for (std::size_t i = 0; i < 5; ++i) {
        if (sum[i] > best) {
            best = sum[i];
            st.type = static_cast<std::uint16_t>(i);
        }
    }
    st.distribution = {static_cast<std::uint16_t>(std::min(sum[4] * 6 / 128, 100U)),
                       static_cast<std::uint16_t>(std::min(sum[3] * 6 / 64, 100U)),
                       static_cast<std::uint16_t>(std::min((sum[2] + sum[1]) * 3 / 128, 100U)),
                       static_cast<std::uint16_t>(std::min(sum[0] * 6 / 128, 100U))};
    const transport::Network& net = *city.net;
    st.stations = 0;
    for (std::size_t i = 0; i < net.stations.count(); ++i) {
        st.stations = static_cast<std::uint16_t>(st.stations + (net.stations.active(i) ? 1 : 0));
    }
    st.bus_stops = 0;
    for (std::size_t i = 0; i < net.bus_stops.count(); ++i) {
        st.bus_stops = static_cast<std::uint16_t>(st.bus_stops + (net.bus_stops.active(i) ? 1 : 0));
    }
    st.train_slots = st.bus_slots = st.bus_slots_flag = 0;
    for (unsigned s = 0; s < transport::kFirstProjectSlot; ++s) {
        const transport::Vehicle& v = net.vehicles[s];
        if (v.model == 0) {
            continue;
        }
        if (s < transport::kFirstBusSlot) {
            ++st.train_slots;
        } else {
            ++st.bus_slots;
            st.bus_slots_flag = static_cast<std::uint16_t>(st.bus_slots_flag + ((v.flags & 1U) != 0 ? 1 : 0));
        }
    }
    track_stats(city, state);
    OA4_LOG_DEBUG("city", "rebuild: size {} population {} type {} stations {} bus stops {} track length {}",
                  city.net->city.size_class, st.population, st.type, st.stations, st.bus_stops, state.track_length);
}

}  // namespace oa4::sim::city

namespace oa4::sim::transport {

CityInputs rebuild_city_blocks(const MapLayers& map, const Tables& tables) {
    std::array<std::uint8_t, 256> weights{};
    for (unsigned v = 0; v < 256; ++v) {
        weights[v] = tables.u8(0x385C + v);
    }
    CityInputs out;
    unsigned sum_c5 = 0;
    for (int b = 0; b < 256; ++b) {
        const auto c = city::block_sums(map, weights, b);
        const auto ub = static_cast<std::size_t>(b);
        out.a[ub] = static_cast<std::uint8_t>((c[1] << 4U) | c[0]);
        out.b[ub] = static_cast<std::uint8_t>((c[3] << 4U) | c[2]);
        out.c[ub] = static_cast<std::uint8_t>((c[5] << 4U) | c[4]);
        sum_c5 += c[5];
    }
    out.size_class = static_cast<std::uint16_t>(std::min(sum_c5 / 300, 4U));
    return out;
}

}  // namespace oa4::sim::transport
