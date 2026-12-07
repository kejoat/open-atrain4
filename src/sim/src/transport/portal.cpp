// Player-built map-edge portals (issue #133, transport.md 4.5a). Remake rules, not the original's.
#include "oa4/sim/transport/portal.hpp"

#include <algorithm>
#include <array>
#include <limits>

#include "oa4/core/log.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::transport {
namespace {

constexpr std::uint8_t kStraightFirst =
    0x40;  // the flat straights 0x40 + (d & 3): 0x40 (directions 0 / 4), 0x41 (1 / 5),
constexpr std::uint8_t kStraightLast = 0x43;  // 0x42 (2 / 6), 0x43 (3 / 7)
constexpr int kMaxLevel = 11;
// A portal is one of the last two cells of its line the view can show: the line leaves the visible part (or the map)
// within this many steps.
constexpr int kExitSteps = 2;
constexpr Message kNotPossible{.a = 0x14, .b = 0x4F};  // the drag's "operation not possible"
constexpr Message kNothingToRemove{.a = 0x14, .b = 0x28};
constexpr Message kVehicleOnIt{.a = 0x14, .b = 0x63};  // the slope tool's "a vehicle stands on it"
constexpr Message kCatalogueFull{.a = 0x23, .b = 0xD1};

// The line direction (0..3, the piece is 0x40 + it) of a flat straight piece; -1 for any other piece.
int line_of(std::uint8_t piece) noexcept {
    return piece >= kStraightFirst && piece <= kStraightLast ? piece - kStraightFirst : -1;
}

// The line from (x, y) in direction d at `level` leaves the visible part of the map (or the map) within kExitSteps.
bool leaves_view(const Network& net, int x, int y, int level, int d) {
    Cell c{x, y};
    for (int k = 0; k < kExitSteps; ++k) {
        c = neighbour(net.tables, c.x, c.y, d);
        if (!MapLayers::inside(c.x, c.y) || !screen_visible(c.x, c.y, level)) {
            return true;
        }
    }
    return false;
}

bool station_cell(const Network& net, int x, int y, int level) {
    return platform_lookup(net, x, y, level).station >= 0;
}

PortalCheck common_checks(const Network& net, int x, int y, int level) {
    if (!player_portals_on(net.rules)) {
        return PortalCheck::disabled;
    }
    if (level < 0 || level > kMaxLevel || !in_portal_band(x, y, level)) {
        return PortalCheck::outside;
    }
    if (station_cell(net, x, y, level)) {
        return PortalCheck::station;
    }
    if (vehicle_at(net, x, y, level) >= 0) {
        return PortalCheck::vehicle;
    }
    return PortalCheck::ok;
}

Message message_of(PortalCheck c, bool remove) noexcept {
    switch (c) {
        case PortalCheck::ok:
        case PortalCheck::disabled:
            return {};
        case PortalCheck::vehicle:
            return kVehicleOnIt;
        case PortalCheck::no_portal:
            return kNothingToRemove;
        default:
            return remove ? kNothingToRemove : kNotPossible;
    }
}

}  // namespace

bool player_portals_on(const RuleOptions& rules) noexcept {
    return rules.modern_construction && rules.tweak.player_portals;
}

bool in_edge_band(int x, int y) noexcept {
    return MapLayers::inside(x, y) &&
           (x < kEdgeBand || y < kEdgeBand || x >= kMapSize - kEdgeBand || y >= kMapSize - kEdgeBand);
}

bool screen_visible(int x, int y, int level) noexcept {
    const int column = 2 * x + (y & 1);
    const int row = y - 2 * level;
    return column >= kFirstScreenColumn && column <= kLastScreenColumn && row >= 0 && row <= kLastScreenRow;
}

bool in_portal_band(int x, int y, int level) noexcept {
    if (!MapLayers::inside(x, y)) {
        return false;
    }
    const int column = 2 * x + (y & 1);
    const int row = y - 2 * level;
    return in_edge_band(x, y) || row < kEdgeBand || row > kLastScreenRow - kEdgeBand ||
           column < kFirstScreenColumn + kEdgeBand || column > kLastScreenColumn - kEdgeBand;
}

std::int32_t portal_fee(const RuleOptions& rules, unsigned size_class) noexcept {
    const std::int64_t fee = static_cast<std::int64_t>(rules.tweak.portal_base_fee) +
                             static_cast<std::int64_t>(std::min(size_class, 4U)) * rules.tweak.portal_class_fee;
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(fee, 0, std::numeric_limits<std::int32_t>::max()));
}

std::int32_t portal_removal_fee(const RuleOptions& rules, unsigned size_class) noexcept {
    return portal_fee(rules, size_class) / std::max(rules.params.remove_divisor, 1);
}

