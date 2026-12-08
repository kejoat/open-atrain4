// Map overlays (issue #261): the colour of every level, the levels computed from the transport model, the cycle and the
// legend texts. The game-level behaviour (key, button, Classic) is tested in app_test.cpp.
#include "oa4/app/map_overlay.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/render/overlay.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/sim/city/land.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/transport/network.hpp"

namespace {

using namespace oa4;
using render::OverlayKind;
namespace tr = sim::transport;

std::size_t at(int x, int y) {
    return static_cast<std::size_t>(y) * 128U + static_cast<std::size_t>(x);
}

}  // namespace

TEST_CASE("overlay colours: known levels of every overlay", "[app][overlay]") {
    using formats::Rgb;
    CHECK(render::overlay_colour(OverlayKind::land_value, 1) == Rgb{60, 120, 220});
    CHECK(render::overlay_colour(OverlayKind::land_value, 5) == Rgb{230, 60, 40});
    CHECK(render::overlay_colour(OverlayKind::population, 1) == Rgb{250, 240, 150});
    CHECK(render::overlay_colour(OverlayKind::population, 5) == Rgb{140, 50, 20});
    CHECK(render::overlay_colour(OverlayKind::demand, 3) == Rgb{60, 190, 90});
    CHECK(render::overlay_colour(OverlayKind::catchment, 3) == Rgb{60, 110, 240});
    CHECK(render::overlay_colour(OverlayKind::catchment, 6) == Rgb{255, 230, 60});  // the station marker
    CHECK(render::overlay_colour(OverlayKind::material, 2) == Rgb{210, 160, 90});
    CHECK(render::overlay_colour(OverlayKind::material, 6) == Rgb{220, 40, 200});  // the factory marker
    // Nothing to tint: level 0, a level beyond the marker, no overlay.
    CHECK(render::overlay_colour(OverlayKind::land_value, 0) == Rgb{});
    CHECK(render::overlay_colour(OverlayKind::land_value, 7) == Rgb{});
    CHECK(render::overlay_colour(OverlayKind::none, 3) == Rgb{});
    // Every shown level of every overlay has its own colour from level 1 to 5 (a legend bar must not repeat).
    for (const OverlayKind k : {OverlayKind::land_value, OverlayKind::population, OverlayKind::demand,
                                OverlayKind::catchment, OverlayKind::material}) {
        for (int a = 1; a <= 5; ++a) {
            for (int b = a + 1; b <= 5; ++b) {
                CHECK_FALSE(render::overlay_colour(k, a) == render::overlay_colour(k, b));
            }
        }
    }
}

TEST_CASE("overlay bands: a value in 0..max becomes level 0..5", "[app][overlay]") {
    CHECK(render::overlay_band(0, 15) == 0);  // nothing there stays untinted
    CHECK(render::overlay_band(1, 15) == 1);
    CHECK(render::overlay_band(3, 15) == 1);
    CHECK(render::overlay_band(4, 15) == 2);
    CHECK(render::overlay_band(8, 15) == 3);
    CHECK(render::overlay_band(15, 15) == 5);
    CHECK(render::overlay_band(100, 15) == 5);  // above the maximum: the top band
    CHECK(render::overlay_band(5, 0) == 0);     // no maximum: nothing to compare with
    CHECK(render::overlay_band(1, 1) == 1);
}

TEST_CASE("overlay blend: the tint is the nearest palette entry to the 45 % mix", "[app][overlay]") {
    const formats::Rgb bg{100, 100, 100};
    const formats::Rgb fg = render::overlay_colour(OverlayKind::land_value, 3);  // 120, 200, 80
    CHECK(render::overlay_blend(fg, bg, 0.45) == formats::Rgb{109, 145, 91});
    CHECK(render::overlay_blend(fg, bg, 0.0) == bg);
    CHECK(render::overlay_blend(fg, bg, 1.0) == fg);

    // A palette in which pixel 0 is the background and pixel 1 is exactly the expected mix.
    formats::Palette pal{};
    pal.colors[0] = bg;
    pal.colors[1] = render::overlay_blend(fg, bg, render::kOverlayOpacity);
    render::Framebuffer8 fb({640, 480}, 0);
    const tr::MapLayers map;  // flat terrain
    render::OverlayGrid grid;
    grid.kind = OverlayKind::land_value;
    grid.level[at(10, 40)] = 3;
    const render::MapViewport view;
    render::OverlayTinter tinter;
    tinter.set_palette(pal);
    const std::size_t changed = tinter.apply(fb, view, map.mh, grid);
    const render::Diamond d = render::cell_diamond(view, map.mh, {10, 40});
    std::size_t inside = 0;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const bool in = render::diamond_contains(d, {x, y}) && view.redraw.contains({x, y});
            inside += in ? 1U : 0U;
            CHECK(fb.at({x, y}) == (in ? 1 : 0));
        }
    }
    CHECK(inside > 100);
    CHECK(changed == inside);
    // A grid without levels changes nothing, and neither does a clip that does not reach the cell.
    render::Framebuffer8 other({640, 480}, 0);
    CHECK(tinter.apply(other, view, map.mh, render::OverlayGrid{}) == 0);
    render::MapViewport narrow;
    narrow.redraw = {0, 0, 40, 40};
    CHECK(tinter.apply(other, narrow, map.mh, grid) == 0);
}

