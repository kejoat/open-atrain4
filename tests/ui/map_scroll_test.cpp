// Map scrolling from input (ui/map_scroll.hpp): vanilla steps and the remake extras; no game data.
#include "oa4/ui/map_scroll.hpp"

#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "oa4/ui/input.hpp"

using namespace oa4;
using render::Camera;
using render::Point;
using render::ScrollDir;
using ui::MapScroller;
using ui::ScrollOptions;

namespace {

const render::CameraBounds kBounds = render::camera_bounds({448, 432});  // Classic view: x 1..111, y 0..60
const render::Size kCanvas{640, 480};

}  // namespace

TEST_CASE("map scroll: vanilla options have no extras", "[ui][scroll]") {
    const ScrollOptions o = ScrollOptions::classic();
    CHECK_FALSE(o.any_extra());
    CHECK(o.step == 1);
    CHECK(ScrollOptions::extras().any_extra());
}

TEST_CASE("map scroll: vanilla, one step per Right Shift + arrow event", "[ui][scroll]") {
    MapScroller s;
    Camera c{.cell_x = 8, .cell_y = 0};
    CHECK(s.scroll_code(c, ui::event::scroll_right, kBounds));
    CHECK(c == Camera{.cell_x = 9, .cell_y = 0});
    CHECK(s.scroll_code(c, ui::event::scroll_page_down, kBounds));
    CHECK(c == Camera{.cell_x = 10, .cell_y = 2});
    CHECK_FALSE(s.scroll_code(c, ui::event::system, kBounds));  // not a scroll code
    c = {.cell_x = 1, .cell_y = 0};
    CHECK_FALSE(s.scroll_code(c, ui::event::scroll_home, kBounds));  // at the corner
    // No extra does anything in vanilla.
    CHECK_FALSE(s.wheel(c, 0, -1, false, kBounds));
    s.drag_begin({100, 100});
    CHECK_FALSE(s.dragging());
    s.set_key_held(ScrollDir::right, true);
    CHECK(s.held_direction() == Point{});
    CHECK_FALSE(s.update(c, 1000, {0, 0}, true, kCanvas, kBounds));  // mouse in the corner: no edge scrolling
    CHECK(c == Camera{.cell_x = 1, .cell_y = 0});
}

TEST_CASE("map scroll: digit keys and pad codes step like Right Shift + arrows", "[ui][scroll]") {
    MapScroller s(ScrollOptions{.step = 3});
    Camera c{.cell_x = 8, .cell_y = 0};
    CHECK(s.scroll_code(c, '3', kBounds));  // down-right: +s columns, +2s rows
    CHECK(c == Camera{.cell_x = 11, .cell_y = 6});
    CHECK(s.scroll_code(c, '7', kBounds));
    CHECK(c == Camera{.cell_x = 8, .cell_y = 0});
    CHECK(s.scroll_code(c, '4', kBounds));
    CHECK(c == Camera{.cell_x = 5, .cell_y = 0});
    // The centre codes only clamp, but the view is redrawn.
    Camera odd{.cell_x = 0, .cell_y = 5};
    CHECK(s.scroll_code(odd, '5', kBounds));
    CHECK(odd == Camera{.cell_x = 1, .cell_y = 4});
    CHECK(s.scroll_code(odd, 0xD7, kBounds));
    CHECK_FALSE(s.scroll_code(odd, '0', kBounds));
    // Smooth mode ignores the Right Shift codes (held keys scroll) but the digit keys still step.
    MapScroller smooth(ScrollOptions{.smooth = true});
    Camera d{.cell_x = 8, .cell_y = 10};
    CHECK_FALSE(smooth.scroll_code(d, ui::event::scroll_down, kBounds));
    CHECK(smooth.scroll_code(d, '2', kBounds));
    CHECK(d == Camera{.cell_x = 8, .cell_y = 12});
}

TEST_CASE("map scroll: movement index buttons", "[ui][scroll]") {
    MapScroller s;
    CHECK(s.movement_index_code(0xE6));
    CHECK(s.options().step == 2);
    CHECK(s.movement_index_code(0xE7));
    CHECK(s.movement_index_code(0xE7));
    CHECK(s.options().step == 1);              // never below 1
    CHECK_FALSE(s.movement_index_code(0xE8));  // window 1's buttons
    CHECK(s.movement_index_code(0xE8, 1));
    CHECK(s.options().step == 2);
    s.set_options({.step = 99});
    CHECK(s.movement_index_code(0xE6));
    CHECK(s.options().step == 99);  // never above 99
    CHECK_FALSE(s.movement_index_code(0x31));
}