int portal_axis(const Network& net, int x, int y, int level) {
    // The line runs into the portal: a neighbour holds the flat straight of its own direction (also the diagonals).
    for (int d = 0; d < 8; ++d) {
        const Cell c = neighbour(net.tables, x, y, d);
        if (MapLayers::inside(c.x, c.y) && line_of(net.map.track_sprite(c.x, c.y, level)) == (d & 3)) {
            return d & 3;
        }
    }
    // The shipped maps: any track along an axis, else another portal of a chain across the band.
    static constexpr std::array<int, 4> kAxisDirs{1, 3, 5, 7};
    for (const bool portals : {false, true}) {
        for (const int d : kAxisDirs) {
            const Cell c = neighbour(net.tables, x, y, d);
            if (!MapLayers::inside(c.x, c.y)) {
                continue;
            }
            const std::uint8_t t = net.map.track_sprite(c.x, c.y, level);
            if (t == kNoSprite) {
                continue;
            }
            const int k = net.tables.track_kind(t);
            if (portals ? t == kPortalPiece : k > 0) {
                return (d & 3) == 1 ? 1 : 3;
            }
        }
    }
    return -1;
}

std::string_view portal_check_name(PortalCheck c) noexcept {
    switch (c) {
        case PortalCheck::ok:
            return "ok";
        case PortalCheck::disabled:
            return "disabled";
        case PortalCheck::outside:
            return "outside";
        case PortalCheck::not_straight:
            return "not_straight";
        case PortalCheck::no_exit:
            return "no_exit";
        case PortalCheck::station:
            return "station";
        case PortalCheck::vehicle:
            return "vehicle";
        case PortalCheck::no_portal:
            return "no_portal";
    }
    return "?";
}

PortalCheck check_portal_build(const Network& net, int x, int y, int level) {
    if (const PortalCheck c = common_checks(net, x, y, level); c != PortalCheck::ok) {
        return c;
    }
    const int line = line_of(net.map.track_sprite(x, y, level));
    if (line < 0) {
        return PortalCheck::not_straight;
    }
    if (!leaves_view(net, x, y, level, line) && !leaves_view(net, x, y, level, line + 4)) {
        return PortalCheck::no_exit;
    }
    return PortalCheck::ok;
}

PortalCheck check_portal_remove(const Network& net, int x, int y, int level) {
    if (const PortalCheck c = common_checks(net, x, y, level); c != PortalCheck::ok) {
        return c;
    }
    return net.map.track_sprite(x, y, level) == kPortalPiece ? PortalCheck::ok : PortalCheck::no_portal;
}

PortalResult portal_build(Network& net, GameState& state, int x, int y, int level, bool remove, bool free) {
    PortalResult out;
    out.check = remove ? check_portal_remove(net, x, y, level) : check_portal_build(net, x, y, level);
    if (out.check != PortalCheck::ok) {
        out.refusal = message_of(out.check, remove);
        OA4_LOG_DEBUG("transport", "portal {} ({}, {}) L{}: refused, {}", remove ? "remove" : "build", x, y, level,
                      portal_check_name(out.check));
        return out;
    }
    const unsigned size_class = net.city.size_class;
    out.price = remove ? portal_removal_fee(net.rules, size_class) : portal_fee(net.rules, size_class);
    if (!free && !can_afford(state, out.price)) {
        out.refused_cash = true;
        OA4_LOG_DEBUG("transport", "portal ({}, {}) L{}: {} units not affordable (cash {})", x, y, level, out.price,
                      state.cash);
        return out;
    }
    std::uint8_t piece = kPortalPiece;
    if (remove) {
        const int line = portal_axis(net, x, y, level);
        piece = line >= 0 ? static_cast<std::uint8_t>(kStraightFirst + line) : kNoSprite;
    }
    if (!net.map.set_track_sprite(x, y, level, piece)) {
        out.catalogue_full = true;
        out.refusal = kCatalogueFull;
        OA4_LOG_WARN("transport", "portal ({}, {}) L{}: the track catalogue is full", x, y, level);
        return out;
    }
    if (!free) {
        economy::book_expense(state, Category::trains, out.price);
        out.booked = out.price;
        net.player_portals_used = true;
    }
    OA4_LOG_INFO("transport", "portal {} at ({}, {}) L{}: piece {:#04x}, {} units booked (size class {})",
                 remove ? "removed" : "built", x, y, level, piece, out.booked, size_class);
    return out;
}

std::optional<PortalSite> drag_portal_site(const Network& net, Cell start, Cell end, int level) {
    for (const Cell c : {end, start}) {
        if (check_portal_build(net, c.x, c.y, level) == PortalCheck::ok) {
            return PortalSite{.x = c.x, .y = c.y, .level = level};
        }
    }
    return std::nullopt;
}

}  // namespace oa4::sim::transport
