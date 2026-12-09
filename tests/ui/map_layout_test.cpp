// Map screen layout for Classic and wider canvases (ui/map_layout.hpp, ADR 0007); no game data.
#include "oa4/ui/map_layout.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include "oa4/ui/map_frame.hpp"
#include "ui_test_support.hpp"

using namespace oa4;
using namespace oa4::ui;
using render::Point;
using render::Rect;
using render::Size;

TEST_CASE("map layout: Classic 640x480 is the original's screen", "[ui][layout]") {
    for (int stage = 1; stage <= 3; ++stage) {
        const MapScreenLayout l = compute_map_screen_layout({640, 480}, stage);
        INFO("stage " << stage);
        CHECK(l.screen == Size{640, 480});
        CHECK(l.title.at == Point{0, 0});
        CHECK(l.title.extra == Size{0, 0});
        CHECK(l.system == Point{248, 0});
        CHECK(l.date.at == Point{392, 0});
        CHECK(l.date.extra == Size{0, 0});
        CHECK(l.date_gap.w == 0);
        CHECK(l.clock_dx == 0);
        CHECK(l.upper_panel == Point{0, 16});
        CHECK(l.lower_panel.at == Point{0, 232});
        CHECK(l.lower_panel.extra == Size{0, 0});
        CHECK(l.quick_panel.at == Point{0, 16});
        CHECK(l.satellite_x == satellite_x(stage));
        CHECK(l.satellite_panel == Point{satellite_x(stage), 16});
        CHECK(l.train_panel.at == Point{satellite_x(stage), 232});
        CHECK(l.train_panel.extra == Size{0, 0});
        CHECK(l.bottom_bar.at == Point{0, 448});
        CHECK(l.bottom_bar.extra == Size{0, 0});
        CHECK(l.bottom_left_gap.w == 0);
        CHECK(l.map_view == Rect{32, 16, satellite_x(stage) - 32, 432});
        CHECK(l.dialog_area == Rect{0, 0, 640, 480});
        CHECK(l.message_box == Point{224, 336});  // ui.md 3: X = 640 - 416, Y = 336
    }
    // The main view of the spec: (32, 16)-(480, 448) with satellite stage 3.
    CHECK(compute_map_screen_layout({640, 480}, 3).map_view == Rect{32, 16, 448, 432});
}

TEST_CASE("map layout: a wider canvas grows the map view, the frame keeps its size", "[ui][layout]") {
    const MapScreenLayout l = compute_map_screen_layout({960, 540}, 3);  // 1080p at zoom 2
    CHECK(l.screen == Size{960, 540});
    // Top bar: System centred, the clock text ends 65 px from the right edge (the title lettering's left margin).
    CHECK(l.title.at == Point{0, 0});
    CHECK(l.system == Point{408, 0});
    CHECK(l.title.extra == Size{160, 0});
    CHECK(l.date.at == Point{659, 0});  // 960 - 65 - 236
    CHECK(l.date.extra == Size{53, 0});
    CHECK(l.date_gap == Rect{552, 0, 107, 16});
    CHECK(l.clock_dx == 267);  // clock text end 628 + 267 = 895 = 960 - 65
    // The bar fits between the panels: both panels and the map view reach the screen bottom, no gap fill.
    CHECK(l.lower_panel.extra == Size{0, 92});
    CHECK(l.quick_panel.extra == Size{0, 92});
    CHECK(l.satellite_x == 800);  // right-anchored
    CHECK(l.satellite_panel == Point{800, 16});
    CHECK(l.train_panel.at == Point{800, 232});
    CHECK(l.train_panel.extra == Size{0, 92});
    CHECK(l.bottom_row == Rect{0, 508, 960, 32});
    CHECK(l.bottom_bar.at == Point{160, 508});  // centred
    CHECK(l.bottom_bar.extra == Size{0, 0});
    CHECK(l.bottom_left_gap.w == 0);
    CHECK(l.map_view == Rect{32, 16, 768, 524});
    CHECK(l.dialog_area == Rect{160, 30, 640, 480});
    CHECK(l.message_box == Point{544, 396});
    // Odd sizes: the extra pixel of the centring goes to the right.
    const MapScreenLayout odd = compute_map_screen_layout({1001, 600}, 1);
    CHECK(odd.bottom_bar.at.x == 180);
    CHECK(odd.bottom_left_gap.w == 0);
    CHECK(odd.bottom_bar.extra.w == 0);
    CHECK(odd.map_view == Rect{32, 16, 1001 - 48 - 32, 600 - 16});
}

