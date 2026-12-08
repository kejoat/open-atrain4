// The right panel of the map windows (ui.md 4.4): event decoding, stage and movement-index rules, the hit table, the
// XOR satellite marker, the CODES numbers and the windows ANZEIGE 20, 180 degrees 21, EBENE 22 on synthetic data.
#include "oa4/app/windows/map_panel.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <vector>

#include "../../ui/ui_test_support.hpp"
#include "oa4/app/windows/registry.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;
using app::PanelAction;
namespace panel = app::panel;

std::optional<std::int32_t> hit_at(const ui::HitTable& t, render::Point p) {
    const std::vector<const ui::HitTable*> tables{&t};
    const auto h = ui::hit_test(tables, p, {0, 0});
    return h ? std::optional<std::int32_t>{h->id} : std::nullopt;
}

}  // namespace

TEST_CASE("map panel: events of window 0 and, in dual mode, window 1", "[app][map-panel]") {
    using K = PanelAction::Kind;
    CHECK(app::decode_panel_event(0x93, false) == PanelAction{K::stage, 0, 0x93});
    CHECK(app::decode_panel_event(0x94, false) == PanelAction{K::stage, 0, 0x94});
    CHECK(app::decode_panel_event(0x97, false) == PanelAction{K::button, 0, 0x97});
    CHECK(app::decode_panel_event(0x9D, false) == PanelAction{K::sat_map, 0, 0});
    CHECK(app::decode_panel_event(0x36, false) == PanelAction{K::pad, 0, 0x36});
    CHECK(app::decode_panel_event(0xE7, false) == PanelAction{K::step, 0, -1});
    // Window 1's codes count only in dual mode.
    CHECK_FALSE(app::decode_panel_event(0xC8, false));
    CHECK(app::decode_panel_event(0xC8, true) == PanelAction{K::stage, 1, 0x93});
    CHECK(app::decode_panel_event(0xCB, true) == PanelAction{K::button, 1, 0x96});
    CHECK(app::decode_panel_event(0xCF, true) == PanelAction{K::split, 1, -1});
    CHECK(app::decode_panel_event(0xD0, true) == PanelAction{K::split, 1, 1});
    CHECK(app::decode_panel_event(0xD1, true) == PanelAction{K::button, 1, 0x9C});
    CHECK(app::decode_panel_event(0xD2, true) == PanelAction{K::sat_map, 1, 0});
    CHECK(app::decode_panel_event(0xD3, true) == PanelAction{K::pad, 1, 0x31});
    CHECK(app::decode_panel_event(0xE5, true) == PanelAction{K::sat_bar, 1, 0});
    CHECK(app::decode_panel_event(0xE8, true) == PanelAction{K::step, 1, 1});
    CHECK_FALSE(app::decode_panel_event(0xA0, true));
}

TEST_CASE("map panel (#187): window 2's codes, only with three views", "[app][map-panel]") {
    using K = PanelAction::Kind;
    CHECK_FALSE(app::decode_panel_event(0x793, true));
    CHECK_FALSE(app::decode_panel_event(0x79A, true, false));
    CHECK(app::decode_panel_event(0x793, true, true) == PanelAction{K::stage, 2, 0x93});
    CHECK(app::decode_panel_event(0x796, true, true) == PanelAction{K::button, 2, 0x96});
    CHECK(app::decode_panel_event(panel::split_left_2, true, true) == PanelAction{K::split, 2, -1});
    CHECK(app::decode_panel_event(panel::split_right_2, true, true) == PanelAction{K::split, 2, 1});
    CHECK(app::decode_panel_event(0x79C, true, true) == PanelAction{K::button, 2, 0x9C});
    CHECK(app::decode_panel_event(0x79D, true, true) == PanelAction{K::sat_map, 2, 0});
    CHECK(app::decode_panel_event(0x79E, true, true) == PanelAction{K::sat_bar, 2, 0});
    CHECK(app::decode_panel_event(0x737, true, true) == PanelAction{K::pad, 2, 0x37});
    CHECK(app::decode_panel_event(0x7E6, true, true) == PanelAction{K::step, 2, 1});
    CHECK(app::decode_panel_event(0x7E7, true, true) == PanelAction{K::step, 2, -1});
    // Other remake ids above 0x700 (vehicle grid of window 2, scroll tracks) are no panel events; window 1's stay.
    CHECK_FALSE(app::decode_panel_event(0x742, true, true));
    CHECK_FALSE(app::decode_panel_event(0x7DC, true, true));
    CHECK_FALSE(app::decode_panel_event(0x7F0, true, true));
    CHECK(app::decode_panel_event(0xCF, true, true) == PanelAction{K::split, 1, -1});
}

