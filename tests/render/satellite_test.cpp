// Satellite map (render/satellite.hpp, maps.md "Satellite map", ui.md 4.4): geometry, marker, hover and click,
// scroll bar, cell colours and the pixel pattern on synthetic tables and maps; no game data.
#include "oa4/render/satellite.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>

#include "oa4/formats/error.hpp"

using namespace oa4;
using render::Point;
using render::Rect;
using render::SatelliteGeometry;
using render::SatelliteRect;

namespace {

constexpr std::uint8_t kOld = 0xEE;
const Rect kView{32, 16, 448, 432};

// The shipped per-stage values (maps.md); the colour table is synthetic.
world::SatelliteTables make_tables() {
    world::SatelliteTables t;
    t.panel_width = {48, 96, 160};
    t.thumb_step = {12, 4, 2};
    t.thumb_left = {1, 7, 31};
    t.thumb_right = {3, 7, 31};
    for (std::size_t id = 1; id <= 128; ++id) {
        t.colour[id] = static_cast<std::uint8_t>(id + 100);
    }
    return t;
}

// Cell type x + 1 in every row; DB(type, 3) = type, so column x has colour x + 101.
world::MapFiles make_files() {
    world::MapFiles f;
    f.mb.resize(world::kMapCells);
    for (std::size_t i = 0; i < world::kMapCells; ++i) {
        f.mb[i] = static_cast<std::uint8_t>(i % 128 + 1);
    }
    f.mr.assign(world::kMapCells * 2, 0);
    f.mh.assign(world::kMapCells, 12);
    f.ma.assign(world::kMapCells, 0);
    f.db.assign(512 * 16, 0xFF);
    for (std::size_t type = 1; type <= 128; ++type) {
        f.db[type * 16 + 3] = static_cast<std::uint8_t>(type);
    }
    f.dr.assign(1024 * 12, 0xFF);
    f.dc.assign(3072, 0);
    f.av.assign(7168, 0);
    return f;
}

constexpr std::uint8_t column_colour(int x) {
    return static_cast<std::uint8_t>(x + 101);
}

}  // namespace

TEST_CASE("satellite: geometry per stage", "[render][satellite]") {
    const SatelliteGeometry s3 = render::satellite_geometry(3, {480, 16});
    CHECK(s3 ==
          SatelliteGeometry{
              .stage = 3, .x1 = 498, .x2 = 618, .y1 = 23, .y2 = 143, .bar_y1 = 145, .bar_y2 = 152, .columns = 60});
    const SatelliteGeometry s2 = render::satellite_geometry(2, {544, 16});
    CHECK(s2.x1 == 562);
    CHECK(s2.x2 == 619);
    CHECK(s2.columns == 28);
    const SatelliteGeometry s1 = render::satellite_geometry(1, {592, 16});
    CHECK(s1.x1 == 610);
    CHECK(s1.x2 == 627);
    CHECK(s1.columns == 12);
    CHECK(render::satellite_geometry(7, {480, 16}).stage == 3);
    CHECK(render::satellite_in_box(s3, {498, 23}));
    CHECK(render::satellite_in_box(s3, {618, 143}));
    CHECK_FALSE(render::satellite_in_box(s3, {497, 50}));
    CHECK_FALSE(render::satellite_in_box(s3, {500, 144}));
    CHECK(render::satellite_in_bar(s3, {500, 145}));
    CHECK_FALSE(render::satellite_in_bar(s3, {500, 153}));
}

