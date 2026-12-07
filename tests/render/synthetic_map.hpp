// A small synthetic map world for the whole-map picture tests (issue #125): sprites, masks, tables and a map with
// varied ground, no game data. The pieces are those of map_view_test.cpp with a map whose cells differ.
#pragma once

#include <cstdint>

#include "oa4/formats/sprites.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/world/game_tables.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::test {

inline render::MapGraphics synthetic_graphics() {
    render::MapGraphics g;
    g.sprites.resize(formats::kSpriteCount);
    for (std::size_t i = 0; i < g.sprites.size(); ++i) {
        formats::Sprite& s = g.sprites[i];
        s.y_offset = static_cast<std::uint16_t>(i % 4);
        s.image.width = 32;
        s.image.height = i == 5 ? 0 : 4;
        s.image.pixels.assign(static_cast<std::size_t>(32) * s.image.height, static_cast<std::uint8_t>(i % 200 + 20));
        for (std::uint32_t row = 0; row < s.image.height; ++row) {
            s.image.pixels[static_cast<std::size_t>(row) * 32] = 0;
        }
    }
    g.masks.assign(render::kSlopeMaskCount * render::kSlopeMaskBytes, 0);
    for (std::size_t row = 0; row < 8; ++row) {
        for (std::size_t col = 0; col < 32; ++col) {
            g.masks[4 * render::kSlopeMaskBytes + row * 32 + col] = row == 0 ? 2 : 1;
        }
    }
    g.tv.assign(world::kTotalSpriteIds, world::kNoMirror);
    g.wide.assign(world::kTotalSpriteIds, 1);
    g.masks16.assign(render::kSlopeMaskCount * render::kHalfMaskBytes, 0);
    return g;
}

inline world::GameTables synthetic_tables() {
    world::GameTables t;
    world::ViewTables& v = t.view;
    v.slope_shape.fill(4);
    v.shape_y.fill(0);
    v.shape_height.fill(8);
    v.wall_left = {24, 20, 16, 12, 8};
    v.wall_right = {24, 20, 16, 12, 8};
    v.wall_bottom = {32, 28, 24, 20, 16};
    for (std::size_t i = 0; i < v.slope_colours.size(); ++i) {
        v.slope_colours[i] = static_cast<std::uint16_t>(0x80 + i);
    }
    for (std::size_t i = 0; i < v.slope_colour_index.size(); ++i) {
        v.slope_colour_index[i] = static_cast<std::int16_t>(i % 17);
    }
    v.terrain_ids = {0x0D, 0x0E, 0x2E, 0x2F, 0x10, 0x11, 0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0x34, 0x35};
    for (std::size_t i = 0; i < v.water_rows.size(); ++i) {
        v.water_rows[i] = static_cast<std::uint16_t>(i % 4);
    }
    v.towers[2].variant = 6;
    for (std::size_t i = 0; i < world::kTowerStoreys; ++i) {
        v.towers[2].storey[i] = static_cast<std::uint8_t>(i + 1);
    }
    v.roof_growing[2] = 0x115;
    v.roof_done[2] = 0x117;
    v.track_kind[0x60] = 1;
    v.track_kind[0x62] = 5;
    v.season_shift = 4;
    for (std::size_t i = 0; i < v.rotate_remap.size(); ++i) {
        v.rotate_remap[i] = static_cast<std::uint8_t>(i);
    }
    return t;
}

// Cell types 1..3 by a fixed pattern (every type shows a sprite at level 3, a different one each), heights 10..14 so
// the ground has slopes and walls.
inline world::MapFiles synthetic_files() {
    world::MapFiles f;
    f.mb.assign(world::kMapCells, 1);
    f.mr.assign(world::kMapCells * 2, 0);
    f.mh.assign(world::kMapCells, 12);
    f.ma.assign(world::kMapCells, 0);
    f.db.assign(512 * 16, 0xFF);
    f.dr.assign(1024 * 12, 0xFF);
    f.dc.assign(3072, 0);
    f.av.assign(7168, 0);
    f.db[1 * 16 + 3] = 7;
    f.db[2 * 16 + 3] = 9;
    f.db[3 * 16 + 3] = 11;
    for (std::size_t i = 0; i < world::kMapCells; ++i) {
        const std::size_t x = i % 128;
        const std::size_t y = i / 128;
        f.mb[i] = static_cast<std::uint8_t>(1 + (x * 7 + y * 13) % 3);
        f.mh[i] = static_cast<std::uint8_t>(10 + (x + 2 * y) % 5);
    }
    return f;
}

}  // namespace oa4::test
