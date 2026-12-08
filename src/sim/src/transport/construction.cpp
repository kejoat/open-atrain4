#include "oa4/sim/transport/construction.hpp"

#include <algorithm>

#include "build_detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/city/land.hpp"
#include "oa4/sim/city/map_alias.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/mod_hooks.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::transport {

int original_tool(TrackTool tool) noexcept {
    switch (tool) {
        case TrackTool::rail:
            return 0;
        case TrackTool::road:
            return 5;
        case TrackTool::tunnel_rail:
        case TrackTool::tunnel_road:
            return 20;
        case TrackTool::bridge_rail:
        case TrackTool::bridge_road:
            return 21;
        case TrackTool::monorail:
            return 24;
    }
    return 0;
}

std::int32_t filtered_price(const Network& net, const GameState& state, int tool, int cells, int level, bool remove,
                            std::int32_t price) {
    return hooks::filter(net.rules, HookId::construction_price, price, {tool, cells, level, remove ? 1 : 0}, state);
}

namespace {

std::int16_t w16(std::int32_t v) noexcept {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint32_t>(v)));
}

int sprite_class(std::uint8_t s) noexcept {
    return detail::buildable_class(s);
}

// "Class 5 above a building whose storeys reach L" (2142:079e): ground level g < L and either flag 0x100 or a tower
// sprite 0x96..0xA7 at g with L <= g + 1 + storeys (MA bits 4-6).
bool storeys_reach(const Network& net, int x, int y, int level, unsigned flags) {
    const int g = net.map.ground_level(x, y);
    if (g >= level) {
        return false;
    }
    if ((flags & 0x100U) != 0) {
        return true;
    }
    const std::uint8_t s = city::sprite_at(net.map, x, y, g);
    // MA of an off-map cell would be other memory of segment 5c31: read as 0 (no storeys), like the town growth.
    const int storeys = MapLayers::inside(x, y) ? (net.map.ma[MapLayers::index(x, y)] >> 4U) & 7 : 0;
    return s >= 0x96 && s <= 0xA7 && level <= g + 1 + storeys;
}

}  // namespace

DragPrice drag_price(TrackTool tool, bool remove, int steps, std::int32_t land, int level, bool diagonal,
                     bool wide_steps, const RuleParams& params) {
    int a = 1;
    int b = 1;
    const bool tunnel = tool == TrackTool::tunnel_rail || tool == TrackTool::tunnel_road;
    const bool bridge = tool == TrackTool::bridge_rail || tool == TrackTool::bridge_road;
    if (tunnel) {
        b = params.tunnel_step_factor;
    } else if (bridge) {
        a = params.bridge_step_factor;
    }
    if ((tunnel || tool == TrackTool::monorail) && diagonal) {
        steps = 0;
        land = 0;
    }
    // The original keeps the step product in 16 bits (quirk 13).
    const auto cut = [wide_steps](std::int32_t x) { return wide_steps ? x : static_cast<std::int32_t>(w16(x)); };
    std::int32_t u = cut(a * b * steps);
    if (level > 3) {
        u = cut(u * (level - 3));
        land *= level - 3;
    } else if (level < 3) {
        u = cut(u * 3 * (3 - level));
        land *= 3 * (3 - level);
    }
    std::int32_t v = u;
    if (tool == TrackTool::monorail) {
        v = params.monorail_drag_value;
    } else if (tunnel) {
        v *= params.tunnel_value_factor;
    }
    std::int32_t cost = v * 1000 / money_divisor(params);  // / 4 DM, / 6 dollars, / 10 pounds (#274)
    if (remove) {
        cost /= params.remove_divisor;
    }
    return {.cost = cost, .land = land};
}

Category track_category(TrackTool tool) noexcept {
    return (tool == TrackTool::road || tool == TrackTool::tunnel_road || tool == TrackTool::bridge_road)
               ? Category::buses
               : Category::trains;
}

void book_drag(GameState& state, TrackTool tool, std::int32_t shown, int built, int visited) {
    if (visited < 1) {
        OA4_LOG_ERROR("transport", "book_drag: visited {} < 1 (built {}, shown {})", visited, built, shown);
        return;
    }
    economy::book_expense(state, track_category(tool), drag_booking(shown, built, visited));
}

std::int32_t drag_booking(std::int32_t shown, int built, int visited) noexcept {
    if (visited < 1) {
        return 0;
    }
    // 59aa:2106 / 206c: a 32-bit product (a long expensive tunnel books a negative amount), then a signed division.
    const auto product =
        static_cast<std::int32_t>(static_cast<std::uint32_t>(shown) * static_cast<std::uint32_t>(built));
    return product / visited;
}

std::int32_t slope_price(int level, bool remove, const RuleParams& params) noexcept {
    std::int32_t c = 40;
    if (level < 3) {
        c = 120 * (3 - level);
    } else if (level > 3) {
        c = 40 * (level - 3);
    }
    std::int32_t v = c * 1000;
    if (remove) {
        v /= params.remove_divisor;
    }
    return v / money_divisor(params);
}

int land_class_price(const Network& net, int x, int y) {
    return city::price_class(net, x, y);  // 2142:0a06, no range check (city-and-market.md 2, 1.12)
}