TEST_CASE("overlay cycle: none, land value, population, demand, catchment, material, none", "[app][overlay]") {
    app::MapOverlay overlay;
    CHECK_FALSE(overlay.active());
    const std::array expected{OverlayKind::land_value, OverlayKind::population, OverlayKind::demand,
                              OverlayKind::catchment,  OverlayKind::material,   OverlayKind::none};
    for (const OverlayKind k : expected) {
        CHECK(overlay.cycle() == k);
        CHECK(overlay.kind() == k);
    }
    CHECK_FALSE(overlay.active());
    CHECK(app::overlay_id(OverlayKind::catchment) == "catchment");
    CHECK(app::next_overlay(OverlayKind::material) == OverlayKind::none);
}

TEST_CASE("overlay legend: every overlay has German and English texts the font can draw", "[app][overlay][texts]") {
    for (const OverlayKind k : {OverlayKind::land_value, OverlayKind::population, OverlayKind::demand,
                                OverlayKind::catchment, OverlayKind::material}) {
        INFO(app::overlay_id(k));
        for (const bool picked : {false, true}) {
            const app::OverlayLegend de = app::overlay_legend(k, app::Language::de, picked);
            const app::OverlayLegend en = app::overlay_legend(k, app::Language::en, picked);
            CHECK_FALSE(de.title.empty());
            CHECK_FALSE(en.title.empty());
            CHECK_FALSE(de.note.empty());
            CHECK_FALSE(en.note.empty());
            CHECK(de.low.empty() == en.low.empty());
            CHECK(de.items.size() == en.items.size());
            CHECK(de.note != en.note);
            std::vector<std::string> all{de.title, de.note, de.low, de.high, en.title, en.note, en.low, en.high};
            for (const auto& [level, label] : de.items) {
                all.push_back(label);
                CHECK(level >= 1);
                CHECK(level <= render::kOverlayMarker);
            }
            for (const auto& [level, label] : en.items) {
                all.push_back(label);
            }
            for (const std::string& t : all) {
                // The game's font has upper case letters only: nothing becomes '?' and nothing is lower case.
                CHECK(app::to_game_text(t).find('?') == std::string::npos);
                CHECK(std::ranges::none_of(t, [](char c) { return c >= 'a' && c <= 'z'; }));
            }
        }
        const std::string label_de{app::overlay_short_name(k, app::Language::de)};
        const std::string label_en{app::overlay_short_name(k, app::Language::en)};
        CHECK(label_de.size() <= 5);
        CHECK(label_en.size() <= 5);
    }
    // The wording itself.
    CHECK(app::overlay_legend(OverlayKind::land_value, app::Language::de, false).title == "BODENWERT");
    CHECK(app::overlay_legend(OverlayKind::land_value, app::Language::en, false).title == "LAND VALUE");
    CHECK(app::overlay_legend(OverlayKind::catchment, app::Language::en, true).note == "STATION UNDER THE MOUSE");
    CHECK(app::overlay_legend(OverlayKind::catchment, app::Language::en, false).note == "ALL STATIONS");
    CHECK(app::overlay_legend(OverlayKind::catchment, app::Language::de, true).items.size() == 3);  // + freight
    CHECK(app::overlay_legend(OverlayKind::catchment, app::Language::de, false).items.size() == 2);
}

