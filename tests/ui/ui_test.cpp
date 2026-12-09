#include <array>
#include <catch2/catch_test_macros.hpp>
#include <tuple>

#include "oa4/formats/error.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/clock.hpp"
#include "oa4/ui/cursor.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/fmt_window.hpp"
#include "oa4/ui/hit.hpp"
#include "oa4/ui/hover.hpp"
#include "oa4/ui/input.hpp"
#include "oa4/ui/map_frame.hpp"
#include "oa4/ui/message.hpp"
#include "oa4/ui/title_flow.hpp"
#include "oa4/ui/window_stack.hpp"
#include "ui_test_support.hpp"

using namespace oa4::ui;
using namespace oa4::ui::test;
using oa4::render::Framebuffer8;
using oa4::render::Point;
using oa4::render::Rect;

namespace {

FmtFonts fonts_of(const oa4::formats::BitmapFont& l16, const oa4::formats::BitmapFont& s16,
                  const oa4::formats::BitmapFont& l8, const oa4::formats::BitmapFont& s8) {
    return {&l16, &s16, &l8, &s8};
}

}  // namespace

TEST_CASE("canvas primitives and clipping", "[ui][canvas]") {
    Framebuffer8 fb({20, 20}, 0);
    Canvas c(fb);
    c.box(2, 2, 5, 4, 7);
    CHECK(fb.at({2, 2}) == 7);
    CHECK(fb.at({5, 4}) == 7);
    CHECK(fb.at({6, 4}) == 0);
    c.outline(10, 10, 14, 13, 3);
    CHECK(fb.at({10, 10}) == 3);
    CHECK(fb.at({12, 13}) == 3);
    CHECK(fb.at({12, 11}) == 0);  // interior untouched
    c.line(0, 19, 5, 19, 9);
    CHECK(fb.at({3, 19}) == 9);
    c.line(0, 0, 4, 4, 5);  // diagonal
    CHECK(fb.at({2, 2}) == 5);
    c.set_clip({0, 0, 3, 3});
    c.box(0, 0, 19, 19, 1);
    CHECK(fb.at({3, 3}) == 1);
    CHECK(fb.at({4, 4}) == 5);  // outside the clip: unchanged
    c.reset_clip();
    c.box(-5, -5, 100, 100, 2);  // never throws, covers everything
    CHECK(fb.at({19, 19}) == 2);
}

TEST_CASE("picture blits and glyphs", "[ui][canvas]") {
    Framebuffer8 fb({16, 16}, 0);
    Canvas c(fb);
    const oa4::formats::IndexedImage img{2, 2, {0, 5, 6, 0}};
    c.picture(img, 1, 1);
    CHECK(fb.at({1, 1}) == 0);
    CHECK(fb.at({2, 1}) == 5);
    fb.fill(9);
    c.picture_keyed(img, 1, 1);
    CHECK(fb.at({1, 1}) == 9);  // index 0 is skipped
    CHECK(fb.at({2, 1}) == 5);
    c.picture(img, 15, 15);  // mostly outside: clipped, no crash
    CHECK(fb.at({15, 15}) == 0);

    const auto font = make_font(16, "A");
    fb.fill(1);
    CHECK(c.glyph_transparent(font, 'A', 0, 0, 7, 16));
    CHECK(fb.at({7, 15}) == 7);
    CHECK_FALSE(c.glyph_transparent(font, 'A', 9, 0, 7, 16));  // 9 + 7 = 16 is outside the 16 columns
    c.set_text_clip(0, 7);
    CHECK_FALSE(c.glyph_transparent(font, 'A', 1, 0, 8, 16));
    c.reset_text_clip();
    fb.fill(1);
    c.glyph_inverse(font, 'A', 0, 0, 12, 10);  // black glyph on 12, 10 rows
    CHECK(fb.at({0, 9}) == 0);
    CHECK(fb.at({0, 10}) == 1);
    c.glyph_inverse(font, 'B', 0, 0, 12, 10);  // empty glyph: all background
    CHECK(fb.at({0, 0}) == 12);
}

TEST_CASE("window frame pixels", "[ui][fmt]") {
    const auto f = make_font(16, "");
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(90, {win(1, 20, 16, {}), win(6, 20, 16, {}), win(70, 30, 16, {})});
    FmtRenderer r(fmt, fonts_of(f, f, f8, f8));
    Framebuffer8 fb({64, 40}, 0x55);
    Canvas c(fb);

    r.draw(c, 1, 4, 4, {.satellite_stage = 1});
    CHECK(fb.at({4, 4}) == colour::black);
    CHECK(fb.at({23, 19}) == colour::black);
    CHECK(fb.at({10, 4}) == colour::black);
    CHECK(fb.at({5, 5}) == colour::dark);
    CHECK(fb.at({6, 5}) == colour::light_grey);
    CHECK(fb.at({5, 18}) == colour::dark);        // bottom left inner corner
    CHECK(fb.at({22, 18}) == colour::dark);       // bottom right
    CHECK(fb.at({22, 5}) == colour::light_grey);  // top right only from satellite stage 2
    CHECK(fb.at({3, 4}) == 0x55);

    fb.fill(0x55);
    r.draw(c, 1, 4, 4, {.satellite_stage = 2});
    CHECK(fb.at({22, 5}) == colour::dark);

    fb.fill(0x55);
    r.draw(c, 6, 4, 4, {.satellite_stage = 3});  // window 6: filled bottom, no bottom corner pixels
    CHECK(fb.at({5, 18}) == colour::light_grey);
    CHECK(fb.at({22, 18}) == colour::light_grey);
    CHECK(fb.at({5, 5}) == colour::dark);

    fb.fill(0x55);
    r.draw(c, 70, 0, 0, {.satellite_stage = 3});  // sales bar: no top right corner pixel
    CHECK(fb.at({28, 1}) == colour::light_grey);

    fb.fill(0x55);
    const auto empty = r.draw(c, 3, 0, 0);
    CHECK(empty.hits.size() == 1);
    CHECK(fb.at({0, 0}) == 0x55);
    CHECK_THROWS_AS(r.draw(c, 90, 0, 0), oa4::formats::FormatError);
}

TEST_CASE("window records: boxes, text offsets, hit boxes", "[ui][fmt]") {
    const auto l16 = make_font(16, "", "P");
    const auto s16 = make_font(16, "", "Q", oa4::formats::FontVariant::small);
    const auto l8 = make_font(8, "", "N");
    const auto s8 = make_font(8, "", "S", oa4::formats::FontVariant::small);
    const auto fmt = make_fmt(
        2,
        {win(1, 200, 100,
             {rec('D', {8, 9, 100, 13}, "PP"), rec('b', {10, 30, 60, 18}, " P"), rec('B', {10, 50, 40, 18}, "P"),
              rec('C', {70, 50, 40, 18}), rec('A', {10, 75, 30, 10}), rec('M', {120, 10, 20, 20}),
              rec('L', {0, 90, 20, 90, 4, 0}), rec('L', {120, 40, 130, 45, 5, 1}), rec('6', {150, 70}, "N"),
              rec('5', {150, 80}, "S"), rec('0', {20, 70}, "P"), rec('3', {160, 10}, "Q"), rec('4', {160, 30}, "P")})});
    FmtRenderer r(fmt, fonts_of(l16, s16, l8, s8));
    Framebuffer8 fb({300, 200}, 0);
    Canvas c(fb);
    const auto w = r.draw(c, 1, 100, 50);

    // D title bar: outline 0x0B, white fill, text centred: offset ((100 - 16 - 1) div 2) - 1 = 40, glyph at +1.
    CHECK(fb.at({108, 59}) == colour::grey);
    CHECK(fb.at({109, 60}) == colour::white);
    CHECK(FmtRenderer::centred_text_offset(100, 2) == 40);
    CHECK(fb.at({100 + 8 + 41, 50 + 9 + 1 + 3}) == colour::black);
    // b: grey fill, left aligned, leading space = 8 px: glyph 'P' column at X + x + 8 + 1.
    CHECK(fb.at({100 + 10 + 5, 50 + 30 + 5}) == colour::grey);
    CHECK(fb.at({100 + 10 + 9, 50 + 30 + 3}) == colour::black);
    CHECK(fb.at({100 + 10 + 10, 50 + 30 + 3}) == colour::grey);
    // B has no outline (bevel 0); C fills from x + 1 with an outline of 0x0B.
    CHECK(fb.at({110, 100}) == colour::grey);
    CHECK(fb.at({171, 101}) == colour::grey);
    // A draws no fill: the window interior shows.
    CHECK(fb.at({115, 127}) == colour::light_grey);
    // L: line colour 4 -> 0x90; mode 1 outline colour 5 -> 0xBB.
    CHECK(fb.at({110, 140}) == colour::dark);
    CHECK(fb.at({220, 90}) == colour::black);
    CHECK(fb.at({225, 95}) == colour::black);
    CHECK(fb.at({225, 92}) == colour::light_grey);  // inside of the outline
    // Texts: type 6 at (X+x, Y+y), type 0 at y + 2, 3/4 at y.
    CHECK(fb.at({250, 120}) == colour::black);
    CHECK(fb.at({250, 130}) == colour::black);
    CHECK(fb.at({120, 122}) == colour::black);
    CHECK(fb.at({260, 60}) == colour::black);
    CHECK(fb.at({260, 80}) == colour::black);

    // Hit boxes: b, B, C, A, M -> ids 1000.. in order (D registers none); flags 0x2000 except M.
    REQUIRE(w.hits.size() == 6);
    CHECK(w.hits[0].id == 1000);
    CHECK(w.hits[0].kind == kHitOffset);
    CHECK(w.hits[0].x1 == 10);
    CHECK(w.hits[0].y2 == 30 + 18 - 1);
    CHECK(w.hits[0].flags == kFlagHoverGrey);
    CHECK(w.hits[3].id == 1003);
    CHECK(w.hits[4].id == 1004);
    CHECK(w.hits[4].flags == 0);
    CHECK(w.hits[5].kind == kHitEnd);

    // Text wider than the box is not visible (unsigned centring).
    CHECK(FmtRenderer::centred_text_offset(10, 5) > 1000);
    CHECK(FmtRenderer::map_line_colour(1) == 0xC1);
    CHECK(FmtRenderer::map_line_colour(2) == 2);
    CHECK(FmtRenderer::map_line_colour(15) == 0xBF);
    CHECK(FmtRenderer::map_line_colour(200) == 200);
}