TEST_CASE("map panel (#187): three views side by side, cut off below the minimum width", "[app][map-panel]") {
    // left 32, right = window 0's panel; panels 1 and 2 at stage 1 (48 wide).
    const std::optional<app::TripleSplit> t = app::triple_split(32, 1760, 48, 48);  // a 1920-wide canvas, stage 3
    REQUIRE(t);
    CHECK(*t == app::TripleSplit{.panel2 = 576, .split2 = 624, .panel1 = 1168, .split1 = 1216});
    CHECK(t->panel2 - 32 == 544);
    CHECK(t->panel1 - t->split2 == 544);
    CHECK(1760 - t->split1 == 544);
    // Window 0 takes the remainder; different panel widths.
    const std::optional<app::TripleSplit> u = app::triple_split(32, 1601, 160, 96);
    REQUIRE(u);
    CHECK(u->panel2 - 32 == 437);
    CHECK(u->panel1 - u->split2 == 437);
    CHECK(1601 - u->split1 == 439);
    // The cut-off: exactly kTripleMinView fits, one pixel less does not.
    const std::int32_t edge = 32 + 3 * app::kTripleMinView + 96;
    CHECK(app::triple_split(32, edge, 48, 48));
    CHECK_FALSE(app::triple_split(32, edge - 1, 48, 48));
    CHECK_FALSE(app::triple_split(32, 640 - 160, 48, 48));  // the Classic screen
    CHECK_FALSE(app::triple_split(32, 20, 48, 48));         // degenerate
}

TEST_CASE("map panel: satellite stages (3df6:0096)", "[app][map-panel]") {
    app::MapWindowView v;  // stage 3, last stage 3
    CHECK(app::apply_stage_event(v, panel::smaller));
    CHECK((v.stage == 2 && v.last_stage == 2));
    CHECK(app::apply_stage_event(v, panel::toggle));  // SATELLIT: to 1, the arrows' stage is kept
    CHECK((v.stage == 1 && v.last_stage == 2));
    CHECK(app::apply_stage_event(v, panel::toggle));  // back to the last arrow stage
    CHECK(v.stage == 2);
    CHECK(app::apply_stage_event(v, panel::smaller));
    CHECK((v.stage == 1 && v.last_stage == 1));
    CHECK_FALSE(app::apply_stage_event(v, panel::smaller));  // minimum 1
    CHECK(app::apply_stage_event(v, panel::toggle));         // last stage 1: the toggle goes to 3
    CHECK((v.stage == 3 && v.last_stage == 1));
    CHECK_FALSE(app::apply_stage_event(v, panel::larger));  // maximum 3
}

TEST_CASE("map panel: movement index 1..99 (1e19:0004)", "[app][map-panel]") {
    app::MapWindowView v;
    CHECK(app::apply_step_event(v, 1));
    CHECK(v.step == 2);
    CHECK(app::apply_step_event(v, -1));
    CHECK_FALSE(app::apply_step_event(v, -1));  // the original returns without printing the box at a limit
    CHECK(v.step == 1);
    v.step = 99;
    CHECK_FALSE(app::apply_step_event(v, 1));
    CHECK(v.step == 99);
}

