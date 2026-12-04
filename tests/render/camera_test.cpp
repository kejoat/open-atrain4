// Camera rules of render/camera.hpp: scroll directions and event codes, steps, pixel offsets, edge clamp, viewport.
#include "oa4/render/camera.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace oa4::render;

namespace {

const Rect kClassicView{32, 16, 448, 432};  // map view of the Classic screen with satellite stage 3

}  // namespace

TEST_CASE("camera: Right Shift + arrow event codes map to the eight directions", "[render][camera]") {
    CHECK(scroll_dir_from_code(0xD3) == ScrollDir::down_left);   // End
    CHECK(scroll_dir_from_code(0xD4) == ScrollDir::down);        // Down
    CHECK(scroll_dir_from_code(0xD5) == ScrollDir::down_right);  // PgDn
    CHECK(scroll_dir_from_code(0xD6) == ScrollDir::left);
    CHECK(scroll_dir_from_code(0xD8) == ScrollDir::right);
    CHECK(scroll_dir_from_code(0xD9) == ScrollDir::up_left);  // Home
    CHECK(scroll_dir_from_code(0xDA) == ScrollDir::up);
    CHECK(scroll_dir_from_code(0xDB) == ScrollDir::up_right);  // PgUp
    CHECK_FALSE(scroll_dir_from_code(0xD7).has_value());
    CHECK_FALSE(scroll_dir_from_code(0xA0).has_value());
    for (const ScrollDir d : {ScrollDir::up, ScrollDir::down, ScrollDir::left, ScrollDir::right, ScrollDir::up_left,
                              ScrollDir::up_right, ScrollDir::down_left, ScrollDir::down_right}) {
        CHECK(scroll_dir_from_vector(direction_vector(d)) == d);
    }
    CHECK_FALSE(scroll_dir_from_vector({0, 0}).has_value());
    CHECK(scroll_dir_from_vector({-5, 7}) == ScrollDir::down_left);
}

TEST_CASE("camera: pixel position round trip with floor division", "[render][camera]") {
    const Camera c{.cell_x = 8, .cell_y = 3, .offset = {5, 7}};
    CHECK(c.pixel() == Point{8 * 32 + 5, 3 * 8 + 7});
    CHECK(Camera::from_pixel(c.pixel()) == c);
    CHECK(Camera::from_pixel({-1, -1}) == Camera{.cell_x = -1, .cell_y = -1, .offset = {31, 7}});
}

TEST_CASE("camera: bounds keep the view on the map", "[render][camera]") {
    CHECK(visible_cells({448, 432}) == Size{14, 54});
    CHECK(camera_bounds({448, 432}) == CameraBounds{.min = {0, 0}, .max = {113, 67}});
    // A wider view shows more cells, so the camera can go less far.
    CHECK(camera_bounds({1408, 920}) == CameraBounds{.min = {0, 0}, .max = {83, 6}});
    // A view larger than the whole map: no scrolling at all.
    CHECK(camera_bounds({8000, 2000}) == CameraBounds{.min = {0, 0}, .max = {0, 0}});
    CHECK(camera_bounds({-5, 0}).max == Point{127, 121});
}

