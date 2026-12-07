// When the OS mouse cursor shows (cursor_policy.hpp): the game draws its own cursor, so inside its window the OS one
// hides.
#include "oa4/app/cursor_policy.hpp"

#include <catch2/catch_test_macros.hpp>

using oa4::app::CursorSituation;
using oa4::app::system_cursor_visible;

TEST_CASE("OS cursor: hidden everywhere in the game window, bars included (#94)", "[app][cursor]") {
    CursorSituation s;
    s.in_window = true;
    CHECK_FALSE(system_cursor_visible(s));  // over the canvas or the letterbox bars of the 4:3 title: the game's cursor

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