TEST_CASE("box clip rule and sales bar clip", "[ui][fmt]") {
    const auto f = make_font(16, "");
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(75, {win(70, 100, 40, {rec('C', {10, 10, 30, 18})})});
    FmtRenderer r(fmt, fonts_of(f, f, f8, f8));
    Framebuffer8 fb({200, 100}, 0);
    Canvas c(fb);
    // Clip starts right of the box: the box is not drawn, but its hit box is still registered.
    auto w = r.draw(c, 70, 0, 0, {.bar_clip = ClipRect{60, 0, 199, 99}});
    CHECK(fb.at({20, 20}) == 0);
    CHECK(fb.at({70, 20}) == colour::light_grey);  // the frame is clipped to the clip rectangle
    CHECK(fb.at({10, 20}) == 0);
    CHECK(w.hits.size() == 2);
    w = r.draw(c, 70, 0, 0);
    CHECK(fb.at({20, 20}) == colour::grey);
}

TEST_CASE("message wrap rule", "[ui][message]") {
    auto lines = wrap_message("ENTSCHULDIGEN SIE DIESE EINSCHALTUNG, HABEN SIE DIE HEUTIGE PRESSE GELESEN ?");
    REQUIRE(lines.size() == 3);
    CHECK(lines[0] == "ENTSCHULDIGEN SIE DIESE");
    CHECK(lines[1] == "EINSCHALTUNG, HABEN SIE DIE");
    CHECK(lines[2] == "HEUTIGE PRESSE GELESEN ?");
    CHECK(wrap_message("A    B   C") == std::vector<std::string>{"A B C"});  // space runs collapse
    // 32 characters fit exactly; a 33rd column is allowed only for a word ending in punctuation.
    const std::string w32(32, 'X');
    CHECK(wrap_message(w32 + " Y")[0] == w32);
    CHECK(wrap_message(std::string(31, 'X') + ". Y")[0] == std::string(31, 'X') + ".");
    CHECK(wrap_message(std::string(32, 'X') + ". Y")[0] == std::string(32, 'X') + ".");  // ends in column 33
    CHECK(wrap_message(std::string(32, 'X') + "A Y")[0] == std::string(32, 'X'));        // plain word: cut
    // A leading space of a line is dropped; at most 4 lines.
    CHECK(wrap_message(" HALLO")[0] == "HALLO");
    const auto many =
        wrap_message(std::string("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA ") + "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB " +
                     "CCCCCCCCCCCCCCCCCCCCCCCCCCCCCCC DDDDDDDDDDDDDDDDDDDDDDDDDDDDDDD EEEEE");
    CHECK(many.size() == 4);
}

TEST_CASE("message resolution: portrait, variant, remap, voice", "[ui][message]") {
    using oa4::formats::MessageRecord;
    using oa4::formats::MessageTable;
    std::vector<MessageRecord> dial(3);
    dial[1] = {0, 1, "GUT"};
    dial[2] = {0, 0, "NEIN"};
    const MessageTable dt(82, dial);
    std::vector<MessageRecord> pn(3);
    pn[0] = {0, 0, "BAUMEISTER:"};
    pn[1] = {1, 7, "BOSS:"};  // 17 = 0x11
    pn[2] = {3, 0, "SEKRETAERIN:"};
    const MessageTable pt(36, pn);

    auto m = resolve_message({.speaker = 2, .dialog = 1}, dt, pt, true, {});
    REQUIRE(m);
    CHECK(m->title == "SEKRETAERIN:");
    CHECK(m->portrait == 30);
    CHECK(m->variant == 1);
    CHECK(m->picture == "F301.256");
    CHECK(m->voice_clip == "1301.CD");
    CHECK(m->lines == std::vector<std::string>{"GUT"});

    m = resolve_message({.speaker = 1, .dialog = 2}, dt, pt, true, {});
    CHECK(m->portrait == 0x11);
    CHECK(m->voice_clip == "1172.CD");
    m = resolve_message({.speaker = 1, .dialog = 2}, dt, pt, true, {.f2557 = true});  // remapped: no voice
    CHECK(m->portrait == 0x1F);
    CHECK(m->voice_clip.empty());
    CHECK(m->picture == "F310.256");

    m = resolve_message({.speaker = 1102, .dialog = 5, .own_text = "EIGEN"}, dt, pt, true, {});
    REQUIRE(m);
    CHECK(m->variant == 1);  // >= 1100: variant 1, speaker 2
    CHECK(m->title == "SEKRETAERIN:");
    CHECK(m->voice_clip == "130995.CD");  // own text: dialog + 990
    CHECK(m->lines == std::vector<std::string>{"EIGEN"});

    CHECK_FALSE(resolve_message({.speaker = 2, .dialog = 1}, dt, pt, false, {}));  // messages off
    CHECK_FALSE(resolve_message({.speaker = 2, .dialog = 0xA0}, dt, pt, true, {}));
    CHECK_THROWS_AS(resolve_message({.speaker = 9, .dialog = 1}, dt, pt, true, {}), oa4::formats::FormatError);
}

TEST_CASE("hit test: kinds, origin, grid, first hit wins", "[ui][hit]") {
    const HitTable t1 = {make_box(kHitAbsolute, 1, 0, 0, 9, 9), make_box(kHitOffset, 2, 0, 0, 9, 9), HitEntry{}};
    const HitTable t2 = {make_box(kHitAbsolute, 3, 0, 0, 99, 99)};
    const std::array<const HitTable*, 2> tables{&t1, &t2};
    CHECK(hit_test(tables, {5, 5}, {50, 50})->id == 1);
    CHECK(hit_test(tables, {55, 55}, {50, 50})->id == 2);
    CHECK(hit_test(tables, {80, 80}, {50, 50})->id == 3);
    CHECK_FALSE(hit_test(tables, {200, 5}, {0, 0}));

    const HitTable disabled = {make_box(-1, 7, 0, 0, 9, 9), make_box(kHitAbsolute, 8, 0, 0, 9, 9)};
    const std::array<const HitTable*, 1> d{&disabled};
    CHECK(hit_test(d, {1, 1}, {0, 0})->id == 8);

    const HitTable with_origin = {make_origin(100, 10), make_box(kHitAbsolute, 4, 0, 0, 9, 9)};
    const HitTable later = {make_box(kHitAbsolute, 5, 0, 0, 9, 9)};
    const std::array<const HitTable*, 2> o{&with_origin, &later};
    CHECK(hit_test(o, {105, 15}, {0, 0})->id == 4);
    CHECK_FALSE(hit_test(o, {5, 5}, {0, 0}));  // the origin also moves the later table
    CHECK(hit_test(o, {105, 15}, {0, 0})->rect == Rect{100, 10, 10, 10});

    HitEntry grid;
    grid.kind = 60;
    grid.columns = 5;
    grid.rows = 6;
    grid.cell_w = 10;
    grid.gap_x = 2;
    grid.cell_h = 8;
    grid.gap_y = 1;
    grid.x0 = 20;
    grid.y0 = 30;
    const HitTable g = {grid};
    const std::array<const HitTable*, 1> gt{&g};
    CHECK(hit_test(gt, {20, 30}, {0, 0})->id == 60 + 246);
    CHECK(hit_test(gt, {20 + 12 * 2 + 3, 30 + 9 * 3 + 1}, {0, 0})->id == 60 + 246 + 3 * 5 + 2);
    CHECK_FALSE(hit_test(gt, {20 + 10, 30}, {0, 0}));           // gap x
    CHECK_FALSE(hit_test(gt, {20, 30 + 8}, {0, 0}));            // gap y
    CHECK(hit_test(gt, {120, 80}, {100, 50})->id == 60 + 246);  // call offset added
    grid.x0 = 1000 + 20;
    grid.y0 = 1000 + 30;
    const HitTable g2 = {grid};
    const std::array<const HitTable*, 1> gt2{&g2};
    CHECK(hit_test(gt2, {20, 30}, {100, 50})->id == 60 + 246);  // absolute: offset ignored
}

TEST_CASE("background stack: save, restore, 20 slots", "[ui][stack]") {
    Framebuffer8 fb({40, 40}, 3);
    Canvas c(fb);
    BackgroundStack stack;
    CHECK(stack.save(c, 5, 2, 2, 10, 10));
    c.box(0, 0, 39, 39, 9);
    CHECK(stack.restore(c, 5, 2, 2));
    CHECK(fb.at({2, 2}) == 3);
    CHECK(fb.at({11, 11}) == 3);
    CHECK(fb.at({12, 12}) == 9);
    CHECK_FALSE(stack.restore(c, 5, 2, 2));  // freed

    for (int i = 0; i < 20; ++i) {
        CHECK(stack.save(c, i, 0, 0, 2, 2));
    }
    CHECK_FALSE(stack.save(c, 99, 0, 0, 2, 2));  // no free slot
    CHECK(stack.used() == 20);
    CHECK(stack.discard(7));
    CHECK(stack.save(c, 99, 0, 0, 2, 2));  // reuses the freed slot
    stack.restore_all(c);
    CHECK(stack.used() == 0);

    // Stacked windows restore in reverse order.
    fb.fill(1);
    CHECK(stack.save(c, 1, 0, 0, 4, 4));
    c.box(0, 0, 3, 3, 2);
    CHECK(stack.save(c, 2, 0, 0, 4, 4));
    c.box(0, 0, 3, 3, 3);
    stack.restore_all(c);
    CHECK(fb.at({0, 0}) == 1);
    // A save partly off screen keeps working.
    CHECK(stack.save(c, 3, 38, 38, 10, 10));
    c.box(38, 38, 39, 39, 8);
    CHECK(stack.restore(c, 3, 38, 38));
    CHECK(fb.at({39, 39}) == 1);
}

TEST_CASE("software cursor draws at mouse - 1 and restores", "[ui][cursor]") {
    Framebuffer8 fb({40, 40}, 4);
    SoftwareCursor cur(test_cursor());
    cur.move(fb, {10, 10});
    CHECK(fb.at({9, 9}) == 4);  // hidden
    cur.show(fb);
    CHECK(fb.at({9, 9}) == 0xFF);
    CHECK(fb.at({11, 11}) == 0xFF);
    CHECK(fb.at({12, 12}) == 4);
    cur.move(fb, {20, 20});
    CHECK(fb.at({9, 9}) == 4);
    CHECK(fb.at({19, 19}) == 0xFF);
    cur.hide(fb);
    CHECK(fb.at({19, 19}) == 4);
    cur.move(fb, {0, 0});
    cur.show(fb);  // partly off screen
    CHECK(fb.at({1, 1}) == 0xFF);
    cur.hide(fb);
    CHECK(fb.at({1, 1}) == 4);
}