TEST_CASE("satellite: view marker, hover rectangle and click", "[render][satellite]") {
    const SatelliteGeometry g = render::satellite_geometry(3, {480, 16});
    // Berlin start: x 514..542, y 23..77.
    CHECK(render::satellite_marker(g, 0, {8, 0}, kView, 1) == SatelliteRect{514, 23, 542, 77});
    CHECK(render::satellite_marker(g, 0, {8, 0}, kView, 2) == SatelliteRect{514, 23, 570, 131});
    CHECK(render::satellite_marker(g, 4, {8, 10}, kView, 1) == SatelliteRect{506, 33, 534, 87});
    // Hover: centred on the cursor, shifted to stay inside the box.
    CHECK(render::satellite_hover(g, {560, 80}, kView, 1) == SatelliteRect{546, 53, 574, 107});
    CHECK(render::satellite_hover(g, {500, 30}, kView, 1) == SatelliteRect{498, 23, 526, 77});
    CHECK(render::satellite_hover(g, {618, 143}, kView, 1) == SatelliteRect{590, 89, 618, 143});
    // Click: vx = (cx - X1 - z Wc) / 2 + e, vy = cy - 23 - z Hh.
    CHECK(render::satellite_click_camera(g, 0, {600, 100}, kView, 1) == Point{44, 50});
    CHECK(render::satellite_click_camera(g, 30, {600, 100}, kView, 1) == Point{74, 50});
    CHECK(render::satellite_click_camera(g, 0, {600, 100}, kView, 1, 3) == Point{41, 50});
    CHECK(render::satellite_click_camera(g, 0, {498, 23}, kView, 1) == Point{0, 0});
    CHECK(render::satellite_click_camera(g, 0, {601, 100}, kView, 1) == Point{44, 50});  // C division by 2
    // The marker of the clicked camera lies where the hover rectangle was.
    const Point cam = render::satellite_click_camera(g, 0, {560, 80}, kView, 1);
    CHECK(render::satellite_marker(g, 0, cam, kView, 1) == render::satellite_hover(g, {560, 80}, kView, 1));
}

TEST_CASE("satellite: hover bands like the original's captures", "[render][satellite]") {
    const SatelliteGeometry g = render::satellite_geometry(3, {480, 16});
    // DOSBox, COMO, Umsatz bar at stage 1 (view bottom 416): cursor (561, 83) gives the band 546..574 x 58..108 - x
    // moved one pixel left so that its left edge lies an even distance from X1 (DS:0x3FBA = 2).
    const Rect bar_view{32, 16, 448, 400};
    CHECK(render::satellite_hover(g, {561, 83}, bar_view, 1) == SatelliteRect{546, 58, 574, 108});
    // The click uses the moved cursor: the same camera as one pixel further left.
    CHECK(render::satellite_click_camera(g, 0, {561, 83}, bar_view, 1) ==
          render::satellite_click_camera(g, 0, {560, 83}, bar_view, 1));
    // A band wider than the box becomes the box (stage 1 is 17 pixels wide).
    const SatelliteGeometry g1 = render::satellite_geometry(1, {592, 16});
    CHECK(render::satellite_hover(g1, {618, 80}, kView, 1) == SatelliteRect{610, 53, 627, 107});
    // Over the scroll bar: thumb-sized (A = B = 31 at stage 3), y 145..152 (capture: cursor (561, 150) gives
    // 530..592).
    const world::SatelliteTables t = make_tables();
    CHECK(render::satellite_bar_hover(g, t, {561, 150}) == SatelliteRect{530, 145, 592, 152});
    CHECK(render::satellite_bar_hover(g, t, {500, 145}) == SatelliteRect{498, 145, 560, 152});
    CHECK(render::satellite_bar_hover(g, t, {618, 152}) == SatelliteRect{556, 145, 618, 152});
    CHECK(render::satellite_bar_hover(g1, t, {615, 148}) == SatelliteRect{614, 145, 618, 152});
}

TEST_CASE("satellite: scroll bar thumb and offsets", "[render][satellite]") {
    const world::SatelliteTables t = make_tables();
    const SatelliteGeometry g3 = render::satellite_geometry(3, {480, 16});
    CHECK(render::satellite_thumb(g3, t, 0) == render::SatelliteThumb{498, 560, 0});
    CHECK(render::satellite_thumb(g3, t, 100) == render::SatelliteThumb{556, 618, 58});  // at most 58
    CHECK(render::satellite_thumb(g3, t, 31).scroll == 31);                              // k = 2: any value
    const SatelliteGeometry g2 = render::satellite_geometry(2, {544, 16});
    CHECK(render::satellite_thumb(g2, t, 500).scroll == 86);
    CHECK(render::satellite_thumb(g2, t, 11).scroll == 10);  // multiples of 2 at stage 2 (k = 4)
    const SatelliteGeometry g1 = render::satellite_geometry(1, {592, 16});
    CHECK(render::satellite_thumb(g1, t, 7) == render::SatelliteThumb{611, 615, 6});  // multiples of 6
    CHECK(render::satellite_thumb(g1, t, 500).scroll == 78);
    CHECK(render::satellite_scroll_at(g3, t, 0) == 0);
    CHECK(render::satellite_scroll_at(g3, t, 559) == 30);
    CHECK(render::satellite_scroll_at(g3, t, 640) == 58);

    world::SatelliteTables bad = t;
    bad.thumb_step[1] = 0;
    CHECK_THROWS_AS(render::SatelliteMap(bad), formats::FormatError);
}