TEST_CASE("camera: vanilla steps move whole cells and stop at the edges", "[render][camera]") {
    const CameraBounds b = camera_bounds({448, 432});
    const Camera start{.cell_x = 8, .cell_y = 0};
    CHECK(scroll_cells(start, ScrollDir::right, 1, b) == Camera{.cell_x = 9, .cell_y = 0});
    CHECK(scroll_cells(start, ScrollDir::down, 1, b) == Camera{.cell_x = 8, .cell_y = 2});
    CHECK(scroll_cells(start, ScrollDir::down_right, 3, b) == Camera{.cell_x = 11, .cell_y = 6});
    CHECK(scroll_cells(start, ScrollDir::up, 1, b) == start);  // already at the top
    CHECK(scroll_cells(start, ScrollDir::up_left, 1, b) == Camera{.cell_x = 7, .cell_y = 0});
    CHECK(scroll_cells(start, ScrollDir::left, 99, b) == Camera{.cell_x = 0, .cell_y = 0});
    CHECK(scroll_cells({.cell_x = 112, .cell_y = 66}, ScrollDir::down_right, 1, b) ==
          Camera{.cell_x = 113, .cell_y = 67});  // one row short of a full step: stops at the edge
    CHECK(scroll_cells({.cell_x = 113, .cell_y = 67}, ScrollDir::down_right, 1, b) ==
          Camera{.cell_x = 113, .cell_y = 67});
    // Step size is clamped to the movement index range 1..99.
    CHECK(scroll_cells(start, ScrollDir::right, 0, b) == Camera{.cell_x = 9, .cell_y = 0});
    CHECK(scroll_cells(start, ScrollDir::right, 500, b) == Camera{.cell_x = 107, .cell_y = 0});
}

TEST_CASE("camera: pixel scrolling (remake extra) and clamping in pixel space", "[render][camera]") {
    const CameraBounds b = camera_bounds({448, 432});
    const Camera start{.cell_x = 8, .cell_y = 0};
    CHECK(scroll_pixels(start, {5, 3}, b) == Camera{.cell_x = 8, .cell_y = 0, .offset = {5, 3}});
    CHECK(scroll_pixels(start, {40, 17}, b) == Camera{.cell_x = 9, .cell_y = 2, .offset = {8, 1}});
    CHECK(scroll_pixels(start, {-1, -1}, b) == Camera{.cell_x = 7, .cell_y = 0, .offset = {31, 0}});
    // The farthest position has offset 0.
    CHECK(scroll_pixels({.cell_x = 113, .cell_y = 67}, {20, 5}, b) == Camera{.cell_x = 113, .cell_y = 67});
    CHECK(clamp_camera({.cell_x = -3, .cell_y = 200}, b) == Camera{.cell_x = 0, .cell_y = 67});
    CHECK(snap_to_cells({.cell_x = 3, .cell_y = 4, .offset = {7, 2}}) == Camera{.cell_x = 3, .cell_y = 4});
    // A step keeps the pixel offset.
    CHECK(scroll_cells({.cell_x = 8, .cell_y = 0, .offset = {5, 3}}, ScrollDir::right, 1, b) ==
          Camera{.cell_x = 9, .cell_y = 0, .offset = {5, 3}});
}

TEST_CASE("camera: centring on a cell", "[render][camera]") {
    const CameraBounds b = camera_bounds({448, 432});
    CHECK(centre_on({64, 64}, {448, 432}, b) == Camera{.cell_x = 57, .cell_y = 37});
    CHECK(centre_on({2, 2}, {448, 432}, b) == Camera{.cell_x = 0, .cell_y = 0});
    CHECK(centre_on({127, 127}, {448, 432}, b) == Camera{.cell_x = 113, .cell_y = 67});
}

TEST_CASE("camera: the viewport of the Classic main view is the original's", "[render][camera]") {
    const MapViewport v = make_viewport({.cell_x = 8, .cell_y = 0}, kClassicView);
    const MapViewport original{.cell_x = 8, .cell_y = 0};
    CHECK(v.cell_x == original.cell_x);
    CHECK(v.cell_y == original.cell_y);
    CHECK(v.origin == original.origin);
    CHECK(v.redraw == original.redraw);
    CHECK(v.deepest_level == original.deepest_level);
    CHECK(v.scroll == Point{});
    CHECK(redraw_cells(v) == redraw_cells(original));
    const MapViewport wide = make_viewport({.cell_x = 8, .cell_y = 0, .offset = {4, 2}}, {32, 16, 1248, 1012}, 12);
    CHECK(wide.redraw == Rect{32, 16, 1248, 1012});
    CHECK(wide.scroll == Point{4, 2});
    CHECK(wide.deepest_level == 12);
}