TEST_CASE("mouse range: Classic keeps the original limit", "[ui][input]") {
    CHECK(mouse_range({640, 480}) == Rect{1, 1, 638, 462});
    InputRouter in;
    in.set_range(mouse_range({640, 480}));
    in.mouse_move({900, 900});
    CHECK(in.position() == Point{638, 462});
    in.mouse_move({-5, -5});
    CHECK(in.position() == Point{1, 1});
}

TEST_CASE("mouse range: widescreen reaches every canvas pixel", "[ui][cursor][input]") {
    for (const oa4::render::Size canvas : {oa4::render::Size{1920, 1080}, oa4::render::Size{3840, 2160}}) {
        INFO(canvas.w << "x" << canvas.h);
        CHECK(mouse_range(canvas) == Rect{0, 0, canvas.w - 1, canvas.h - 1});
        InputRouter in;
        in.set_range(mouse_range(canvas));
        in.mouse_move({canvas.w + 50, canvas.h + 50});
        CHECK(in.position() == Point{canvas.w - 1, canvas.h - 1});
        in.mouse_move({-5, -5});
        CHECK(in.position() == Point{0, 0});
        in.mouse_move({canvas.w - 1, canvas.h - 1});
        CHECK(in.position() == Point{canvas.w - 1, canvas.h - 1});
    }
    // The cursor at the last pixel: the hotspot (image (1, 1)) is drawn there, the rest is clipped, and hiding it
    // restores what was below.
    Framebuffer8 fb({40, 30}, 4);
    SoftwareCursor cur(test_cursor());
    cur.move(fb, {39, 29});
    cur.show(fb);
    CHECK(fb.at({39, 29}) == 0xFF);
    CHECK(fb.at({38, 28}) == 0xFF);
    CHECK(fb.at({37, 27}) == 4);
    cur.hide(fb);
    CHECK(fb.at({39, 29}) == 4);
    CHECK(fb.at({38, 28}) == 4);
}

TEST_CASE("cursor image from the executable", "[ui][cursor]") {
    std::vector<std::uint8_t> exe(kCursorExeOffset + 600, 0xFF);
    for (std::size_t i = 0; i < 256; ++i) {
        exe[kCursorExeOffset + i] = i == 17 ? 0x00 : 0xFF;
        exe[kCursorExeOffset + 256 + i] = static_cast<std::uint8_t>(i);
    }
    const CursorImage img = read_cursor_from_exe(exe);
    CHECK(img.mask[17] == 0);
    CHECK(img.colour[17] == 17);
    exe[kCursorExeOffset + 3] = 0x12;
    CHECK_THROWS_AS(read_cursor_from_exe(exe), oa4::formats::FormatError);
    CHECK_THROWS_AS(read_cursor_from_exe(std::span<const std::uint8_t>(exe).first(100)), oa4::formats::FormatError);
}

TEST_CASE("hover highlight leaves the keep rectangles as drawn (#392)", "[ui][hover]") {
    Framebuffer8 fb({10, 10}, 0x20);
    Canvas c(fb);
    fb.put({2, 2}, 0x55);
    HoverHighlight h;
    h.set_keep({{2, 2, 2, 2}});
    h.update(c, HitResult{.id = 1, .flags = 11, .rect = {0, 0, 6, 6}}, true);
    CHECK(fb.at({0, 0}) == 255 - 0x20);
    CHECK(fb.at({2, 2}) == 0x55);
    h.update(c, std::nullopt, true);
    CHECK(fb.at({0, 0}) == 0x20);
    CHECK(fb.at({2, 2}) == 0x55);
}

TEST_CASE("hover highlight styles", "[ui][hover]") {
    Framebuffer8 fb({10, 10}, 0x0B);
    Canvas c(fb);
    fb.put({1, 1}, 0x55);
    apply_hover(c, {0, 0, 4, 4}, 0x2000, false);
    CHECK(fb.at({0, 0}) == 0xB7);
    CHECK(fb.at({1, 1}) == 0x55);
    apply_hover(c, {0, 0, 4, 4}, 0x2000, true);
    CHECK(fb.at({0, 0}) == 0x0B);
    apply_hover(c, {0, 0, 3, 3}, 11, false);  // style 0: invert
    CHECK(fb.at({1, 1}) == 255 - 0x55);
    CHECK(fb.at({0, 0}) == 255 - 0x0B);
    apply_hover(c, {0, 0, 3, 3}, 11, true);
    CHECK(fb.at({0, 0}) == 0x0B);
    apply_hover(c, {5, 5, 4, 4}, 0x1007, false);  // style 1: XOR outline, interior untouched
    CHECK(fb.at({5, 5}) == (0x0B ^ 7));
    CHECK(fb.at({6, 6}) == 0x0B);

    fb.fill(0x0B);
    HoverHighlight h;
    h.update(c, HitResult{.id = 1, .flags = 0x2000, .rect = {1, 1, 3, 3}}, true);
    CHECK(fb.at({2, 2}) == 0xB7);
    h.update(c, HitResult{.id = 2, .flags = 0x2000, .rect = {5, 5, 2, 2}}, true);
    CHECK(fb.at({2, 2}) == 0x0B);
    CHECK(fb.at({5, 5}) == 0xB7);
    h.update(c, std::nullopt, true);
    CHECK(fb.at({5, 5}) == 0x0B);
    h.update(c, HitResult{.id = 1, .flags = 0, .rect = {1, 1, 3, 3}}, true);  // flags 0: no highlight
    CHECK_FALSE(h.active());
    h.update(c, HitResult{.id = 1, .flags = 0x2000, .rect = {1, 1, 3, 3}}, false);  // cursor hidden
    CHECK_FALSE(h.active());
}

namespace {

struct InputFixture {
    HitTable table = {make_box(kHitAbsolute, 42, 100, 100, 199, 199, kFlagHoverGrey),
                      make_box(kHitAbsolute, 43, 0, 0, 50, 50, kFlagReportInverted), HitEntry{}};
    std::array<const HitTable*, 1> tables{&table};
    InputRouter in;
    PollResult poll(bool press = true, bool right_not_esc = false, bool ff = false) {
        return in.poll(
            {.report_on_press = press, .right_click_is_not_esc = right_not_esc, .fast_forward = ff, .tables = tables});
    }
    static KeyInput ch(char c) { return {.key = Key::character, .ch = c}; }
};

}  // namespace

TEST_CASE("input: mouse press, held mode, right click is Esc", "[ui][input]") {
    InputFixture f;
    f.in.mouse_move({150, 150});
    CHECK(f.poll().code == 0);
    f.in.mouse_button(Button::left, true);
    auto r = f.poll();
    CHECK(r.code == 42);
    CHECK(r.hover->id == 42);
    CHECK(f.poll().code == 0);        // press mode reports once
    CHECK(f.poll(false).code == 42);  // held mode: while the button is down
    f.in.mouse_button(Button::left, false);
    CHECK(f.poll(false).code == 0);

    f.in.mouse_move({300, 300});
    f.in.mouse_button(Button::left, true);
    CHECK(f.poll().code == 0);  // press that hits nothing
    f.in.mouse_button(Button::left, false);

    f.in.mouse_button(Button::right, true);
    CHECK(f.poll().code == 0x1B);
    f.in.mouse_button(Button::right, false);
    f.in.mouse_button(Button::right, true);
    f.in.mouse_move({150, 150});
    CHECK(f.poll(true, true).code == 42);  // bit 7: right click is a normal button
    f.in.mouse_button(Button::right, false);

    // Both buttons: left wins.
    f.in.mouse_button(Button::right, true);
    f.in.mouse_button(Button::left, true);
    CHECK(f.poll().code == 42);
}

TEST_CASE("input: flag bit 6 inverts the report mode of an entry", "[ui][input]") {
    InputFixture f;
    f.in.mouse_move({10, 10});
    f.in.mouse_button(Button::left, true);
    CHECK(f.poll(true).code == 43);  // inverted: reported while held
    f.in.mouse_button(Button::left, false);
    f.in.mouse_button(Button::left, true);
    f.in.mouse_button(Button::left, false);
    CHECK(f.poll(true).code == 0);  // press happened but the button is up again: nothing held
}

TEST_CASE("input: keys", "[ui][input]") {
    InputFixture f;
    f.in.set_position({100, 100});
    const auto key = [&](KeyInput k) {
        f.in.key(k);
        return f.poll();
    };
    CHECK(key(InputFixture::ch('a')).code == 'a');
    CHECK(key(InputFixture::ch(' ')).code == 0x20);
    CHECK(f.in.take_input_flag());
    CHECK(key({.key = Key::character, .ch = 'A', .shift_left = true}).code == 0);  // shifted: ignored
    CHECK(key(InputFixture::ch('{')).code == 0);                                   // above 0x7A
    CHECK(key({.key = Key::backspace}).code == 8);
    CHECK(key({.key = Key::escape}).code == 0x1B);
    CHECK(key({.key = Key::del}).code == 0x1B);

    CHECK(key({.key = Key::character, .ch = '1', .alt = true}).code == 0x80);
    CHECK(key({.key = Key::character, .ch = '2', .alt = true}).code == 0x82);
    CHECK(key({.key = Key::character, .ch = '3', .alt = true}).code == 0x83);
    CHECK(key({.key = Key::character, .ch = '4', .alt = true}).code == 0x89);
    CHECK(key({.key = Key::character, .ch = '9', .alt = true}).code == 0x8E);
    CHECK(key({.key = Key::character, .ch = 's', .alt = true}).code == 0x88);
    CHECK(key({.key = Key::character, .ch = 's', .ctrl = true}).code == 0x94);
    f.in.key({.key = Key::character, .ch = '1', .alt = true});
    CHECK(f.poll(true, false, true).code == 0);  // fast forward: shortcuts off

    // Arrow keys move the cursor by 8 pixels, diagonals both.
    CHECK(key({.key = Key::up}).code == 0);
    CHECK(f.in.position() == Point{100, 92});
    key({.key = Key::right});
    CHECK(f.in.position() == Point{108, 92});
    key({.key = Key::end});  // down-left
    CHECK(f.in.position() == Point{100, 100});
    key({.key = Key::page_up});  // up-right
    CHECK(f.in.position() == Point{108, 92});
    f.in.set_position({2, 2});
    key({.key = Key::left});
    CHECK(f.in.position().x == 2);  // left only while x > 3
    f.in.set_position({4, 4});
    key({.key = Key::home});
    CHECK(f.in.position() == Point{1, 1});  // clamped to the driver range
    f.in.set_position({630, 460});
    key({.key = Key::page_down});
    CHECK(f.in.position() == Point{638, 462});

    // Right Shift + arrow scrolls the map, the call returns 0; left shift does nothing.
    f.in.key({.key = Key::up, .shift_right = true});
    auto r = f.poll();
    CHECK(r.code == 0);
    CHECK(r.map_scroll == event::scroll_up);
    f.in.key({.key = Key::page_down, .shift_right = true});
    CHECK(f.poll().map_scroll == event::scroll_page_down);
    f.in.key({.key = Key::left, .shift_left = true});
    r = f.poll();
    CHECK_FALSE(r.map_scroll);
    CHECK(r.code == 0);

    // Enter and Insert click at the cursor position.
    f.in.set_position({150, 150});
    CHECK(key({.key = Key::enter}).code == 42);
    CHECK(key({.key = Key::insert}).code == 42);
}

