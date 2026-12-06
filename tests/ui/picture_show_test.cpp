// The news picture show (ui.md 3.1): picture over the saved background, clip first, the wait, Esc during the clip,
// the stale abort flag with no clip, the intro's no-wait mode, and the animated variant (ui.md 3.2).
#include "oa4/ui/picture_show.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

#include "../formats/flic_builder.hpp"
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

namespace {

using namespace oa4::formats::test;

// A 4 x 2 FLI: frame 0 = palette entry 0 + all 9, frame 1 = all 10, ring frame = all 11 (not played).
formats::Flic small_flic() {
    return formats::read_flic(flic(false, 4, 2,
                                   {{color(formats::flic_chunk::color_256, 0, {252, 0, 0}), brun_fill(4, 2, 9)},
                                    {brun_fill(4, 2, 10)},
                                    {brun_fill(4, 2, 11)}},
                                   2),
                              "RE_006.FLC");
}

formats::Palette base_palette() {
    formats::Palette p;
    p.colors.fill({5, 5, 5});
    return p;
}

}  // namespace

TEST_CASE("animated show: frames every 18 ms at (270,90), the palette one step later, the clip, two waits",
          "[ui][picture][flic]") {
    Setup s;
    const formats::Flic f = small_flic();
    PictureShow show;
    show.open(s.d, s.picture, {80, 60}, &s.voice,
              {.clip = "NEWS.VOC", .animation = PictureShow::Animation{.flic = &f, .palette = base_palette()}});
    CHECK(s.started == "NEWS.VOC");  // after the first frame (2767:024e, then voice_play)
    CHECK(s.fb.at({80 + 270, 60 + 90}) == 9);
    CHECK(s.fb.at({80 + 273, 60 + 91}) == 9);
    CHECK(s.fb.at({80 + 274, 60 + 90}) == 77);  // only the FLIC's own size is drawn
    REQUIRE(show.palette() != nullptr);
    CHECK(show.palette()->colors[0] == formats::Rgb{5, 5, 5});  // frame 0 shows with the picture's palette first
    CHECK_FALSE(show.update(s.d, 17'000));
    CHECK(show.frames_shown() == 1);
    CHECK_FALSE(show.update(s.d, 1'000));  // 18 ms: palette of frame 0, then frame 1
    CHECK(show.frames_shown() == 2);
    CHECK(show.palette()->colors[0] == formats::Rgb{255, 0, 0});  // 252 >> 2 = 63 -> 255
    CHECK(show.palette()->colors[224] == formats::Rgb{5, 5, 5});  // entries 224..255 stay the picture's
    CHECK(s.fb.at({80 + 270, 60 + 90}) == 10);
    CHECK_FALSE(show.update(s.d, 18'000));
    CHECK_FALSE(show.animating());  // the ring frame is not played
    CHECK(s.fb.at({80 + 270, 60 + 90}) == 10);
    CHECK(s.playing);  // the clip runs on after the last frame
    s.playing = false;
    CHECK_FALSE(show.update(s.d));
    for (int wait = 0; wait < 2; ++wait) {
        CHECK_FALSE(show.update(s.d));
        s.press(Button::left, {300, 100});
        CHECK_FALSE(show.update(s.d));  // answered
        if (wait == 0) {
            CHECK_FALSE(show.update(s.d));  // released: the second wait (2767:0b47) starts
        }
    }
    CHECK(show.update(s.d));
    show.close(s.d);
    CHECK(show.palette() == nullptr);
    CHECK(s.fb.at({80 + 270, 60 + 90}) == 5);
}

TEST_CASE("animated show: Esc during the clip ends it without a wait", "[ui][picture][flic]") {
    Setup s;
    const formats::Flic f = small_flic();
    PictureShow show;
    show.open(s.d, s.picture, {0, 0}, &s.voice,
              {.clip = "NEWS.VOC", .animation = PictureShow::Animation{.flic = &f, .palette = base_palette()}});
    s.press(Button::right);
    CHECK_FALSE(show.update(s.d, 18'000));
    CHECK_FALSE(s.playing);
    CHECK(show.voice_aborted());
    CHECK(show.frames_shown() == 1);  // stopped before the next frame
    CHECK(show.update(s.d));
    show.close(s.d);
}

TEST_CASE("animated show without sound: the frames run alone, Esc stops them, the waits follow",
          "[ui][picture][flic]") {
    Setup s;
    const formats::Flic f = small_flic();
    PictureShow show;
    show.open(s.d, s.picture, {0, 0}, nullptr,
              {.clip = "NEWS.VOC", .animation = PictureShow::Animation{.flic = &f, .palette = base_palette()}});
    CHECK(show.animating());
    CHECK_FALSE(show.update(s.d, 18'000));
    CHECK(show.frames_shown() == 2);
    CHECK_FALSE(show.update(s.d, 18'000));  // end of the frames: the first wait
    CHECK_FALSE(show.animating());
    s.press(Button::left, {10, 10});
    CHECK_FALSE(show.update(s.d));
    CHECK_FALSE(show.update(s.d));  // second wait
    s.press(Button::left, {10, 10});
    CHECK_FALSE(show.update(s.d));
    CHECK(show.update(s.d));
    show.close(s.d);

    // Esc (or the right button) stops the frames; DS:0x2561 is untouched, so both waits still come.
    show.open(s.d, s.picture, {0, 0}, nullptr,
              {.animation = PictureShow::Animation{.flic = &f, .palette = base_palette()}});
    s.press(Button::right);
    CHECK_FALSE(show.update(s.d, 18'000));
    CHECK(show.frames_shown() == 1);
    CHECK_FALSE(show.voice_aborted());
    CHECK_FALSE(show.update(s.d));
    show.close(s.d);

    // A clip stopped earlier (stale flag) skips the waits after the frames.
    show.open(s.d, s.picture, {0, 0}, nullptr,
              {.aborted_before = true, .animation = PictureShow::Animation{.flic = &f, .palette = base_palette()}});
    CHECK_FALSE(show.update(s.d, 18'000));
    CHECK(show.update(s.d, 18'000));
    show.close(s.d);
}

TEST_CASE("animated show with a missing file: the picture stays still, no clip, the waits", "[ui][picture][flic]") {
    Setup s;
    PictureShow show;
    show.open(s.d, s.picture, {0, 0}, &s.voice,
              {.clip = "NEWS.VOC", .animation = PictureShow::Animation{.flic = nullptr, .palette = base_palette()}});
    CHECK(s.started.empty());
    REQUIRE(show.palette() != nullptr);
    CHECK(show.palette()->colors[0] == formats::Rgb{5, 5, 5});
    CHECK_FALSE(show.update(s.d, 50'000));
    s.press(Button::left, {10, 10});
    CHECK_FALSE(show.update(s.d));
    CHECK_FALSE(show.update(s.d));
    s.press(Button::left, {10, 10});
    CHECK_FALSE(show.update(s.d));
    CHECK(show.update(s.d));
    show.close(s.d);
}