int cell_free(const Network& net, int x, int y, int level, int w, int h, unsigned flags, int view_level) {
    int sum = 0;
    int row_x = x;
    int row_y = y;
    for (int r = 0; r < h; ++r) {
        int cx = row_x;
        int cy = row_y;
        for (int i = 0; i < w; ++i) {
            // No range check (city-and-market.md 1.12): cells past the edge read the aliased layers.
            const std::uint8_t sprite = city::sprite_at(net.map, cx, cy, level);
            const std::uint8_t track = city::track_at(net.map, cx, cy, level);
            if (net.map.max_corner(cx, cy) > 4 * level && sprite != 0x36 && sprite != 0 && sprite != 1) {
                return 0;
            }
            if ((view_level < 3 && sprite == kNoSprite) || (level > 2 && sprite == 0x36)) {
                return 0;
            }
            const int cls = sprite_class((flags & 2U) != 0 ? track : sprite);
            if (cls == 0) {
                return 0;
            }
            if (cls == 5 && storeys_reach(net, cx, cy, level, flags)) {
                return 0;
            }
            if (((flags & 1U) != 0 && track != kNoSprite) || ((flags & 4U) != 0 && track == kNoSprite)) {
                return 0;
            }
            sum += land_class_price(net, cx, cy);
            const Cell n = neighbour(net.tables, cx, cy, 5);
            cx = n.x;
            cy = n.y;
        }
        const Cell n = neighbour(net.tables, row_x, row_y, 3);
        row_x = n.x;
        row_y = n.y;
    }
    return 1 + sum;
}

std::int32_t land_price(const Network& net, int x, int y, int a, int b) {
    return city::land_price(net, x, y, a, b);  // 2142:0b6c, the same aliased reads past the map edge
}

std::int32_t station_build_price(std::int32_t tool_price, std::int32_t land, bool remove,
                                 const RuleParams& params) noexcept {
    const std::int32_t d = money_divisor(params);
    std::int32_t price = tool_price * 1000 / d;
    if (remove) {
        return price / params.remove_divisor;
    }
    return price + land / d;
}

bool country_station_rule(const Network& net, std::size_t st) noexcept {
    return net.rules.tweak.larger_country_station && st < net.stations.count() && net.stations.active(st) &&
           net.stations.size_class(st) < 4;
}

std::int32_t station_expand_price(const Network& net, std::size_t st, std::int32_t land) {
    if ((net.stations.byte(st, kStationTrack + 1) & 0x30U) != 0) {
        return 0;
    }
    // #220: a small station expands once, from stage 1; the price is the original's own for its size class (3.8.4e).
    const unsigned word = static_cast<unsigned>(net.stations.byte(st, kStationTrack)) |
                          (static_cast<unsigned>(net.stations.byte(st, kStationTrack + 1)) << 8U);
    if ((country_station_rule(net, st) && word != 0x0001U) ||
        (word == kCountryExpanded && net.stations.size_class(st) < 4)) {
        return 0;
    }
    const std::int32_t base = net.stations.size_class(st) < 4 ? 400'000 : 800'000;
    return base + land;
}

std::int32_t station_reduce_price(const Network& net, std::size_t st) {
    if ((net.stations.byte(st, kStationTrack) & 0x0CU) == 0) {
        return 0;
    }
    const std::int32_t base = net.stations.size_class(st) < 4 ? 400'000 : 800'000;
    return base / net.rules.params.remove_divisor;
}

int station_rank(const Network& net, std::size_t st) {
    int rank = 1;
    const std::uint16_t own = net.stations.stat(st, kStatRevenue);
    for (std::size_t i = 0; i < net.stations.count() && net.stations.active(i); ++i) {
        if (net.stations.stat(i, kStatRevenue) > own) {
            ++rank;
        }
    }
    return rank;
}

ProjectCost super_project_cost(int project, int n, int land, int terrain, bool wide, Currency currency) noexcept {
    std::array<std::int32_t, 5> v{};
    if (project == 0) {
        v = {land + n, 15 * n, 50 * terrain + 30 * n, land + 40 * terrain + 50 * n, 0};
    } else {
        v = {land + n, 30 * n, 50 * terrain + 35 * n, land + 45 * terrain + 50 * n, 0};
    }
    // Vanilla: every line is an i16 word, the miscellaneous line divides the (possibly wrapped) signed words.
    const auto cut = [wide](std::int32_t x) { return wide ? x : static_cast<std::int32_t>(w16(x)); };
    for (std::size_t k = 0; k < 4; ++k) {
        v[k] = cut(v[k]);
    }
    v[4] = cut(v[3] / 10 + v[2] / 10 + v[1] / 10);
    ProjectCost c;
    std::int32_t sum = 0;
    for (std::size_t k = 0; k < v.size(); ++k) {
        c.lines[k] = w16(v[k]);
        sum += v[k];
    }
    const std::int32_t multiplier = currency_rules(currency).project_multiplier[project == 0 ? 0 : 1];
    c.total = cut(sum) * multiplier;  // vanilla: i16 sum (overflow quirk 2)
    return c;
}

}  // namespace oa4::sim::transport