TEST_CASE("map scroll: the step size is the movement index", "[ui][scroll]") {
    MapScroller s(ScrollOptions{.step = 4});
    Camera c{.cell_x = 8, .cell_y = 0};
    CHECK(s.scroll_code(c, ui::event::scroll_down, kBounds));
    CHECK(c == Camera{.cell_x = 8, .cell_y = 8});
    s.set_options({.step = 1000});
    CHECK(s.options().step == render::kMaxScrollStep);
}

TEST_CASE("map scroll: smooth keys move by pixels while held", "[ui][scroll]") {
    MapScroller s(ScrollOptions{.smooth = true, .speed = 1000});
    Camera c{.cell_x = 8, .cell_y = 10};
    CHECK_FALSE(s.scroll_code(c, ui::event::scroll_right, kBounds));  // smooth: the held keys scroll instead
    s.set_key_held(ScrollDir::right, true);
    CHECK(s.held_direction() == Point{1, 0});
    CHECK(s.update(c, 10, {320, 240}, true, kCanvas, kBounds));
    CHECK(c == Camera{.cell_x = 8, .cell_y = 10, .offset = {10, 0}});
    s.set_key_held(ScrollDir::up, true);
    CHECK(s.held_direction() == Point{1, -1});
    CHECK(s.update(c, 4, {320, 240}, true, kCanvas, kBounds));  // vertical at half speed: 2 pixels
    CHECK(c == Camera{.cell_x = 8, .cell_y = 9, .offset = {14, 6}});
    s.release_keys();
    CHECK_FALSE(s.update(c, 100, {320, 240}, true, kCanvas, kBounds));
    // Switching smooth off snaps back to whole cells and an even top row.
    s.set_options(ScrollOptions::classic());
    CHECK(s.update(c, 0, {320, 240}, true, kCanvas, kBounds));
    CHECK(c == Camera{.cell_x = 8, .cell_y = 8});
}

TEST_CASE("map scroll: sub-pixel rest is kept between frames", "[ui][scroll]") {
    MapScroller s(ScrollOptions{.smooth = true, .speed = 100});
    Camera c{.cell_x = 8, .cell_y = 10};
    s.set_key_held(ScrollDir::right, true);
    for (int i = 0; i < 10; ++i) {
        static_cast<void>(s.update(c, 3, {320, 240}, true, kCanvas, kBounds));  // 0.3 pixels per frame
    }
    CHECK(c.offset.x == 3);
}

TEST_CASE("map scroll: edge scrolling", "[ui][scroll]") {
    CHECK(MapScroller::edge_direction({0, 240}, kCanvas, 2) == Point{-1, 0});
    CHECK(MapScroller::edge_direction({2, 2}, kCanvas, 2) == Point{-1, -1});
    CHECK(MapScroller::edge_direction({3, 3}, kCanvas, 2) == Point{0, 0});
    CHECK(MapScroller::edge_direction({637, 477}, kCanvas, 2) == Point{1, 1});
    CHECK(MapScroller::edge_direction({636, 476}, kCanvas, 2) == Point{0, 0});

    SECTION("step mode: one step at once, then one per interval") {
        MapScroller s(ScrollOptions{.edge = true, .repeat_ms = 100});
        Camera c{.cell_x = 8, .cell_y = 10};
        CHECK(s.update(c, 16, {639, 240}, true, kCanvas, kBounds));
        CHECK(c.cell_x == 9);
        CHECK_FALSE(s.update(c, 50, {639, 240}, true, kCanvas, kBounds));
        CHECK(s.update(c, 50, {639, 240}, true, kCanvas, kBounds));
        CHECK(c.cell_x == 10);
        CHECK_FALSE(s.update(c, 500, {639, 240}, false, kCanvas, kBounds));  // mouse left the window
        CHECK_FALSE(s.update(c, 16, {320, 240}, true, kCanvas, kBounds));
        CHECK(c == Camera{.cell_x = 10, .cell_y = 10});
    }
    SECTION("smooth mode: pixels per second") {
        MapScroller s(ScrollOptions{.smooth = true, .edge = true, .speed = 1000});
        Camera c{.cell_x = 8, .cell_y = 10};
        CHECK(s.update(c, 20, {0, 479}, true, kCanvas, kBounds));
        CHECK(c.pixel() == Point{8 * 32 - 20, 10 * 8 + 10});
    }
}