TEST_CASE("overlay levels: land value is the price class relative to the map's highest", "[app][overlay]") {
    tr::Network net;
    net.city.a[0] = 0xFF;  // block 0: c0 = c1 = 15
    net.city.b[0] = 0xFF;  // c2 = c3 = 15
    render::OverlayGrid grid;
    app::compute_land_value(net, grid);
    const int high = sim::city::price_class(net, 0, 0);
    const int low = sim::city::price_class(net, 100, 100);
    REQUIRE(high > low);
    CHECK(grid.kind == OverlayKind::land_value);
    CHECK(grid.level[at(0, 0)] ==
          render::overlay_band(static_cast<std::uint32_t>(high), static_cast<std::uint32_t>(high)));
    CHECK(grid.level[at(0, 0)] == 5);
    CHECK(grid.level[at(100, 100)] ==
          render::overlay_band(static_cast<std::uint32_t>(low), static_cast<std::uint32_t>(high)));
    CHECK(grid.level[at(7, 7)] == 5);  // the whole block shares its nibbles
}

TEST_CASE("overlay levels: population is the block's population index", "[app][overlay]") {
    tr::Network net;
    // Block 0: c0 = 8 (housing), c1 = 4, c2 = 2, c3 = 2 -> ((4 + 2 + 2) / 2 + 8) / 2 = 6.
    net.city.a[0] = 0x48;
    net.city.b[0] = 0x22;
    // Block 17 (x 8..15, y 8..15): c0 = 2 only -> (0 + 2) / 2 = 1.
    net.city.a[17] = 0x02;
    render::OverlayGrid grid;
    app::compute_population(net, grid);
    CHECK(grid.kind == OverlayKind::population);
    CHECK(grid.level[at(3, 3)] == 5);  // the densest block is the top band
    CHECK(grid.level[at(9, 9)] == render::overlay_band(1, 6));
    CHECK(grid.level[at(9, 9)] == 1);
    CHECK(grid.level[at(100, 100)] == 0);  // nothing built
    app::MapOverlay unused;                // the module links without a game
    CHECK_FALSE(unused.active());
}

TEST_CASE("overlay levels: demand follows the hourly profile and is relative to the peak block", "[app][overlay]") {
    tr::Network net;
    sim::GameState state;
    state.hour = 8;
    state.day_type = 0;                 // a working day
    net.tables.set_u8(0x395E + 8, 50);  // H1 at 8 h; H2 stays 0
    net.city.b[0] = 0x04;               // block 0: workplaces c2 = 4
    net.city.b[1] = 0x02;               // block 1: c2 = 2
    render::OverlayGrid grid;
    app::compute_demand(net, state, grid);
    const int d0 = tr::demand(net, state, 0, 0);
    const int d1 = tr::demand(net, state, 8, 0);
    REQUIRE(d0 > d1);
    REQUIRE(d1 > 0);
    CHECK(grid.level[at(0, 0)] == 5);  // the peak block
    CHECK(grid.level[at(8, 0)] == render::overlay_band(static_cast<std::uint32_t>(d1), static_cast<std::uint32_t>(d0)));
    CHECK(grid.level[at(8, 0)] < 5);
    CHECK(grid.level[at(100, 100)] == 0);
    // At night (profile 0) nobody travels: nothing is tinted.
    state.hour = 3;
    app::compute_demand(net, state, grid);
    CHECK(std::ranges::all_of(grid.level, [](std::uint8_t l) { return l == 0; }));
}

TEST_CASE("overlay levels: the small night demand still tints (#335)", "[app][overlay]") {
    tr::Network net;
    sim::GameState state;
    state.day_type = 0;
    state.economy_index = 0;
    state.hour = 3;                    // night: the profile values are 1..2, demand() truncates to 0
    net.tables.set_u8(0x395E + 3, 1);  // H1; H2 stays 0
    net.city.b[0] = 0x04;              // block 0: c2 = 4
    net.city.b[1] = 0x02;              // block 1: c2 = 2
    REQUIRE(tr::demand(net, state, 0, 0) == 0);
    render::OverlayGrid grid;
    app::compute_demand(net, state, grid);
    CHECK(grid.any());
    CHECK(grid.level[at(0, 0)] == 5);  // the busiest block is the top band, as by day
    CHECK(grid.level[at(8, 0)] > 0);
    CHECK(grid.level[at(8, 0)] < 5);
    CHECK(grid.level[at(100, 100)] == 0);
}

