// When the OS mouse cursor shows (cursor_policy.hpp): the game draws its own cursor, so only over the canvas it hides.
#include "oa4/app/cursor_policy.hpp"

#include <catch2/catch_test_macros.hpp>

using oa4::app::CursorSituation;
using oa4::app::system_cursor_visible;

TEST_CASE("OS cursor: hidden over the canvas, shown everywhere the game draws no cursor", "[app][cursor]") {
    CursorSituation s;
    s.canvas = {100, 50, 640, 480};  // letterbox bars left and right
    s.in_window = true;
    s.pointer = {300, 200};
    CHECK_FALSE(system_cursor_visible(s));  // over the canvas: only the game's cursor

    SECTION("outside the canvas: letterbox bar, other edges") {
        s.pointer = {50, 200};  // left bar
        CHECK(system_cursor_visible(s));
        s.pointer = {100 + 640, 200};  // first pixel right of the canvas
        CHECK(system_cursor_visible(s));
        s.pointer = {100, 50};  // first canvas pixel
        CHECK_FALSE(system_cursor_visible(s));
        s.pointer = {100 + 639, 50 + 479};  // last canvas pixel
        CHECK_FALSE(system_cursor_visible(s));
    }
    SECTION("over an ImGui overlay: F1 diagnostics, the map editor") {
        s.over_overlay = true;
        CHECK(system_cursor_visible(s));
    }
    SECTION("focus lost or the pointer left the window") {
        s.focused = false;
        CHECK(system_cursor_visible(s));
        s.focused = true;
        s.in_window = false;
        CHECK(system_cursor_visible(s));
    }
    SECTION("relative mouse mode keeps it hidden whatever else") {
        s.relative = true;
        s.over_overlay = true;
        s.focused = false;
        CHECK_FALSE(system_cursor_visible(s));
    }
}
