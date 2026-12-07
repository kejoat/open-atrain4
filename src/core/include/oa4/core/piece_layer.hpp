#pragma once
// The remake-only piece layer of freely placed multi-cell buildings (issue #195; docs/spec/transport.md 3.8.5a,
// docs/spec/formats/saves.md 15). Shared by the simulation (turnover, footprints) and the map view (world, render), so
// every place that maps a cell to the piece of its building uses the same arithmetic.
//
// The original stores only the building id in each cell of a class-0 building and the map view picks the piece from
// the cell's diagonal position u, v modulo the footprint w x h (152e:2b36, maps.md "Sprite selection"); its tools snap
// such buildings so their anchor has u = 0 (mod w) and v = 0 (mod h). A building placed with
// tweak.free_building_placement may start on any cell: each of its cells then gets an entry holding the anchor's
// shift (su, sv) = (u_a mod w, v_a mod h) and the building's level. A cell without an entry (every cell of an aligned
// building, every cell of a map in the original's format) keeps the original rule unchanged.

#include <cstdint>

namespace oa4::core::pieces {

// Diagonal coordinates of screen cell (x, ys) (ys = map y - 2 level): u = x + ys - ys / 2, v = ys - u, with C
// division (toward zero) as the original's code and sim::city::snap_cursor.
struct Diagonal {
    int u = 0;
    int v = 0;
};
[[nodiscard]] constexpr Diagonal diagonal(int x, int ys) noexcept {
    const int u = x + ys - ys / 2;
    return {.u = u, .v = ys - u};
}
// The inverse: the screen cell (x, ys) of diagonal (u, v).
struct ScreenCell {
    int x = 0;
    int ys = 0;
};
[[nodiscard]] constexpr ScreenCell from_diagonal(int u, int v) noexcept {
    const int ys = u + v;
    return {.x = u - (ys - ys / 2), .ys = ys};
}

[[nodiscard]] constexpr int floor_mod(int a, int m) noexcept {
    const int r = a % m;
    return r < 0 ? r + m : r;
}

// One cell's entry: 0 = none; else bit 15 set, bits 8-11 the building's level, bits 4-7 sv, bits 0-3 su.
using Entry = std::uint16_t;
inline constexpr Entry kNone = 0;
inline constexpr Entry kPresent = 0x8000;
inline constexpr int kMaxSide = 16;  // footprint sides are 1..16 (nibble 15 = 16), so a shift fits 4 bits

[[nodiscard]] constexpr bool present(Entry e) noexcept {
    return (e & kPresent) != 0;
}
[[nodiscard]] constexpr int level_of(Entry e) noexcept {
    return (e >> 8U) & 15U;
}
[[nodiscard]] constexpr int shift_u(Entry e) noexcept {
    return e & 15U;
}
[[nodiscard]] constexpr int shift_v(Entry e) noexcept {
    return (e >> 4U) & 15U;
}
[[nodiscard]] constexpr Entry make_entry(int level, int su, int sv) noexcept {
    return static_cast<Entry>(kPresent | ((static_cast<unsigned>(level) & 15U) << 8U) |
                              ((static_cast<unsigned>(sv) & 15U) << 4U) | (static_cast<unsigned>(su) & 15U));
}
// True for an entry this release writes (bits 12-14 clear); others are rejected when a save is read.
[[nodiscard]] constexpr bool well_formed(Entry e) noexcept {
    return present(e) && (e & 0x7000U) == 0 && (shift_u(e) != 0 || shift_v(e) != 0);
}

// The entry of every cell of a w x h class-0 building anchored at screen cell (x, ys) on `level`: kNone when the anchor
// lies on the original's grid (u = 0 mod w, v = 0 mod h), so aligned buildings never need one.
[[nodiscard]] constexpr Entry anchor_entry(int x, int ys, int level, int w, int h) noexcept {
    if (w < 1 || h < 1 || w > kMaxSide || h > kMaxSide) {
        return kNone;
    }
    const Diagonal d = diagonal(x, ys);
    const int su = floor_mod(d.u, w);
    const int sv = floor_mod(d.v, h);
    return su == 0 && sv == 0 ? kNone : make_entry(level, su, sv);
}

// The map cell whose original position rule gives the piece that map cell (x, y) at `level` shows with entry `e`: the
// cell moved back by the anchor's shift along both diagonals. (x, y) itself without an entry for that level. The result
// may lie outside the map; only its coordinates feed the rule.
struct MapCell {
    int x = 0;
    int y = 0;
    bool operator==(const MapCell&) const = default;
};
[[nodiscard]] constexpr MapCell rule_cell(int x, int y, int level, Entry e) noexcept {
    if (!present(e) || level_of(e) != level) {
        return {.x = x, .y = y};
    }
    const Diagonal d = diagonal(x, y - 2 * level);
    const ScreenCell s = from_diagonal(d.u - shift_u(e), d.v - shift_v(e));
    return {.x = s.x, .y = s.ys + 2 * level};
}

}  // namespace oa4::core::pieces
