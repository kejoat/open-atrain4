// Map view rules (docs/spec/formats/maps.md) on synthetic sprites, masks, tables and maps; no game data.
#include "oa4/render/map_view.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "oa4/formats/error.hpp"

using namespace oa4;
using render::MapDrawCall;

namespace {

constexpr int kTestX = 10;  // the cell under test; the view starts at cell (8, 0) like the Berlin start
constexpr int kTestY = 46;
constexpr int kCellX = 80;  // its screen position: X = 2 * 32 + 0 + 32 - 16, Y = 45 * 8 + 16
constexpr int kCellY = 376;
constexpr std::uint16_t kEmpty = 5;  // sprite with height 0: the filler of every other cell
constexpr std::uint8_t kOldPixel = 0xEE;

// Sprite i: 2 rows (0x3F: 3 rows), y offset i % 4, every pixel (i % 200) + 20 except column 0 (transparent).
render::MapGraphics make_graphics() {
    render::MapGraphics g;
    g.sprites.resize(formats::kSpriteCount);
    for (std::size_t i = 0; i < g.sprites.size(); ++i) {
        formats::Sprite& s = g.sprites[i];
        s.y_offset = static_cast<std::uint16_t>(i % 4);
        s.image.width = 32;
        s.image.height = i == kEmpty ? 0 : (i == 0x3F ? 3 : 2);
        s.image.pixels.assign(static_cast<std::size_t>(32) * s.image.height, static_cast<std::uint8_t>(i % 200 + 20));
        for (std::uint32_t row = 0; row < s.image.height; ++row) {
            s.image.pixels[static_cast<std::size_t>(row) * 32] = 0;
        }
    }
    g.masks.assign(render::kSlopeMaskCount * render::kSlopeMaskBytes, 0);
    for (std::size_t row = 0; row < 8; ++row) {  // mask 4: row 0 value 2, rows 1..7 value 1
        for (std::size_t col = 0; col < 32; ++col) {
            g.masks[4 * render::kSlopeMaskBytes + row * 32 + col] = row == 0 ? 2 : 1;
        }
    }
    g.tv.assign(world::kTotalSpriteIds, world::kNoMirror);
    return g;
}

world::GameTables make_tables() {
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
    return t;
}

// Every cell is type 1 (level 3 = the empty sprite, flat ground: no terrain); the test cell gets type 2.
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
    f.db[1 * 16 + 3] = kEmpty;
    f.db[2 * 16 + 3] = kEmpty;
    f.mb[kTestY * 128 + kTestX] = 2;
    return f;
}

void set_db(world::MapFiles& f, int level, std::uint8_t id) {
    f.db[2 * 16 + static_cast<std::size_t>(level)] = id;
}

struct Result {
    render::Framebuffer8 fb;
    std::vector<MapDrawCall> trace;
    // Draw calls of the test cell only.
    [[nodiscard]] std::vector<MapDrawCall> cell() const {
        std::vector<MapDrawCall> out;
        std::ranges::copy_if(trace, std::back_inserter(out),
                             [](const MapDrawCall& c) { return c.cell_x == kTestX && c.cell_y == kTestY; });
        return out;
    }
};

Result draw(const world::MapFiles& files, const render::MapViewState& state = {},
            const render::MapGraphics& graphics = make_graphics(), const world::GameTables& tables = make_tables()) {
    Result r{render::Framebuffer8({640, 480}, kOldPixel), {}};
    render::MapRenderer renderer(graphics, tables);
    renderer.set_trace(&r.trace);
    renderer.draw(r.fb, world::MapData::from_files(files, "synthetic"), {.cell_x = 8, .cell_y = 0}, state);
    return r;
}

MapDrawCall sprite(int level, std::uint16_t id, int x, int y, bool mirrored = false) {
    return {.kind = MapDrawCall::Kind::sprite,
            .cell_x = kTestX,
            .cell_y = kTestY,
            .level = level,
            .id = id,
            .at = {x, y},
            .mirrored = mirrored};
}

// Top-left y of a sprite at `level` before its own y offset.
constexpr int level_y(int level) {
    return kCellY - 16 - 16 * level;
}

}  // namespace