TEST_CASE("satellite: cell colours", "[render][satellite]") {
    world::MapFiles f = make_files();
    const std::size_t i = 46 * 128 + 10;
    f.mr[2 * i] = 1;          // track entry 1
    f.dr[1 * 12 + 2] = 0x05;  // the higher level wins
    f.dr[1 * 12 + 7] = 0x09;
    f.dr[1 * 12 + 9] = 0x90;   // no colour: skipped
    f.mb[47 * 128 + 10] = 0;   // type 0: no colour
    f.mh[48 * 128 + 10] = 20;  // lowest corner level 5 (all four corners of (10, 48) are cells of rows 47..49)
    f.mh[47 * 128 + 10] = 20;
    f.mh[49 * 128 + 10] = 20;
    f.mh[48 * 128 + 11] = 20;
    f.db[11 * 16 + 5] = 0x30;
    const world::MapData map = world::MapData::from_files(f, "synthetic");
    const render::SatelliteMap sat(make_tables());
    CHECK(sat.cell_colour(map, 3, 20) == column_colour(3));
    CHECK(sat.cell_colour(map, 10, 46) == 0x09 + 100);
    CHECK(sat.cell_colour(map, 10, 47) == render::kSatelliteNoColour);
    CHECK(sat.cell_colour(map, 10, 48) == 0x30 + 100);  // DB at max(3, lowest corner level)
}

TEST_CASE("satellite: network map colours and pixels (3df6:0d06 / 0b4c)", "[render][satellite]") {
    world::MapFiles f = make_files();
    const std::size_t i = 46 * 128 + 10;
    f.mr[2 * i] = 1;
    f.dr[1 * 12 + 4] = 0x05;
    f.mb[47 * 128 + 10] = 0;   // type 0
    f.db[20 * 16 + 3] = 0x7F;  // type 20 (column 19) shows water: 0x7F + 100 = 0xE3
    world::SatelliteTables t = make_tables();
    t.colour[0x7F] = 0xD3;
    t.colour[0x05] = 0xD4;
    const world::MapData map = world::MapData::from_files(f, "synthetic");
    const render::SatelliteMap sat(t);
    CHECK(sat.route_colour(map, 10, 46) == 0xD4);  // track colour
    CHECK(sat.route_colour(map, 10, 46, true) == 0xD5);
    CHECK(sat.route_colour(map, 10, 47) == 0xB2);  // empty cell
    CHECK(sat.route_colour(map, 19, 20) == 0xD3);  // water stays
    CHECK(sat.route_colour(map, 3, 20) == 0);      // any other ground is black

    render::Framebuffer8 fb({640, 480}, kOld);
    sat.draw_route_map(fb, map, {328, 235});
    CHECK(fb.at({328 + 2 * 19, 235}) == 0xD3);  // row 6, even: c0 c0 c1 c1 ...
    CHECK(fb.at({328 + 2 * 19 + 1, 235}) == 0xD3);
    CHECK(fb.at({328 + 2 * 18, 235}) == 0);
    CHECK(fb.at({328 + 255, 235}) == 0);
    CHECK(fb.at({328 + 256, 235}) == kOld);
    CHECK(fb.at({328 + 2 * 19 + 1, 236}) == 0xD3);  // row 7, odd: shifted one pixel right
    CHECK(fb.at({328 + 2 * 19 + 3, 236}) == 0);
    CHECK(fb.at({328, 236}) == 0);                       // carried colour starts at 0
    CHECK(fb.at({328 + 2 * 20, 236}) == 0xD3);           // carried from the previous group (column 19)
    CHECK(fb.at({328 + 2 * 10 + 1, 235 + 40}) == 0xD4);  // the track cell (10, 46)
    CHECK(fb.at({328 + 2 * 10 + 1, 235 + 41}) == 0xB2);  // (10, 47), odd row: c0 at x + 1
    CHECK(fb.at({328, 355}) == 0);                       // row 126
    CHECK(fb.at({328, 356}) == kOld);
    CHECK(fb.at({328, 234}) == kOld);
}

