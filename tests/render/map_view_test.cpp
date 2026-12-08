// Map view rules (docs/spec/formats/maps.md) on synthetic sprites, masks, tables and maps; no game data. Covers the
// full-size view, the cut level D < 15, the half-size view, the 180 degree view and the mesh option.
#include "oa4/render/map_view.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "oa4/core/piece_layer.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/hd_image.hpp"
#include "oa4/render/hd_canvas.hpp"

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
    // Half size: WIDE.DAT parity 1 (rows 0, 2, ...) and MT.X16 mask 4 = row 0 value 2, rows 1..15 value 1.
    g.wide.assign(world::kTotalSpriteIds, 1);
    g.masks16.assign(render::kSlopeMaskCount * render::kHalfMaskBytes, 0);
    for (std::size_t row = 0; row < 16; ++row) {
        for (std::size_t col = 0; col < 16; ++col) {
            g.masks16[4 * render::kHalfMaskBytes + row * 16 + col] = row == 0 ? 2 : 1;
        }
    }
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
    for (std::size_t i = 0; i < v.rotate_remap.size(); ++i) {
        v.rotate_remap[i] = static_cast<std::uint8_t>(i);  // identity unless a test changes it
    }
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
            const render::MapGraphics& graphics = make_graphics(), const world::GameTables& tables = make_tables(),
            const render::MapViewport& view = {.cell_x = 8, .cell_y = 0}) {
    Result r{render::Framebuffer8({640, 480}, kOldPixel), {}};
    render::MapRenderer renderer(graphics, tables);
    renderer.set_trace(&r.trace);
    renderer.draw(r.fb, world::MapData::from_files(files, "synthetic"), view, state);
    return r;
}

Result draw_view(const world::MapFiles& files, const render::MapViewport& view,
                 const world::GameTables& tables = make_tables()) {
    return draw(files, {}, make_graphics(), tables, view);
}