TEST_CASE("map scroll: wheel", "[ui][scroll]") {
    SECTION("step mode: one step per notch, fractions add up") {
        MapScroller s(ScrollOptions{.wheel = true});
        Camera c{.cell_x = 8, .cell_y = 10};
        CHECK(s.wheel(c, 0, -1, false, kBounds));  // towards the user = down
        CHECK(c == Camera{.cell_x = 8, .cell_y = 12});
        CHECK(s.wheel(c, 0, 1, true, kBounds));  // Shift: horizontal, away = left
        CHECK(c == Camera{.cell_x = 7, .cell_y = 12});
        CHECK_FALSE(s.wheel(c, 0.5F, 0, false, kBounds));
        CHECK(s.wheel(c, 0.5F, 0, false, kBounds));
        CHECK(c == Camera{.cell_x = 8, .cell_y = 12});
    }
    SECTION("smooth mode: one notch = one step's distance") {
        MapScroller s(ScrollOptions{.smooth = true, .wheel = true});
        Camera c{.cell_x = 8, .cell_y = 10};
        CHECK(s.wheel(c, 0, -0.5F, false, kBounds));
        CHECK(c == Camera{.cell_x = 8, .cell_y = 11});
    }
}

TEST_CASE("map scroll: middle-button drag", "[ui][scroll]") {
    SECTION("smooth mode follows the mouse pixel by pixel") {
        MapScroller s(ScrollOptions{.smooth = true, .drag = true});
        Camera c{.cell_x = 8, .cell_y = 10};
        s.drag_begin({100, 100});
        CHECK(s.dragging());
        CHECK(s.drag_move(c, {95, 98}, kBounds));
        CHECK(c == Camera{.cell_x = 8, .cell_y = 10, .offset = {5, 2}});
        s.drag_end();
        CHECK_FALSE(s.drag_move(c, {0, 0}, kBounds));
    }
    SECTION("step mode moves in whole steps") {
        MapScroller s(ScrollOptions{.drag = true});
        Camera c{.cell_x = 8, .cell_y = 10};
        s.drag_begin({100, 100});
        CHECK_FALSE(s.drag_move(c, {80, 90}, kBounds));  // 20 / 10 pixels: less than a step
        CHECK(s.drag_move(c, {60, 80}, kBounds));        // 40 / 20 pixels: one column, one cell row pair
        CHECK(c == Camera{.cell_x = 9, .cell_y = 12});
        CHECK(s.drag_move(c, {130, 100}, kBounds));  // -70 / -20 plus the rest 8 / 4: -1 column, -1 cell height
        CHECK(c == Camera{.cell_x = 8, .cell_y = 10});
    }
}

TEST_CASE("map zoom: wheel steps half -> full -> 2x -> 3x and back", "[ui][zoom]") {
    const ui::MapZoom half{.zoom = ui::kMapZoomHalf};
    const ui::MapZoom full{};
    const ui::MapZoom two{.magnify = 2};
    const ui::MapZoom three{.magnify = 3};
    // Without magnified levels (max 1): only half and full size.
    CHECK(ui::step_map_zoom(half, 1) == full);  // up = zoom in
    CHECK(ui::step_map_zoom(full, -1) == half);
    CHECK(ui::step_map_zoom(full, 1) == full);  // clamped at both ends
    CHECK(ui::step_map_zoom(half, -4) == half);
    CHECK(ui::step_map_zoom(half, 0) == half);
    CHECK(ui::step_map_zoom({.zoom = 7}, 0) == full);  // unknown = full size
    // With magnification up to 3x: one notch per level, clamped.
    ui::MapZoom z = half;
    std::vector<ui::MapZoom> seen;
    for (int i = 0; i < 4; ++i) {
        z = ui::step_map_zoom(z, 1, 3);
        seen.push_back(z);
    }
    CHECK(seen == std::vector<ui::MapZoom>{full, two, three, three});
    CHECK(ui::step_map_zoom(three, -1, 3) == two);
    CHECK(ui::step_map_zoom(three, -3, 3) == half);
    CHECK(ui::step_map_zoom(half, 9, 3) == three);
    CHECK(ui::step_map_zoom(full, 1, 2) == two);
    CHECK(ui::step_map_zoom(three, 0, 2) == two);    // the setting went down: its highest level
    CHECK(ui::step_map_zoom(full, 5, 99) == three);  // never above render::kMaxMagnify

    float rest = 0;  // touchpad fractions add up to a notch
    CHECK(ui::take_wheel_notches(rest, 0.4F) == 0);
    CHECK(ui::take_wheel_notches(rest, 0.4F) == 0);
    CHECK(ui::take_wheel_notches(rest, 0.4F) == 1);
    rest = 0;
    CHECK(ui::take_wheel_notches(rest, -2.0F) == -2);
}