TEST_CASE("satellite: pixel pattern of the map rows", "[render][satellite]") {
    const world::MapData map = world::MapData::from_files(make_files(), "synthetic");
    const render::SatelliteMap sat(make_tables());
    SECTION("stage 3, two pixels per column, odd rows one pixel right, frame pixels") {
        const SatelliteGeometry g = render::satellite_geometry(3, {480, 16});
        render::Framebuffer8 fb({640, 480}, kOld);
        sat.draw_rows(fb, map, g, 4);
        const int x = g.x1;
        CHECK(fb.at({x, 23}) == 0xBF);  // row 6, even
        CHECK(fb.at({x + 1, 23}) == 0xBB);
        CHECK(fb.at({x + 2, 23}) == column_colour(5));
        CHECK(fb.at({x + 3, 23}) == column_colour(5));
        CHECK(fb.at({x + 6, 23}) == column_colour(7));
        CHECK(fb.at({x + 8, 23}) == column_colour(8));
        CHECK(fb.at({x + 119, 23}) == column_colour(4 + 59));
        CHECK(fb.at({x + 120, 23}) == kOld);
        CHECK(fb.at({x + 2, 24}) == column_colour(4));  // row 7, odd: p c0 c0 c1 c1 c2 c2 c3
        CHECK(fb.at({x + 3, 24}) == column_colour(5));
        CHECK(fb.at({x + 7, 24}) == column_colour(7));
        CHECK(fb.at({x + 8, 24}) == column_colour(7));  // the previous group's last colour
        CHECK(fb.at({x + 9, 24}) == column_colour(8));
        CHECK(fb.at({x, 143}) == 0xBF);  // row 126
        CHECK(fb.at({x + 5, 22}) == kOld);
        CHECK(fb.at({x + 5, 144}) == kOld);
    }
    SECTION("stage 1 ends with the right frame") {
        const SatelliteGeometry g = render::satellite_geometry(1, {592, 16});
        render::Framebuffer8 fb({640, 480}, kOld);
        sat.draw_rows(fb, map, g, 0, 6, 8);
        const int x = g.x1;
        CHECK(fb.at({x + 15, 23}) == column_colour(7));
        CHECK(fb.at({x + 16, 23}) == column_colour(8));
        CHECK(fb.at({x + 17, 23}) == column_colour(8));
        CHECK(fb.at({x + 16, 24}) == column_colour(7));  // odd: p c0
        CHECK(fb.at({x + 17, 24}) == column_colour(8));
        const std::array<std::uint8_t, 6> frame{0xBB, 0xBF, 0xBF, 0xBF, 0xBB, 0xBB};
        for (std::size_t i = 0; i < frame.size(); ++i) {
            CHECK(fb.at({x + 18 + static_cast<int>(i), 23}) == frame[i]);
        }
        CHECK(fb.at({x + 24, 23}) == kOld);
        CHECK(fb.at({x + 5, 25}) == kOld);  // only rows 6 and 7 were asked for
    }
}

TEST_CASE("satellite: scroll bar and XOR rectangles", "[render][satellite]") {
    const SatelliteGeometry g = render::satellite_geometry(3, {480, 16});
    const render::SatelliteMap sat(make_tables());
    render::Framebuffer8 fb({640, 480}, 0x10);
    CHECK(sat.draw_bar(fb, g, 30) == 30);
    // Thumb 528..590: outline 0x90, inside 0xBF; the rest of the track 0x0F.
    CHECK(fb.at({g.x1, 148}) == 0x0F);
    CHECK(fb.at({528, 148}) == 0x90);
    CHECK(fb.at({529, 145}) == 0x90);
    CHECK(fb.at({529, 148}) == 0xBF);
    CHECK(fb.at({590, 148}) == 0x90);
    CHECK(fb.at({g.x2, 152}) == 0x0F);
    CHECK(fb.at({g.x2 + 1, 152}) == 0x10);

    // XOR: edges flip, corners are hit twice, the part outside the box is clipped, not shifted.
    render::SatelliteMap::xor_rect(fb, g, {490, 20, 520, 40});
    CHECK(fb.at({520, 30}) == (0x10 ^ 0x0F));
    CHECK(fb.at({505, 40}) == (0x10 ^ 0x0F));
    CHECK(fb.at({520, 40}) == 0x10);                            // corner
    CHECK(fb.at({505, 30}) == 0x10);                            // inside
    CHECK(fb.at({490, 30}) == 0x10);                            // left edge outside the box
    CHECK(fb.at({505, 20}) == 0x10);                            // top edge outside the box
    render::SatelliteMap::xor_rect(fb, g, {490, 20, 520, 40});  // drawing it again erases it
    CHECK(fb.at({520, 30}) == 0x10);
}

