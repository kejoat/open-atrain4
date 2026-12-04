#pragma once
// REMAKE APPROXIMATION of the satellite panel's small map. The original's satellite drawer is not specified yet
// (docs/spec/formats/maps.md "Open"; TODO(M3.3): replace this with the spec'd routine once it is reverse engineered).
// It is shown only with the remake extras switched on.
//
// What is approximated and where it comes from:
//  - geometry, observed on a raw capture of the original (Berlin start, satellite stage 3), not read from the code:
//    every cell is 2 x 1 pixels, staggered like the main view, i.e. cell (x, y) lies at
//    (area.x + 2 (x - first.x) + (y & 1), area.y + y - first.y); the area starts 17 pixels right of and 7 pixels
//    below the panel picture's corner; the visible part of the main view is outlined in white (index 0xFF);
//  - colours: our own rule, not the original's: the most frequent pixel index of the top-most sprite of the cell
//    (after the variant rules), the water sprite for water cells, otherwise the cell's terrain colour (flat ground
//    0x1F, slopes their slope colour from the terrain rules). Being palette indices, the colours follow the
//    season/hour palette like the main view.
#include <array>
#include <cstdint>
#include <optional>

#include "oa4/render/camera.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/world/game_tables.hpp"
#include "oa4/world/map_data.hpp"
#include "oa4/world/sprite_resolver.hpp"

namespace oa4::render {

inline constexpr std::int32_t kSatelliteCellWidth = 2;
inline constexpr std::uint8_t kSatelliteOutline = 0xFF;  // white in the map palettes
inline constexpr std::uint8_t kSatelliteGround = 0x1F;   // flat ground (maps.md "Terrain" step 7, colour 1)

struct SatelliteView {
    Rect area{};    // pixels of the small map on the canvas
    Point first{};  // cell at the area's top-left
    friend bool operator==(const SatelliteView&, const SatelliteView&) = default;
};

// Area of the small map inside a satellite panel picture placed at `panel` with `panel_width` (48, 96 or 160).
[[nodiscard]] Rect satellite_area(Point panel, std::int32_t panel_width) noexcept;
// First cell so that the main view (top-left `camera`, `view_cells` cells) sits in the middle, clamped to the map.
[[nodiscard]] Point satellite_first_cell(Rect area, const Camera& camera, Size view_cells) noexcept;
// Canvas pixel of the left half of a cell.
[[nodiscard]] Point satellite_pixel(const SatelliteView& view, Point cell) noexcept;
// Cell under a canvas pixel; nullopt outside the area or the map.
[[nodiscard]] std::optional<Point> satellite_cell_at(const SatelliteView& view, Point pixel) noexcept;

class SatelliteApprox {
public:
    // `graphics` must outlive this object. Throws formats::FormatError for inconsistent tables (like MapRenderer).
    SatelliteApprox(const MapGraphics& graphics, world::GameTables tables);

    // Palette index of a cell (rules at the top of this file).
    [[nodiscard]] std::uint8_t cell_colour(const world::MapData& map, int x, int y) const;
    // Draws the cells into view.area (clipped to it and the framebuffer) and outlines the main view
    // (top-left `camera`, `view_cells` cells).
    void draw(Framebuffer8& fb, const world::MapData& map, const SatelliteView& view, const Camera& camera,
              Size view_cells) const;

private:
    const MapGraphics& graphics_;
    world::GameTables tables_;
    world::SpriteResolver resolver_;
    std::array<std::uint8_t, formats::kSpriteCount> colours_{};  // most frequent index per sprite; 0 = empty sprite
};

}  // namespace oa4::render