TEST_CASE("overlay levels: station catchment, all stations or the chosen one", "[app][overlay]") {
    tr::Network net;
    net.stations.set_byte(0, tr::kStopX, 40);
    net.stations.set_byte(0, tr::kStopY, 50);
    net.bus_stops.set_byte(0, tr::kStopX, 100);
    net.bus_stops.set_byte(0, tr::kStopY, 100);
    render::OverlayGrid grid;

    // Every station: its block (level 5) and its anchor (6), no freight reach.
    app::compute_catchment(net, std::nullopt, grid);
    CHECK(grid.kind == OverlayKind::catchment);
    CHECK(grid.level[at(40, 50)] == render::kOverlayMarker);
    CHECK(grid.level[at(41, 50)] == 5);  // block 5, 6: x 40..47, y 48..55
    CHECK(grid.level[at(47, 55)] == 5);
    CHECK(grid.level[at(48, 50)] == 0);  // the next block
    CHECK(grid.level[at(100, 100)] == render::kOverlayMarker);
    CHECK(grid.level[at(101, 101)] == 5);

    // The chosen railway station: its freight reach, radius 18, under the block.
    app::compute_catchment(net, app::StationRef{.bus = false, .index = 0}, grid);
    CHECK(grid.level[at(40, 50)] == render::kOverlayMarker);
    CHECK(grid.level[at(44, 52)] == 5);
    CHECK(grid.level[at(40 + 18, 50)] == 3);
    CHECK(grid.level[at(40 + 19, 50)] == 0);
    CHECK(grid.level[at(40, 50 - 18)] == 3);
    CHECK(grid.level[at(40, 50 + 19)] == 0);
    CHECK(grid.level[at(100, 100)] == 0);  // the other stop is not part of it

    // A bus stop carries passengers only: its block, no freight reach.
    app::compute_catchment(net, app::StationRef{.bus = true, .index = 0}, grid);
    CHECK(grid.level[at(100, 100)] == render::kOverlayMarker);
    CHECK(grid.level[at(100 - 10, 100)] == 0);
    CHECK(grid.level[at(96, 96)] == 5);
    CHECK(grid.level[at(40, 50)] == 0);

    // An unused record tints nothing.
    app::compute_catchment(net, app::StationRef{.bus = false, .index = 7}, grid);
    CHECK_FALSE(grid.any());
}

TEST_CASE("overlay levels: a train station's area follows the head car, not the anchor", "[app][overlay]") {
    tr::Network net;
    // Direction 2 = one cell east, 6 = one cell west (both row parities).
    for (int row = 0; row < 2; ++row) {
        net.tables.set_u16(static_cast<std::uint32_t>(0x02A2 + 2 * (row * 9 + 2)), 1);
        net.tables.set_u16(static_cast<std::uint32_t>(0x02A2 + 2 * (row * 9 + 6)), 0xFFFF);
    }
    // Eastbound station: anchor (44, 50), platform cells 45..51 (blocks x 40..47 and 48..55).
    net.stations.set_byte(0, tr::kStopX, 44);
    net.stations.set_byte(0, tr::kStopY, 50);
    net.stations.set_byte(0, tr::kStopKind, 2);
    net.stations.set_byte(0, tr::kStationTrack, 0x55);
    net.stations.set_byte(0, tr::kStationTrack + 1, 0x55);
    render::OverlayGrid grid;
    app::compute_catchment(net, app::StationRef{.bus = false, .index = 0}, grid);
    CHECK(grid.level[at(44, 50)] == render::kOverlayMarker);
    CHECK(grid.level[at(41, 50)] == 5);  // the anchor's own block
    CHECK(grid.level[at(52, 50)] == 5);  // the block to the right: the head stops there
    CHECK(grid.level[at(56, 50)] != 5);
    CHECK(grid.level[at(41, 48)] == 5);
    CHECK(grid.level[at(41, 47)] != 5);
    // The freight reach is centred on the first stopping cell (45, 50).
    CHECK(grid.level[at(45 + 18, 50)] == 3);
    CHECK(grid.level[at(45 + 19, 50)] == 0);

    // Westbound station: anchor (60, 90), cells 59..53: the area lies to the left of it.
    net.stations.set_byte(1, tr::kStopX, 60);
    net.stations.set_byte(1, tr::kStopY, 90);
    net.stations.set_byte(1, tr::kStopKind, 6);
    net.stations.set_byte(1, tr::kStationTrack, 0x55);
    net.stations.set_byte(1, tr::kStationTrack + 1, 0x55);
    app::compute_catchment(net, app::StationRef{.bus = false, .index = 1}, grid);
    CHECK(grid.level[at(60, 90)] == render::kOverlayMarker);
    CHECK(grid.level[at(56, 90)] == 5);  // cells 59..53: block 56..63 and 48..55 (53..55)
    CHECK(grid.level[at(50, 90)] == 5);
    CHECK(grid.level[at(47, 90)] != 5);
}