TEST_CASE("map layout: a canvas too narrow for the bar between the panels keeps the gap fill", "[ui][layout]") {
    // 800 wide, stage 3: bar 80..719 overlaps the train panel (x 640): the right side keeps the old fill, the left
    // side has room (80 >= 32), so the map view still reaches the bottom.
    const MapScreenLayout l = compute_map_screen_layout({800, 600}, 3);
    CHECK(l.bottom_bar.at == Point{80, 568});
    CHECK(l.bottom_bar.extra == Size{80, 0});
    CHECK(l.bottom_left_gap.w == 0);
    CHECK(l.lower_panel.extra == Size{0, 152});
    CHECK(l.train_panel.extra == Size{0, 120});
    CHECK(l.map_view == Rect{32, 16, 608, 584});
    // 660 wide: no room on either side, as before.
    const MapScreenLayout n = compute_map_screen_layout({660, 480}, 1);
    CHECK(n.bottom_left_gap == Rect{0, 448, 10, 32});
    CHECK(n.bottom_bar.extra == Size{10, 0});
    CHECK(n.lower_panel.extra == Size{0, 0});
    CHECK(n.map_view == Rect{32, 16, 660 - 48 - 32, 432});
}

TEST_CASE("map layout: widescreen bottom bar frame and Umsatz bar position", "[ui][layout]") {
    // Classic: no extra frame (the screen edge closes the bar), the Umsatz bar at x 32 (ui.md 11).
    const MapScreenLayout c = compute_map_screen_layout({640, 480}, 3);
    CHECK(c.bottom_left_frame.w == 0);
    CHECK(c.sales_bar_x == 32);
    // 4K at zoom 3 (owner report 2026-12-05): the centred bar gets the mirrored frame left of it, and the Umsatz bar
    // keeps x 32 of the bar picture instead of the map view's left edge.
    const MapScreenLayout w = compute_map_screen_layout({1280, 720}, 1);
    CHECK(w.bottom_bar.at == Point{320, 688});
    CHECK(w.bottom_left_frame == Rect{318, 688, 2, 32});
    CHECK(w.sales_bar_x == 352);
    // 4K at zoom 4 / 1080p at zoom 2.
    const MapScreenLayout z4 = compute_map_screen_layout({960, 540}, 3);
    CHECK(z4.bottom_left_frame == Rect{158, 508, 2, 32});
    CHECK(z4.sales_bar_x == 192);
    // A bar that touches the left panel (or leaves no room) gets no extra frame.
    CHECK(compute_map_screen_layout({704, 480}, 1).bottom_left_frame.w == 0);  // bar x 32: frame would hit the panel
    CHECK(compute_map_screen_layout({708, 480}, 1).bottom_left_frame == Rect{32, 448, 2, 32});
    CHECK(compute_map_screen_layout({660, 480}, 1).bottom_left_frame.w == 0);
    CHECK(compute_map_screen_layout({660, 480}, 1).sales_bar_x == 42);
}

TEST_CASE("map layout: widescreen top bar at 1920x1080 and 3840x2160 (owner report 2026-12-05)", "[ui][layout]") {
    for (const Size canvas : {Size{1920, 1080}, Size{3840, 2160}, Size{1275, 540}}) {
        const MapScreenLayout l = compute_map_screen_layout(canvas, 3);
        INFO(canvas.w << "x" << canvas.h);
        // System button centred (the odd pixel goes to the right).
        CHECK(l.system.x == (canvas.w - 144) / 2);
        CHECK(l.system.x + 144 + l.system.x <= canvas.w);
        CHECK(canvas.w - (l.system.x + 144) - l.system.x <= 1);
        // The title reaches the button; the date bar and its gap fill the rest without overlap or holes.
        CHECK(l.title.at.x + 248 + l.title.extra.w == l.system.x);
        CHECK(l.date_gap.x == l.system.x + 144);
        CHECK(l.date_gap.x + l.date_gap.w == l.date.at.x);
        CHECK(l.date.at.x + 248 + l.date.extra.w == canvas.w);
        // Clock text (originally ending at x 628) ends 65 px from the right edge, like the title lettering at x 65.
        CHECK(canvas.w - (628 + l.clock_dx) == 65);
    }
    // Narrow canvases: the date bar never moves left of the System button, and fills the width.
    for (std::int32_t w = 640; w <= 760; ++w) {
        const MapScreenLayout l = compute_map_screen_layout({w, 480}, 1);
        INFO(w);
        CHECK(l.date.at.x >= l.system.x + 144);
        CHECK(l.date_gap.w >= 0);
        CHECK(l.date.extra.w >= 0);
        CHECK(l.title.extra.w >= 0);
        CHECK(l.date.at.x + 248 + l.date.extra.w == w);
    }
}