TEST_CASE("clock names from the executable and the clock layout", "[ui][clock]") {
    std::vector<std::uint8_t> exe(0x6A240 + 0x2000, 0);
    const auto put = [&](std::size_t ds, const std::string& s) {
        for (std::size_t i = 0; i < s.size(); ++i) {
            exe[ds + 0x6A240 + i] = static_cast<std::uint8_t>(s[i]);
        }
    };
    put(0x1EBE, "MO DI MI DO FR SA SO ");
    put(0x1EDF, "JANFEBMARAPRMAIJUNJULAUGSEPOKTNOVDEZ");
    exe[0x1ED4 + 0x6A240] = 0xBE;
    exe[0x1ED4 + 0x6A240 + 1] = 0x1E;
    exe[0x1F04 + 0x6A240] = 0xDF;
    exe[0x1F04 + 0x6A240 + 1] = 0x1E;
    const ClockNames names = read_clock_names_from_exe(exe);
    CHECK(names.weekday[1] == "DI ");
    CHECK(names.month[3] == "APR");
    CHECK_THROWS_AS(read_clock_names_from_exe(std::span<const std::uint8_t>(exe).first(100)),
                    oa4::formats::FormatError);

    const auto font = make_font(16, "ADJMNOPRSTI0123456789 :");
    Framebuffer8 fb({640, 16}, 12);
    Canvas c(fb);
    draw_status_clock(c, font, names, {.weekday = 1, .day = 1, .month = 4, .year = 1, .hour = 10}, true, true);
    CHECK(fb.at({402, 2}) == 0);  // 'D' solid glyph: black
    CHECK(fb.at({402, 11}) == 0);
    CHECK(fb.at({402, 12}) == 12);  // only 10 rows
    CHECK(fb.at({402, 1}) == 12);   // y origin + 2

    // English builds (#280): YEAR y MON d (WDAY) to fit their top bar.
    ClockNames en = names;
    en.english_order = true;
    Framebuffer8 fe({640, 16}, 12);
    Canvas ce(fe);
    draw_status_clock(ce, font, en, {.weekday = 1, .day = 1, .month = 4, .year = 1, .hour = 10}, true, true);
    CHECK(fe.at({538, 2}) == 0);       // weekday 'D'
    CHECK(fe.at({481, 2}) == 0);       // month 'A'
    CHECK(fe.at({402, 2}) == 12);      // nothing at the German weekday field
    CHECK_FALSE(names.english_order);  // the reference layout
}

TEST_CASE("map frame draws the pictures in order", "[ui][map]") {
    const auto f = make_font(16, "");
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(1, {});
    FakePictures pics;
    pics.add("MENUTTL1.256", 248, 16, 1);
    pics.add("MENUSYS1.256", 144, 16, 2);
    pics.add("MENUDAY.256", 248, 16, 3);
    pics.add("MENUC1A.256", 32, 216, 4);
    pics.add("MENUC3A.256", 32, 216, 5);
    pics.add("MENUSAT3.256", 160, 216, 6);
    pics.add("MENUSATC.256", 160, 216, 7);
    pics.add("MENURPT.256", 640, 32, 8);
    Framebuffer8 fb({640, 480}, 0);
    Desktop d(fb, {.fmt = &fmt, .fonts = fonts_of(f, f, f8, f8), .pictures = &pics}, test_cursor());
    ClockNames names;
    names.weekday.fill("MO ");
    names.month.fill("JAN");
    draw_map_frame(d, {.satellite_stage = 3}, names, [](Canvas& cv) { cv.box(32, 16, 479, 447, 9); });
    CHECK(fb.at({0, 0}) == 1);
    CHECK(fb.at({248, 0}) == 2);
    CHECK(fb.at({392, 0}) == 3);
    CHECK(fb.at({0, 16}) == 4);
    CHECK(fb.at({0, 232}) == 5);
    CHECK(fb.at({100, 100}) == 9);
    CHECK(fb.at({480, 16}) == 6);
    CHECK(fb.at({480, 232}) == 7);
    CHECK(fb.at({639, 447}) == 7);
    CHECK(fb.at({0, 448}) == 8);
    CHECK(satellite_x(1) == 592);
    CHECK(satellite_x(2) == 544);
    CHECK(satellite_x(3) == 480);
}

TEST_CASE("system menu geometry", "[ui][title]") {
    CHECK(system_menu_subwindow_position(0xA0) == Point{240, 32});
    CHECK(system_menu_subwindow_position(0xA1) == Point{240, 64});
    CHECK(system_menu_subwindow_position(0xA2) == Point{240, 80});
    CHECK(system_menu_subwindow_position(0xA3) == Point{240, 96});
    CHECK(system_menu_subwindow_position(0xA4) == Point{240, 112});
    CHECK(system_menu_subwindow_position(0xA5) == Point{240, 144});
    CHECK(system_menu_subwindow_position(0xA6) == Point{240, 160});
    CHECK(system_menu_subwindow_position(0xA7) == Point{240, 176});
    const HitTable no_game = system_menu_table(false);
    CHECK(no_game.size() == 6);  // 5 items + end
    CHECK(system_menu_table(true).size() == 10);
    CHECK(no_game[0].y1 == 13);
    CHECK(no_game[1].y1 == 33);
}

TEST_CASE("system menu: remake items after Optionen, rows, hit boxes and sub-window positions", "[ui][title]") {
    const std::vector<MenuItem> map_items{{0xA8, "B"}, {0xA9, "T"}, {0xAA, "M"}};
    const std::vector<MenuItem> title_items{{0xA8, "B"}, {0xA9, "T"}, {0xAA, "M"}, {0xAB, "K"}};
    CHECK(system_menu_order(map_items) ==
          std::vector<std::uint16_t>{0xA0, 0xA1, 0xA2, 0xA3, 0xA8, 0xA9, 0xAA, 0xA4, 0xA5, 0xA6, 0xA7});
    CHECK(system_menu_slot(0xA4, map_items) == 7);
    CHECK(system_menu_slot(0xAB, map_items) == -1);
    CHECK(system_menu_slot(0xAB, title_items) == 7);
    CHECK(system_menu_height(4) == 272);
    CHECK(system_menu_slot_position(3) == system_menu_subwindow_position(0xA3));
    CHECK(system_menu_slot_position(7) == Point{240, 176});
    // No game: A0, A1, A3, A5, A7 and every remake item.
    const HitTable title = system_menu_table(false, title_items);
    CHECK(title.size() == 10);
    CHECK(title[3].id == 0xA8);
    CHECK(title[3].y1 == 13 + 20 * 4);
    CHECK(title[7].id == 0xA5);
    CHECK(title[7].y1 == 13 + 20 * 9);
    // With a game: the SYSTEM box moves down with the extra rows.
    const HitTable game = system_menu_table(true, map_items);
    CHECK(game.size() == 13);  // SYSTEM box, 11 items, end
    CHECK(game[0].id == 0x88);
    CHECK(game[0].y1 == 172 + 60);
    CHECK(game[0].y2 == 191 + 60);
}

TEST_CASE("system menu: hidden original rows and items placed above Beenden", "[ui][title]") {
    constexpr std::uint8_t hidden = menu_item_bit(0xA2) | menu_item_bit(0xA4) | menu_item_bit(0xA6);
    const std::vector<MenuItem> items{{0xA8, "B"}, {0xAC, "K", 0xA7}};
    CHECK(system_menu_order(items, hidden) == std::vector<std::uint16_t>{0xA0, 0xA1, 0xA3, 0xA8, 0xA5, 0xAC, 0xA7});
    CHECK(system_menu_slot(0xA7, items, hidden) == 6);
    CHECK(system_menu_slot(0xA2, items, hidden) == -1);
    CHECK(system_menu_height(2, hidden) == 192 - 20);
    const HitTable t = system_menu_table(false, items, hidden);
    CHECK(t.size() == 8);  // 7 rows + end
    CHECK(t[5].id == 0xAC);
    CHECK(t[5].y1 == 13 + 20 * 5);
    CHECK(t[6].id == 0xA7);
}