TEST_CASE("overlay levels: a long train's head reaches the neighbouring block", "[app][overlay]") {
    tr::Network net;
    for (int row = 0; row < 2; ++row) {
        net.tables.set_u16(static_cast<std::uint32_t>(0x02A2 + 2 * (row * 9 + 2)), 1);
        net.tables.set_u16(static_cast<std::uint32_t>(0x02A2 + 2 * (row * 9 + 6)), 0xFFFF);
    }
    // One platform cell (48, 50) at a block's left edge; the anchor is (47, 50).
    net.stations.set_byte(0, tr::kStopX, 47);
    net.stations.set_byte(0, tr::kStopY, 50);
    net.stations.set_byte(0, tr::kStopKind, 2);
    net.stations.set_byte(0, tr::kStationTrack, 0x01);
    render::OverlayGrid grid;
    app::compute_catchment(net, app::StationRef{.bus = false, .index = 0}, grid);
    CHECK(grid.level[at(44, 50)] != 5);  // no train yet: the head stands on the middle car
    CHECK(grid.level[at(50, 50)] == 5);
    net.vehicles[0].flags = tr::kFlagOnMap;
    net.vehicles[0].cars_n = 5;  // 5 cars: the head is 2 cells before or behind the middle car
    app::compute_catchment(net, app::StationRef{.bus = false, .index = 0}, grid);
    CHECK(grid.level[at(44, 50)] == 5);  // head at (46, 50) in the block to the left
    CHECK(grid.level[at(50, 50)] == 5);
}

TEST_CASE("overlay levels: the station under the mouse", "[app][overlay]") {
    tr::Network net;
    net.stations.set_byte(0, tr::kStopX, 40);
    net.stations.set_byte(0, tr::kStopY, 50);
    net.bus_stops.set_byte(0, tr::kStopX, 42);
    net.bus_stops.set_byte(0, tr::kStopY, 50);
    CHECK(app::station_near(net, 43, 52) == app::StationRef{.bus = false, .index = 0});
    CHECK_FALSE(app::station_near(net, 46, 50));
    CHECK_FALSE(app::station_near(net, 10, 10));
    // A bus stop beside a station wins the cell it stands on (and one cell around it).
    CHECK(app::station_near(net, 42, 50) == app::StationRef{.bus = true, .index = 0});
    CHECK(app::station_near(net, 43, 51) == app::StationRef{.bus = true, .index = 0});
}

TEST_CASE("overlay levels: material piles and factories", "[app][overlay]") {
    tr::Network net;
    net.map.recount();  // every cell uses track entry 0: the setter gives a cell its own entry
    REQUIRE(net.map.set_track_sprite(10, 10, 0, 0xFC));  // 2 units
    REQUIRE(net.map.set_track_sprite(20, 20, 0, 0xFE));  // 4 + 4 units on two levels
    REQUIRE(net.map.set_track_sprite(20, 20, 1, 0xFE));
    REQUIRE(net.map.set_track_sprite(30, 30, 2, 0xFB));  // 1 unit, a level above the ground
    sim::city::City city(net);
    REQUIRE(city.state.subs.alloc(0, 60, 70) >= 0);  // a factory
    REQUIRE(city.state.subs.alloc(5, 80, 90) >= 0);  // another category: not a producer
    render::OverlayGrid grid;
    app::compute_material(net, &city, grid);
    CHECK(grid.kind == OverlayKind::material);
    CHECK(grid.level[at(10, 10)] == render::overlay_band(2, 8));
    CHECK(grid.level[at(20, 20)] == 5);
    CHECK(grid.level[at(30, 30)] == 1);
    CHECK(grid.level[at(11, 10)] == 0);
    CHECK(grid.level[at(60, 70)] == render::kOverlayMarker);
    CHECK(grid.level[at(80, 90)] == 0);
    // Without the city model the piles still show.
    app::compute_material(net, nullptr, grid);
    CHECK(grid.level[at(60, 70)] == 0);
    CHECK(grid.level[at(20, 20)] == 5);
}