TEST_CASE("map view geometry: redraw range and cell positions", "[render][mapview]") {
    const render::MapViewport main{.cell_x = 8, .cell_y = 0};
    CHECK(render::redraw_cells(main) == render::CellRange{8, 24, -1, 86});
    CHECK(render::cell_screen_position(main, 8, 0) == render::Point{16, 8});
    CHECK(render::cell_screen_position(main, 9, 1) == render::Point{64, 16});
    CHECK(render::cell_screen_position(main, kTestX, kTestY) == render::Point{kCellX, kCellY});
    const render::MapViewport corner{.cell_x = 120, .cell_y = 110};
    const render::CellRange r = render::redraw_cells(corner);
    CHECK(r.x1 == 127);  // row/column 127 is never drawn
    CHECK(r.y1 == 127);
}

TEST_CASE("map view: the remake's pixel scroll moves the picture and visits one more column", "[render][mapview]") {
    const render::MapViewport plain{.cell_x = 8, .cell_y = 0};
    const render::MapViewport scrolled{.cell_x = 8, .cell_y = 0, .scroll = {5, 3}};
    CHECK(render::cell_screen_position(scrolled, kTestX, kTestY) == render::Point{kCellX - 5, kCellY - 3});
    CHECK(render::redraw_cells(scrolled).x1 == render::redraw_cells(plain).x1 + 1);
    CHECK(render::redraw_cells(render::MapViewport{.cell_x = 8, .cell_y = 0, .scroll = {0, 3}}) ==
          render::redraw_cells(plain));

    world::MapFiles f = make_files();
    set_db(f, 3, 0x20);
    Result r{render::Framebuffer8({640, 480}, kOldPixel), {}};
    const render::MapGraphics graphics = make_graphics();
    render::MapRenderer renderer(graphics, make_tables());
    renderer.set_trace(&r.trace);
    renderer.draw(r.fb, world::MapData::from_files(f, "synthetic"), scrolled);
    REQUIRE(r.cell() == std::vector{sprite(3, 0x20, kCellX - 5, level_y(3) - 3)});
    CHECK(r.fb.at({kCellX - 4, level_y(3) - 3}) == 0x20 + 20);
    CHECK(r.fb.at({31, 100}) == kOldPixel);  // the clip rectangle still holds
}

TEST_CASE("map view: a level sprite lands at (X, Y - 16 - 16 L + offset), index 0 is transparent",
          "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 3, 0x20);
    const Result r = draw(f);
    REQUIRE(r.cell() == std::vector{sprite(3, 0x20, kCellX, level_y(3) + 0)});
    CHECK(r.fb.at({kCellX + 1, level_y(3)}) == 0x20 + 20);
    CHECK(r.fb.at({kCellX, level_y(3)}) == kOldPixel);
    CHECK(r.fb.at({kCellX + 1, level_y(3) + 2}) == kOldPixel);
}

TEST_CASE("map view: pixels outside the redraw rectangle stay untouched", "[render][mapview]") {
    world::MapFiles f = make_files();
    for (std::size_t i = 0; i < 16; ++i) {
        f.db[1 * 16 + i] = 0x21;  // every cell draws something on every level
    }
    const Result r = draw(f);
    CHECK(r.fb.at({0, 0}) == kOldPixel);
    CHECK(r.fb.at({31, 100}) == kOldPixel);
    CHECK(r.fb.at({480, 100}) == kOldPixel);
    CHECK(r.fb.at({100, 15}) == kOldPixel);
    CHECK(r.fb.at({100, 448}) == kOldPixel);
    CHECK(r.fb.at({100, 441}) == 0x21 + 20);  // rows 8 y + 1 - 16 L: row 441 = cell row 56 + 2 L
}

TEST_CASE("map view: TV.DAT mirroring", "[render][mapview]") {
    render::MapGraphics g = make_graphics();
    g.tv[0x21] = 2;  // id 0x21 is sprite 2 mirrored, with sprite 2's offset
    world::MapFiles f = make_files();
    set_db(f, 3, 0x21);
    const Result r = draw(f, {}, g);
    REQUIRE(r.cell() == std::vector{sprite(3, 2, kCellX, level_y(3) + 2, true)});
    CHECK(r.fb.at({kCellX, level_y(3) + 2}) == 2 + 20);
    CHECK(r.fb.at({kCellX + 31, level_y(3) + 2}) == kOldPixel);
}

