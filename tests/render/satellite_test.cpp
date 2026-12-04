// Satellite approximation (render/satellite.hpp, a remake stand-in until M3.3): geometry and the colour rule on
// synthetic sprites and maps; no game data.
#include "oa4/render/satellite.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

#include "oa4/formats/error.hpp"

using namespace oa4;
using render::Point;
using render::Rect;

namespace {

constexpr std::uint8_t kOld = 0xEE;

// Sprite i: 2 x 2 pixels of index (i % 200) + 20 (column 0 transparent).
render::MapGraphics make_graphics() {
    render::MapGraphics g;
    g.sprites.resize(formats::kSpriteCount);
    for (std::size_t i = 0; i < g.sprites.size(); ++i) {
        formats::Sprite& s = g.sprites[i];
        s.image.width = 2;
        s.image.height = 2;
        s.image.pixels = {0, static_cast<std::uint8_t>(i % 200 + 20), 0, static_cast<std::uint8_t>(i % 200 + 20)};
    }
    g.sprites[0x60].image = {};  // an empty sprite falls through to the level below
    g.masks.assign(render::kSlopeMaskCount * render::kSlopeMaskBytes, 0);
    g.tv.assign(world::kTotalSpriteIds, world::kNoMirror);
    return g;
}

world::MapFiles make_files() {
    world::MapFiles f;
    f.mb.assign(world::kMapCells, 1);
    f.mr.assign(world::kMapCells * 2, 0);
    f.mh.assign(world::kMapCells, 12);
    f.ma.assign(world::kMapCells, 0);
    f.db.assign(512 * 16, 0xFF);
    f.dr.assign(1024 * 12, 0xFF);
    f.dc.assign(3072, 0);
    f.av.assign(7168, 0);
    return f;
}

void set_type(world::MapFiles& f, int x, int y, std::uint8_t type) {
    f.mb[static_cast<std::size_t>(y * 128 + x)] = type;
}

constexpr std::uint8_t colour_of(int id) {
    return static_cast<std::uint8_t>(id % 200 + 20);
}

}  // namespace

TEST_CASE("satellite approximation: area and first cell", "[render][satellite]") {
    CHECK(render::satellite_area({480, 16}, 160) == Rect{497, 23, 126, 121});
    CHECK(render::satellite_area({592, 16}, 48) == Rect{609, 23, 14, 121});
    const Rect area = render::satellite_area({480, 16}, 160);
    CHECK(render::satellite_first_cell(area, {.cell_x = 8, .cell_y = 0}, {14, 54}) == Point{0, 0});
    CHECK(render::satellite_first_cell(area, {.cell_x = 50, .cell_y = 3}, {14, 54}) == Point{26, 0});
    CHECK(render::satellite_first_cell(area, {.cell_x = 100, .cell_y = 70}, {14, 54}) == Point{65, 7});
}

TEST_CASE("satellite approximation: cells are 2 x 1 pixels, odd rows shifted by one", "[render][satellite]") {
    const render::SatelliteView v{.area = {10, 10, 20, 8}, .first = {3, 4}};
    CHECK(render::satellite_pixel(v, {3, 4}) == Point{10, 10});
    CHECK(render::satellite_pixel(v, {3, 5}) == Point{11, 11});
    CHECK(render::satellite_pixel(v, {5, 6}) == Point{14, 12});
    CHECK(render::satellite_cell_at(v, {10, 10}) == Point{3, 4});
    CHECK(render::satellite_cell_at(v, {11, 10}) == Point{3, 4});
    CHECK(render::satellite_cell_at(v, {10, 11}) == Point{2, 5});  // right half of the shifted cell 2
    CHECK(render::satellite_cell_at(v, {12, 11}) == Point{3, 5});
    CHECK_FALSE(render::satellite_cell_at(v, {9, 10}).has_value());   // outside the area
    CHECK_FALSE(render::satellite_cell_at(v, {10, 18}).has_value());  // below the area
    const render::SatelliteView edge{.area = {0, 0, 20, 8}, .first = {0, 0}};
    CHECK_FALSE(render::satellite_cell_at(edge, {0, 1}).has_value());  // left of cell 0 in an odd row
    for (int y = 4; y < 12; ++y) {
        for (int x = 3; x < 12; ++x) {
            const Point p = render::satellite_pixel(v, {x, y});
            if (v.area.contains(p)) {
                CHECK(render::satellite_cell_at(v, p) == Point{x, y});
            }
        }
    }
}