TEST_CASE("system menu: letters taken from the picture write the remake items", "[ui][title]") {
    // A plain 144 x 192 picture (button grey 11) with two letters in the first button: "A" = columns 20..22,
    // "B" = 25..26, ink rows 18..20 (index 10); markers in column 0 show where the rows end up.
    oa4::formats::IndexedImage pic{144, 192, std::vector<std::uint8_t>(144 * 192, 11)};
    const auto put = [&](std::int32_t x, std::int32_t y, std::uint8_t v) {
        pic.pixels[static_cast<std::size_t>(y * 144 + x)] = v;
    };
    for (std::int32_t y = 18; y <= 20; ++y) {
        for (const std::int32_t x : {20, 21, 22, 25, 26}) {
            put(x, y, 10);
        }
    }
    put(0, 80, 66);   // inside the Optionen button (the template of the new rows)
    put(50, 80, 10);  // Optionen's "label": erased in the copies
    put(0, 100, 77);  // inside the Spielinfo button: moves down
    const std::array<std::string_view, 1> labels{"AB"};
    MenuLetters letters(pic, labels);
    CHECK(letters.letter_count() == 2);
    CHECK(letters.text_index() == 10);
    CHECK(letters.width("BA") == 2 + 2 + 3);  // the picture's gap is 2 columns
    CHECK(letters.can_write("BA"));
    CHECK_FALSE(letters.can_write("BX"));  // no X and no fallback font
    CHECK_FALSE(letters.can_write(""));

    const std::vector<MenuItem> items{{0xA8, "BA"}};
    const oa4::formats::IndexedImage out = compose_system_menu(pic, items, letters, nullptr);
    REQUIRE(out.width == 144);
    REQUIRE(out.height == 212);
    const auto at = [&](std::int32_t x, std::int32_t y) { return out.pixels[static_cast<std::size_t>(y * 144 + x)]; };
    CHECK(at(0, 80) == 66);
    CHECK(at(50, 80) == 10);
    CHECK(at(0, 100) == 66);   // the new row is a copy of Optionen
    CHECK(at(50, 100) == 11);  // without its label
    CHECK(at(0, 120) == 77);   // Spielinfo one row further down
    // "BA" centred in the button (x 8 + (128 - 7) / 2 = 68), letter rows 98..100.
    CHECK(at(68, 98) == 10);
    CHECK(at(69, 100) == 10);
    CHECK(at(70, 99) == 11);
    CHECK(at(72, 98) == 10);
    CHECK(at(74, 100) == 10);
    CHECK(at(75, 99) == 11);
    CHECK(at(68, 97) == 11);
    // Without remake items the picture stays as it is.
    CHECK(compose_system_menu(pic, {}, letters, nullptr).pixels == pic.pixels);
}

TEST_CASE("system menu: a word whose letters touch is skipped, the other words still give letters", "[ui][title]") {
    // "AB" touches (columns 20..24 form one run), a space gap, then "CD" (31..32, 34..35).
    oa4::formats::IndexedImage pic{144, 192, std::vector<std::uint8_t>(144 * 192, 11)};
    for (std::int32_t y = 18; y <= 20; ++y) {
        for (const std::int32_t x : {20, 21, 22, 23, 24, 31, 32, 34, 35}) {
            pic.pixels[static_cast<std::size_t>(y * 144 + x)] = 10;
        }
    }
    const std::array<std::string_view, 1> labels{"AB CD"};
    MenuLetters letters(pic, labels);
    CHECK(letters.letter_count() == 2);
    CHECK(letters.can_write("CD"));
    CHECK_FALSE(letters.can_write("AB"));
}

TEST_CASE("title flow: menu, list window, message box", "[ui][title]") {
    const auto l16 = make_font(16, "P");
    const auto s16 = make_font(16, "");
    const auto f8 = make_font(8, "");
    const auto fmt =
        make_fmt(25, {win(0, 100, 60, {rec('b', {10, 10, 50, 18}, "P")}),
                      win(24, 368, 112, {rec('D', {8, 9, 256, 13}, ""), rec('L', {0, 43, 258, 43, 0, 0})})});
    FakePictures pics;
    pics.add("OVER05.256", 640, 480, 20);
    pics.add("MENUSYS2.256", 144, 192, 21);
    pics.add("F301.256", 100, 100, 22);
    const oa4::formats::MessageTable pname(36, {{3, 0, "SEK:"}});
    const oa4::formats::MessageTable dial(82, {{0, 1, "HALLO"}});
    Framebuffer8 fb({640, 480}, 0);
    Desktop d(fb, {.fmt = &fmt, .fonts = fonts_of(l16, s16, f8, f8), .dial = &dial, .pname = &pname, .pictures = &pics},
              test_cursor());
    TitleFlow flow;
    std::vector<std::uint16_t> items;
    flow.on_item = [&](TitleFlow&, Desktop&, std::uint16_t code) { items.push_back(code); };
    flow.start(d);
    CHECK(fb.at({10, 10}) == 20);
    CHECK(fb.at({250, 5}) == 21);
    CHECK(d.input().position() == Point{420, 20});
    CHECK(fb.at({419, 19}) == 0xFF);  // cursor at mouse - 1
    CHECK(d.stack().has(1014));

    // Click "Optionen" (0xA3): y 13 + 60.
    d.input().mouse_move({300, 13 + 60 + 5});
    d.input().mouse_button(Button::left, true);
    d.input().mouse_button(Button::left, false);
    flow.update(d);
    REQUIRE(items.size() == 1);
    CHECK(items[0] == 0xA3);

    // Right click without a game does not close the menu.
    d.input().mouse_button(Button::right, true);
    d.input().mouse_button(Button::right, false);
    flow.update(d);
    CHECK(flow.menu_open());

    // Neues Spiel opens window 0 at (240,32) with the background saved; a right click closes it again.
    CHECK(fb.at({300, 50}) == 21);
    d.input().mouse_move({300, 13 + 5});
    d.input().mouse_button(Button::left, true);
    d.input().mouse_button(Button::left, false);
    flow.update(d);
    CHECK(flow.list_window_open());
    CHECK(fb.at({240, 32}) == colour::black);
    CHECK(d.stack().has(0));
    d.input().mouse_button(Button::right, true);
    d.input().mouse_button(Button::right, false);
    flow.update(d);
    CHECK_FALSE(flow.list_window_open());
    CHECK(fb.at({300, 50}) == 21);

    // A message box: portrait at (226,342), closes on a click above y 400 but not below.
    flow.show_message(d, *resolve_message({.speaker = 0, .dialog = 0}, dial, pname, true, {}));
    CHECK(flow.message_open());
    CHECK(fb.at({226, 342}) == 22);
    CHECK(fb.at({224, 336}) == colour::black);
    d.input().mouse_move({300, 420});
    d.input().mouse_button(Button::left, true);
    d.input().mouse_button(Button::left, false);
    flow.update(d);
    CHECK(flow.message_open());  // y >= 400: nothing happens
    // #225, verified in DOSBox (bank message): y 400 keeps the box, y 399 closes it.
    d.input().mouse_move({300, 400});
    d.input().mouse_button(Button::left, true);
    d.input().mouse_button(Button::left, false);
    flow.update(d);
    CHECK(flow.message_open());
    d.input().mouse_move({300, 399});
    d.input().mouse_button(Button::left, true);
    flow.update(d);
    CHECK_FALSE(flow.message_open());
    CHECK(fb.at({226, 342}) == 20);  // background restored
    flow.update(d);                  // button still down: waits for the release
    d.input().mouse_button(Button::left, false);
    flow.update(d);
    CHECK(flow.menu_open());

    // Beenden
    d.input().mouse_move({300, 13 + 140 + 5});
    d.input().mouse_button(Button::left, true);
    d.input().mouse_button(Button::left, false);
    flow.update(d);
    CHECK(flow.quit_requested());
}

TEST_CASE("message box voice: a right click stops the clip and closes, Esc only stops it, the rest is dropped",
          "[ui][message]") {
    const auto l16 = make_font(16, "");
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(25, {win(24, 368, 112, {})});
    FakePictures pics;
    Framebuffer8 fb({640, 480}, 0);
    Desktop d(fb, {.fmt = &fmt, .fonts = fonts_of(l16, l16, f8, f8), .pictures = &pics}, test_cursor());
    bool playing = false;
    std::string started;
    VoiceHooks v;
    v.start = [&](const std::string& n) {
        started = n;
        playing = true;
    };
    v.playing = [&] { return playing; };
    v.stop = [&] { playing = false; };
    MessageBox box;
    ResolvedMessage m;
    m.picture = "F000.256";
    m.voice_clip = "10001.CD";
    m.lines = {"X"};
    const auto press = [&](Button b) {
        d.input().mouse_button(b, true);
        d.input().mouse_button(b, false);
    };
    // Verified headless 2026-12-06: left clicks and keys other than Esc are lost while the clip plays.
    box.open(d, m, &v);
    CHECK(started == "10001.CD");
    d.input().mouse_move({300, 100});
    press(Button::left);
    CHECK_FALSE(box.update(d));
    d.input().key({.key = Key::character, .ch = 'a'});
    CHECK_FALSE(box.update(d));
    CHECK(box.is_open());
    CHECK(playing);
    // Esc stops the clip; the box waits for the next event.
    d.input().key({.key = Key::escape});
    CHECK_FALSE(box.update(d));
    CHECK_FALSE(playing);
    CHECK(box.is_open());
    press(Button::right);
    CHECK(box.update(d));
    CHECK_FALSE(box.is_open());
    // A right click while the clip plays stops it and closes the box at once (the original's wait sees the held
    // button).
    box.open(d, m, &v);
    REQUIRE(playing);
    press(Button::right);
    CHECK(box.update(d));
    CHECK_FALSE(playing);
    CHECK_FALSE(box.is_open());
    // Without a clip a left click below row 400 (the lower part of the box) is outside the wait table.
    box.open(d, m, &v);
    playing = false;
    d.input().mouse_move({300, 420});
    press(Button::left);
    CHECK_FALSE(box.update(d));
    CHECK(box.is_open());
    box.close(d);
}

TEST_CASE("message box, remake extra one click: any event stops the clip and closes, the box itself counts",
          "[ui][message]") {
    const auto l16 = make_font(16, "");
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(25, {win(24, 368, 112, {})});
    FakePictures pics;
    Framebuffer8 fb({640, 480}, 0);
    Desktop d(fb, {.fmt = &fmt, .fonts = fonts_of(l16, l16, f8, f8), .pictures = &pics}, test_cursor());
    bool playing = false;
    VoiceHooks v;
    v.start = [&](const std::string&) { playing = true; };
    v.playing = [&] { return playing; };
    v.stop = [&] { playing = false; };
    MessageBox box;
    box.set_one_click(true);
    ResolvedMessage m;
    m.picture = "F000.256";
    m.voice_clip = "10001.CD";
    const auto press = [&](Button b) {
        d.input().mouse_button(b, true);
        d.input().mouse_button(b, false);
    };
    for (const Point at : {Point{300, 100}, Point{300, 420}}) {  // the map, the lower part of the box (224..591)
        CAPTURE(at.y);
        box.open(d, m, &v);
        REQUIRE(playing);
        d.input().mouse_move(at);
        press(Button::left);
        CHECK(box.update(d));
        CHECK_FALSE(playing);
        CHECK_FALSE(box.is_open());
    }
    box.open(d, m, &v);
    d.input().key({.key = Key::escape});
    CHECK(box.update(d));
    CHECK_FALSE(playing);
    box.open(d, m, &v);
    d.input().key({.key = Key::character, .ch = 'a'});
    CHECK(box.update(d));
    // Outside the box below row 400 nothing happens, as in the original.
    box.open(d, m, &v);
    d.input().mouse_move({100, 420});
    press(Button::left);
    CHECK_FALSE(box.update(d));
    CHECK(playing);
    box.close(d);
}