TEST_CASE("map panel: hit table of window 0 at stage 3 and of window 1 at stage 1", "[app][map-panel]") {
    const ui::HitTable w0 = app::panel_hit_table(0, {.x_sat = 480, .column = 592, .stage = 3});
    CHECK(hit_at(w0, {489, 30}) == 0x93);
    CHECK(hit_at(w0, {489, 100}) == 0x94);
    CHECK(hit_at(w0, {489, 140}) == 0x95);
    CHECK(hit_at(w0, {618, 143}) == 0x9D);  // map box x 498..618 (x2 = 138)
    CHECK(hit_at(w0, {619, 100}) == std::nullopt);
    CHECK(hit_at(w0, {500, 150}) == 0x9E);
    CHECK(hit_at(w0, {603, 190}) == 0x37);
    CHECK(hit_at(w0, {615, 220}) == std::nullopt);  // the pad's centre has no box
    CHECK(hit_at(w0, {628, 240}) == 0x33);
    CHECK(hit_at(w0, {600, 285}) == 0xE6);
    CHECK(hit_at(w0, {620, 285}) == 0xE7);
    CHECK(hit_at(w0, {610, 335}) == 0x42);
    CHECK(hit_at(w0, {607, 366}) == 0x96);
    CHECK(hit_at(w0, {607, 419}) == 0x99);
    CHECK(hit_at(w0, {625, 375}) == 0x9A);
    CHECK(hit_at(w0, {625, 393}) == 0x9B);
    CHECK(hit_at(w0, {625, 411}) == 0x9C);
    CHECK(hit_at(w0, {617, 411}) == 0x9C);  // Classic: the original's box starts at column 25 (#128)
    const ui::HitTable modern =
        app::panel_hit_table(0, {.x_sat = 480, .column = 592, .stage = 3, .trim_fast_edge = true});
    CHECK_FALSE(hit_at(modern, {617, 411}));  // the light edge of the button is not inverted
    CHECK(hit_at(modern, {618, 411}) == 0x9C);

    const ui::HitTable w1 = app::panel_hit_table(1, {.x_sat = 304, .column = 304, .stage = 1});
    CHECK(hit_at(w1, {310, 30}) == 0xC8);
    CHECK(hit_at(w1, {339, 100}) == 0xD2);  // stage 1: x2 = 35
    CHECK(hit_at(w1, {340, 100}) == std::nullopt);
    CHECK(hit_at(w1, {315, 190}) == 0xD9);
    CHECK(hit_at(w1, {315, 366}) == 0xCB);
    CHECK(hit_at(w1, {337, 375}) == 0xCF);
    CHECK(hit_at(w1, {337, 393}) == 0xD0);
    CHECK(hit_at(w1, {320, 335}) == std::nullopt);  // no BMP in window 1

    // Window 2 (#187): window 0's codes + 0x700, no BMP.
    const ui::HitTable w2 = app::panel_hit_table(2, {.x_sat = 304, .column = 304, .stage = 1});
    CHECK(hit_at(w2, {310, 30}) == 0x793);
    CHECK(hit_at(w2, {339, 100}) == 0x79D);
    CHECK(hit_at(w2, {325, 150}) == 0x79E);
    CHECK(hit_at(w2, {315, 190}) == 0x737);
    CHECK(hit_at(w2, {315, 285}) == 0x7E6);
    CHECK(hit_at(w2, {335, 285}) == 0x7E7);
    CHECK(hit_at(w2, {315, 366}) == 0x796);
    CHECK(hit_at(w2, {337, 375}) == panel::split_left_2);
    CHECK(hit_at(w2, {337, 393}) == panel::split_right_2);
    CHECK(hit_at(w2, {320, 335}) == std::nullopt);
}

TEST_CASE("map panel: movement index box (1e19:0094)", "[app][map-panel]") {
    const formats::BitmapFont font = make_font(16, "12");
    render::Framebuffer8 fb({640, 480}, 0x0F);
    ui::Canvas canvas(fb);
    app::draw_movement_index(canvas, font, 640, 1);
    CHECK(fb.at({612, 300}) == 0x0C);  // the box and the empty left cell
    CHECK(fb.at({619, 299}) == 0x0C);
    CHECK(fb.at({626, 312}) == 0x00);  // the solid test glyph "1", black, in the cell at 620..627, rows 299..312
    CHECK(fb.at({627, 299}) == 0x00);
    CHECK(fb.at({620, 313}) == 0x0F);  // 14 rows only
    CHECK(fb.at({611, 305}) == 0x0F);
}

TEST_CASE("map panel: the satellite marker is XOR-ed and moves without leaving traces", "[app][map-panel]") {
    world::SatelliteTables t{};
    t.thumb_step = {12, 4, 2};
    t.thumb_left = {1, 7, 31};
    t.thumb_right = {3, 7, 31};
    const render::SatelliteMap sat(t);
    world::MapFiles f;
    f.mb.assign(world::kMapCells, 0);
    f.mr.assign(world::kMapCells * 2, 0);
    f.mh.assign(world::kMapCells, 12);
    f.ma.assign(world::kMapCells, 0);
    f.db.assign(512 * 16, 0xFF);
    f.dr.assign(1024 * 12, 0xFF);
    f.dc.assign(3072, 0);
    f.av.assign(7168, 0);
    const world::MapData map = world::MapData::from_files(f, "synthetic");
    render::Framebuffer8 fb({640, 480}, 0x0C);
    app::MapWindowView view;
    view.sat_scroll = 0;
    app::SatelliteView sv;
    const render::SatelliteGeometry g = render::satellite_geometry(3, {480, 16});
    const render::Rect rect{32, 16, 448, 432};
    sv.draw(fb, sat, map, g, view, {8, 0}, rect);
    REQUIRE(sv.marker());
    render::Framebuffer8 without({640, 480}, 0x0C);
    app::MapWindowView v2 = view;
    sat.draw_bar(without, g, v2.sat_scroll);
    sat.draw_rows(without, map, g, v2.sat_scroll);
    CHECK(!std::ranges::equal(fb.pixels(), without.pixels()));
    sv.move_marker(fb, {20, 10}, view.sat_scroll, 1, rect);
    sv.move_marker(fb, {8, 0}, view.sat_scroll, 1, rect);
    sv.hover(fb, render::Point{550, 80}, 1, rect);
    sv.clear_hover(fb);
    // Back at the first camera with the hover gone: the screen is the drawn panel again.
    render::Framebuffer8 again({640, 480}, 0x0C);
    app::SatelliteView sv2;
    app::MapWindowView v3;
    sv2.draw(again, sat, map, g, v3, {8, 0}, rect);
    CHECK(std::ranges::equal(fb.pixels(), again.pixels()));

    // The map band XORs 0xBF, the scroll-bar band 0x0F; moving from one to the other leaves no trace.
    const std::uint8_t at_map = fb.at({551, 53});
    CHECK(sv.hover(fb, render::Point{560, 80}, 1, rect, &t));
    CHECK(sv.hover_rect() == render::SatelliteRect{546, 53, 574, 107});
    CHECK_FALSE(sv.hover_in_bar());
    CHECK(fb.at({551, 53}) == (at_map ^ render::kSatelliteHoverXor));
    const std::uint8_t at_bar = again.at({540, 145});
    CHECK(sv.hover(fb, render::Point{561, 150}, 1, rect, &t));
    CHECK(sv.hover_in_bar());
    CHECK(sv.hover_rect() == render::SatelliteRect{530, 145, 592, 152});
    CHECK(fb.at({540, 145}) == (at_bar ^ render::kSatelliteBarHoverXor));
    CHECK(fb.at({551, 53}) == at_map);
    CHECK_FALSE(sv.hover(fb, render::Point{561, 150}, 1, rect, &t));  // no motion, no change
    CHECK(sv.hover(fb, render::Point{561, 150}, 1, rect));            // without the tables the bar has no band
    CHECK_FALSE(sv.hover_rect());
    CHECK(std::ranges::equal(fb.pixels(), again.pixels()));
}