TEST_CASE("map layout: Filialen and Boerse anchors in widescreen", "[ui][layout]") {
    // Classic: both at the original's (0, 0).
    const MapScreenLayout c = compute_map_screen_layout({640, 480}, 3);
    CHECK(bottom_bar_origin(c) == Point{0, 0});
    CHECK(c.dialog_area == Rect{0, 0, 640, 480});
    // 1920x1080: the windows above the bottom bar move with the centred bar, the 640x480 Börse is centred.
    const MapScreenLayout w = compute_map_screen_layout({1920, 1080}, 3);
    CHECK(bottom_bar_origin(w) == Point{640, 600});
    CHECK(w.dialog_area == Rect{640, 300, 640, 480});
    const MapScreenLayout k = compute_map_screen_layout({3840, 2160}, 3);
    CHECK(bottom_bar_origin(k) == Point{1600, 1680});
    CHECK(k.dialog_area == Rect{1600, 840, 640, 480});
}

TEST_CASE("map layout: canvases below 640x480 are laid out as 640x480, stages are clamped", "[ui][layout]") {
    CHECK(compute_map_screen_layout({320, 200}, 3) == compute_map_screen_layout({640, 480}, 3));
    CHECK(compute_map_screen_layout({640, 480}, 0) == compute_map_screen_layout({640, 480}, 1));
    CHECK(compute_map_screen_layout({640, 480}, 7) == compute_map_screen_layout({640, 480}, 3));
}

TEST_CASE("map layout: lengthening rule", "[ui][layout]") {
    // A picture of 5 columns lengthened by 3 before column 4, filled with column 3.
    CHECK(extension_source(0, 5, 3, 4, 3) == 0);
    CHECK(extension_source(3, 5, 3, 4, 3) == 3);
    CHECK(extension_source(4, 5, 3, 4, 3) == 3);
    CHECK(extension_source(6, 5, 3, 4, 3) == 3);
    CHECK(extension_source(7, 5, 3, 4, 3) == 4);
    CHECK(extension_source(8, 5, 3, 4, 3) == -1);
    CHECK(extension_source(4, 5, 0, 4, 3) == 4);  // no extra: as it is
    CHECK(extension_source(5, 5, 0, 4, 3) == -1);
    CHECK(extension_source(-1, 5, 3, 4, 3) == -1);
}

TEST_CASE("map layout: draw_picture_extended and fill_from_column", "[ui][layout]") {
    // 4 x 3 picture, pixel = 10 * row + column + 1.
    formats::IndexedImage img{4, 3, {}};
    for (std::uint8_t r = 0; r < 3; ++r) {
        for (std::uint8_t c = 0; c < 4; ++c) {
            img.pixels.push_back(static_cast<std::uint8_t>(10 * r + c + 1));
        }
    }
    render::Framebuffer8 fb({16, 8}, 0);
    Canvas canvas(fb);
    draw_picture_extended(canvas, img, {.at = {1, 1}, .extra = {2, 1}, .split = {3, 2}, .source = {2, 1}});
    // Columns 0,1,2 | 2,2 | 3 ; rows 0,1 | 1 | 2.
    CHECK(fb.at({1, 1}) == 1);
    CHECK(fb.at({3, 1}) == 3);
    CHECK(fb.at({4, 1}) == 3);
    CHECK(fb.at({5, 1}) == 3);
    CHECK(fb.at({6, 1}) == 4);
    CHECK(fb.at({7, 1}) == 0);
    CHECK(fb.at({1, 3}) == 11);  // gap row repeats row 1
    CHECK(fb.at({6, 4}) == 24);  // last row = picture row 2
    CHECK(fb.at({1, 5}) == 0);
    // Without extra it equals the plain picture.
    render::Framebuffer8 a({8, 8}, 0);
    render::Framebuffer8 b({8, 8}, 0);
    Canvas ca(a);
    Canvas cb(b);
    draw_picture_extended(ca, img, {.at = {2, 3}});
    cb.picture(img, 2, 3);
    CHECK(std::ranges::equal(a.pixels(), b.pixels()));
    // Column fill.
    render::Framebuffer8 c({8, 8}, 0);
    Canvas cc(c);
    fill_from_column(cc, img, 1, {0, 0, 3, 5});
    CHECK(c.at({0, 0}) == 2);
    CHECK(c.at({2, 2}) == 22);
    CHECK(c.at({2, 3}) == 0);  // rows past the picture are left alone
    CHECK(c.at({3, 0}) == 0);
}

