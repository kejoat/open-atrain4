// Construction rules fixed by the M9.1 oracle comparison (transport.md 3.8.2-3.8.4c, 10), on synthetic tables.
#include <catch2/catch_test_macros.hpp>

#include "build_test_util.hpp"
#include "oa4/sim/transport/construction.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::BuildWorld;

namespace {

DragRequest drag(TrackTool tool, Cell c, int dir, int steps, bool remove = false, int view = 3) {
    return {.tool = tool,
            .remove = remove,
            .x = c.x,
            .ys = c.y - 2 * view,
            .view_level = view,
            .tunnel_level = view,
            .dir = dir,
            .steps = steps};
}

// Raises the corners of the cells x0..x1, y0..y1 to `quarters` (MH low 6 bits).
void hill(BuildWorld& w, int x0, int x1, int y0, int y1, int quarters) {
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            w.net.map.mh[MapLayers::index(x, y)] = static_cast<std::uint8_t>(quarters);
        }
    }
}

}  // namespace

TEST_CASE("cell-type setter 1f6e:00aa: 0xFF release of 12 levels, reuse of an equal row", "[transport][build]") {
    BuildWorld w;
    auto& m = w.net.map;
    m.db[0 * 16 + 14] = 0x55;  // a byte above level 11 in the row of type 0
    // Cell (40, 40) alone gets a new type with sprite 7 on level 3.
    REQUIRE(m.set_cell_sprite(40, 40, 3, 7));
    const std::size_t t = m.cell_type(40, 40);
    REQUIRE(t != 0);
    CHECK(m.dc[t] == 1);
    CHECK(m.db[t * 16 + 14] == 0x55);
    // Back to the row of type 0: the cell moves to entry 0, its old row is released with 0xFF on levels 0..11 only.
    REQUIRE(m.set_cell_sprite(40, 40, 3, 0x00));
    CHECK(m.cell_type(40, 40) == 0);
    CHECK(m.dc[t] == 0);
    for (int l = 0; l < 12; ++l) {
        CHECK(m.db[t * 16 + static_cast<std::size_t>(l)] == 0xFF);
    }
    CHECK(m.db[t * 16 + 14] == 0x55);
    // Writing the sprite a level already has keeps the cell where it is.
    const auto before = w.snapshot();
    REQUIRE(m.set_cell_sprite(40, 40, 3, 0x00));
    CHECK(w.snapshot() == before);
}

