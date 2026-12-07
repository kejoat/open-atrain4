// Keeping the mouse inside the window (mouse_confine.hpp): when the grab is on and released, without a real window.
#include "oa4/app/mouse_confine.hpp"

#include <catch2/catch_test_macros.hpp>
#include <vector>

using oa4::app::ConfineSituation;
using oa4::app::MouseConfine;

namespace {
struct FakeGrabber final : oa4::app::MouseGrabber {
    std::vector<bool> calls;
    bool accept = true;
    bool set_grab(bool grab) override {
        calls.push_back(grab);
        return accept;
    }
};
}  // namespace

TEST_CASE("mouse confine: off by default, grabs only when wanted", "[app][confine]") {
    FakeGrabber g;
    MouseConfine c(g);
    c.update({});
    CHECK(g.calls.empty());
    CHECK_FALSE(c.grabbed());
    ConfineSituation s;
    s.wanted = true;
    c.update(s);
    c.update(s);  // no repeat call
    CHECK(g.calls == std::vector<bool>{true});
    CHECK(c.grabbed());
}

TEST_CASE("mouse confine: released on focus loss, dialog and Ctrl+Alt, grabbed again after", "[app][confine]") {
    FakeGrabber g;
    MouseConfine c(g);
    ConfineSituation s;
    s.wanted = true;
    c.update(s);
    s.focused = false;
    c.update(s);
    CHECK_FALSE(c.grabbed());
    s.focused = true;
    c.update(s);
    CHECK(c.grabbed());
    s.dialog_open = true;
    c.update(s);
    CHECK_FALSE(c.grabbed());
    s.dialog_open = false;
    s.ctrl_alt_held = true;
    c.update(s);
    CHECK_FALSE(c.grabbed());
    s.ctrl_alt_held = false;
    c.update(s);
    CHECK(c.grabbed());
    s.wanted = false;  // switched off in Optionen
    c.update(s);
    CHECK_FALSE(c.grabbed());
    CHECK(g.calls == std::vector<bool>{true, false, true, false, true, false});
}

TEST_CASE("mouse confine: exclusive fullscreen needs no grab; a refusal is not retried; the end frees",
          "[app][confine]") {
    FakeGrabber g;
    {
        MouseConfine c(g);
        ConfineSituation s;
        s.wanted = true;
        s.exclusive_fullscreen = true;
        c.update(s);
        CHECK(g.calls.empty());
        g.accept = false;
        s.exclusive_fullscreen = false;
        c.update(s);
        c.update(s);
        CHECK(g.calls.size() == 1);
        CHECK_FALSE(c.grabbed());
        g.accept = true;
    }
    CHECK(g.calls.size() == 2);  // the destructor released (wish was still on)
    CHECK_FALSE(g.calls.back());
}