namespace {

// Window 0 / 1 as in A4.FMT (ui.md 5.4): title bar, drive box, ten rows 64,26 + 19 i, 199 x 18.
oa4::formats::FmtWindow list_window(std::uint32_t id) {
    std::vector<oa4::formats::FmtRecord> r{rec('D', {8, 9, 256, 13}, ""), rec('B', {8, 26, 48, 41}, ""),
                                           rec('L', {8, 26, 56, 66, 10, 1})};
    for (std::int32_t i = 0; i < 10; ++i) {
        r.push_back(rec('b', {64, 26 + 19 * i, 199, 18}, " PLAN"));
    }
    return win(id, 272, 230, std::move(r));
}

std::vector<std::string> numbered_rows(std::size_t n) {
    std::vector<std::string> rows;
    for (std::size_t i = 0; i < n; ++i) {
        rows.push_back(std::string(i + 1, 'A'));  // row i: i + 1 solid glyphs
    }
    return rows;
}

// Pixels of the window rectangle (240,32) 272 x 230.
std::vector<std::uint8_t> window_pixels(const Framebuffer8& fb) {
    std::vector<std::uint8_t> out;
    for (std::int32_t y = 32; y < 32 + 230; ++y) {
        for (std::int32_t x = 240; x < 240 + 272; ++x) {
            out.push_back(fb.at({x, y}));
        }
    }
    return out;
}

}  // namespace

TEST_CASE("title flow: more than ten list entries scroll, ten stay the original's window", "[ui][title][scroll]") {
    const auto l16 = make_font(16, "APvwxy");
    const auto s16 = make_font(16, "");
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(25, {list_window(0), list_window(1)});
    FakePictures pics;
    pics.add("OVER05.256", 640, 480, 20);
    pics.add("MENUSYS2.256", 144, 192, 21);
    const oa4::formats::MessageTable none(36, std::vector<oa4::formats::MessageRecord>{});
    const UiResources res{
        .fmt = &fmt, .fonts = fonts_of(l16, s16, f8, f8), .dial = &none, .pname = &none, .pictures = &pics};
    const auto open_new_game = [](Desktop& d, TitleFlow& flow) {
        flow.start(d);
        d.input().mouse_move({300, 13 + 5});
        d.input().mouse_button(Button::left, true);
        d.input().mouse_button(Button::left, false);
        flow.update(d);
        REQUIRE(flow.list_window_open());
    };
    const auto click_at = [](Desktop& d, TitleFlow& flow, Point p) {
        d.input().mouse_move(p);
        d.input().mouse_button(Button::left, true);
        d.input().mouse_button(Button::left, false);
        flow.update(d);
    };

    // Reference: the original's window with ten rows drawn by the row hook alone.
    Framebuffer8 ref_fb({640, 480}, 0);
    Desktop ref(ref_fb, res, test_cursor());
    const DrawnWindow ref_win = ref.open_window(0, 240, 32);
    const std::vector<std::string> ten = numbered_rows(10);
    draw_list_rows(ref, ref_win, {240, 32}, ten);

    SECTION("ten entries: pixel-identical to the original, no scroll boxes") {
        Framebuffer8 fb({640, 480}, 0);
        Desktop d(fb, res, test_cursor());
        TitleFlow flow;
        flow.list_rows = [&](std::uint16_t) { return ten; };
        open_new_game(d, flow);
        CHECK_FALSE(flow.list_scrolls());
        CHECK(window_pixels(fb) == window_pixels(ref_fb));
        CHECK_FALSE(flow.scroll_list(d, 1));
        std::vector<std::uint16_t> items;
        flow.on_item = [&](TitleFlow&, Desktop&, std::uint16_t code) { items.push_back(code); };
        click_at(d, flow, {240 + 48 + 6, 32 + 194 + 10});  // where the down arrow would be: the window interior
        CHECK(items.empty());
    }

    SECTION("twelve entries: arrows, track and thumb; arrows, wheel and rows follow the first shown entry") {
        Framebuffer8 fb({640, 480}, 0);
        Desktop d(fb, res, test_cursor());
        TitleFlow flow;
        const std::vector<std::string> twelve = numbered_rows(12);
        flow.list_rows = [&](std::uint16_t) { return twelve; };
        std::vector<std::uint16_t> items;
        flow.on_item = [&](TitleFlow&, Desktop&, std::uint16_t code) { items.push_back(code); };
        open_new_game(d, flow);
        REQUIRE(flow.list_scrolls());
        CHECK(flow.list_top() == 0);
        const auto px = [&](std::int32_t x, std::int32_t y) { return fb.at({240 + x, 32 + y}); };
        // Up arrow box grey with the glyphs from (47, 72), down arrow glyphs from (47, 197).
        CHECK(px(48, 70) == colour::grey);
        CHECK(px(60, 90) == colour::grey);
        CHECK(px(48, 72) == colour::black);  // 'v' (solid in the test font) covers x 47..54
        CHECK(px(48, 197) == colour::black);
        CHECK(px(48, 196) == colour::grey);
        // Track: grid lines every 4 px; thumb (10 of 12 = 85 px) white with a dark edge at the top.
        CHECK(px(48, 91) == colour::dark);
        CHECK(px(50, 92) == colour::white);
        CHECK(px(50, 91 + 84) == colour::dark);
        CHECK(px(50, 91 + 86) == colour::light_grey);
        CHECK(px(52, 91 + 90) == colour::grey);
        // Outside the column and the rows the window is the original's.
        CHECK(px(30, 120) == ref_fb.at({240 + 30, 32 + 120}));
        CHECK(px(47, 120) == colour::light_grey);
        CHECK(px(61, 120) == colour::light_grey);

        // Down arrow: entries 1..10 shown; the first row reports 1001 and the caller adds list_top().
        click_at(d, flow, {240 + 48 + 6, 32 + 194 + 10});
        CHECK(flow.list_top() == 1);
        CHECK(items.empty());
        CHECK(px(50, 91 + 8) == colour::dark);  // thumb top at 91 + 103 x 1 / 12
        // Row 0 shows "AA" (2 glyphs): x 64 + 9 .. 64 + 24 solid, the 3rd cell not.
        CHECK(px(64 + 9 + 9, 26 + 3) == colour::black);
        CHECK(px(64 + 9 + 17, 26 + 3) == colour::grey);
        click_at(d, flow, {240 + 100, 32 + 30});
        REQUIRE(items.size() == 1);
        CHECK(items[0] == oa4::ui::system_menu::list_first_row);

        // Further down stops at the last ten; wheel up (negative rows) goes back to the top.
        CHECK(flow.scroll_list(d, 5));
        CHECK(flow.list_top() == 2);
        CHECK(px(50, 91 + 103 - 85) == colour::dark);  // the last ten shown: thumb at the bottom
        CHECK_FALSE(flow.scroll_list(d, 1));
        CHECK(flow.scroll_list(d, -10));
        CHECK(flow.list_top() == 0);
        click_at(d, flow, {240 + 48 + 6, 32 + 70 + 10});  // up at the top: nothing
        CHECK(flow.list_top() == 0);
        CHECK(px(64 + 9 + 9, 26 + 3) == colour::grey);  // row 0 is "A" again

        // Closing and opening again starts at the top; the window background is restored.
        d.input().mouse_button(Button::right, true);
        d.input().mouse_button(Button::right, false);
        flow.update(d);
        CHECK_FALSE(flow.list_window_open());
        CHECK_FALSE(flow.list_scrolls());
        CHECK(fb.at({450, 150}) == 20);
    }
}

TEST_CASE("list window growth: rows by height, grown window records, scroll column at the last row",
          "[ui][title][scroll]") {
    using oa4::ui::system_menu::list_rows;
    CHECK(list_window_rows(25, 30, 32, 230, 448) == 19);  // 448 - 32 - 230 = 186: nine more rows of 19
    CHECK(list_window_rows(11, 30, 32, 230, 448) == 11);
    CHECK(list_window_rows(10, 30, 32, 230, 448) == list_rows);
    CHECK(list_window_rows(25, list_rows, 32, 230, 448) == list_rows);  // Classic
    CHECK(list_window_rows(25, 30, 32, 230, 200) == list_rows);         // no room
    CHECK(list_window_rows(100, 30, 32, 230, 2000) == 30);              // the cap
    const oa4::formats::FmtWindow w = list_window(0);
    CHECK(grown_list_window(w, 10).records.size() == w.records.size());
    const oa4::formats::FmtWindow g = grown_list_window(w, 12);
    CHECK(g.height == 230 + 2 * 19);
    REQUIRE(g.records.size() == w.records.size() + 2);
    CHECK(g.records.back().type == 'b');
    CHECK(g.records.back().numbers[1] == 197 + 2 * 19);
    CHECK(g.records.back().numbers[0] == 64);
    const ScrollColumn c = list_scroll_column(12);
    CHECK(c.up.y == 70);
    CHECK(c.down.y + c.down.h - 1 == 214 + 2 * 19);  // ends on the last row
    CHECK(c.track.y + c.track.h == c.down.y);
}