TEST_CASE("drag booking: wrapping 32-bit product, signed truncating division", "[transport][build]") {
    CHECK(drag_booking(1'010, 5, 5) == 1'010);
    CHECK(drag_booking(1'000, 2, 3) == 666);
    CHECK(drag_booking(70'875'312, 36, 36) == -48'429'335);  // a long underground tunnel (oracle case)
    CHECK(drag_booking(100, 1, 0) == 0);
}

TEST_CASE("land helpers read past the map edge through the aliased layers (city-and-market.md 1.12)",
          "[transport][build]") {
    BuildWorld w;
    // Cell (0, 41) gets land class 3 (MR bits 10-11); x = 128 of row 40 reads it (row-major next cell).
    w.net.map.mr[MapLayers::index(0, 41)] = static_cast<std::uint16_t>(w.net.map.mr[MapLayers::index(0, 41)] | 0x0C00U);
    CHECK(land_class_price(w.net, 0, 41) == 9 * 3 / 16 + 1);
    CHECK(land_class_price(w.net, 128, 40) == 9 * 3 / 16 + 1);
    CHECK(land_class_price(w.net, 127, 40) == 1);
    // cell_free over a row that crosses the right edge ((127, 41) -> (128, 42) = cell (0, 43)) reads the alias.
    w.net.map.mr[MapLayers::index(0, 43)] = static_cast<std::uint16_t>(w.net.map.mr[MapLayers::index(0, 43)] | 0x0C00U);
    CHECK(cell_free(w.net, 127, 41, 3, 2, 1, 0, 3) == 1 + 1 + (9 * 3 / 16 + 1));
}

TEST_CASE("tool_price: price words per tool through the count table, live words first", "[transport][build]") {
    BuildWorld w;
    CHECK(w.net.tables.tool_price_index(3, 5) == 5);
    CHECK(w.net.tables.tool_price_index(8, 2) == 10);
    CHECK(w.net.tables.tool_price(3, 0) == 480);
    CHECK(w.net.tables.tool_price(3, 6) == 960);
    CHECK(w.net.tables.tool_price(8, 1) == 2);
    CHECK(w.net.tables.tool_price(8, 4) == 10);
    std::array<std::int16_t, kToolPriceWords> live{};
    live[9] = 7;
    CHECK(w.net.tables.tool_price(8, 1, live) == 7);
    CHECK(w.net.tables.tool_price(40, 0) == 0);  // outside the 82 words: logged, 0
}

TEST_CASE("station tool: land area by orientation, bus-stop price, tool variant", "[transport][build]") {
    BuildWorld w;
    const Cell cursor{.x = 40, .y = 40};
    const Cell road = w.step(cursor, 1);  // bus stop type 0: c = 1
    REQUIRE(w.net.map.set_track_sprite(road.x, road.y, 3, 0x8C));
    const StationRequest stop{.bus = true, .type = 0, .remove = false, .x = 40, .ys = 34, .view_level = 3};
    const StationResult r = station_tool(w.net, w.state, stop, false, true);
    REQUIRE(r.ok());
    CHECK(r.price == 2 * 1000 / 4);  // tool_price(8, 0) = word 8
    // land_price(anchor, 5, 1): 6 rows of 2 cells of class 1 (sprite 0 is not own land): stops above 3 -> 300.
    CHECK(r.land == 300 / 4);
    CHECK(r.booked == 500 + 75);
    CHECK(w.net.tool_variant == 0);
    // The station window takes its EXPAND area from the variant of the tool opened last.
    w.net.tool_variant = 5;
    CHECK(station_land(w.net, 0) == land_price(w.net, w.net.stations.x(0), w.net.stations.y(0), 1, 5));
}

TEST_CASE("station tool: start level searches stop at the view level", "[transport][build]") {
    BuildWorld w;
    const Cell cursor{.x = 40, .y = 40};
    // Five straights at level 5 in the track row of a type-5 (large) station whose cursor is map cell (40, 40) at
    // level 5 (screen row 30): row = cursor + c (7), cells along a (5).
    const Cell row = w.step(cursor, 7);
    for (int j = 0; j < 5; ++j) {
        const Cell t = w.step(row, 5, j);
        REQUIRE(w.net.map.set_track_sprite(t.x, t.y, 5, 0x41));
    }
    StationRequest req{.bus = false, .type = 5, .remove = false, .x = 40, .ys = 40 - 10, .view_level = 11};
    CHECK(station_tool(w.net, w.state, req, false, false).level == 5);
    req.view_level = 4;  // 1f6e:08f8 searches from min(view, 11) down: level 5 is not seen
    CHECK(station_tool(w.net, w.state, req, false, false).level == -1);
}

TEST_CASE("clearance reads the cell itself on every level (1f6e:0b48)", "[transport][build]") {
    BuildWorld w;
    // Flat ground at level 3: levels 0..3 occupied (soil, ground sprite) -> C = 0 at 3, 1 at 4.
    CHECK(clearance(w.net, 40, 40, 3) == 0);
    CHECK(clearance(w.net, 40, 40, 4) == 1);
    // Rows above the map bottom only count while y + 2l <= 127: at y = 125, level 1 is the highest tested.
    CHECK(clearance(w.net, 40, 125, 4) == 4 - 1);
}

TEST_CASE("level crossings use the clearance of the clicked cell (454e:02ad)", "[transport][build]") {
    BuildWorld w;
    // Cell type 2: soil on levels 0..4 and the ground sprite on level 5; the start cell (40, 40) stands on it.
    for (std::size_t lv = 0; lv < 16; ++lv) {
        w.net.map.db[2 * 16 + lv] = lv < 5 ? 0x36 : (lv == 5 ? 0x00 : kNoSprite);
    }
    w.net.map.mb[MapLayers::index(40, 40)] = 2;
    for (const auto& [x, y] : {std::pair{40, 39}, std::pair{40, 40}, std::pair{41, 40}, std::pair{40, 41}}) {
        w.net.map.mh[MapLayers::index(x, y)] = 20;  // all four corners at level 5
    }
    w.net.map.recount();
    // The next cell in direction 5 is ordinary ground (level 3) with an elevated road at level 5.
    const Cell next = w.step({.x = 40, .y = 40}, 5);
    REQUIRE(w.net.map.ground_level(next.x, next.y) == 3);
    REQUIRE(w.net.map.set_track_sprite(next.x, next.y, 5, 0x8D));
    REQUIRE(clearance(w.net, next.x, next.y, 5) > 0);  // its own clearance would forbid a crossing
    const DragRequest req{.tool = TrackTool::rail, .x = 40, .ys = 40 - 10, .view_level = 11, .dir = 5, .steps = 1};
    const DragResult r = track_drag(w.net, w.state, req, false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 5);
    CHECK(w.piece(next.x, next.y, 5) == 0x85);  // the clicked cell's clearance (0) made it a crossing
}

TEST_CASE("monorail supports: the walk stops on water (2142:0e7a)", "[transport][build]") {
    BuildWorld w;
    w.valley(30, 60, 30, 60);  // ground level 1, water 0x34 on level 1
    const Cell c{.x = 40, .y = 40};
    REQUIRE(w.net.map.set_track_sprite(c.x, c.y, 4, 0x61));
    REQUIRE(w.net.map.set_track_sprite(c.x, c.y, 2, 0x3C));
    REQUIRE(w.net.map.set_track_sprite(c.x, c.y, 0, 0x3C));  // below the water level: not reached
    const DragRequest rm{
        .tool = TrackTool::monorail, .remove = true, .x = c.x, .ys = c.y - 8, .view_level = 4, .dir = -1, .steps = 0};
    const DragResult r = track_drag(w.net, w.state, rm, false, true);
    REQUIRE(r.ok());
    CHECK(r.built == 1);
    CHECK(w.piece(c.x, c.y, 4) == kNoSprite);
    CHECK(w.piece(c.x, c.y, 2) == kNoSprite);
    CHECK(w.piece(c.x, c.y, 0) == 0x3C);
}

TEST_CASE("bus stop removal: inside-terrain test of the unshifted screen cell (1f6e:05ec)", "[transport][build]") {
    BuildWorld w;
    w.valley(30, 60, 36, 60);  // the screen cell (40, 34) stays on level-3 ground, rows 36.. are a valley
    // A stop record at (40, 36) level 1: the map cell of level 1 under the cursor (40, 34).
    w.net.bus_stops.set_byte(0, kStopX, 40);
    w.net.bus_stops.set_byte(0, kStopY, 36);
    w.net.bus_stops.set_byte(0, kStopLevel, 1);
    w.net.bus_stops.set_byte(0, kStopKind, 0x01);
    const StationRequest rm{.bus = true, .type = 0, .remove = true, .x = 40, .ys = 34, .view_level = 2};
    // Level 2 counts as inside the terrain because the screen cell's ground is 3 (not the valley's 1): no stop there.
    const StationResult r = station_tool(w.net, w.state, rm, false, false);
    CHECK(r.level == 2);
    CHECK(r.code == -13);
}

TEST_CASE("tunnel: the clicked cell is tested first, no direction is refused", "[transport][build]") {
    BuildWorld w;
    w.state.cash = 1'000'000'000;
    hill(w, 30, 60, 30, 60, 4 * 6);  // a hill whose corners reach level 6
    // Clicked inside the hill at tunnel level 3; corners 24 > 12: the extent runs to both sides.
    DragRequest req = drag(TrackTool::tunnel_rail, {45, 45}, 5, 0);
    const DragResult ok = track_drag(w.net, w.state, req, false, false);
    CHECK(ok.ok());
    // No direction (start = cursor): refused (0x14, 0x28) also in build mode.
    req.dir = -1;
    const DragResult none = track_drag(w.net, w.state, req, false, false);
    CHECK(none.refusal == Message{.a = 0x14, .b = 0x28});
    // A clicked cell whose corners are exactly 4L passes the start check and ends both sides at once: refused.
    hill(w, 45, 45, 45, 45, 12);
    hill(w, 44, 46, 44, 46, 12);
    req.dir = 5;
    CHECK(track_drag(w.net, w.state, req, false, false).refusal == Message{.a = 0x14, .b = 0x28});
}

TEST_CASE("slope tool: build at the end of a line, MH sub-steps, booking, remove (3.8.3)", "[transport][build]") {
    BuildWorld w;
    const Cell start{.x = 40, .y = 40};
    REQUIRE(track_drag(w.net, w.state,
                       {.tool = TrackTool::rail, .x = 40, .ys = 34, .view_level = 3, .dir = 1, .steps = 3}, false, true)
                .ok());
    const Cell low_end = w.step(start, 1, 3);  // the last rail cell (B)
    // Variant 1 rises in direction 1; the cursor is the cell past the top end (B + 5 d - 1 d).
    const Cell cursor = w.step(low_end, 1, 4);
    SlopeRequest req{.road = false, .variant = 1, .remove = false, .x = cursor.x, .ys = cursor.y - 6, .view_level = 3};
    const std::int64_t cash = w.state.cash;
    const SlopeResult r = slope_tool(w.net, w.state, req, false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 3);
    CHECK(r.written == 4);
    CHECK(r.price.cost == 40 * 1000 / 4);
    CHECK(r.booked == 10'000);
    CHECK(w.state.cash == cash - 10'000);
    CHECK(w.net.tool_variant == 1);
    Cell c = low_end;
    for (int i = 0; i < 4; ++i) {
        c = w.step(c, 1);
        CHECK(w.piece(c.x, c.y) == 0x70);
        CHECK(w.net.map.height_flags(c.x, c.y) == i);
        CHECK(w.piece(c.x, c.y, 2) == 0x0F);
    }
    // Building again on the same cells: the first cell (MH flags 0) holds a piece at L, cell_free flag 1 fails: 0x7C.
    CHECK(slope_tool(w.net, w.state, req, false, false).refusal == Message{.a = 0x14, .b = 0x7C});
    // Nothing to connect to: (0x14, 0x48).
    req.x = 90;
    req.ys = 90 - 6;
    CHECK(slope_tool(w.net, w.state, req, false, false).refusal == Message{.a = 0x14, .b = 0x48});
    // Remove by clicking the third slope cell: all four go, MH flags back to 0, a fifth of the price.
    const Cell third = w.step(low_end, 1, 3);
    const SlopeRequest rm{
        .road = false, .variant = 1, .remove = true, .x = third.x, .ys = third.y - 6, .view_level = 3};
    const SlopeResult removed = slope_tool(w.net, w.state, rm, false, true);
    REQUIRE(removed.ok());
    CHECK(removed.booked == 40 * 1000 / 5 / 4);
    c = low_end;
    for (int i = 0; i < 4; ++i) {
        c = w.step(c, 1);
        CHECK(w.piece(c.x, c.y) == kNoSprite);
        CHECK(w.net.map.height_flags(c.x, c.y) == 0);
    }
    CHECK(w.piece(low_end.x, low_end.y) != kNoSprite);  // the line itself stays
    // No track left under the cursor (the foundations went with the pieces): (0x14, 0x39).
    CHECK(slope_tool(w.net, w.state, rm, false, false).refusal == Message{.a = 0x14, .b = 0x39});
    // A rail piece that is not a slope: (0x14, 0x4C).
    const SlopeRequest on_line{
        .road = false, .variant = 1, .remove = true, .x = low_end.x, .ys = low_end.y - 6, .view_level = 3};
    CHECK(slope_tool(w.net, w.state, on_line, false, false).refusal == Message{.a = 0x14, .b = 0x4C});
}

TEST_CASE("shaft: a station at level 2 on ground level 2 gets the entrance sprite 0x1E (3c1f:1c3e)",
          "[transport]"
          "[build]") {
    BuildWorld w;
    // Ground level 2 everywhere around, the large station type 4 at level 2, track row laid at level 2.
    hill(w, 20, 70, 20, 70, 8);
    for (std::size_t lv = 0; lv < 16; ++lv) {
        w.net.map.db[lv] = lv < 2 ? 0x36 : (lv == 2 ? 0x00 : kNoSprite);
    }
    w.net.map.recount();
    w.net.tables.set_u8(0x47EE + 5 * 4 + 2, 0xCC);  // a stair sprite in the middle of the type-4 building row
    const Cell cursor{.x = 40, .y = 40};
    const Cell row = w.step(cursor, 1);  // type 4: o = 0, c = 1, a = 3
    for (int j = 0; j < 5; ++j) {
        const Cell t = w.step(row, 3, j);
        REQUIRE(w.net.map.set_track_sprite(t.x, t.y, 2, 0x43));
    }
    const StationRequest req{.bus = false, .type = 4, .remove = false, .x = 40, .ys = 40 - 4, .view_level = 11};
    const StationResult r = station_tool(w.net, w.state, req, false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 2);
    // The stair cell (the anchor, cursor + 2a) is on the ground level, so the shaft's entrance 0x1E replaces it.
    const Cell mid = w.step(cursor, 3, 2);
    CHECK(w.sprite(mid.x, mid.y, 2) == 0x1E);
    CHECK(w.piece(mid.x, mid.y, 1) == 0x0F);  // the support routine below it (soil -> 0x0F)
}