TEST_CASE("map view: sprite filter for soil, 0x0F and the deepest level", "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 1, 0x36);   // soil: only at the deepest level
    set_db(f, 2, 0x0F);   // only at L >= D
    set_db(f, 15, 0xBD);  // L == D: 0xBD -> 9
    const Result r = draw(f);
    REQUIRE(r.cell() == std::vector{sprite(15, 9, kCellX, level_y(15) + 1)});
}

TEST_CASE("map view: season shift of ids 0 and 1, variants, special ids", "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 3, 1);
    set_db(f, 4, 0x30);  // scatter kind 0x1E: h(10, 46) = 3 * 10 / 3 + 838 / 7 = 129 -> 0x30 + 0
    set_db(f, 5, 0x38);  // -> 0x0C
    set_db(f, 6, 0xC7);  // -> DS:0x61B4
    render::MapViewState state;
    state.season_shift = 6;
    state.sprite_c7 = 0x44;
    const Result r = draw(f, state);
    REQUIRE(r.cell() == std::vector{sprite(3, 7, kCellX, level_y(3) + 3), sprite(4, 0x30, kCellX, level_y(4) + 0),
                                    sprite(5, 0x0C, kCellX, level_y(5) + 0), sprite(6, 0x44, kCellX, level_y(6) + 0)});
}

TEST_CASE("map view: composite 0x1F, water frames and the MH-shifted ids", "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 3, 0x1F);
    set_db(f, 4, 0x72);  // water: f = MH >> 6 = 2, r = water_rows[4 * 2 + 2] = 2
    f.mh[kTestY * 128 + kTestX] = 12 | 0x80;
    const Result r = draw(f);
    const int y3 = level_y(3);
    const int y4 = level_y(4);
    // 0x3F has 3 rows: the first 3 - r rows at y + offset(0x3F) + r, then 0x72 four pixels per frame higher.
    REQUIRE(r.cell() == std::vector{sprite(3, 1, kCellX, y3 + 1), sprite(3, 0x1F, kCellX, y3 + 3 + 8),
                                    sprite(3, 0x1F, kCellX, y3 + 3), sprite(4, 0x3F, kCellX, y4 + 3 + 2),
                                    sprite(4, 0x72, kCellX, y4 + 2 - 8)});
    CHECK(r.fb.at({kCellX + 1, y4 + 3 + 2}) == 0x3F + 20);
    CHECK(r.fb.at({kCellX + 1, y4 + 3 + 3}) != 0x3F + 20);  // only one row of the overlay

    // Ids 0x14C..0x18B with id % 16 >= 12 move down by (id % 16 - f - 12) * 4; such ids come from building pieces.
    world::GameTables t = make_tables();
    t.modes[0] = 2;
    t.footprints[0] = 0x11;
    t.pieces = {0x14E};
    world::MapFiles g = make_files();
    set_db(g, 3, 0xA8);
    g.mh[kTestY * 128 + kTestX] = 12 | 0x40;  // f = 1: (14 - 1 - 12) * 4 = 4
    const Result shifted = draw(g, {}, make_graphics(), t);
    REQUIRE(shifted.cell() == std::vector{sprite(3, 0x14E, kCellX, level_y(3) + 4 + 2)});
}

TEST_CASE("map view: office tower storeys and roof", "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 3, 0x98);                  // k = 2
    f.ma[kTestY * 128 + kTestX] = 0x31;  // 2 storeys, 1 built of 3: growing roof 0x115 -> 0x100 since (x + y) % 9 == 2
    const Result r = draw(f);
    REQUIRE(r.cell() == std::vector{sprite(3, 0x0B, kCellX, level_y(3) + 3), sprite(3, 0x101, kCellX, level_y(3) + 1),
                                    sprite(4, 0x102, kCellX, level_y(4) + 2), sprite(5, 0x100, kCellX, level_y(5))});

    f.ma[kTestY * 128 + kTestX] = 0x08;  // 1 storey, not growing, bit 3: roof 0x117
    const Result done = draw(f);
    REQUIRE(done.cell().size() == 3);
    CHECK(done.cell().back() == sprite(4, 0x117, kCellX, level_y(4) + 3));
}