TEST_CASE("title flow: a grown list window shows more rows; another entry count resizes it", "[ui][title][scroll]") {
    const auto l16 = make_font(16, "APvwxy");
    const auto s16 = make_font(16, "");
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(25, {list_window(0), list_window(1)});
    FakePictures pics;
    pics.add("OVER05.256", 640, 480, 20);
    pics.add("MENUSYS2.256", 144, 192, 21);
    const oa4::formats::MessageTable none(36, std::vector<oa4::formats::MessageRecord>{});
    const UiResources res{
        .fmt = &fmt, .fonts = fonts_of(l16, s16, f8, f8), .dial = &none, .pname = &none, .pictures = &pics};
    Framebuffer8 ref_fb({640, 480}, 0);
    Desktop ref(ref_fb, res, test_cursor());
    ref.draw_picture("OVER05.256", 0, 0);
    const DrawnWindow ref_win = ref.open_window(0, 240, 32);
    const std::vector<std::string> five = numbered_rows(5);
    draw_list_rows(ref, ref_win, {240, 32}, five);

    Framebuffer8 fb({640, 480}, 0);
    Desktop d(fb, res, test_cursor());
    TitleFlow flow;
    flow.list_max_rows = oa4::ui::system_menu::list_max_rows;
    flow.list_bottom = 448;
    std::vector<std::string> entries = numbered_rows(25);
    flow.list_rows = [&](std::uint16_t) { return entries; };
    std::vector<std::uint16_t> items;
    flow.on_item = [&](TitleFlow&, Desktop&, std::uint16_t code) { items.push_back(code); };
    const auto click_at = [&](Point p) {
        d.input().mouse_move(p);
        d.input().mouse_button(Button::left, true);
        d.input().mouse_button(Button::left, false);
        flow.update(d);
    };
    flow.start(d);
    click_at({300, 13 + 5});
    REQUIRE(flow.list_window_open());
    CHECK(flow.list_visible_rows() == 19);
    CHECK(flow.list_scrolls());
    const auto px = [&](std::int32_t x, std::int32_t y) { return fb.at({240 + x, 32 + y}); };
    CHECK(px(271, 229 + 9 * 19) == ref_fb.at({240 + 271, 32 + 229}));  // the frame's bottom right, 171 rows lower
    CHECK(px(271, 230 + 9 * 19) == 20);
    CHECK(px(64, 26 + 19 * 18) == colour::grey);  // the 19th row box
    // Row 19 reports 1019; the down arrow at the last row scrolls; the end shows the last 19 of 25.
    click_at({240 + 100, 32 + 26 + 19 * 18 + 5});
    REQUIRE(items.size() == 1);
    CHECK(items[0] == oa4::ui::system_menu::list_first_row + 18);
    click_at({240 + 48 + 6, 32 + 194 + 9 * 19 + 10});
    CHECK(flow.list_top() == 1);
    // #345: the thumb (track 91.., 274 px, thumb 208 px at 101) drags, the pointer may leave the window.
    d.input().mouse_move({240 + 54, 32 + 101 + 5});
    d.input().mouse_button(Button::left, true);
    flow.update(d);
    d.input().mouse_move({240 + 54, 32 + 91 + 38});
    flow.update(d);
    CHECK(flow.list_top() == 3);
    d.input().mouse_move({600, 470});
    flow.update(d);
    CHECK(flow.list_top() == 6);
    d.input().mouse_move({240 + 54, 32 + 91 + 2});
    flow.update(d);
    CHECK(flow.list_top() == 0);
    d.input().mouse_button(Button::left, false);
    flow.update(d);
    CHECK(items.size() == 1);                          // nothing was picked
    click_at({240 + 48 + 6, 32 + 194 + 9 * 19 + 10});  // the arrow again: one entry
    CHECK(flow.list_top() == 1);
    CHECK(flow.scroll_list(d, 100));
    CHECK(flow.list_top() == 6);
    // Twelve entries: twelve rows, no scroll column.
    entries = numbered_rows(12);
    flow.refresh_list(d, true);
    CHECK(flow.list_visible_rows() == 12);
    CHECK_FALSE(flow.list_scrolls());
    CHECK(px(271, 230 + 2 * 19) == 20);
    // Five entries: the original's window again, pixel for pixel (the background below restored).
    entries = five;
    flow.refresh_list(d, true);
    CHECK(flow.list_visible_rows() == oa4::ui::system_menu::list_rows);
    CHECK(window_pixels(fb) == window_pixels(ref_fb));
    CHECK(px(271, 240) == 20);
}

TEST_CASE("title flow: the shrinking list (#334) has as many rows as entries, scrolls only when too long",
          "[ui][title][scroll]") {
    using oa4::ui::system_menu::list_min_rows;
    using oa4::ui::system_menu::list_rows;
    CHECK(list_window_rows(1, 30, 32, 230, 448, true) == list_min_rows);
    CHECK(list_window_rows(3, 30, 32, 230, 448, true) == list_min_rows);
    CHECK(list_window_rows(7, 30, 32, 230, 448, true) == 7);
    CHECK(list_window_rows(3, 30, 32, 230, 448, false) == list_rows);
    CHECK(list_window_rows(3, list_rows, 32, 230, 448, true) == list_rows);  // Classic
    const oa4::formats::FmtWindow w = list_window(1);
    const oa4::formats::FmtWindow s = grown_list_window(w, 6);
    CHECK(s.height == 230 - 4 * 19);
    CHECK(s.records.size() == w.records.size() - 4);
    CHECK(s.records.back().numbers[1] == 26 + 19 * 5);

    const auto l16 = make_font(16, "APvwxy");
    const auto s16 = make_font(16, "");
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(25, {list_window(0), list_window(1)});
    FakePictures pics;
    pics.add("OVER05.256", 640, 480, 20);
    pics.add("MENUSYS2.256", 144, 192, 21);
    const oa4::formats::MessageTable none(36, std::vector<oa4::formats::MessageRecord>{});
    const UiResources res{
        .fmt = &fmt, .fonts = fonts_of(l16, s16, f8, f8), .dial = &none, .pname = &none, .pictures = &pics};
    Framebuffer8 fb({640, 480}, 0);
    Desktop d(fb, res, test_cursor());
    TitleFlow flow;
    flow.list_max_rows = oa4::ui::system_menu::list_max_rows;
    flow.list_bottom = 448;
    flow.list_shrink = true;
    std::vector<std::string> entries = numbered_rows(1);
    flow.list_rows = [&](std::uint16_t) { return entries; };
    flow.start(d);
    d.input().mouse_move({300, 13 + 5});
    d.input().mouse_button(Button::left, true);
    d.input().mouse_button(Button::left, false);
    flow.update(d);
    REQUIRE(flow.list_window_open());
    const auto bottom_edge = [&](std::size_t rows) { return 32 + 230 - static_cast<std::int32_t>(10 - rows) * 19; };
    // 1, 3, 12 and 45 entries: rows, height (frame bottom) and scroll state.
    const std::array<std::tuple<std::size_t, std::size_t, bool>, 5> cases{
        {{1, list_min_rows, false}, {3, list_min_rows, false}, {7, 7, false}, {12, 12, false}, {45, 19, true}}};
    for (const auto& [count, rows, scrolls] : cases) {
        entries = numbered_rows(count);
        flow.refresh_list(d, true);
        CAPTURE(count);
        CHECK(flow.list_visible_rows() == rows);
        CHECK(flow.list_scrolls() == scrolls);
        CHECK(fb.at({240 + 271, bottom_edge(rows) - 1}) != 20);  // the frame ends on its last row
        CHECK(fb.at({240 + 271, bottom_edge(rows)}) == 20);      // and the picture is back below it
    }
}

TEST_CASE("scroll track (#361): the thumb's frame is yellow while pressed and normal after the release",
          "[ui][scroll]") {
    const auto l16 = make_font(16, "vwxy");
    const auto s16 = make_font(16, "");
    const auto f8 = make_font(8, "");
    const oa4::formats::MessageTable none(36, std::vector<oa4::formats::MessageRecord>{});
    const auto fmt = make_fmt(25, {list_window(0)});  // Desktop binds *fmt; a null one is UB (UBSan)
    FakePictures pics;
    const UiResources res{
        .fmt = &fmt, .fonts = fonts_of(l16, s16, f8, f8), .dial = &none, .pname = &none, .pictures = &pics};
    Framebuffer8 fb({200, 300}, 0);
    Desktop d(fb, res, test_cursor());
    const ScrollColumn column{.up = {0, 0, 13, 21}, .down = {0, 142, 13, 21}, .track = {0, 21, 13, 100}};
    const Point origin{10, 20};
    const std::int32_t track_y = origin.y + 21;
    ScrollTrackDrag drag;
    draw_scroll_column(d, origin, column, 0, 10, 100, drag.thumb_held());
    CHECK(fb.at({10, track_y}) == oa4::ui::colour::dark);  // the thumb's top-left frame pixel
    d.input().mouse_move({16, track_y + 3});
    d.input().mouse_button(Button::left, true);
    CHECK_FALSE(drag.follow(d.input(), origin, column, 0, 10, 100).has_value());
    d.input().clear_presses();
    drag.refresh(d, origin, column, 0, 10, 100);
    CHECK(fb.at({10, track_y}) == oa4::ui::colour::hover_yellow);
    CHECK(fb.at({22, track_y + 9}) == oa4::ui::colour::hover_yellow);
    d.input().mouse_button(Button::left, false);
    CHECK_FALSE(drag.follow(d.input(), origin, column, 0, 10, 100).has_value());
    drag.refresh(d, origin, column, 0, 10, 100);
    CHECK(fb.at({10, track_y}) == oa4::ui::colour::dark);
}

TEST_CASE("title flow: a Modern list window widens where the canvas has room (#372)", "[ui][title]") {
    const oa4::formats::FmtWindow w = list_window(1);
    const oa4::formats::FmtWindow wide = grown_list_window(w, 10, 100);
    CHECK(wide.width == w.width + 100);
    CHECK(wide.records.size() == w.records.size());
    for (std::size_t i = 0; i < w.records.size(); ++i) {
        if (w.records[i].type == 'D' || w.records[i].type == 'b') {
            CHECK(wide.records[i].numbers[2] == w.records[i].numbers[2] + 100);
        } else {
            CHECK(wide.records[i].numbers == w.records[i].numbers);  // the left strip and the frame parts stay
        }
    }
    CHECK(grown_list_window(w, 10, 0).width == w.width);
    const auto l16 = make_font(16, "APvwxy");
    const auto s16 = make_font(16, "");
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(25, {list_window(0), list_window(1)});
    FakePictures pics;
    pics.add("OVER05.256", 640, 480, 20);
    pics.add("MENUSYS2.256", 144, 192, 21);
    const oa4::formats::MessageTable none(36, std::vector<oa4::formats::MessageRecord>{});
    const UiResources res{
        .fmt = &fmt, .fonts = fonts_of(l16, s16, f8, f8), .dial = &none, .pname = &none, .pictures = &pics};
    // The window at x 240: a 640 canvas leaves 632 - 240 - 272 = 120 px; a wide one the full 160.
    for (const auto& [right, extra] : {std::pair{632, 120}, std::pair{1900, 160}, std::pair{500, 0}}) {
        Framebuffer8 fb({640, 480}, 0);
        Desktop d(fb, res, test_cursor());
        TitleFlow flow;
        flow.list_widen = 160;
        flow.list_right = right;
        flow.list_rows = [&](std::uint16_t) { return numbered_rows(3); };
        flow.start(d);
        d.input().mouse_move({300, 13 + 5});
        d.input().mouse_button(Button::left, true);
        d.input().mouse_button(Button::left, false);
        flow.update(d);
        REQUIRE(flow.list_window_open());
        CAPTURE(right);
        CHECK(flow.list_extra_width() == extra);
    }
}