TEST_CASE("map zoom: the point under the mouse stays put", "[ui][zoom]") {
    constexpr ui::MapZoom kFull{};
    constexpr ui::MapZoom kHalf{.zoom = ui::kMapZoomHalf};
    const render::CameraBounds half = render::camera_bounds({448, 432}, ui::kMapZoomHalf);
    const render::CameraBounds full = render::camera_bounds({448, 432}, ui::kMapZoomFull);
    const Camera at_full{.cell_x = 40, .cell_y = 20};
    const Point anchor{224, 216};  // middle of the Classic view
    // Zoom out: the view covers twice as much; horizontally the anchor's map point is unchanged. Vertically the half
    // size view (108 rows) almost shows the whole map, so the limits (rows 0..7) win.
    const Camera out = ui::zoom_camera(at_full, anchor, kFull, kHalf, half, true);
    CHECK(out.pixel().x == 40 * 32 + 224 - 448);
    CHECK(out.pixel().y >= 0);
    CHECK(out.pixel().y <= 7 * 8);
    const Camera back = ui::zoom_camera(out, anchor, kHalf, kFull, full, true);
    CHECK(back.pixel().x == at_full.pixel().x);
    // Without smooth scrolling the result is on whole cells with an even top row.
    const Camera cells = ui::zoom_camera(at_full, {100, 77}, kFull, kHalf, half, false);
    CHECK(cells.offset == Point{});
    CHECK(cells.cell_y % 2 == 0);
    // Clamped to the new limits.
    const Camera edge = ui::zoom_camera({.cell_x = 1, .cell_y = 0}, {0, 0}, kHalf, kFull, full, true);
    CHECK(edge == Camera{.cell_x = 1, .cell_y = 0});
}

TEST_CASE("map zoom: magnified levels keep the point under the mouse, limits follow the smaller source",
          "[ui][zoom][magnify]") {
    constexpr render::Rect kView{32, 16, 896, 524};
    const ui::MapZoom full{};
    const ui::MapZoom two{.magnify = 2};
    const ui::MapZoom three{.magnify = 3};
    const render::CameraBounds b1 = render::camera_bounds({kView.w, kView.h});
    const render::CameraBounds b2 = render::camera_bounds(render::Magnifier{kView, 2}.source_size());
    const render::CameraBounds b3 = render::camera_bounds(render::Magnifier{kView, 3}.source_size());
    // A smaller source shows less of the map: the camera may go further right and down.
    CHECK(b2.max.x > b1.max.x);
    CHECK(b3.max.x > b2.max.x);
    CHECK(b3.max.y > b2.max.y);
    const Camera start{.cell_x = 40, .cell_y = 30};
    const Point anchor{300, 210};  // canvas pixel relative to the view
    const Camera in2 = ui::zoom_camera(start, anchor, full, two, b2, true);
    // The map point under the anchor: camera + anchor * zoom / magnify, the same before and after.
    CHECK(in2.pixel().x + anchor.x / 2 == start.pixel().x + anchor.x);
    CHECK(in2.pixel().y + anchor.y / 2 == start.pixel().y + anchor.y);
    const Camera in3 = ui::zoom_camera(in2, anchor, two, three, b3, true);
    CHECK(in3.pixel().x + anchor.x / 3 == start.pixel().x + anchor.x);
    CHECK(in3.pixel().y + anchor.y / 3 == start.pixel().y + anchor.y);
    const Camera back = ui::zoom_camera(in3, anchor, three, full, b1, true);
    CHECK(back == start);
}

TEST_CASE("map scroll: magnified, dragging and smooth scrolling move by canvas pixels", "[ui][scroll][magnify]") {
    ui::ScrollOptions o = ui::ScrollOptions::extras();
    o.edge = false;
    ui::MapScroller s(o);
    s.set_magnify(2);
    Camera c{.cell_x = 20, .cell_y = 20};
    const Point start = c.pixel();
    s.drag_begin({100, 100});
    CHECK(s.drag_move(c, {90, 96}, kBounds));  // 10 x 4 canvas pixels = 5 x 2 map pixels
    CHECK(c.pixel() == Point{start.x + 5, start.y + 2});
    CHECK_FALSE(s.drag_move(c, {89, 96}, kBounds));  // half a map pixel: kept for the next move
    CHECK(s.drag_move(c, {88, 96}, kBounds));
    CHECK(c.pixel() == Point{start.x + 6, start.y + 2});
    s.drag_end();
    // Smooth keys: half the map pixels per second at 2x (480 px/s -> 240; 200 ms -> 48 instead of 96).
    Camera k{.cell_x = 20, .cell_y = 20};
    s.set_key_held(render::ScrollDir::right, true);
    CHECK(s.update(k, 200, {300, 300}, true, {640, 480}, kBounds));
    CHECK(k.pixel().x == 20 * 32 + 48);
    s.set_magnify(1);
    Camera f{.cell_x = 20, .cell_y = 20};
    CHECK(s.update(f, 200, {300, 300}, true, {640, 480}, kBounds));
    CHECK(f.pixel().x == 20 * 32 + 96);
}
