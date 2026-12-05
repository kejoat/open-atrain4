#include "oa4/editor_ui/preview.hpp"

#include <cstdlib>

#include "oa4/formats/sprites.hpp"
#include "oa4/world/sprite_resolver.hpp"

namespace oa4::editor_ui {

namespace {

constexpr std::size_t kFlatMask = 4;  // the renderer's mask for flat cells

// Upper half of a diamond `side` pixels wide: rows 0 .. side / 4 - 1, 1 inside, 2 on the outline (the mesh line).
void diamond_mask(std::vector<std::uint8_t>& masks, std::size_t index, std::size_t side) {
    const std::size_t rows = side / 4;
    const std::size_t half = side / 2;
    for (std::size_t r = 0; r < rows; ++r) {
        const std::size_t w = 2 * (r + 1);
        for (std::size_t c = half - w; c < half + w; ++c) {
            const bool edge = c == half - w || c + 1 == half + w;
            masks[index * side * side + r * side + c] = edge ? 2 : 1;
        }
    }
}

}  // namespace

PreviewSet make_preview_set() {
    PreviewSet p;
    render::MapGraphics& g = p.graphics;
    g.sprites.resize(formats::kSpriteCount);
    for (formats::Sprite& s : g.sprites) {
        s.image.width = 32;
        s.image.height = 0;
    }
    g.masks.assign(render::kSlopeMaskCount * render::kSlopeMaskBytes, 0);
    g.masks16.assign(render::kSlopeMaskCount * render::kHalfMaskBytes, 0);
    for (std::size_t m = 0; m < render::kSlopeMaskCount; ++m) {
        diamond_mask(g.masks, m, render::kSlopeMaskSide);
        diamond_mask(g.masks16, m, render::kHalfMaskSide);
    }
    g.tv.assign(world::kTotalSpriteIds, world::kNoMirror);
    g.wide.assign(world::kTotalSpriteIds, 1);

    world::ViewTables& v = p.tables.view;
    v.slope_shape.fill(kFlatMask);
    v.shape_y.fill(0);
    v.shape_height.fill(8);
    v.wall_left = {24, 20, 16, 12, 8};
    v.wall_right = {24, 20, 16, 12, 8};
    v.wall_bottom = {32, 28, 24, 20, 16};
    for (std::size_t i = 0; i < v.slope_colours.size(); ++i) {
        v.slope_colours[i] = static_cast<std::uint16_t>(0x80 + i);
    }
    for (std::size_t i = 0; i < v.slope_colour_index.size(); ++i) {
        // Colour index by slope pattern i - 40: steeper patterns get darker entries of the shade row.
        v.slope_colour_index[i] = static_cast<std::int16_t>(std::abs(static_cast<int>(i) - 40) % 17);
    }
    v.season_shift = 4;
    for (std::size_t i = 0; i < v.rotate_remap.size(); ++i) {
        v.rotate_remap[i] = static_cast<std::uint8_t>(i);
    }

    // Palette: black, greens for the ground (0x1E/0x1F), browns for soil, a green-to-grey ramp for slopes.
    auto& c = p.palette.colors;
    const auto set = [&](std::size_t i, std::uint8_t r, std::uint8_t gr, std::uint8_t b) { c[i] = {r, gr, b}; };
    for (std::size_t i = 0; i < c.size(); ++i) {
        const auto grey = static_cast<std::uint8_t>(i);
        set(i, grey, grey, grey);
    }
    set(0, 0, 0, 0);
    set(0x1E, 70, 120, 60);
    set(0x1F, 96, 150, 80);
    set(0x67, 130, 95, 60);
    set(0x6B, 100, 70, 45);
    set(0x77, 60, 90, 55);
    set(0x78, 80, 80, 80);
    for (std::size_t i = 0; i < 68; ++i) {
        const auto shade = static_cast<std::uint8_t>(60 + (i % 17) * 6);
        set(0x80 + i, static_cast<std::uint8_t>(shade / 2), shade, static_cast<std::uint8_t>(shade / 3));
    }
    return p;
}

}  // namespace oa4::editor_ui