TEST_CASE("map view: track pieces, split kinds and vehicles", "[render][mapview]") {
    world::MapFiles f = make_files();
    const std::size_t i = kTestY * 128 + kTestX;
    f.mr[2 * i] = 1;          // track entry 1
    f.dr[1 * 12 + 3] = 0x60;  // kind 1: drawn after the level sprite
    f.dr[1 * 12 + 4] = 0x62;  // kind 5: 0x61, the vehicles, 0x62
    set_db(f, 3, 0x20);
    f.at.assign(world::kVehicleSlots * world::kVehicleRecordSize, 0);
    f.at[0] = 1;       // active
    f.at[0x17] = 1;    // one car
    f.at[2] = kTestX;  // at the test cell, level 4
    f.at[3] = kTestY;
    f.at[4] = 4;
    f.at[0x27] = 0x02;  // sprite 0x142
    const Result r = draw(f);
    REQUIRE(r.cell() == std::vector{sprite(3, 0x20, kCellX, level_y(3)), sprite(3, 0x60, kCellX, level_y(3)),
                                    sprite(4, 0x61, kCellX, level_y(4) + 1), sprite(4, 0x142, kCellX, level_y(4) + 2),
                                    sprite(4, 0x62, kCellX, level_y(4) + 2)});
}

TEST_CASE("map view: vehicle recolouring by model colour code", "[render][mapview]") {
    world::GameTables t = make_tables();
    t.view.car_colour[5] = 0xC4;  // class 5
    t.view.car_colour[6] = 0x77;  // not a known code: undefined in the original, pixels stay
    for (std::size_t i = 0; i < 4; ++i) {
        t.view.recolour_low[20 + i] = static_cast<std::uint8_t>(0xE0 + i);
        t.view.recolour_high[20 + i] = static_cast<std::uint8_t>(0xE8 + i);
    }
    CHECK(render::recolour_vehicle_pixel(t.view, 5, 0x11) == 0xE1);
    CHECK(render::recolour_vehicle_pixel(t.view, 5, 0xEF) == 0xEB);
    CHECK(render::recolour_vehicle_pixel(t.view, 5, 0x14) == 0x14);
    CHECK(render::recolour_vehicle_pixel(t.view, 5, 0xEB) == 0xEB);
    CHECK(render::recolour_vehicle_pixel(t.view, 0, 0x11) == 0x11);  // code 0: none
    CHECK(render::recolour_vehicle_pixel(t.view, 6, 0x11) == 0x11);
    CHECK(render::recolour_vehicle_pixel(t.view, 200, 0x11) == 0x11);  // model beyond the table

    render::MapGraphics g = make_graphics();
    formats::Sprite& car = g.sprites[0x142];
    car.image.height = 3;  // a third row sticks out below the track piece drawn over it
    car.image.pixels.assign(96, 0);
    car.image.pixels[64 + 1] = 0x11;
    car.image.pixels[64 + 2] = 0xEE;
    car.image.pixels[64 + 3] = 0x50;
    world::MapFiles f = make_files();
    const std::size_t i = kTestY * 128 + kTestX;
    f.mr[2 * i] = 1;
    f.dr[1 * 12 + 3] = 0x60;
    f.dr[1 * 12 + 4] = 0x62;
    set_db(f, 3, 0x20);
    f.at.assign(world::kVehicleSlots * world::kVehicleRecordSize, 0);
    f.at[0] = 1;
    f.at[1] = 5;  // model
    f.at[0x17] = 1;
    f.at[2] = kTestX;
    f.at[3] = kTestY;
    f.at[4] = 4;
    f.at[0x27] = 0x02;
    const Result r = draw(f, {}, g, t);
    const int y = level_y(4) + 2 + 2;
    CHECK(r.fb.at({kCellX + 1, y}) == 0xE1);
    CHECK(r.fb.at({kCellX + 2, y}) == 0xEA);
    CHECK(r.fb.at({kCellX + 3, y}) == 0x50);
}

