#include "oa4/sim/transport/construction.hpp"

#include <algorithm>

#include "build_detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::transport {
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
    const std::uint8_t s = net.map.cell_sprite(x, y, g);
    const int storeys = (net.map.ma[MapLayers::index(x, y)] >> 4U) & 7;
    return s >= 0x96 && s <= 0xA7 && level <= g + 1 + storeys;
}

}  // namespace

DragPrice drag_price(TrackTool tool, bool remove, int steps, std::int32_t land, int level, bool diagonal) {
    int a = 1;
    int b = 1;
    const bool tunnel = tool == TrackTool::tunnel_rail || tool == TrackTool::tunnel_road;
    const bool bridge = tool == TrackTool::bridge_rail || tool == TrackTool::bridge_road;
    if (tunnel) {
        b = 27;
    } else if (bridge) {
        a = 50;
    }
    if ((tunnel || tool == TrackTool::monorail) && diagonal) {
        steps = 0;
        land = 0;
    }
    std::int16_t u = w16(a * b * steps);
    if (level > 3) {
        u = w16(u * (level - 3));
        land *= level - 3;
    } else if (level < 3) {
        u = w16(u * 3 * (3 - level));
        land *= 3 * (3 - level);
    }
    std::int32_t v = u;
    if (tool == TrackTool::monorail) {
        v = 500;
    } else if (tunnel) {
        v *= 50;
    }
    std::int32_t cost = v * 1000 / 4;
    if (remove) {
        cost /= 5;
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

std::int32_t slope_price(int level, bool remove) noexcept {
    std::int32_t c = 40;
    if (level < 3) {
        c = 120 * (3 - level);
    } else if (level > 3) {
        c = 40 * (level - 3);
    }
    std::int32_t v = c * 1000;
    if (remove) {
        v /= 5;
    }
    return v / 4;
}

int land_class_price(const Network& net, int x, int y) {
    if (!MapLayers::inside(x, y)) {
        return 0;
    }
    const auto blk = static_cast<std::size_t>((y / 8) * 16 + x / 8);
    const int a = net.city.a[blk] & 15;
    const int b = net.city.a[blk] >> 4;
    const int clo = net.city.b[blk] & 15;
    const int chi = net.city.b[blk] >> 4;
    const int m = net.map.landclass(x, y);
    return std::min(15, (2 * a + 3 * clo + chi + b + 9 * m) / 16 + 1);
}

int cell_free(const Network& net, int x, int y, int level, int w, int h, unsigned flags, int view_level) {
    int sum = 0;
    int row_x = x;
    int row_y = y;
    for (int r = 0; r < h; ++r) {
        int cx = row_x;
        int cy = row_y;
        for (int i = 0; i < w; ++i) {
            if (!MapLayers::inside(cx, cy)) {
                return 0;
            }
            const std::uint8_t sprite = net.map.cell_sprite(cx, cy, level);
            const std::uint8_t track = net.map.track_sprite(cx, cy, level);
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
    int sum = 0;
    int row_x = x;
    int row_y = y;
    for (int r = 0; r <= a && sum <= 3; ++r) {
        int cx = row_x;
        int cy = row_y;
        for (int i = 0; i <= b && sum <= 3; ++i) {
            if (MapLayers::inside(cx, cy) && net.map.cell_sprite(cx, cy, net.map.ground_level(cx, cy)) != 1) {
                sum += land_class_price(net, cx, cy);
            }
            const Cell n = neighbour(net.tables, cx, cy, 5);
            cx = n.x;
            cy = n.y;
        }
        const Cell n = neighbour(net.tables, row_x, row_y, 3);
        row_x = n.x;
        row_y = n.y;
    }
    return std::min(sum, 3) * 100;
}

std::int32_t station_build_price(std::int32_t tool_price, std::int32_t land, bool remove) noexcept {
    std::int32_t price = tool_price * 1000 / 4;
    if (remove) {
        return price / 5;
    }
    return price + land / 4;
}

std::int32_t station_expand_price(const Network& net, std::size_t st, std::int32_t land) {
    if ((net.stations.byte(st, kStationTrack + 1) & 0x30U) != 0) {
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
    return base / 5;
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

ProjectCost super_project_cost(int project, int n, int land, int terrain) noexcept {
    ProjectCost c;
    if (project == 0) {
        c.lines = {w16(land + n), w16(15 * n), w16(50 * terrain + 30 * n), w16(land + 40 * terrain + 50 * n), 0};
    } else {
        c.lines = {w16(land + n), w16(30 * n), w16(50 * terrain + 35 * n), w16(land + 45 * terrain + 50 * n), 0};
    }
    c.lines[4] = w16(c.lines[3] / 10 + c.lines[2] / 10 + c.lines[1] / 10);
    std::int32_t sum = 0;
    for (const std::int16_t l : c.lines) {
        sum += l;
    }
    c.total = sum * (project == 0 ? 2500 : 3750);
    return c;
}

}  // namespace oa4::sim::transport