TEST_CASE("map panel: CODES I.D. and end code (4c42:051e, 4c42:000c)", "[app][map-panel]") {
    CHECK(app::online_id(app::kDosBoxDriveSerial) == 60876);  // capture panels/14
    CHECK(app::online_id(0x00050003) == 2);
    // The capture's state: COMO (DS:0x0FA6 = 1), year 1, no majorities, profit band 37.
    CHECK(app::end_code(1, false, 1, 0, 137'000'000) == 85372110);
    // Bands: lost games have year value 0, the check digit follows the sum.
    const std::int32_t lost = app::end_code(1, true, 1, 0, 137'000'000);
    CHECK(lost != 85372110);
    CHECK((lost - 30'000'003) % 7 == 0);
    CHECK(app::end_code(0, false, 25, 9, 0) == 7 * 1'502'031 + 30'000'003);
}

TEST_CASE("map panel: vehicle follow cell (1177:2f66) against the original in DOSBox (#225)", "[app][map-panel]") {
    // Berlin, tick gate stopped, a number of the vehicle grid clicked; the camera before its clamp (y bit 0 cleared,
    // limits) equals these values (local/tmp/i225, 2026-12-08).
    const render::Rect main{32, 16, 448, 432};    // window 0 alone, satellite stage 3
    const render::Rect dual0{352, 16, 128, 432};  // dual view: window 0 right of the split at 352
    CHECK(app::follow_cell(main, 432, 1, 109, 92, 1) == render::Point{101, 63});  // camera (101, 60) after the clamp
    CHECK(app::follow_cell(main, 432, 2, 92, 34, 1) == render::Point{77, -22});   // zoom 2: camera (77, 0)
    CHECK(app::follow_cell(main, 432, 2, 21, 57, 1) == render::Point{6, 1});      // camera (6, 0): bit 0 cleared
    CHECK(app::follow_cell(dual0, 432, 1, 21, 57, 1) == render::Point{8, 28});    // camera (8, 28)
    CHECK(app::follow_cell(dual0, 432, 2, 106, 87, 1) == render::Point{81, 31});  // camera (81, 6)
    // Window 1 left of the split (32..304) uses its own l..r but window 0's t..b; level bits above 15 are ignored.
    CHECK(app::follow_cell({32, 16, 272, 432}, 432, 1, 50, 60, 0x12) == render::Point{45, 29});
}

TEST_CASE("map panel (#358): Modern stage 3 hit boxes of the satellite reach the picture's frame", "[app][map-panel]") {
    const ui::HitTable wide = app::panel_hit_table(0, {.x_sat = 480, .column = 592, .stage = 3, .wide_box = true});
    CHECK(hit_at(wide, {624, 143}) == 0x9D);  // x2 = 144
    CHECK(hit_at(wide, {625, 100}) == std::nullopt);
    CHECK(hit_at(wide, {624, 150}) == 0x9E);
    // The flag changes stage 3 only.
    const ui::HitTable s2 = app::panel_hit_table(0, {.x_sat = 544, .column = 592, .stage = 2, .wide_box = true});
    CHECK(hit_at(s2, {619, 100}) == 0x9D);  // 544 + 75
    CHECK(hit_at(s2, {620, 100}) == std::nullopt);
}