TEST_CASE("satellite: route colours of the Spielinfo line map, every remap (3df6:0d06)", "[render][satellite]") {
    world::MapFiles f = make_files();
    world::SatelliteTables t = make_tables();
    t.colour[0x20] = 0xFF;  // white track (trains) -> 0xE2 for buses
    t.colour[0x21] = 0xD4;  // -> 0xD5
    t.colour[0x22] = 0xD5;  // -> 0xEB
    t.colour[0x23] = 0xD3;  // water as a ground sprite
    const auto track = [&f](int x, int y, std::size_t entry, std::uint8_t sprite) {
        const std::size_t i = static_cast<std::size_t>(y) * 128 + static_cast<std::size_t>(x);
        f.mr[2 * i] = static_cast<std::uint8_t>(entry);
        f.dr[entry * 12 + 3] = sprite;
    };
    track(10, 20, 1, 0x20);
    track(11, 20, 2, 0x21);
    track(12, 20, 3, 0x22);
    f.mb[30 * 128 + 5] = 0x23;  // type 0x23: DB(0x23, 3) = sprite 0x23 = water colour
    f.db[0x23 * 16 + 3] = 0x23;
    f.mb[31 * 128 + 5] = 0;  // type 0
    const world::MapData map = world::MapData::from_files(f, "synthetic");
    const render::SatelliteMap sat(t);
    CHECK(sat.route_colour(map, 10, 20, false) == 0xFF);
    CHECK(sat.route_colour(map, 10, 20, true) == 0xE2);
    CHECK(sat.route_colour(map, 11, 20, true) == 0xD5);
    CHECK(sat.route_colour(map, 12, 20, true) == 0xEB);
    CHECK(sat.route_colour(map, 12, 20, false) == 0xD5);
    CHECK(sat.route_colour(map, 5, 30, false) == 0xD3);  // water stays
    CHECK(sat.route_colour(map, 3, 20, false) == 0);     // land with a colour turns black
    CHECK(sat.route_colour(map, 5, 31, false) == 0xB2);  // cell type 0
}

TEST_CASE("satellite (#358): the Modern stage 3 box and bar run to the picture's frame", "[render][satellite]") {
    const SatelliteGeometry classic = render::satellite_geometry(3, {480, 16});
    const SatelliteGeometry wide = render::satellite_geometry(3, {480, 16}, true);
    CHECK(wide.x1 == classic.x1);
    CHECK(wide.x2 == 624);  // x_sat + 144 instead of 138
    CHECK(wide.columns == 63);
    CHECK(wide.wide);
    CHECK_FALSE(classic.wide);
    for (const int stage : {1, 2}) {  // only stage 3 changes
        CHECK(render::satellite_geometry(stage, {480, 16}, true) == render::satellite_geometry(stage, {480, 16}));
    }

    const world::MapData map = world::MapData::from_files(make_files(), "synthetic");
    const render::SatelliteMap sat(make_tables());
    render::Framebuffer8 fb({640, 480}, kOld);
    sat.draw_rows(fb, map, wide, 4);
    CHECK(fb.at({wide.x1 + 125, 23}) == column_colour(4 + 62));  // the 63rd column's second pixel
    CHECK(fb.at({wide.x2, 23}) != kOld);                         // the half column up to the frame
    CHECK(fb.at({wide.x2 + 1, 23}) == kOld);                     // the picture's frame stays
    CHECK(fb.at({wide.x2 + 1, 143}) == kOld);

    // The bar and the thumb use the same width: the largest offset grows from 58 to 64 columns (63 shown of 128).
    const world::SatelliteTables t = make_tables();
    CHECK(render::satellite_scroll_at(classic, t, 9999) == 58);
    CHECK(render::satellite_scroll_at(wide, t, 9999) == 64);
    render::Framebuffer8 bar({640, 480}, 0x10);
    CHECK(sat.draw_bar(bar, wide, 100) == 64);
    CHECK(bar.at({wide.x2, 148}) == 0x90);  // thumb outline at the right end
    CHECK(bar.at({wide.x2 + 1, 148}) == 0x10);

    // Hover and click stay inside the wider box; the click maps the box's right end to a camera column.
    const Rect view{32, 16, 448, 432};
    CHECK(render::satellite_hover(wide, {wide.x2, 80}, view, 1).x1 <= wide.x2);
    CHECK(render::satellite_in_box(wide, {wide.x2, 80}));
    CHECK_FALSE(render::satellite_in_box(classic, {wide.x2, 80}));
    CHECK(render::satellite_click_camera(wide, 64, {wide.x2, 80}, view, 1).x >
          render::satellite_click_camera(classic, 58, {classic.x2, 80}, view, 1).x);
}