TEST_CASE("map screen: widescreen frame keeps the pictures and fills the gaps", "[ui][layout]") {
    test::FakePictures pics;
    pics.add("MENUTTL1.256", 248, 16, 1);
    pics.add("MENUSYS1.256", 144, 16, 2);
    pics.add("MENUDAY.256", 248, 16, 3);
    pics.add("MENUC1A.256", 32, 216, 4);
    pics.add("MENUC3A.256", 32, 216, 5);
    pics.add("MENUSAT3.256", 160, 216, 6);
    pics.add("MENUSATC.256", 160, 216, 7);
    pics.add("MENURPT.256", 640, 32, 8);
    pics.images["MENURPT.256"].pixels[0] = 9;     // column 0, row 0: the left gap repeats it
    for (std::size_t row = 0; row < 32; ++row) {  // the right frame: 638 red, 639 the outer column
        pics.images["MENURPT.256"].pixels[row * 640 + 638] = 0x0C;
        pics.images["MENURPT.256"].pixels[row * 640 + 639] = 0x0E;
    }
    const formats::A4Fmt fmt = test::make_fmt(1, {});
    render::Framebuffer8 fb({960, 540}, 0);
    Desktop d(fb, {.fmt = &fmt, .fonts = {}, .dial = nullptr, .pname = nullptr, .pictures = &pics},
              test::test_cursor());
    ClockNames names;
    const MapScreenLayout l = compute_map_screen_layout(fb.size(), 3);
    bool satellite_called = false;
    draw_map_screen(
        d, l, {.satellite_stage = 3}, names,
        [&](Canvas& cv) {
            CHECK(cv.clip() == ClipRect{0, 0, 959, 539});
            cv.box(l.map_view.x, l.map_view.y, l.map_view.x + l.map_view.w - 1, l.map_view.y + l.map_view.h - 1, 0x55);
        },
        [&](Canvas&) { satellite_called = true; });
    CHECK(satellite_called);
    CHECK(fb.at({0, 0}) == 1);
    CHECK(fb.at({247, 0}) == 1);
    CHECK(fb.at({407, 0}) == 1);  // title lengthened up to the centred System button
    CHECK(fb.at({408, 0}) == 2);
    CHECK(fb.at({551, 15}) == 2);
    CHECK(fb.at({552, 0}) == 3);  // gap filled from the date bar
    CHECK(fb.at({659, 0}) == 3);
    CHECK(fb.at({959, 15}) == 3);  // date bar lengthened
    CHECK(fb.at({0, 16}) == 4);
    CHECK(fb.at({0, 232}) == 5);
    CHECK(fb.at({31, 539}) == 5);  // lower panel lengthened to the screen bottom
    CHECK(fb.at({32, 16}) == 0x55);
    CHECK(fb.at({799, 507}) == 0x55);
    CHECK(fb.at({800, 16}) == 6);
    CHECK(fb.at({959, 539}) == 7);    // train panel lengthened to the screen bottom
    CHECK(fb.at({32, 539}) == 0x55);  // the map view left of the bar (no grey fill)
    CHECK(fb.at({157, 508}) == 0x55);
    CHECK(fb.at({158, 520}) == 0x0E);  // the right frame mirrored left of the bar (owner report 2026-12-05)
    CHECK(fb.at({159, 520}) == 0x0C);
    CHECK(fb.at({160, 508}) == 9);  // the centred bar itself starts with column 0
    CHECK(fb.at({161, 508}) == 8);
    CHECK(fb.at({798, 539}) == 0x0C);
    CHECK(fb.at({799, 539}) == 0x0E);
    CHECK(fb.at({800, 539}) == 7);
    // The bar alone is drawn again over a redrawn map view, with its left frame.
    fb.fill_rect(l.map_view, 0x55);
    draw_bottom_bar(d, l);
    CHECK(fb.at({161, 520}) == 8);
    CHECK(fb.at({159, 520}) == 0x0C);
    CHECK(fb.at({100, 520}) == 0x55);
}

TEST_CASE("map ui rects: exact rectangles, an open menu leaves the map above it free (#393)", "[ui][layout]") {
    const auto covered = [](const std::vector<Rect>& rs, Point p) {
        return std::ranges::any_of(rs, [p](const Rect& r) { return r.contains(p); });
    };
    for (const Size canvas : {Size{640, 480}, Size{1280, 720}, Size{1920, 1080}}) {
        const MapScreenLayout l = compute_map_screen_layout(canvas, 1);
        const Rect menu{kLeftPanelWidth, 300, 200, 150};  // a sub-menu beside the panel, low in the view
        const Rect sales{l.map_view.x, l.bottom_row.y - 60, l.map_view.w, 60};
        const std::vector<Rect> rs = map_ui_rects(l, kLeftPanelWidth, {menu, sales});
        CAPTURE(canvas.w, canvas.h);
        CHECK(covered(rs, {menu.x + 5, menu.y + 5}));
        CHECK(covered(rs, {l.map_view.x + 20, sales.y + 5}));              // status line above the button bar
        CHECK(covered(rs, {l.bottom_bar.at.x + 10, l.bottom_row.y + 5}));  // the button bar
        CHECK_FALSE(covered(rs, {menu.x + 100, 100}));                     // map above the menu
        CHECK_FALSE(covered(rs, {menu.x + 250, 350}));                     // map right of the menu
        CHECK(covered(rs, {10, 100}));                                     // the panel strip
    }
}