void set_height(world::MapFiles& f, int x, int y, std::uint8_t h) {
    f.mh[static_cast<std::size_t>(y * 128 + x)] = h;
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

// The widescreen Filialen site preview (ui.md 13): window 78 moves with the centred bottom bar, so the map view's
// origin and its rectangle move together. The picture must be the Classic one, shifted (it was empty: the cell
// range was taken from the absolute rectangle).
TEST_CASE("map view: a view moved with its origin draws the same picture, shifted", "[render][mapview]") {
    world::MapFiles f = make_files();
    for (std::size_t i = 0; i < 16; ++i) {
        f.db[1 * 16 + i] = 0x21;  // every cell draws something on every level
    }
    set_db(f, 3, 0x20);
    const render::Point shift{320, 60};  // a 1280 x 540 canvas: the bar origin of the widescreen layout
    const render::Rect preview{456, 129, 128, 126};
    const render::MapViewport classic{.cell_x = 0, .cell_y = 20, .redraw = preview};
    const render::MapViewport moved{.cell_x = 0,
                                    .cell_y = 20,
                                    .origin = {32 + shift.x, 16 + shift.y},
                                    .redraw = {preview.x + shift.x, preview.y + shift.y, preview.w, preview.h}};
    CHECK(render::redraw_cells(moved) == render::redraw_cells(classic));

    const render::MapGraphics graphics = make_graphics();
    const world::GameTables tables = make_tables();
    render::MapRenderer renderer(graphics, tables);
    const world::MapData map = world::MapData::from_files(f, "synthetic");
    render::Framebuffer8 a({1280, 540}, kOldPixel);
    render::Framebuffer8 b({1280, 540}, kOldPixel);
    renderer.draw(a, map, classic);
    renderer.draw(b, map, moved);
    std::size_t drawn = 0;
    std::size_t different = 0;
    for (std::int32_t y = preview.y; y < preview.y + preview.h; ++y) {
        for (std::int32_t x = preview.x; x < preview.x + preview.w; ++x) {
            drawn += a.at({x, y}) != kOldPixel ? 1U : 0U;
            different += a.at({x, y}) != b.at({x + shift.x, y + shift.y}) ? 1U : 0U;
        }
    }
    CHECK(drawn > 0);
    CHECK(different == 0);
    CHECK(b.at({preview.x + shift.x - 1, preview.y + shift.y + 50}) == kOldPixel);  // the clip moved too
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

TEST_CASE("map view: mesh shift of ids 0 and 1, variants, special ids", "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 3, 1);
    set_db(f, 4, 0x30);  // scatter kind 0x1E: h(10, 46) = 3 * 10 / 3 + 838 / 7 = 129 -> 0x30 + 0
    set_db(f, 5, 0x38);  // -> 0x0C
    set_db(f, 6, 0xC7);  // -> DS:0x61B4
    render::MapViewState state;
    state.mesh = 6;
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

TEST_CASE("map view: office towers for every MA value", "[render][mapview][tower]") {
    // Sweeps all 256 MA bytes of a tower at ground level 3 against the spec (maps.md "Office towers"): the ground
    // sprite 0x0B, storey i at level 3 + i for n = (MA & 7) + 1 storeys, then the roof at level 3 + n: growing
    // (built < target) the word 0x115 (0x100 when (x + y) % 9 == 2), finished with bit 3 the word 0x117 (0x116 when
    // (x + y) % 11 == 6), else none. The test cell has (x + y) % 9 == 2 and % 11 != 6.
    static_assert((kTestX + kTestY) % 9 == 2 && (kTestX + kTestY) % 11 != 6);
    world::MapFiles f = make_files();
    set_db(f, 3, 0x98);  // k = 2
    const render::MapGraphics gfx = make_graphics();
    const world::GameTables tables = make_tables();
    for (unsigned ma = 0; ma < 256; ++ma) {
        f.ma[kTestY * 128 + kTestX] = static_cast<std::uint8_t>(ma);
        const Result r = draw(f, {}, gfx, tables);
        const int n = static_cast<int>(ma & 7U) + 1;
        const int hi = static_cast<int>((ma >> 4U) & 7U);
        std::vector<std::pair<int, std::uint16_t>> want{{3, 0x0B}};
        for (int i = 0; i < n; ++i) {
            want.emplace_back(3 + i, static_cast<std::uint16_t>(0x100 + (i + 1)));
        }
        if (static_cast<int>(ma & 7U) < hi) {
            want.emplace_back(3 + n, 0x100);
        } else if ((ma & 8U) != 0) {
            want.emplace_back(3 + n, 0x117);
        }
        std::vector<std::pair<int, std::uint16_t>> got;
        for (const MapDrawCall& c : r.cell()) {
            if (c.kind == MapDrawCall::Kind::sprite) {
                got.emplace_back(c.level, c.id);
            }
        }
        INFO("MA 0x" << std::hex << ma);
        CHECK(got == want);
    }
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

TEST_CASE("map view: flat empty ground gets terrain only with a corner above level 3", "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 3, 0xFF);  // empty level 3 on flat ground at level 3: no terrain part, nothing drawn
    CHECK(draw(f).cell().empty());

    // The whole map one level higher (corners 16): the empty level 4 gets terrain with p7 = 0 (three equal corners).
    f.mh.assign(world::kMapCells, 16);
    const Result r = draw(f);
    const auto calls = r.cell();
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].kind == MapDrawCall::Kind::terrain);
    CHECK(calls[0].level == 4);
    CHECK(calls[0].corners == std::array{16, 16, 16, 16});
    CHECK(calls[0].flags == std::array{0, 0, 2, 1, 0});
    // Surface rows Y - 64 .. Y - 57 (row 0 value 2 -> 0x1E with the mesh, others 0x1F), then 8 wall rows 0x1F; the
    // cells below draw later and cover the wall's lower rows.
    CHECK(r.fb.at({kCellX, kCellY - 64}) == 0x1E);
    CHECK(r.fb.at({kCellX + 31, kCellY - 63}) == 0x1F);

    // Mesh off (DS:0x0EE2 = 0): mask value 2 becomes 0x1F too.
    render::MapViewState no_mesh;
    no_mesh.mesh = 0;
    const Result plain = draw(f, no_mesh);
    CHECK(plain.fb.at({kCellX, kCellY - 64}) == 0x1F);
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

// --- deepest level D < 15 (maps.md "Deepest level D < 15") ---------------------------------------------------------

TEST_CASE("map view, cut: a cell above the cut becomes flat by capping and gets a terrain part", "[render][mapview]") {
    world::MapFiles f = make_files();
    f.mh.assign(world::kMapCells, 16);  // ground at level 4 everywhere
    set_db(f, 3, 0xFF);
    const Result r = draw_view(f, {.cell_x = 8, .cell_y = 0, .deepest_level = 3});
    const auto calls = r.cell();
    REQUIRE(calls.size() == 1);
    // m = min(4, D) = 3; the corners capped to 12 are flat, the raw ones above 12 keep the terrain; the raw lowest
    // level 4 > 3, so it is the slope call with the capped corners (p12 = 0, p11 = 0 below 15).
    CHECK(calls[0].kind == MapDrawCall::Kind::terrain);
    CHECK(calls[0].level == 3);
    CHECK(calls[0].corners == std::array{12, 12, 12, 12});
    CHECK(calls[0].flags == std::array{1, 0, 0, 0, 0});
}

TEST_CASE("map view, cut: soil only at L == D, nothing above D", "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 1, 0x36);  // soil: only at L == D
    set_db(f, 2, 0x0F);  // only at L >= D
    set_db(f, 4, 0x20);  // above the cut
    const Result r = draw_view(f, {.cell_x = 8, .cell_y = 0, .deepest_level = 2});
    REQUIRE(r.cell() == std::vector{sprite(2, 0x0F, kCellX, level_y(2) + 3)});
    const Result soil = draw_view(f, {.cell_x = 8, .cell_y = 0, .deepest_level = 1});
    REQUIRE(soil.cell() == std::vector{sprite(1, 0x36, kCellX, level_y(1) + 2)});
}

TEST_CASE("map view, cut: a tower storey at the cut level on ground at D shows as sprite 2", "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 3, 0x98);                  // k = 2, storey i = 0x101 + i
    f.ma[kTestY * 128 + kTestX] = 0x08;  // 1 storey, roof 0x117 when allowed
    const Result r = draw_view(f, {.cell_x = 8, .cell_y = 0, .deepest_level = 3});
    // The roof is not drawn: D equals the cell's lowest corner level.
    REQUIRE(r.cell() == std::vector{sprite(3, 0x0B, kCellX, level_y(3) + 3), sprite(3, 2, kCellX, level_y(3) + 2)});
}

TEST_CASE("map view, cut: the tower roof keeps the last storey's cut flag", "[render][mapview]") {
    world::MapFiles f = make_files();
    set_db(f, 3, 0x98);
    f.ma[kTestY * 128 + kTestX] = 0x09;  // 2 storeys (levels 3, 4), done, bit 3: roof 0x117 at level 5
    const Result r = draw_view(f, {.cell_x = 8, .cell_y = 0, .deepest_level = 4});
    REQUIRE(r.cell() == std::vector{sprite(3, 0x0B, kCellX, level_y(3) + 3), sprite(3, 0x101, kCellX, level_y(3) + 1),
                                    sprite(4, 0x102, kCellX, level_y(4) + 2),
                                    sprite(5, 0x117, kCellX, level_y(5) + 3)});
    // D = 3: the second storey lies above the cut and so does the roof's flag.
    const Result low = draw_view(f, {.cell_x = 8, .cell_y = 0, .deepest_level = 3});
    REQUIRE(low.cell() == std::vector{sprite(3, 0x0B, kCellX, level_y(3) + 3), sprite(3, 2, kCellX, level_y(3) + 2)});
}

// --- half size (maps.md "Half-size view") ----------------------------------------------------------------------------

TEST_CASE("map view, half size: cell range, sprite position and half sprites", "[render][mapview]") {
    CHECK(render::redraw_cells({.cell_x = 8, .cell_y = 0, .zoom = 2}) == render::CellRange{8, 39, -1, 127});
    CHECK(render::redraw_cells({.cell_x = 8, .cell_y = 40, .zoom = 2}).y1 == 127);
    CHECK(render::redraw_cells({.cell_x = 8, .cell_y = 0, .redraw = {32, 16, 448, 200}, .zoom = 2}).y1 ==
          2 * (216 / 8) + 30);

    world::MapFiles f = make_files();
    set_db(f, 3, 0x20);
    set_db(f, 4, 0x1F);  // composite: half sprite 1, half 0x1F four rows lower, half 0x1F
    const Result r = draw_view(f, {.cell_x = 8, .cell_y = 0, .zoom = 2});
    // Virtual X = 80, Yc - 16 = 312 (level 3) -> x = (80 - 32) / 2 + 32 = 56, y = (312 - 16) / 2 + 16 = 164; half
    // offsets (offset + 1) / 2: 0x20 -> 0, 1 -> 1, 0x1F -> 2.
    REQUIRE(r.cell() == std::vector{sprite(3, 0x20, 56, 164), sprite(4, 1, 56, 156 + 1),
                                    sprite(4, 0x1F, 56, 156 + 2 + 4), sprite(4, 0x1F, 56, 156 + 2)});
    CHECK(r.fb.at({57, 164}) == 0x20 + 20);  // 16 pixels wide, column 0 of the source pair (0, 1) is transparent
    CHECK(r.fb.at({56, 164}) == kOldPixel);
    CHECK(r.fb.at({72, 164}) == kOldPixel);  // nothing beyond 16 pixels
}

TEST_CASE("map view, half size: terrain halves", "[render][mapview]") {
    const world::GameTables tables = make_tables();
    world::ViewTables t = tables.view;
    t.half_shape_y.fill(3);
    const render::TerrainHalf full{.shape = 4, .top = 0, .rows = 8, .wall = 7, .surface_colour = 1, .wall_colour = 1};
    // top = y - yoffH[s] - 2 c_top + 9, rows (H + 1) / 2, wall (e + 1) / 2; the right half is 8 pixels further.
    CHECK(render::half_terrain(t, full, 12, 56, 187, false) == render::HalfTerrain{56, 187 - 3 - 24 + 9, 4, 4});
    CHECK(render::half_terrain(t, full, 12, 56, 187, true).x == 64);
    const render::TerrainHalf negative{.shape = 4, .rows = 0, .wall = -3};
    CHECK(render::half_terrain(t, negative, 0, 0, 0, false).wall == -1);  // C division

    // A flat map one level up: every cell draws terrain; the surface is drawn one row taller than its height and the
    // wall one row longer, and the clip includes the row below the view (y 448), reported as overflow.
    world::MapFiles f = make_files();
    f.mh.assign(world::kMapCells, 16);
    const render::MapGraphics g = make_graphics();
    render::MapRenderer renderer(g, make_tables());
    render::Framebuffer8 fb({640, 480}, kOldPixel);
    renderer.draw(fb, world::MapData::from_files(f, "synthetic"), {.cell_x = 8, .cell_y = 0, .zoom = 2});
    REQUIRE_FALSE(renderer.overflow().empty());
    render::Framebuffer8 replay({640, 480}, kOldPixel);
    for (const render::MapRenderer::Pixel& p : renderer.overflow()) {
        CHECK(p.at.y == 448);
        replay.put(p.at, p.index);
    }
    for (int x = 0; x < 640; ++x) {
        CHECK(replay.at({x, 448}) == fb.at({x, 448}));
    }
    CHECK(fb.at({100, 448}) != kOldPixel);
    CHECK(fb.at({100, 449}) == kOldPixel);
    CHECK(fb.at({31, 200}) == kOldPixel);
    CHECK(fb.at({480, 200}) == kOldPixel);
    CHECK(fb.at({100, 15}) == kOldPixel);
    // The full-size view of the same map never writes outside its rectangle.
    render::Framebuffer8 full_fb({640, 480}, kOldPixel);
    renderer.draw(full_fb, world::MapData::from_files(f, "synthetic"), {.cell_x = 8, .cell_y = 0});
    CHECK(renderer.overflow().empty());
    CHECK(full_fb.at({100, 448}) == kOldPixel);
}

TEST_CASE("map view, half size: needs WIDE.DAT and MT.X16", "[render][mapview]") {
    render::MapGraphics g = make_graphics();
    g.wide.clear();
    render::MapRenderer renderer(g, make_tables());
    render::Framebuffer8 fb({640, 480});
    const world::MapData map = world::MapData::from_files(make_files(), "synthetic");
    CHECK_THROWS_AS(renderer.draw(fb, map, {.cell_x = 8, .cell_y = 0, .zoom = 2}), formats::FormatError);
    CHECK_THROWS_AS(renderer.draw(fb, map, {.cell_x = 8, .cell_y = 0, .zoom = 3}), formats::FormatError);
    CHECK_NOTHROW(renderer.draw(fb, map, {.cell_x = 8, .cell_y = 0}));
}

// --- 180 degree view (maps.md "180 degree view") ------------------------------------------------------------------

TEST_CASE("map view, rotated: mirrored cells, remap and drop list", "[render][mapview]") {
    // The view cell (10, 46) shows the map cell (117, 81).
    constexpr int kMx = 127 - kTestX;
    constexpr int kMy = 127 - kTestY;
    world::MapFiles f = make_files();
    f.mb[kTestY * 128 + kTestX] = 1;
    f.mb[kMy * 128 + kMx] = 2;
    set_db(f, 3, 0x20);
    set_db(f, 4, 0x13);  // dropped in the rotated view
    set_db(f, 5, 0x22);
    world::GameTables t = make_tables();
    t.view.rotate_remap[0x20] = 0x24;
    const Result r = draw_view(f, {.cell_x = 8, .cell_y = 0, .rotated = true}, t);
    REQUIRE(r.cell() == std::vector{sprite(3, 0x24, kCellX, level_y(3) + 0), sprite(5, 0x22, kCellX, level_y(5) + 2)});
    // Unrotated, the view cell is the plain type-1 cell.
    CHECK(draw_view(f, {.cell_x = 8, .cell_y = 0}, t).cell().empty());
}

TEST_CASE("map view, rotated: corner heights come from the mirrored cell's right neighbour", "[render][mapview]") {
    constexpr int kMx = 127 - kTestX;
    constexpr int kMy = 127 - kTestY;
    world::MapFiles f = make_files();
    f.mb[kTestY * 128 + kTestX] = 1;
    f.mb[kMy * 128 + kMx] = 2;
    set_db(f, 3, 0x20);
    // The view cell's left corner = MH & 0x3F of the linear cell after the mirrored one, (118, 81); bits 6-7 of the
    // mirrored cell itself do not change the corner.
    set_height(f, kMx + 1, kMy, 16);
    set_height(f, kMx, kMy, 12 | 0xC0);
    const Result r = draw_view(f, {.cell_x = 8, .cell_y = 0, .rotated = true});
    const auto calls = r.cell();
    REQUIRE(calls.size() == 2);
    CHECK(calls[0] == sprite(3, 0x20, kCellX, level_y(3)));
    CHECK(calls[1].kind == MapDrawCall::Kind::terrain);
    CHECK(calls[1].corners == std::array{12, 16, 12, 12});
}

TEST_CASE("map view, HD: without HD art the HD picture is the 8-bit picture scaled up", "[render][mapview][hd]") {
    world::MapFiles f = make_files();
    for (std::size_t i = 0; i < 16; ++i) {
        f.db[1 * 16 + i] = 0x21;  // every cell draws on every level
    }
    set_height(f, kTestX, kTestY - 1, 14);  // a slope: terrain from masks and walls
    const Result plain = draw(f);

    const render::MapGraphics graphics = make_graphics();
    render::MapRenderer renderer(graphics, make_tables());
    render::Framebuffer8 fb({640, 480}, kOldPixel);
    render::HdCanvas hd;
    hd.reset({0, 0, 640, 480}, 3, kOldPixel);
    const render::HdSpriteSet none{.scale = 3, .sprites = {}};
    renderer.set_hd(&hd, &none);
    renderer.draw(fb, world::MapData::from_files(f, "synthetic"), {.cell_x = 8, .cell_y = 0});
    CHECK(std::ranges::equal(fb.pixels(), plain.fb.pixels()));  // the 8-bit picture does not change

    render::HdCanvas expected;
    expected.reset({0, 0, 640, 480}, 3, kOldPixel);
    expected.upscale(fb, {0, 0, 640, 480});
    CHECK(std::ranges::equal(hd.indices(), expected.indices()));
    CHECK(hd.colours().empty());
}

TEST_CASE("map view, HD: a sprite with HD art is drawn from it, the 8-bit picture keeps the original",
          "[render][mapview][hd]") {
    world::MapFiles f = make_files();
    set_db(f, 3, 0x20);
    const Result plain = draw(f);

    // 0x20 at 2x: 64 x 4, index 0x99, the first four columns transparent.
    formats::IndexedImage art{.width = 64, .height = 4, .pixels = std::vector<std::uint8_t>(256, 0x99)};
    for (std::size_t row = 0; row < 4; ++row) {
        std::fill_n(art.pixels.begin() + static_cast<std::ptrdiff_t>(row * 64), 4, std::uint8_t{0});
    }
    render::HdSpriteSet set{.scale = 2, .sprites = std::vector<formats::HdImage>(formats::kSpriteCount)};
    set.sprites[0x20] = formats::make_hd_image(art, 2);

    const render::MapGraphics graphics = make_graphics();
    render::MapRenderer renderer(graphics, make_tables());
    render::Framebuffer8 fb({640, 480}, kOldPixel);
    render::HdCanvas hd;
    hd.reset({0, 0, 640, 480}, 2, kOldPixel);
    renderer.set_hd(&hd, &set);
    renderer.draw(fb, world::MapData::from_files(f, "synthetic"), {.cell_x = 8, .cell_y = 0});
    CHECK(std::ranges::equal(fb.pixels(), plain.fb.pixels()));
    CHECK(hd.index_at({2 * kCellX + 4, 2 * level_y(3)}) == 0x99);
    CHECK(hd.index_at({2 * kCellX + 63, 2 * level_y(3) + 3}) == 0x99);
    CHECK(hd.index_at({2 * kCellX + 3, 2 * level_y(3)}) == kOldPixel);  // transparent in the HD art
    CHECK(hd.index_at({2 * kCellX + 2, 2 * level_y(3) + 4}) == kOldPixel);

    // Art of another scale is not used: the original is drawn as blocks.
    render::Framebuffer8 fb3({640, 480}, kOldPixel);
    render::HdCanvas hd3;
    hd3.reset({0, 0, 640, 480}, 3, kOldPixel);
    renderer.set_hd(&hd3, &set);
    renderer.draw(fb3, world::MapData::from_files(f, "synthetic"), {.cell_x = 8, .cell_y = 0});
    CHECK(hd3.index_at({3 * (kCellX + 1), 3 * level_y(3)}) == 0x20 + 20);
}

TEST_CASE("map view, world edge (Modern #132): only what the original can show, an earth band below the front edge",
          "[render][mapview][edge]") {
    world::MapFiles f = make_files();
    for (std::size_t i = 0; i < 16; ++i) {
        f.db[1 * 16 + i] = 0x21;  // every cell draws something on every level
    }
    f.db[3 * 16 + 3] = 0x34;  // type 3: water on the ground level
    f.mb[114 * 128 + 105] = 3;
    // Camera (100, 100) at full size: the world (map x 32..3999, y 0..911) ends at screen y 16 + 912 - 800 = 128.
    render::MapViewport view{.cell_x = 100, .cell_y = 100, .world_edge = true};
    CHECK(render::world_screen_rect(view) == render::Rect{32 + 32 - 3200, 16 - 800, 3968, 912});
    const Result r = draw_view(f, view);
    CHECK(r.fb.at({100, 113}) == 0x21 + 20);  // inside the world: the cells as always (sprite rows 8 n + 1, + 2)
    CHECK(r.fb.at({100, 128}) == 0x1E);       // the band: earth, darker in its last 4 rows
    CHECK(r.fb.at({100, 147}) == 0x1E);
    CHECK(r.fb.at({100, 148}) == 0x1D);
    CHECK(r.fb.at({100, 151}) == 0x1D);
    CHECK(r.fb.at({100, 152}) == 0x20);  // below it the neutral void colour (no stray cells)
    CHECK(r.fb.at({100, 300}) == 0x20);
    // Edge cell (105, 114) holds water: map x 3344..3375 = screen x 176..207 get the water sprite's colour.
    CHECK(r.fb.at({176, 140}) == 0x34 + 20);
    CHECK(r.fb.at({207, 140}) == 0x34 + 20);
    CHECK(r.fb.at({175, 140}) == 0x1E);
    // The original's picture draws the cells there.
    CHECK(r.fb.at({100, 137}) == 0x1E);
    view.world_edge = false;
    CHECK(draw_view(f, view).fb.at({100, 137}) == 0x21 + 20);
    // Right edge: camera x 120 puts map x 4000 at screen x 32 + 4000 - 3840 = 192; half size halves the distances.
    const Result right = draw_view(f, {.cell_x = 120, .cell_y = 0, .world_edge = true});
    CHECK(right.fb.at({191, 105}) == 0x21 + 20);
    CHECK(right.fb.at({192, 105}) == 0x1E);  // the earth side: 12 pixels, the outer 4 darker
    CHECK(right.fb.at({199, 105}) == 0x1E);
    CHECK(right.fb.at({200, 105}) == 0x1D);
    CHECK(right.fb.at({203, 105}) == 0x1D);
    CHECK(right.fb.at({204, 105}) == 0x20);  // beyond it the void
    CHECK(right.fb.at({300, 105}) == 0x20);
    CHECK(render::world_screen_rect({.cell_x = 40, .cell_y = 80, .zoom = 2, .world_edge = true}) ==
          render::Rect{32 + (32 - 1280) / 2, 16 - 320, 1984, 456});
}

TEST_CASE("map view, world edge at half size and in the corners (Modern #217): slab sides, void colour around",
          "[render][mapview][edge]") {
    world::MapFiles f = make_files();
    for (std::size_t i = 0; i < 16; ++i) {
        f.db[1 * 16 + i] = 0x21;
    }
    // Half size, camera (120, 0): the right edge is at screen x 32 + (4000 - 3840) / 2 = 112; the side is 6 pixels
    // wide (the outer 2 darker), the rows below the world's front edge hold the band and then the void.
    const Result r = draw_view(f, {.cell_x = 120, .cell_y = 0, .zoom = 2, .world_edge = true});
    CHECK(r.fb.at({112, 100}) == 0x1E);
    CHECK(r.fb.at({115, 100}) == 0x1E);
    CHECK(r.fb.at({116, 100}) == 0x1D);
    CHECK(r.fb.at({117, 100}) == 0x1D);
    CHECK(r.fb.at({118, 100}) == 0x20);
    CHECK(r.fb.at({400, 100}) == 0x20);
    // The world's top-left corner (camera 1, 0): the picture starts at the view's corner, nothing outside to fill.
    const Result tl = draw_view(f, {.cell_x = 1, .cell_y = 0, .world_edge = true});
    CHECK(tl.fb.at({32, 16}) != 0x20);
    // The bottom-right corner joins band and side: no void pixel inside the slab.
    const Result br = draw_view(f, {.cell_x = 120, .cell_y = 115, .world_edge = true});
    const render::Rect w = render::world_screen_rect({.cell_x = 120, .cell_y = 115, .world_edge = true});
    CHECK(br.fb.at({w.x + w.w + 11, w.y + w.h + 10}) == 0x1E);  // beside the front band: still the slab
    CHECK(br.fb.at({w.x + w.w + 12, w.y + w.h + 10}) == 0x20);
    CHECK(br.fb.at({w.x + w.w + 5, w.y + w.h + 24}) == 0x20);  // below the band
}

TEST_CASE("map view, portals (Modern #133): drawn as the tunnel mouth of their line, Classic keeps the portal piece",
          "[render][mapview][portal]") {
    world::MapFiles f = make_files();
    world::GameTables t = make_tables();
    t.view.track_kind[0x43] = 1;
    t.view.track_kind[0x41] = 1;
    t.view.track_kind[0x08] = -1;
    const auto set_piece = [&f](int x, int y, std::uint8_t entry, std::uint8_t piece) {
        const auto i = static_cast<std::size_t>(y * 128 + x);
        f.mr[2 * i] = entry;
        f.dr[static_cast<std::size_t>(entry) * 12 + 3] = piece;
    };
    set_piece(kTestX, kTestY, 1, 0x08);          // the portal
    set_piece(kTestX - 1, kTestY + 1, 2, 0x43);  // its line: direction 3 of an even row is (x - 1, y + 1)
    const auto ids = [](const Result& r) {
        std::vector<std::uint16_t> out;
        for (const MapDrawCall& c : r.cell()) {
            if (c.level == 3) {
                out.push_back(c.id);
            }
        }
        return out;
    };
    const auto has = [](const std::vector<std::uint16_t>& v, std::uint16_t id) {
        return std::ranges::find(v, id) != v.end();
    };
    render::MapViewport classic{.cell_x = 8, .cell_y = 0};
    const std::vector<std::uint16_t> original = ids(draw_view(f, classic, t));
    CHECK(has(original, 0x08));
    CHECK_FALSE(has(original, 0x47));
    render::MapViewport modern = classic;
    modern.portal_tunnels = true;
    const std::vector<std::uint16_t> tunnel = ids(draw_view(f, modern, t));
    CHECK_FALSE(has(tunnel, 0x08));
    CHECK(has(tunnel, 0x46));  // back half, the vehicles, then the mouth
    CHECK(has(tunnel, 0x47));
    CHECK(std::ranges::find(tunnel, 0x46) < std::ranges::find(tunnel, 0x47));

    // The axis rule on its own: a line along 1 / 5 gives 0x45, a chain of portals the chain's axis, nothing 0.
    CHECK(render::portal_tunnel_piece(f, t.view.track_kind, kTestX, kTestY, 3) == 0x47);
    set_piece(kTestX - 1, kTestY + 1, 2, 0xFF);
    CHECK(render::portal_tunnel_piece(f, t.view.track_kind, kTestX, kTestY, 3) == 0);
    CHECK(ids(draw_view(f, modern, t)) == ids(draw_view(f, classic, t)));  // no line: the portal piece stays
    set_piece(kTestX, kTestY - 1, 3, 0x08);  // direction 7 of an even row: (x, y - 1), another portal
    CHECK(render::portal_tunnel_piece(f, t.view.track_kind, kTestX, kTestY, 3) == 0x47);
    set_piece(kTestX - 1, kTestY - 1, 4, 0x41);  // direction 1: (x - 1, y - 1), track wins over the portal chain
    CHECK(render::portal_tunnel_piece(f, t.view.track_kind, kTestX, kTestY, 3) == 0x45);
    CHECK(render::portal_tunnel_piece(f, t.view.track_kind, kTestX, kTestY, 12) == 0);
}

TEST_CASE("map view, Super Project girders (Modern #149): a pillar-less span over water gets a deeper deck",
          "[render][mapview][girder]") {
    world::MapFiles f = make_files();
    world::GameTables t = make_tables();
    t.view.track_kind[0x66] = 1;
    t.view.track_kind[0x67] = 1;
    set_db(f, 3, 0x34);  // the test cell: water on level 3
    const auto set_piece = [&f](int x, int y, std::uint8_t entry, int level, std::uint8_t piece) {
        const auto i = static_cast<std::size_t>(y * 128 + x);
        f.mr[2 * i] = entry;
        f.dr[static_cast<std::size_t>(entry) * 12 + static_cast<std::size_t>(level)] = piece;
    };
    const auto deck = [&f, &t](bool girders) {
        render::MapViewport v{.cell_x = 8, .cell_y = 0};
        v.project_girders = girders;
        const Result r = draw_view(f, v, t);
        return std::ranges::count_if(r.cell(), [](const MapDrawCall& c) { return c.id == 0x66 && c.level == 4; });
    };
    set_piece(kTestX, kTestY, 1, 4, 0x66);
    CHECK(deck(false) == 1);
    CHECK(deck(true) == 1);  // a single pillar-less cell is the original's odd row: unchanged
    f.mb[static_cast<std::size_t>(kTestY * 128 + kTestX + 1)] = 2;
    set_piece(kTestX + 1, kTestY, 2, 4, 0x67);  // a second pillar-less cell beside it: a ship lane's gap
    CHECK(deck(false) == 1);
    CHECK(deck(true) == 4);                 // the deck plus three copies below it
    set_piece(kTestX, kTestY, 1, 3, 0x37);  // with its pillar standing it is an ordinary span
    CHECK(deck(true) == 1);
}

TEST_CASE("map view, free placement (#195): an off-grid building with its piece layer is the aligned one's picture",
          "[render][mapview][free_placement]") {
    namespace pc = oa4::core::pieces;
    world::GameTables t = make_tables();
    t.footprints[2] = 0x22;  // id 0xAA: 2 x 2, pieces 0x1F0..0x1F3
    t.modes[2] = static_cast<std::uint16_t>(world::VariantMode::building);
    t.pieces = {0x1F0, 0x1F1, 0x1F2, 0x1F3};
    // The park's four cells from anchor (u, v) at level 3: every cell type 3 (0xAA on level 3).
    const auto park = [](int u, int v, bool layer) {
        world::MapFiles f = make_files();
        f.db[3 * 16 + 3] = 0xAA;
        if (layer) {
            f.pieces.assign(world::kMapCells, 0);
        }
        for (int i = 0; i < 2; ++i) {
            for (int j = 0; j < 2; ++j) {
                const pc::ScreenCell s = pc::from_diagonal(u + i, v + j);
                const auto at = static_cast<std::size_t>((s.ys + 6) * 128 + s.x);
                f.mb[at] = 3;
                if (layer) {
                    f.pieces[at] = pc::anchor_entry(pc::from_diagonal(u, v).x, pc::from_diagonal(u, v).ys, 3, 2, 2);
                }
            }
        }
        return f;
    };
    const auto same = [](const Result& a, const Result& b) { return std::ranges::equal(a.fb.pixels(), b.fb.pixels()); };
    // Aligned at (40, 14) (screen (13, 54), map row 60); moved by (+1, +1) = two map rows down, shift (1, 1).
    const world::MapFiles aligned = park(40, 14, false);
    const world::MapFiles moved = park(41, 15, true);
    const world::MapFiles scrambled = park(41, 15, false);  // the original's picture of the same cells
    REQUIRE(moved.pieces[static_cast<std::size_t>(62 * 128 + 13)] == pc::make_entry(3, 1, 1));
    const Result a = draw_view(aligned, {.cell_x = 4, .cell_y = 30}, t);
    const Result b = draw_view(moved, {.cell_x = 4, .cell_y = 32}, t);
    const Result s = draw_view(scrambled, {.cell_x = 4, .cell_y = 32}, t);
    CHECK(same(a, b));
    CHECK_FALSE(same(a, s));
    const auto ids = [](const Result& r) {
        std::vector<std::uint16_t> out;
        for (const MapDrawCall& c : r.trace) {
            if (c.id >= 0x1F0 && c.id <= 0x1F3) {
                out.push_back(c.id);
            }
        }
        return out;
    };
    CHECK(ids(a).size() == 4);
    CHECK(ids(b) == ids(a));
    // The 180 degree view: the layer is in map coordinates, so the moved park shows the aligned one's rotated picture.
    const Result ra = draw_view(aligned, {.cell_x = 105, .cell_y = 50, .rotated = true}, t);
    const Result rb = draw_view(moved, {.cell_x = 105, .cell_y = 48, .rotated = true}, t);
    CHECK(ids(ra).size() == 4);
    CHECK(same(ra, rb));
    // A map without a layer draws as before (the vanilla picture): the empty layer changes nothing.
    world::MapFiles empty_layer = aligned;
    empty_layer.pieces.assign(world::kMapCells, 0);
    CHECK(same(draw_view(empty_layer, {.cell_x = 4, .cell_y = 30}, t), a));
}

TEST_CASE("map view, portal tunnels (Modern #218): the mouth on the portal cell, the tunnel from it to the map edge",
          "[render][mapview][portal]") {
    world::GameTables t = make_tables();
    for (const int straight : {0x40, 0x41, 0x42, 0x43}) {
        t.view.track_kind[static_cast<std::size_t>(straight)] = 1;
    }
    t.view.track_kind[0x08] = -1;
    t.view.track_kind[0x45] = 5;
    t.view.track_kind[0x47] = 5;
    std::uint16_t next_entry = 1;
    const auto set_piece = [&next_entry](world::MapFiles& f, int x, int y, std::uint8_t piece) {
        const auto i = static_cast<std::size_t>(y * 128 + x);
        if (f.mr[2 * i] == 0) {
            f.mr[2 * i] = static_cast<std::uint8_t>(next_entry & 0xFF);
            f.mr[2 * i + 1] = static_cast<std::uint8_t>(next_entry >> 8);
            ++next_entry;
        }
        const auto entry = static_cast<unsigned>(f.mr[2 * i] | (f.mr[2 * i + 1] << 8U));
        f.dr[static_cast<std::size_t>(entry) * 12 + 3] = piece;
    };

    // A line along 1 / 5 ending at (20, 119) on level 3: screen row 113, so it leaves the view (row 115) two
    // cells on.
    world::MapFiles f = make_files();
    set_piece(f, 19, 117, 0x41);
    set_piece(f, 20, 118, 0x41);  // direction 1 of the odd row 119 is (x, y - 1)
    set_piece(f, 20, 119, 0x08);
    const render::PortalTunnel tunnel = render::portal_tunnel(f, t.view.track_kind, 20, 119, 3);
    CHECK(tunnel.back == 0x44);
    CHECK(tunnel.mouth == 0x45);
    CHECK(tunnel.exit == 5);
    const std::vector<render::Point> beyond = render::portal_tunnel_cells(f, t.view.track_kind, 20, 119, 3);
    REQUIRE(beyond.size() == 8);  // rows 120 .. 127, direction 5
    CHECK(beyond.front() == render::Point{21, 120});
    CHECK(beyond[1] == render::Point{21, 121});
    CHECK(beyond.back() == render::Point{24, 127});

    // Pixels: the Modern picture equals the game's own tunnel piece 0x45 on the portal cell and on every cell
    // beyond it (back half, vehicles, mouth at the cell's own place): the mouth stands on the portal cell, not
    // a cell higher.
    const render::MapViewport bottom{.cell_x = 8, .cell_y = 60};
    render::MapViewport modern = bottom;
    modern.portal_tunnels = true;
    world::MapFiles tunnel_files = f;
    set_piece(tunnel_files, 20, 119, 0x45);
    for (const render::Point c : beyond) {
        set_piece(tunnel_files, c.x, c.y, 0x45);
    }
    const Result picture = draw_view(f, modern, t);
    const Result reference = draw_view(tunnel_files, bottom, t);
    CHECK(std::ranges::equal(picture.fb.pixels(), reference.fb.pixels()));
    // The mouth at the portal cell's place: the sprite's top-left corner as for any piece of that cell.
    const auto mouth_at = [](const Result& r, int x, int y) {
        for (const MapDrawCall& c : r.trace) {
            if (c.cell_x == x && c.cell_y == y && c.level == 3 && c.id == 0x45) {
                return c.at;
            }
        }
        return render::Point{-1, -1};
    };
    const render::Point cell = render::cell_screen_position(bottom, 20, 119);
    CHECK(mouth_at(picture, 20, 119) == render::Point{cell.x, cell.y - 16 - 3 * 16 + 0x45 % 4});
    CHECK(mouth_at(picture, 21, 120) == mouth_at(reference, 21, 120));
    CHECK(mouth_at(picture, 21, 120).y == mouth_at(picture, 20, 119).y + 8);  // one row further out

    // Classic and the switch off: the portal piece, nothing beyond.
    const Result classic = draw_view(f, bottom, t);
    CHECK(std::ranges::none_of(classic.trace, [](const MapDrawCall& c) { return c.id == 0x45 || c.id == 0x44; }));

    // Far from the edge (screen row 40): the mouth, but no tunnel beyond.
    world::MapFiles inland = make_files();
    set_piece(inland, 19, 45, 0x41);
    set_piece(inland, 20, 46, 0x08);  // direction 5 of the odd row 45 is (x + 1, y + 1)
    CHECK(render::portal_tunnel(inland, t.view.track_kind, 20, 46, 3).mouth == 0x45);
    CHECK(render::portal_tunnel(inland, t.view.track_kind, 20, 46, 3).exit == -1);
    CHECK(render::portal_tunnel_cells(inland, t.view.track_kind, 20, 46, 3).empty());

    // Diagonal lines: their own straight under the mouth whose arch faces the line.
    world::MapFiles diagonal = make_files();
    set_piece(diagonal, 30, 118, 0x40);  // straight down to (30, 120): screen row 114
    set_piece(diagonal, 30, 120, 0x08);
    const render::PortalTunnel down = render::portal_tunnel(diagonal, t.view.track_kind, 30, 120, 3);
    CHECK(down.back == 0x40);
    CHECK(down.mouth == 0x45);
    CHECK(down.exit == 4);
    CHECK(render::portal_tunnel_cells(diagonal, t.view.track_kind, 30, 120, 3).size() == 3);  // rows 122, 124, 126
    set_piece(diagonal, 124, 64, 0x42);  // to the right edge: (125, 64) is screen column 250
    set_piece(diagonal, 125, 64, 0x08);
    const render::PortalTunnel right = render::portal_tunnel(diagonal, t.view.track_kind, 125, 64, 3);
    CHECK(right.back == 0x42);
    CHECK(right.mouth == 0x47);
    CHECK(right.exit == 6);
    CHECK(render::portal_tunnel_cells(diagonal, t.view.track_kind, 125, 64, 3) ==
          std::vector<render::Point>{{126, 64}, {127, 64}});
}
