// The news picture show (ui.md 3.1): picture over the saved background, clip first, the wait, Esc during the clip,
// the stale abort flag with no clip, and the intro's no-wait mode.
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "oa4/ui/picture_show.hpp"
#include "ui_test_support.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui;
using namespace oa4::ui::test;
using render::Framebuffer8;

struct Setup {
    formats::BitmapFont l16 = make_font(16, "");
    formats::BitmapFont f8 = make_font(8, "");
    formats::A4Fmt fmt = make_fmt(25, {});
    FakePictures pics;
    Framebuffer8 fb{{800, 600}, 5};
    Desktop d{fb, {.fmt = &fmt, .fonts = {&l16, &l16, &f8, &f8}, .pictures = &pics}, test_cursor()};
    formats::IndexedImage picture{640, 480, std::vector<std::uint8_t>(640 * 480, 77)};
    bool playing = false;
    std::string started;
    VoiceHooks voice;

    Setup() {
        voice.start = [this](const std::string& n) {
            started = n;
            playing = true;
        };
        voice.playing = [this] { return playing; };
        voice.stop = [this] { playing = false; };
    }
    void press(Button b, render::Point at = {300, 100}) {
        d.input().mouse_move(at);
        d.input().mouse_button(b, true);
        d.input().mouse_button(b, false);
    }
};

}  // namespace

TEST_CASE("picture show: the clip plays to the end, then any event ends it; the background comes back",
          "[ui][picture]") {
    Setup s;
    PictureShow show;
    show.open(s.d, s.picture, {80, 60}, &s.voice, {.clip = "NEWS.VOC"});
    CHECK(s.started == "NEWS.VOC");
    CHECK(s.fb.at({80, 60}) == 77);
    CHECK(s.fb.at({719, 539}) == 77);
    CHECK(s.fb.at({79, 60}) == 5);  // only the 640x480 area
    // A left click while the clip plays is not an answer.
    s.press(Button::left, {300, 100});
    CHECK_FALSE(s.d.input().button_down());
    CHECK_FALSE(show.update(s.d));
    CHECK(s.playing);
    s.playing = false;  // the clip ends
    CHECK_FALSE(show.update(s.d));
    // A left click below y 400 of the picture is no answer either (wait table 0..639 x 0..399 of the picture).
    s.press(Button::left, {300, 60 + 420});
    CHECK_FALSE(show.update(s.d));
    s.press(Button::left, {300, 60 + 100});
    CHECK_FALSE(show.update(s.d));  // answered; now the release wait
    CHECK(show.update(s.d));
    CHECK_FALSE(show.voice_aborted());
    show.close(s.d);
    CHECK_FALSE(show.is_open());
    CHECK(s.fb.at({80, 60}) == 5);
    CHECK(s.fb.at({719, 539}) == 5);
}

TEST_CASE("picture show: Esc during the clip stops it and skips the wait (DS:0x2561)", "[ui][picture]") {
    Setup s;
    PictureShow show;
    show.open(s.d, s.picture, {0, 0}, &s.voice, {.clip = "NEWS.VOC"});
    s.press(Button::right);  // = Esc
    CHECK_FALSE(show.update(s.d));
    CHECK_FALSE(s.playing);
    CHECK(show.voice_aborted());
    CHECK(show.update(s.d));  // buttons up: over, no wait
    show.close(s.d);

    // No clip plays (sound off): the old flag decides. Aborted before: no wait at all.
    PictureShow silent;
    silent.open(s.d, s.picture, {0, 0}, nullptr, {.clip = "NEWS.VOC", .aborted_before = true});
    CHECK(silent.update(s.d));
    CHECK(silent.voice_aborted());
    silent.close(s.d);
    // Not aborted before: it waits for an event.
    silent.open(s.d, s.picture, {0, 0}, nullptr, {.clip = "NEWS.VOC", .aborted_before = false});
    CHECK_FALSE(silent.update(s.d));
    s.press(Button::left, {10, 10});
    CHECK_FALSE(silent.update(s.d));
    CHECK(silent.update(s.d));
    silent.close(s.d);
}

TEST_CASE("picture show without wait: the picture stays until close (the first game's intro)", "[ui][picture]") {
    Setup s;
    PictureShow show;
    show.open(s.d, s.picture, {0, 0}, &s.voice, {.wait = false});
    CHECK(s.started.empty());
    CHECK(show.update(s.d));
    CHECK(show.is_open());
    CHECK(s.fb.at({5, 5}) == 77);
    show.close(s.d);
    CHECK(s.fb.at({5, 5}) == 5);
}
