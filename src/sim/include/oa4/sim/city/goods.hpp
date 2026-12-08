#pragma once
// Material piles for the Modern demolish tool (#365, city-and-market.md 1.8, transport.md 3.8.5k): find the pile under
// a cursor cell, the free cell it moves to, and the two actions (move, delete). Both cost nothing.

#include <cstdint>
#include <optional>

#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::transport {
struct Network;
}

namespace oa4::sim::city {

struct City;

// Rings searched around a pile for its new cell (the material walk's square spiral, city-and-market.md 1.8).
inline constexpr int kGoodsMoveRadius = 6;

// DR piece 0xFB..0xFE = 1..4 units of material.
[[nodiscard]] constexpr bool is_goods_pile(std::uint8_t piece) noexcept {
    return piece >= 0xFB && piece <= 0xFE;
}

// A material pile on map cell (x, y) at `level`; `ground` is the DB sprite under it (0x01 land / 0x0B yard).
struct GoodsPile {
    int x = 0;
    int y = 0;
    int level = 0;
    int units = 0;
    std::uint8_t ground = 0;
    bool operator==(const GoodsPile&) const = default;
};

// The pile at screen cell (x, ys) of the view level: the topmost level <= min(view, 11) whose track entry is not empty
// (the demolish tool's pick, demolish.hpp), when that entry is a pile. Above-ground views start at the cell's ground.
[[nodiscard]] std::optional<GoodsPile> find_goods(const transport::Network& net, int x, int ys, int view_level);

// The nearest free cell for `pile`: spiral of kGoodsMoveRadius rings around it, same level, same ground sprite
// (0x01 / 0x0B, so the owner and type stay), no track piece or pile there, not a reserved site (`city` may be null).
// nullopt = none free.
[[nodiscard]] std::optional<transport::Cell> goods_target(const transport::Network& net, const City* city,
                                                          const GoodsPile& pile);

// The whole pile to the free cell `to` (goods_target's answer); false when a cell is not as expected.
bool goods_move(transport::Network& net, const GoodsPile& pile, transport::Cell to);
// The pile gone; false when the cell is not a pile.
bool goods_delete(transport::Network& net, const GoodsPile& pile);

}  // namespace oa4::sim::city