TEST_CASE("scroll track (#345): the thumb drags in proportion, the track pages and repeats, a release ends it",
          "[ui][scroll]") {
    // 100 entries, 10 visible: a 100 px track at (10, 20) gives a 10 px thumb; the top entry is the pointer's row.
    const ScrollColumn column{.up = {0, 0, 13, 21}, .down = {0, 142, 13, 21}, .track = {0, 21, 13, 100}};
    const Point origin{10, 20};
    const std::int32_t track_y = origin.y + 21;
    CHECK(scroll_thumb({10, track_y, 13, 100}, 0, 10, 100).h == 10);
    CHECK(scroll_thumb({10, track_y, 13, 100}, 90, 10, 100).y == track_y + 90);
    InputRouter in;
    ScrollTrackDrag drag;
    std::size_t top = 0;
    const auto step = [&] {
        const auto to = drag.follow(in, origin, column, top, 10, 100);
        if (to) {
            top = *to;
        }
        in.clear_presses();
    };
    // Grab the thumb 3 px below its top and pull down 40 px: the top entry moves 40 * 90 / 90 = 40.
    in.mouse_move({16, track_y + 3});
    in.mouse_button(Button::left, true);
    step();
    CHECK(drag.dragging());
    CHECK(top == 0);
    in.mouse_move({16, track_y + 43});
    step();
    CHECK(top == 40);
    in.mouse_move({300, track_y + 5000});  // outside the bar and the window: the end
    step();
    CHECK(top == 90);
    in.mouse_move({0, track_y - 500});
    step();
    CHECK(top == 0);
    in.mouse_button(Button::left, false);
    step();
    CHECK_FALSE(drag.dragging());
    in.mouse_move({16, track_y + 60});
    step();
    CHECK(top == 0);  // no button: nothing follows

    // The track beside the thumb: one page (9 entries) toward the pointer at the press, repeating while held.
    in.mouse_move({16, track_y + 50});
    in.mouse_button(Button::left, true);
    step();
    CHECK(top == 9);
    for (int i = 1; i < ScrollTrackDrag::kRepeatDelay; ++i) {
        step();
    }
    CHECK(top == 9);  // the delay
    step();
    CHECK(top == 18);
    for (int i = 0; i < ScrollTrackDrag::kRepeatEvery; ++i) {
        step();
    }
    CHECK(top == 27);
    for (int i = 0; i < 100; ++i) {
        step();
    }
    CHECK(top == 45);  // stops when the thumb (45..54 of 100 at track row 45..) reaches the pointer row 50
    in.mouse_button(Button::left, false);
    step();
    // A quick click (press and release within one frame) pages once, upwards above the thumb.
    in.mouse_move({16, track_y + 1});
    in.mouse_button(Button::left, true);
    in.mouse_button(Button::left, false);
    step();
    CHECK(top == 36);
    // A press outside the track (an arrow's column box, the rows) starts nothing.
    in.mouse_move({40, track_y + 90});
    in.mouse_button(Button::left, true);
    step();
    in.mouse_move({16, track_y + 90});
    step();
    CHECK(top == 36);
    in.mouse_button(Button::left, false);
    step();
    // Nothing to scroll: no reaction.
    in.mouse_move({16, track_y + 50});
    in.mouse_button(Button::left, true);
    CHECK_FALSE(drag.follow(in, origin, column, 0, 100, 100).has_value());
}

TEST_CASE("list rows: save-slot fields end at the original's printers; the drive letter sits in the drive box",
          "[ui][title]") {
    const auto l16 = make_font(16, "", "PL-:0123456789");  // one ink column per glyph: its left edge
    const auto s16 = make_font(16, "", "CD", oa4::formats::FontVariant::small);
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(25, {list_window(1)});
    const UiResources res{.fmt = &fmt, .fonts = fonts_of(l16, s16, f8, f8)};
    Framebuffer8 fb({640, 480}, 0);
    Desktop d(fb, res, test_cursor());
    const Point at{240, 64};
    const DrawnWindow w = d.open_window(1, at.x, at.y);
    // Row 0 (box at window 64, 26): an empty slot of 4917:0cf8 with its four fields.
    draw_list_rows(d, w, at, std::vector<std::string>{"PL\t-\t-- --- -----\t--:--", "PL\t1\t01 APR J 001\t10:00"});
    const auto ink = [&](std::int32_t wx, std::int32_t row) { return fb.at({at.x + wx, at.y + 26 + 19 * row + 3}); };
    CHECK(ink(73, 0) == colour::black);  // 'P' at the row box + 9 (captures title/04, system/04: x 313)
    CHECK(ink(65, 0) == colour::grey);
    CHECK(ink(81, 0) == colour::black);  // 'L'
    CHECK(ink(96, 0) == colour::black);  // the number field ends at 104: '-' at 96
    CHECK(ink(95, 0) == colour::grey);
    CHECK(ink(112, 0) == colour::black);  // the date (12 glyphs) ends at 208
    CHECK(ink(111, 0) == colour::grey);
    CHECK(ink(200, 0) == colour::black);
    CHECK(ink(216, 0) == colour::black);  // the time (5 glyphs) ends at 256
    CHECK(ink(232, 0) == colour::black);  // its ':'
    CHECK(ink(215, 0) == colour::grey);
    CHECK(ink(96, 1) == colour::black);  // map number 1
    CHECK(ink(112, 1) == colour::black);
    CHECK(ink(216, 1) == colour::black);

    // The drive letter: ASC16S, an opaque 10-row cell at window (14, 29).
    draw_list_drive(d, at, 'C');
    CHECK(fb.at({at.x + 14, at.y + 29}) == colour::black);
    CHECK(fb.at({at.x + 15, at.y + 29}) == colour::grey);
    CHECK(fb.at({at.x + 14, at.y + 38}) == colour::black);
    CHECK(fb.at({at.x + 14, at.y + 39}) != colour::black);
    draw_list_drive(d, at, 'Q');  // a code without a glyph: the cell is the box grey
    CHECK(fb.at({at.x + 14, at.y + 29}) == colour::grey);
}

TEST_CASE("list rows: Modern slot rows keep name, date and value inside the row box", "[ui][title]") {
    const auto l16 = make_font(16, "", "ABCDEFGHIJKLMNOPQRSTUVWXYZ.-0123456789:");
    const auto f8 = make_font(8, "");
    const auto fmt = make_fmt(25, {list_window(1)});
    const UiResources res{.fmt = &fmt, .fonts = fonts_of(l16, l16, f8, f8)};
    Framebuffer8 fb({640, 480}, 0);
    Desktop d(fb, res, test_cursor());
    const Point at{240, 64};
    const DrawnWindow w = d.open_window(1, at.x, at.y);
    const char sep = kModernRowSep;
    const std::vector<std::string> rows{
        std::string("COMO") + sep + "1-04-01" + sep + "1.4B",
        std::string("A VERY LONG SAVE NAME THAT NEVER FITS") + sep + "123-12-31" + sep + "999.9M",
        std::string() + sep + "1-04-01 12:30" + sep + "1.4B"};
    draw_list_rows(d, w, at, rows);
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const HitEntry* box = nullptr;
        for (const HitEntry& e : w.hits) {
            if (e.kind == kHitOffset && e.id == static_cast<std::int32_t>(system_menu::list_first_row + r)) {
                box = &e;
            }
        }
        REQUIRE(box != nullptr);
        bool any = false;
        for (std::int32_t y = at.y + box->y1; y <= at.y + box->y2; ++y) {
            for (std::int32_t x = at.x + box->x1 - 8; x <= at.x + box->x2 + 8; ++x) {
                if (fb.at({x, y}) != colour::black) {
                    continue;
                }
                CAPTURE(r, x, y);
                CHECK(x > at.x + box->x1);
                CHECK(x <= at.x + box->x2);
                any = true;
            }
        }
        CHECK(any);
    }
}

TEST_CASE("8-pixel fonts compose Ae/Oe/Ue from A/O/U plus two dots above the cell", "[ui][canvas][text]") {
    const auto large = make_font(8, "AOU");
    const auto small = make_font(8, "AOU", "", oa4::formats::FontVariant::small);
    for (const auto* font : {&large, &small}) {
        const bool big = font == &large;
        Framebuffer8 fb({40, 20}, 0);
        Canvas c(fb);
        draw_text8(c, *font, "fgh", 0, 5, 7);  // f/g/h have no glyph in the 8-pixel fonts
        const std::int32_t pen = big ? 9 : 6;
        for (std::int32_t i = 0; i < 3; ++i) {
            CAPTURE(big, i);
            CHECK(fb.at({i * pen, 5}) == 7);                  // the base letter is drawn
            CHECK(fb.at({i * pen + (big ? 2 : 1), 3}) == 7);  // left dot, one blank row above the cell top
            CHECK(fb.at({i * pen + (big ? 5 : 3), 3}) == 7);  // right dot
            CHECK(fb.at({i * pen + (big ? 3 : 2), 3}) == 0);  // between the dots
            CHECK(fb.at({i * pen + (big ? 2 : 1), 4}) == 0);  // gap row
        }
    }
    Framebuffer8 fb({16, 16}, 0);
    Canvas c(fb);
    draw_text8(c, large, "A", 0, 5, 7);  // a plain letter gets no dots
    CHECK(fb.at({2, 3}) == 0);
}

TEST_CASE("draw_text8_vertical reads bottom to top, glyph rows left to right (#359)", "[ui][canvas][text]") {
    const auto font = make_font(8, "", "AB", oa4::formats::FontVariant::small);  // only the glyph's left column
    Framebuffer8 fb({30, 40}, 0);
    Canvas c(fb);
    draw_text8_vertical(c, font, "A B", 10, 30, 7);
    // 'A' pen 0: its column lands on row 30, its 8 glyph rows on x 10..17; the space advances 3, 'B' starts at pen 9.
    for (std::int32_t r = 0; r < 8; ++r) {
        CHECK(fb.at({10 + r, 30}) == 7);
        CHECK(fb.at({10 + r, 21}) == 7);
        CHECK(fb.at({10 + r, 29}) == 0);
        CHECK(fb.at({10 + r, 25}) == 0);
    }
    CHECK(fb.at({9, 30}) == 0);
    CHECK(text8_length(font, "A B") == 6 + 3 + 6 - 1);
    CHECK(text8_length(font, "") == 0);
}
