// Material piles for the Modern demolish tool (goods.hpp, #365).
#include "oa4/sim/city/goods.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::city {
namespace {

namespace tr = sim::transport;

constexpr std::uint8_t kLandGround = 0x01;  // player land / warehouse area
constexpr std::uint8_t kYardGround = 0x0B;  // factory yard

}  // namespace

std::optional<GoodsPile> find_goods(const tr::Network& net, int x, int ys, int view_level) {
    for (int l = std::min(view_level, tr::kDrLevels - 1); l >= 0; --l) {
        const int y = ys + 2 * l;
        if (!tr::MapLayers::inside(x, y)) {
            continue;
        }
        if (view_level >= tr::kDrLevels && l < net.map.ground_level(x, y)) {
            break;  // an above-ground view does not reach into the terrain
        }
        const std::uint8_t piece = net.map.track_sprite(x, y, l);
        if (piece == tr::kNoSprite) {
            continue;
        }
        if (!is_goods_pile(piece)) {
            return std::nullopt;  // a track piece (or station) is what the demolish tool sees there
        }
        return GoodsPile{.x = x, .y = y, .level = l, .units = piece - 0xFA, .ground = net.map.cell_sprite(x, y, l)};
    }
    return std::nullopt;
}

std::optional<tr::Cell> goods_target(const tr::Network& net, const City* city, const GoodsPile& pile) {
    if (pile.ground != kLandGround && pile.ground != kYardGround) {
        return std::nullopt;
    }
    int x = pile.x;
    int y = pile.y;
    int d = 1;
    // The material walk's spiral (1b60:02ec): ring r = 1..radius, two legs of r steps, d advancing by 2 per leg.
    for (int ring = 1; ring <= kGoodsMoveRadius; ++ring) {
        for (int leg = 0; leg < 2; ++leg) {
            for (int step = 0; step < ring; ++step) {
                const tr::Cell c = tr::neighbour(net.tables, x, y, d);
                x = c.x;
                y = c.y;
                if (!tr::MapLayers::inside(x, y) || net.map.cell_sprite(x, y, pile.level) != pile.ground ||
                    net.map.track_sprite(x, y, pile.level) != tr::kNoSprite ||
                    (city != nullptr && reserved(*city, x, y))) {
                    continue;
                }
                return tr::Cell{.x = x, .y = y};
            }
            d = (d + 2) & 7;
        }
    }
    return std::nullopt;
}

bool goods_move(tr::Network& net, const GoodsPile& pile, tr::Cell to) {
    const std::uint8_t piece = net.map.track_sprite(pile.x, pile.y, pile.level);
    if (!is_goods_pile(piece) || !tr::MapLayers::inside(to.x, to.y) ||
        net.map.cell_sprite(to.x, to.y, pile.level) != pile.ground ||
        net.map.track_sprite(to.x, to.y, pile.level) != tr::kNoSprite) {
        OA4_LOG_WARN("city", "goods move ({}, {}) L{} -> ({}, {}): cells not as expected", pile.x, pile.y, pile.level,
                     to.x, to.y);
        return false;
    }
    if (!net.map.set_track_sprite(to.x, to.y, pile.level, piece)) {
        return false;
    }
    return net.map.set_track_sprite(pile.x, pile.y, pile.level, tr::kNoSprite);
}

bool goods_delete(tr::Network& net, const GoodsPile& pile) {
    if (!is_goods_pile(net.map.track_sprite(pile.x, pile.y, pile.level))) {
        return false;
    }
    return net.map.set_track_sprite(pile.x, pile.y, pile.level, tr::kNoSprite);
}

}  // namespace oa4::sim::city