TEST_CASE("satellite approximation: colour of the top-most sprite, water, track, ground", "[render][satellite]") {
    const render::MapGraphics g = make_graphics();
    world::MapFiles f = make_files();
    f.db[2 * 16 + 3] = 0x20;  // type 2: one sprite at the ground level
    f.db[3 * 16 + 3] = 0x20;  // type 3: and a higher one
    f.db[3 * 16 + 5] = 0x40;
    f.db[4 * 16 + 3] = 0x34;  // type 4: water
    f.db[5 * 16 + 3] = 0x20;  // type 5: an empty sprite on top falls through
    f.db[5 * 16 + 4] = 0x60;
    f.db[6 * 16 + 2] = 0x36;  // type 6: only soil below ground -> ground colour
    set_type(f, 1, 0, 2);
    set_type(f, 2, 0, 3);
    set_type(f, 3, 0, 4);
    set_type(f, 4, 0, 5);
    set_type(f, 5, 0, 6);
    set_type(f, 6, 0, 2);
    f.dr[7 * 12 + 3] = 0x50;  // track entry 7 on cell (6, 0): drawn after the cell sprite, so it wins
    f.mr[2 * 6] = 7;
    const world::MapData map = world::MapData::from_files(f, "synthetic");
    const render::SatelliteApprox sat(g, world::GameTables{});
    CHECK(sat.cell_colour(map, 0, 0) == render::kSatelliteGround);
    CHECK(sat.cell_colour(map, 1, 0) == colour_of(0x20));
    CHECK(sat.cell_colour(map, 2, 0) == colour_of(0x40));
    CHECK(sat.cell_colour(map, 3, 0) == colour_of(0x34));
    CHECK(sat.cell_colour(map, 4, 0) == colour_of(0x20));
    CHECK(sat.cell_colour(map, 5, 0) == render::kSatelliteGround);
    CHECK(sat.cell_colour(map, 6, 0) == colour_of(0x50));
}

TEST_CASE("satellite approximation: bare slopes take the main view's slope colour", "[render][satellite]") {
    const render::MapGraphics g = make_graphics();
    world::MapFiles f = make_files();
    f.mh[10 * 128 + 10] = 14;  // raises the left corner of cell (10, 10)
    world::GameTables t;
    t.view.slope_colours.fill(0x80);
    const render::SatelliteApprox sat(g, t);
    const world::MapData map = world::MapData::from_files(f, "synthetic");
    CHECK(sat.cell_colour(map, 10, 10) == 0x80);
    CHECK(sat.cell_colour(map, 20, 20) == render::kSatelliteGround);  // flat
    world::GameTables bad;
    bad.view.slope_colour_index[3] = 17;
    CHECK_THROWS_AS(render::SatelliteApprox(g, bad), formats::FormatError);
}

TEST_CASE("satellite approximation: drawing stays in the area and outlines the main view", "[render][satellite]") {
    const render::MapGraphics g = make_graphics();
    const world::MapData map = world::MapData::from_files(make_files(), "synthetic");
    const render::SatelliteApprox sat(g, world::GameTables{});
    render::Framebuffer8 fb({64, 40}, kOld);
    const render::SatelliteView v{.area = {10, 10, 20, 8}, .first = {0, 0}};
    sat.draw(fb, map, v, {.cell_x = 0, .cell_y = 0}, {2, 3});
    // Outline x 10..14, y 10..12.
    CHECK(fb.at({10, 10}) == render::kSatelliteOutline);
    CHECK(fb.at({14, 12}) == render::kSatelliteOutline);
    CHECK(fb.at({12, 11}) == render::kSatelliteGround);  // inside the outline
    CHECK(fb.at({20, 14}) == render::kSatelliteGround);  // cell (5, 4)
    CHECK(fb.at({10, 15}) == kOld);                      // odd row: cell 0 starts one pixel to the right
    CHECK(fb.at({11, 15}) == render::kSatelliteGround);
    CHECK(fb.at({9, 12}) == kOld);   // left of the area
    CHECK(fb.at({30, 12}) == kOld);  // right of the area
    CHECK(fb.at({12, 18}) == kOld);  // below the area
}