TEST_CASE("map view: flat empty ground gets terrain", "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 3, 0xFF);  // empty level 3 on flat ground: terrain with p7 = 0 (three equal corners)
    const Result r = draw(f);
    const auto calls = r.cell();
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].kind == MapDrawCall::Kind::terrain);
    CHECK(calls[0].level == 3);
    CHECK(calls[0].corners == std::array{12, 12, 12, 12});
    CHECK(calls[0].flags == std::array{0, 0, 2, 1, 0});
    // Surface rows Y - 48 .. Y - 41 (row 0 value 2 -> 0x1E, others 0x1F), then 8 wall rows 0x1F.
    CHECK(r.fb.at({kCellX, kCellY - 48}) == 0x1E);
    CHECK(r.fb.at({kCellX + 31, kCellY - 47}) == 0x1F);
    CHECK(r.fb.at({kCellX + 5, kCellY - 33}) == 0x1F);
    CHECK(r.fb.at({kCellX + 5, kCellY - 32}) == kOldPixel);
}

TEST_CASE("terrain shape: masks, walls and colours", "[render][mapview]") {
    const world::GameTables tables = make_tables();
    const world::ViewTables& t = tables.view;
    const render::TerrainShape flat = render::terrain_shape(t, {12, 12, 12, 12}, {}, false, 4, 100);
    REQUIRE(flat.visible);
    CHECK(flat.halves[0] == render::TerrainHalf{4, 100 - 48, 8, 8, 1, 1});
    CHECK(flat.halves[1] == flat.halves[0]);
    CHECK(flat.flag == 4);

    // Top corner one level up: left = right = bottom -> surfaces C(d2 - d1 - 9 d0), walls u; shade row 2.
    const render::TerrainShape top = render::terrain_shape(t, {16, 12, 12, 12}, {.p7 = 1}, false, 4, 100);
    const int c = 0x80 + 17 * 2 + ((-36 + 40) % 17);
    CHECK(top.halves[0].surface_colour == c);
    CHECK(top.halves[1].surface_colour == c);
    CHECK(top.halves[0].wall_colour == 1);
    CHECK(top.halves[0].top == 100 - 64);

    CHECK_FALSE(render::terrain_shape(t, {20, 12, 12, 12}, {}, false, 4, 100).visible);  // more than 4 quarters
    CHECK_FALSE(render::terrain_shape(t, {8, 8, 8, 8}, {}, true, 4, 100).visible);       // under water

    // One corner below level 3 (p13): the bottom corner marks both walls as soil, the flag becomes 1.
    const render::TerrainShape soil = render::terrain_shape(t, {12, 12, 12, 11}, {.p7 = 1, .p13 = 1}, false, 4, 100);
    CHECK(soil.halves[0].wall_colour == 0x67);
    CHECK(soil.halves[1].wall_colour == 0x67);
    CHECK(soil.flag == 1);
}

TEST_CASE("terrain surface pixels", "[render][mapview]") {
    CHECK(render::terrain_surface_pixel(2, 1, 4) == 0x1E);
    CHECK(render::terrain_surface_pixel(2, 1, 0) == 0x1F);
    CHECK(render::terrain_surface_pixel(1, 1, 4) == 0x1F);
    CHECK(render::terrain_surface_pixel(2, 0x67, 1) == 0x6B);
    CHECK(render::terrain_surface_pixel(1, 0x67, 1) == 0x67);
    CHECK(render::terrain_surface_pixel(2, 0x85, 4) == 0x77);
    CHECK(render::terrain_surface_pixel(2, 0x85, 0) == 0x85);
    CHECK(render::terrain_surface_pixel(1, 0x85, 4) == 0x85);
}

TEST_CASE("map view rejects bad input", "[render][mapview]") {
    const render::MapGraphics g = make_graphics();
    world::GameTables bad = make_tables();
    bad.view.slope_shape[3] = 9;
    CHECK_THROWS_AS(render::MapRenderer(g, bad), formats::FormatError);
    render::MapRenderer renderer(g, make_tables());
    render::Framebuffer8 fb({640, 480});
    const world::MapData map = world::MapData::from_files(make_files(), "synthetic");
    render::MapViewport view{.cell_x = 8, .cell_y = 0};
    view.deepest_level = 16;
    CHECK_THROWS_AS(renderer.draw(fb, map, view), formats::FormatError);
}
