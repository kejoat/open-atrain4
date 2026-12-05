// Camera rules of render/camera.hpp (maps.md "Camera limits", "180 degree view"; ui.md 4.4): scroll codes, steps,
// the original's clamp, pixel offsets, the rotated camera and the viewport.
#include "oa4/render/camera.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace oa4::render;

namespace {

const Rect kClassicView{32, 16, 448, 432};  // map view of the Classic screen with satellite stage 3

CameraBounds smooth(CameraBounds b) {
    b.even_rows = false;
    return b;
}

}  // namespace

TEST_CASE("camera: scroll event codes map to the eight directions", "[render][camera]") {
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
    // Digit keys and pad buttons: the number-pad layout.
    CHECK(scroll_dir_from_code('1') == ScrollDir::down_left);
    CHECK(scroll_dir_from_code('2') == ScrollDir::down);
    CHECK(scroll_dir_from_code('4') == ScrollDir::left);
    CHECK(scroll_dir_from_code('6') == ScrollDir::right);
    CHECK(scroll_dir_from_code('7') == ScrollDir::up_left);
    CHECK(scroll_dir_from_code('9') == ScrollDir::up_right);
    CHECK_FALSE(scroll_dir_from_code('5').has_value());
    CHECK_FALSE(scroll_dir_from_code('0').has_value());
    CHECK(is_scroll_centre_code('5'));
    CHECK(is_scroll_centre_code(0xD7));
    CHECK_FALSE(is_scroll_centre_code('6'));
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

TEST_CASE("camera: the original's clamp range", "[render][camera]") {
    CHECK(visible_cells({448, 432}) == Size{14, 54});
    // Main view with the satellite at stage 3: x 1..111, y 0..61 (60 after clearing bit 0) at full size, x 1..97,
    // y 0..7 (6) at half size.
    CHECK(camera_limits(kClassicView) == CameraBounds{.min = {1, 0}, .max = {111, 61}});
    CHECK(camera_limits(kClassicView, 2) == CameraBounds{.min = {1, 0}, .max = {97, 7}});
    CHECK(camera_bounds({448, 432}) == camera_limits(kClassicView));
    // Stage 1 (satellite x 592) and a height that is not a multiple of 8.
    CHECK(camera_limits({32, 16, 560, 432}).max == Point{108, 61});
    CHECK(camera_limits({32, 16, 448, 428}).max == Point{111, 61});  // -428 / 8 = -53, minus 1 for the remainder
    // C division truncates toward zero: -450 / 32 = -14.
    CHECK(camera_limits({32, 16, 450, 432}).max.x == 111);
    // Both left sub-menus open (left edge 128) in a single window: both limits move by -3z.
    CHECK(camera_limits({128, 16, 352, 432}) == CameraBounds{.min = {-2, 0}, .max = {111, 61}});
    CHECK(camera_limits({128, 16, 352, 432}, 2).min.x == -5);
    CHECK(camera_limits({128, 16, 352, 432}, 1, {.single_window = false}).min.x == 1);
    // Window 0 in dual mode: -z * (shift / 32).
    CHECK(camera_limits(kClassicView, 2, {.single_window = false, .dual_shift = 70}).min.x == 1 - 2 * 2);
    // A wider view shows more cells, so the camera can go less far.
    CHECK(camera_bounds({1408, 920}) == CameraBounds{.min = {1, 0}, .max = {81, 0}});
}

TEST_CASE("camera: clamping keeps the top row even", "[render][camera]") {
    const CameraBounds b = camera_limits(kClassicView);
    CHECK(clamp_camera({.cell_x = -3, .cell_y = 200}, b) == Camera{.cell_x = 1, .cell_y = 60});
    CHECK(clamp_camera({.cell_x = 50, .cell_y = 33}, b) == Camera{.cell_x = 50, .cell_y = 32});
    CHECK(clamp_camera({.cell_x = 0, .cell_y = 0}, b) == Camera{.cell_x = 1, .cell_y = 0});  // column 0 never
    CHECK(clamp_camera({.cell_x = 50, .cell_y = 33}, smooth(b)) == Camera{.cell_x = 50, .cell_y = 33});
    // A view larger than the map: the minimum wins.
    CHECK(clamp_camera({.cell_x = 40, .cell_y = 40}, camera_bounds({8000, 2000})) == Camera{.cell_x = 1, .cell_y = 0});
}

TEST_CASE("camera: vanilla steps move s columns or 2 s rows and stop at the limits", "[render][camera]") {
    const CameraBounds b = camera_limits(kClassicView);
    const Camera start{.cell_x = 8, .cell_y = 0};
    CHECK(scroll_cells(start, ScrollDir::right, 1, b) == Camera{.cell_x = 9, .cell_y = 0});
    CHECK(scroll_cells(start, ScrollDir::down, 1, b) == Camera{.cell_x = 8, .cell_y = 2});
    CHECK(scroll_cells(start, ScrollDir::down_right, 3, b) == Camera{.cell_x = 11, .cell_y = 6});
    CHECK(scroll_cells(start, ScrollDir::up, 1, b) == start);  // already at the top
    CHECK(scroll_cells(start, ScrollDir::up_left, 1, b) == Camera{.cell_x = 7, .cell_y = 0});
    CHECK(scroll_cells(start, ScrollDir::left, 99, b) == Camera{.cell_x = 1, .cell_y = 0});
    CHECK(scroll_cells({.cell_x = 110, .cell_y = 60}, ScrollDir::down_right, 1, b) ==
          Camera{.cell_x = 111, .cell_y = 60});
    // Step size is clamped to the movement index range 1..99.
    CHECK(scroll_cells(start, ScrollDir::right, 0, b) == Camera{.cell_x = 9, .cell_y = 0});
    CHECK(scroll_cells(start, ScrollDir::right, 500, b) == Camera{.cell_x = 107, .cell_y = 0});
}

TEST_CASE("camera: pixel scrolling (remake extra) and clamping in pixel space", "[render][camera]") {
    const CameraBounds b = smooth(camera_limits(kClassicView));
    const Camera start{.cell_x = 8, .cell_y = 0};
    CHECK(scroll_pixels(start, {5, 3}, b) == Camera{.cell_x = 8, .cell_y = 0, .offset = {5, 3}});
    CHECK(scroll_pixels(start, {40, 17}, b) == Camera{.cell_x = 9, .cell_y = 2, .offset = {8, 1}});
    CHECK(scroll_pixels(start, {-1, -1}, b) == Camera{.cell_x = 7, .cell_y = 0, .offset = {31, 0}});
    // The farthest position has offset 0.
    CHECK(scroll_pixels({.cell_x = 111, .cell_y = 61}, {20, 5}, b) == Camera{.cell_x = 111, .cell_y = 61});
    CHECK(snap_to_cells({.cell_x = 3, .cell_y = 4, .offset = {7, 2}}) == Camera{.cell_x = 3, .cell_y = 4});
    // A step keeps the pixel offset.
    CHECK(scroll_cells({.cell_x = 8, .cell_y = 0, .offset = {5, 3}}, ScrollDir::right, 1, b) ==
          Camera{.cell_x = 9, .cell_y = 0, .offset = {5, 3}});
}

TEST_CASE("camera: centring on a cell", "[render][camera]") {
    const CameraBounds b = camera_limits(kClassicView);
    CHECK(centre_on({64, 64}, {448, 432}, b) == Camera{.cell_x = 57, .cell_y = 36});
    CHECK(centre_on({2, 2}, {448, 432}, b) == Camera{.cell_x = 1, .cell_y = 0});
    CHECK(centre_on({127, 127}, {448, 432}, b) == Camera{.cell_x = 111, .cell_y = 60});
}

TEST_CASE("camera: the 180 degree picture's mirrored camera", "[render][camera]") {
    const CameraBounds b = camera_limits(kClassicView);
    // vx' = 2 (64 - 1) - vx - 14, vy' = 118 - vy - 54, at most 114 - 54.
    CHECK(rotated_camera({.cell_x = 8, .cell_y = 0}, kClassicView, 1, b) == Camera{.cell_x = 104, .cell_y = 60});
    CHECK(rotated_camera({.cell_x = 40, .cell_y = 20}, kClassicView, 1, b) == Camera{.cell_x = 72, .cell_y = 44});
    CHECK(rotated_camera({.cell_x = 111, .cell_y = 60}, kClassicView, 1, b) == Camera{.cell_x = 1, .cell_y = 4});
    // Clamped like every camera change: odd rows become even, x stays >= 1.
    CHECK(rotated_camera({.cell_x = 112, .cell_y = 3}, kClassicView, 1, b) == Camera{.cell_x = 1, .cell_y = 60});
    // Half size: H = 108, vx' = 2 (64 - 2) - vx - 28.
    const CameraBounds b2 = camera_limits(kClassicView, 2);
    CHECK(rotated_camera({.cell_x = 8, .cell_y = 0}, kClassicView, 2, b2) == Camera{.cell_x = 88, .cell_y = 6});
}

TEST_CASE("camera: the viewport of the Classic main view is the original's", "[render][camera]") {
    const MapViewport v = make_viewport({.cell_x = 8, .cell_y = 0}, kClassicView);
    const MapViewport original{.cell_x = 8, .cell_y = 0};
    CHECK(v.cell_x == original.cell_x);
    CHECK(v.cell_y == original.cell_y);
    CHECK(v.origin == original.origin);
    CHECK(v.redraw == original.redraw);
    CHECK(v.deepest_level == original.deepest_level);
    CHECK(v.zoom == 1);
    CHECK_FALSE(v.rotated);
    CHECK(v.scroll == Point{});
    CHECK(redraw_cells(v) == redraw_cells(original));
    const MapViewport wide =
        make_viewport({.cell_x = 8, .cell_y = 0, .offset = {4, 2}}, {32, 16, 1248, 1012}, 12, 2, true);
    CHECK(wide.redraw == Rect{32, 16, 1248, 1012});
    CHECK(wide.scroll == Point{4, 2});
    CHECK(wide.deepest_level == 12);
    CHECK(wide.zoom == 2);
    CHECK(wide.rotated);
}
