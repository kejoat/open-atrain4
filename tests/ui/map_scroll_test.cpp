// Map scrolling from input (ui/map_scroll.hpp): vanilla steps and the remake extras; no game data.
#include "oa4/ui/map_scroll.hpp"

#include <catch2/catch_test_macros.hpp>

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

TEST_CASE("map zoom: wheel steps between half and full size", "[ui][zoom]") {
    CHECK(ui::step_map_zoom(ui::kMapZoomHalf, 1) == ui::kMapZoomFull);  // up = zoom in
    CHECK(ui::step_map_zoom(ui::kMapZoomFull, -1) == ui::kMapZoomHalf);
    CHECK(ui::step_map_zoom(ui::kMapZoomFull, 1) == ui::kMapZoomFull);  // clamped at both ends
    CHECK(ui::step_map_zoom(ui::kMapZoomHalf, -4) == ui::kMapZoomHalf);
    CHECK(ui::step_map_zoom(ui::kMapZoomHalf, 0) == ui::kMapZoomHalf);
    CHECK(ui::step_map_zoom(7, 0) == ui::kMapZoomFull);  // unknown = full size

    float rest = 0;  // touchpad fractions add up to a notch
    CHECK(ui::take_wheel_notches(rest, 0.4F) == 0);
    CHECK(ui::take_wheel_notches(rest, 0.4F) == 0);
    CHECK(ui::take_wheel_notches(rest, 0.4F) == 1);
    rest = 0;
    CHECK(ui::take_wheel_notches(rest, -2.0F) == -2);
}

TEST_CASE("map zoom: the point under the mouse stays put", "[ui][zoom]") {
    const render::CameraBounds half = render::camera_bounds({448, 432}, ui::kMapZoomHalf);
    const render::CameraBounds full = render::camera_bounds({448, 432}, ui::kMapZoomFull);
    const Camera at_full{.cell_x = 40, .cell_y = 20};
    const Point anchor{224, 216};  // middle of the Classic view
    // Zoom out: the view covers twice as much; horizontally the anchor's map point is unchanged. Vertically the half
    // size view (108 rows) almost shows the whole map, so the limits (rows 0..7) win.
    const Camera out = ui::zoom_camera(at_full, anchor, ui::kMapZoomFull, ui::kMapZoomHalf, half, true);
    CHECK(out.pixel().x == 40 * 32 + 224 - 448);
    CHECK(out.pixel().y >= 0);
    CHECK(out.pixel().y <= 7 * 8);
    const Camera back = ui::zoom_camera(out, anchor, ui::kMapZoomHalf, ui::kMapZoomFull, full, true);
    CHECK(back.pixel().x == at_full.pixel().x);
    // Without smooth scrolling the result is on whole cells with an even top row.
    const Camera cells = ui::zoom_camera(at_full, {100, 77}, ui::kMapZoomFull, ui::kMapZoomHalf, half, false);
    CHECK(cells.offset == Point{});
    CHECK(cells.cell_y % 2 == 0);
    // Clamped to the new limits.
    const Camera edge =
        ui::zoom_camera({.cell_x = 1, .cell_y = 0}, {0, 0}, ui::kMapZoomHalf, ui::kMapZoomFull, full, true);
    CHECK(edge == Camera{.cell_x = 1, .cell_y = 0});
}
