#pragma once
// Stage 2 and 3 of the generator (design 2, 4): the heightfield with sea, lakes and rivers. The field is computed as a
// pure function of (params, seed) with integer-only noise (identical on every platform), then applied to a Document
// through the editor's terrain commands (never as raw bytes).
//
// Heights are MH corner points in quarter levels (maps.md): land is >= kGroundHeight (12), water corners are below it,
// the four corners of a cell differ by at most 4. A cell is water when all four corners are below the ground level.

#include <array>
#include <cstdint>
#include <vector>

#include "oa4/editor/document.hpp"
#include "oa4/mapgen/params.hpp"

namespace oa4::mapgen {

inline constexpr int kGridSize = 128;
inline constexpr std::size_t kGridCells = static_cast<std::size_t>(kGridSize) * kGridSize;

struct Box {  // the used part of the grid (params.extent), cells x0..x1-1 and y0..y1-1
    int x0 = 0;
    int y0 = 0;
    int x1 = kGridSize;
    int y1 = kGridSize;
    [[nodiscard]] bool contains(int x, int y) const noexcept { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};
[[nodiscard]] Box extent_box(unsigned extent_percent) noexcept;

// A place the terrain keeps flat for the main city (#449): the heightfield levels the land inside the disc, vegetation
// leaves it free and the towns stage grows the city there.
// The map cells lie on a slanted grid (odd rows shifted half a cell, transport.md 3.2): the cell axes run along the
// odd directions, u = x + (y + 1) / 2 and v = y / 2 - x count cells along them (y = u + v), and a disc in (u, v) is
// round on the screen. Cities are grown in these coordinates (#449).
[[nodiscard]] constexpr int iso_u(int x, int y) noexcept {
    return x + (y + 1) / 2;
}
[[nodiscard]] constexpr int iso_v(int x, int y) noexcept {
    return y / 2 - x;
}
[[nodiscard]] constexpr int iso_x(int u, int v) noexcept {  // inverse: the column of the cell (u, v)
    return u - (u + v + 1) / 2;
}

struct CitySite {
    int x = 0;
    int y = 0;
    int radius = 0;  // cells along the axes (a disc in iso_u / iso_v)
    // Squared iso distance of cell (cx, cy) from the centre.
    [[nodiscard]] constexpr int dist2(int cx, int cy) const noexcept {
        const int du = iso_u(cx, cy) - iso_u(x, y);
        const int dv = iso_v(cx, cy) - iso_v(x, y);
        return du * du + dv * dv;
    }
};

struct Heightfield {
    std::vector<std::uint8_t> heights =
        std::vector<std::uint8_t>(kGridCells, 12);  // corner point (x, y) = [y * 128 + x]
    Box box{};
    int sea_threshold = 0;           // noise units: land lies above it (diagnostics)
    unsigned rivers = 0;             // rivers actually carved (may be fewer than requested)
    std::vector<CitySite> cities{};  // land levelled for the main city (only with towns on and a city wanted)

    [[nodiscard]] int height(int x, int y) const noexcept {
        return heights[static_cast<std::size_t>(y) * kGridSize + static_cast<std::size_t>(x)];
    }
    // Water cell as the original draws it: the lowest corner is below the ground level, so shore cells (some corners on
    // land) count as water, as in the shipped maps.
    [[nodiscard]] bool water_cell(int x, int y) const noexcept;
    // Open water: all four corners below the ground level (what the editor's water tool makes).
    [[nodiscard]] bool open_water_cell(int x, int y) const noexcept;
    // Share of the cells inside `box` that are water_cell(), in permille.
    [[nodiscard]] unsigned water_permille() const noexcept;
};

// Pure function of (params, seed): the same release gives the same field everywhere.
[[nodiscard]] Heightfield make_heightfield(const Params& params, std::uint64_t seed);

// Cells that differ by more than 4 quarters between their corners (empty on a valid field).
[[nodiscard]] std::size_t spread_violations(const Heightfield& hf);

// Applies the field to the document with terrain commands (set for the corner heights, water for open water) and cell
// stack commands (shore and slope stacks as the shipped maps have them), as one undo step. Throws MapgenError when a
// command is refused or the result differs from the field.
void apply_heightfield(editor::Document& doc, const Heightfield& hf);

// A land cell whose ground renders black: a sloped cell that keeps soil or a surface on level 3 or above (the game
// draws slopes from the heights and leaves that part of the stack empty), or a flat cell with a hole in its stack
// (no soil below its ground level, no surface on it) or soil/surface above it. Water cells never count.
[[nodiscard]] bool black_cell(const sim::transport::MapLayers& map, int x, int y);

// Puts the stacks of all `black_cell`s right (soil and surfaces only, other sprites stay); returns how many were
// changed. Run after the terrain tool moved corners (levelled slopes), which leaves such stacks behind (#451).
int repair_black_cells(editor::Document& doc);

}  // namespace oa4::mapgen
