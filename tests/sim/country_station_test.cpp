// Remake rule #220 (tweak.larger_country_station, transport.md 3.8.4e) on the synthetic construction fixture: the
// switch on, off, the original's stages, the expansion limits, set_rule determinism and the save round trip.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "build_test_util.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/save/sidecar.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::BuildWorld;

namespace {

constexpr Cell kCursor{.x = 40, .y = 40};

// A station of `type` (1 = small, 5 = large; rows along a = 5, tracks along c = 7) at stage 1, cursor kCursor, level 3.
void build_station(BuildWorld& w, int type) {
    w.lay(w.step(kCursor, 7), 5, 5, 0x41);
    const StationRequest build{
        .bus = false, .type = type, .remove = false, .x = kCursor.x, .ys = kCursor.y - 6, .view_level = 3};
    REQUIRE(station_tool(w.net, w.state, build, false, true).ok());
}

// Cell j (0..4) of row r: anchor (cursor + 2 a) + r c + (j - 2) a.
Cell row_cell(const BuildWorld& w, int r, int j) {
    const Cell row = w.step(w.step(kCursor, 5, 2), 7, r);
    return j < 2 ? w.step(row, 1, 2 - j) : w.step(row, 5, j - 2);
}

std::uint16_t platform_word(const BuildWorld& w) {
    return static_cast<std::uint16_t>(w.net.stations.byte(0, kStationTrack) |
                                      (w.net.stations.byte(0, kStationTrack + 1) << 8U));
}

Car car_at(Cell c) {
    return Car{.x = static_cast<std::uint8_t>(c.x), .y = static_cast<std::uint8_t>(c.y), .level = 3};
}

// The map as drawn: a copy of the layers with the render-only cells applied (as app::network_map_data does).
MapLayers drawn(const BuildWorld& w) {
    MapLayers m = w.net.map;
    for (const MirroredStationCell& c : country_station_mirror(w.net)) {
        if (c.sprite != 0xFF) {
            (void)m.set_cell_sprite(c.x, c.y, c.level, c.sprite);
        }
        if (c.piece >= 0) {
            (void)m.set_track_sprite(c.x, c.y, c.level, static_cast<std::uint8_t>(c.piece));
        }
    }
    return m;
}

}  // namespace

TEST_CASE("larger country station: one expansion adds a second track and a second platform (#220)",
          "[transport][build][country]") {
    BuildWorld w;
    w.net.rules.tweak.larger_country_station = true;
    build_station(w, 1);
    CHECK(country_station_rule(w.net, 0));
    const Cell row4 = row_cell(w, 4, 0);
    const std::uint8_t row4_before = w.piece(row4.x, row4.y);

    // EXPAND at the original's price for a small station: 400,000 + land, a quarter booked.
    const std::int32_t land = station_land(w.net, 0);
    CHECK(station_expand_price(w.net, 0, land) == 400'000 + land);
    const std::int64_t cash = w.state.cash;
    const ActionResult ex = apply_station_stage(w.net, w.state, 0, true, 3);
    REQUIRE(ex.ok());
    CHECK(ex.amount == (400'000 + land) / 4);
    CHECK(w.state.cash == cash - ex.amount);
    CHECK(platform_word(w) == kCountryExpanded);
    // Rows 0..3 as the original's first expansion: entrance j = 3 through the building row, both tracks and the new
    // platform; row 4 (the original's third track) stays as it was.
    CHECK(w.sprite(row_cell(w, 0, 3).x, row_cell(w, 0, 3).y) == 0xCB - 2);
    CHECK(w.piece(row_cell(w, 1, 3).x, row_cell(w, 1, 3).y) == 0x81);
    for (const int j : {0, 1, 2, 4}) {
        CHECK(w.piece(row_cell(w, 1, j).x, row_cell(w, 1, j).y) == 0x80);
        CHECK(w.piece(row_cell(w, 2, j).x, row_cell(w, 2, j).y) == 0x80);
        CHECK(w.sprite(row_cell(w, 3, j).x, row_cell(w, 3, j).y) == 0xD3);
    }
    CHECK(w.piece(row_cell(w, 2, 3).x, row_cell(w, 2, 3).y) == 0x81);
    CHECK(w.sprite(row_cell(w, 3, 3).x, row_cell(w, 3, 3).y) == 0xD3 - 2);
    CHECK(w.piece(row4.x, row4.y) == row4_before);
    CHECK(w.sprite(row4.x, row4.y) == 0x00);

    // Trains stop on both tracks (4.6): the centres of rows 1 and 2; the timetable offers tracks 0 and 1.
    CHECK(train_station_at(w.net, car_at(row_cell(w, 1, 2))) == 0);
    CHECK(train_station_at(w.net, car_at(row_cell(w, 2, 2))) == 0);
    // Row 4 holds no station track. The original's shift quirk (8.1) still reads its field as "track"; the bug fix
    // reads the 2-bit field and ends there.
    CHECK(train_station_at(w.net, car_at(row_cell(w, 4, 2))) == 0);
    w.net.rules.fix.station_track_field = true;
    CHECK(train_station_at(w.net, car_at(row_cell(w, 4, 2))) == -1);
    CHECK(train_station_at(w.net, car_at(row_cell(w, 2, 2))) == 0);
    w.net.rules.fix.station_track_field = false;

    // No second expansion, no third track: price 0, stage refused, nothing changes.
    CHECK(station_expand_price(w.net, 0, land) == 0);
    CHECK(station_stage(w.net, 0, 2, 3) == -23);
    const auto before = w.snapshot();
    CHECK(apply_station_stage(w.net, w.state, 0, true, 3).refusal == Refusal::stage_refused);
    CHECK(w.snapshot() == before);
    // Switched off later, the station stays as it is and still never expands (the original's stage 4 would stamp row
    // 4 without its test).
    w.net.rules.tweak.larger_country_station = false;
    CHECK_FALSE(country_station_rule(w.net, 0));
    CHECK(station_expand_price(w.net, 0, land) == 0);
    CHECK(apply_station_stage(w.net, w.state, 0, true, 3).refusal == Refusal::stage_refused);
    CHECK(w.snapshot() == before);
    w.net.rules.tweak.larger_country_station = true;

    // REDUCE: the original's stage 6 takes rows 2 and 3 away, the track becomes plain rail, the entrance goes.
    CHECK(station_reduce_price(w.net, 0) == 80'000);
    const ActionResult red = apply_station_stage(w.net, w.state, 0, false, 3);
    REQUIRE(red.ok());
    CHECK(red.amount == 80'000 / 4);
    CHECK(platform_word(w) == 0x0001);
    CHECK(w.piece(row_cell(w, 2, 0).x, row_cell(w, 2, 0).y) == 0x41);
    CHECK(w.sprite(row_cell(w, 3, 0).x, row_cell(w, 3, 0).y) == 1);
    CHECK(w.piece(row_cell(w, 1, 3).x, row_cell(w, 1, 3).y) == 0x80);
    CHECK(w.piece(row4.x, row4.y) == row4_before);
    // ... and it can be expanded again.
    REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());
    CHECK(platform_word(w) == kCountryExpanded);

    // Removing the station takes rows 0..3 (stage 2), the record goes.
    const StationRequest rm{
        .bus = false, .type = 1, .remove = true, .x = kCursor.x, .ys = kCursor.y - 6, .view_level = 3};
    REQUIRE(station_tool(w.net, w.state, rm, false, true).ok());
    CHECK_FALSE(w.net.stations.active(0));
    CHECK(w.sprite(row_cell(w, 3, 0).x, row_cell(w, 3, 0).y) == 1);
    CHECK(w.piece(row_cell(w, 2, 0).x, row_cell(w, 2, 0).y) == 0x41);
}

TEST_CASE("larger country station: off, Classic and large stations keep the original's stages (#220)",
          "[transport][build][country]") {
    // Off (the Classic state: tweaks are never on there): a small station expands to the original's stage 3, as the
    // oracle-verified stage code does for every type.
    {
        BuildWorld w;
        build_station(w, 1);
        CHECK_FALSE(country_station_rule(w.net, 0));
        REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());
        CHECK(platform_word(w) == 0x0075);
    }
    // A large station: the same bytes with the switch on and off, both expansions.
    std::vector<std::uint8_t> off;
    for (const bool on : {false, true}) {
        CAPTURE(on);
        BuildWorld w;
        w.net.rules.tweak.larger_country_station = on;
        build_station(w, 5);
        CHECK_FALSE(country_station_rule(w.net, 0));
        REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());
        CHECK(platform_word(w) == 0x0075);
        REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());
        CHECK(platform_word(w) == 0x1D75);
        if (on) {
            CHECK(w.snapshot() == off);
        } else {
            off = w.snapshot();
        }
    }
}

TEST_CASE("larger country station: only rows 2 and 3 are tested and built (#220)", "[transport][build][country]") {
    // A curve in the centre of row 4: the original's stage 3 refuses it (its third track), the country expansion
    // leaves it alone.
    for (const bool on : {false, true}) {
        CAPTURE(on);
        BuildWorld w;
        w.net.rules.tweak.larger_country_station = on;
        build_station(w, 1);
        const Cell curve = row_cell(w, 4, 2);
        REQUIRE(w.net.map.set_track_sprite(curve.x, curve.y, 3, 0x48));
        const ActionResult r = apply_station_stage(w.net, w.state, 0, true, 3);
        if (on) {
            REQUIRE(r.ok());
            CHECK(w.piece(curve.x, curve.y) == 0x48);
        } else {
            CHECK(r.refusal == Refusal::rebuild_failed);
            CHECK(platform_word(w) == 0x0001);
        }
    }
    // A curve in row 2 refuses the country expansion too.
    BuildWorld w;
    w.net.rules.tweak.larger_country_station = true;
    build_station(w, 1);
    const Cell curve = row_cell(w, 2, 1);
    REQUIRE(w.net.map.set_track_sprite(curve.x, curve.y, 3, 0x48));
    const auto before = w.snapshot();
    CHECK(apply_station_stage(w.net, w.state, 0, true, 3).refusal == Refusal::rebuild_failed);
    CHECK(w.snapshot() == before);
}

TEST_CASE("larger country station: Modern refuses new rows over water, row 4 does not count (#220, #141)",
          "[transport][build][country]") {
    for (const int flooded : {3, 4}) {
        CAPTURE(flooded);
        BuildWorld w;
        w.net.rules.modern_construction = true;
        w.net.rules.tweak.larger_country_station = true;
        for (int j = 0; j < 5; ++j) {
            const Cell c = row_cell(w, flooded, j);
            const std::size_t i = MapLayers::index(c.x, c.y);
            w.net.map.mh[i] = 4;
            w.net.map.mb[i] = 1;
        }
        w.net.map.recount();
        build_station(w, 1);
        const ActionResult r = apply_station_stage(w.net, w.state, 0, true, 3);
        if (flooded == 4) {
            CHECK(r.ok());
        } else {
            CHECK(r.refusal == Refusal::rebuild_failed);
            CHECK(station_stage(w.net, 0, 2, 3) == -21);
        }
    }
}

TEST_CASE("larger country station: set_rule mid-game gives the same game as the rule from the start (#220)",
          "[transport][build][country][cmd]") {
    std::vector<std::uint8_t> from_start;
    for (const bool mid_game : {false, true}) {
        CAPTURE(mid_game);
        BuildWorld w;
        w.rules.modern_construction = true;
        w.rules.tweak.larger_country_station = !mid_game;
        w.net.rules = w.rules;
        cmd::Controls controls;
        cmd::Target t{.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c, .controls = &controls};
        t.edit_rules = &w.rules;
        build_station(w, 1);
        if (mid_game) {
            REQUIRE(cmd::apply(cmd::make_set_rule("tweak.larger_country_station", 1), t).ok());
            CHECK(w.net.rules.tweak.larger_country_station);
        }
        const cmd::Result r = cmd::apply(cmd::StationStage{.station = 0, .expand = 1, .view_level = 3}, t);
        REQUIRE(r.ok());
        CHECK(platform_word(w) == kCountryExpanded);
        CHECK(cmd::apply(cmd::StationStage{.station = 0, .expand = 1, .view_level = 3}, t).reason ==
              cmd::Reason::stage_refused);
        if (mid_game) {
            CHECK(w.snapshot() == from_start);
        } else {
            from_start = w.snapshot();
        }
    }
}

TEST_CASE("larger country station: the expanded station and the switches survive save and load (#220)",
          "[transport][build][country][save]") {
    BuildWorld w;
    w.net.rules.tweak.larger_country_station = true;
    build_station(w, 1);
    REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());
    oa4::save::SaveSet set;
    set.write_network(w.net);
    Network back;
    REQUIRE(set.read_network(back));
    CHECK(back.stations.byte(0, kStationTrack) == 0x35);
    CHECK(back.stations.byte(0, kStationTrack + 1) == 0x00);
    const auto as = back.stations.raw();
    const auto orig = w.net.stations.raw();
    CHECK(std::vector<std::uint8_t>(as.begin(), as.end()) == std::vector<std::uint8_t>(orig.begin(), orig.end()));

    RuleOptions r;
    r.tweak.larger_country_station = true;
    const oa4::save::Json json = oa4::save::options_to_json(r);
    CHECK(json.keys() == std::vector<std::string>{"tweak.larger_country_station"});
    const RuleOptions read = oa4::save::options_from_json(json);
    CHECK(read == r);
    CHECK_FALSE(read.vanilla());
}

TEST_CASE("larger country station: the far platform shows the mirrored building, render-only (#312)",
          "[transport][build][country]") {
    BuildWorld w;
    w.net.rules.tweak.larger_country_station = true;
    build_station(w, 1);
    CHECK(country_station_mirror(w.net).empty());  // stage 1: no far platform yet
    REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());

    const MapLayers shown = drawn(w);
    const std::uint8_t far_before = w.sprite(row_cell(w, 3, 1).x, row_cell(w, 3, 1).y);
    // Point symmetry along the station: cell j of the building row -> cell 4 - j of the new platform, same level; the
    // entrance variant of the near building (j = 3) counts as plain (#374).
    for (int j = 1; j <= 3; ++j) {
        const Cell src = row_cell(w, 0, j);
        const Cell dst = row_cell(w, 3, 4 - j);
        const int near = shown.cell_sprite(src.x, src.y, 3);
        CHECK(near == (j == 3 ? w.sprite(src.x, src.y) + 2 : w.sprite(src.x, src.y)));
        CHECK(shown.cell_sprite(dst.x, dst.y, 3) == near);  // fixture: one sprite per type, orientation 1 -> 2 equal
    }
    // Nothing of the simulation changes: the layers still hold the bare platform.
    CHECK(w.sprite(row_cell(w, 3, 1).x, row_cell(w, 3, 1).y) == far_before);

    w.net.rules.tweak.larger_country_station = false;  // rule off (Classic): nothing is drawn differently
    CHECK(country_station_mirror(w.net).empty());
}

TEST_CASE("larger country station: the mirrored building sits right in all four directions (#329)",
          "[transport][build][country]") {
    // Table values of 3.8.4a: track direction c and row direction a per orientation o.
    constexpr int kTrack[4] = {1, 7, 3, 5};
    constexpr int kRow[4] = {3, 5, 5, 3};
    for (int o = 0; o < 4; ++o) {
        INFO("orientation " << o);
        BuildWorld w;
        // A building sprite of its own per type (0xC8 + type), so the opposite orientation shows in the sprite.
        for (int type = 0; type < 8; ++type) {
            const std::uint8_t building[5] = {0xD2, static_cast<std::uint8_t>(0xC8 + type),
                                              static_cast<std::uint8_t>(0xC8 + type),
                                              static_cast<std::uint8_t>(0xC8 + type), 0xD2};
            for (unsigned j = 0; j < 5; ++j) {
                w.net.tables.set_u8(0x47EE + 5 * static_cast<unsigned>(type) + j, building[j]);
            }
        }
        w.net.rules.tweak.larger_country_station = true;
        const int a = kRow[o];
        const int c = kTrack[o];
        w.lay(w.step(kCursor, c), a, 5, (o == 0 || o == 3) ? 0x43 : 0x41);
        const StationRequest build{
            .bus = false, .type = o, .remove = false, .x = kCursor.x, .ys = kCursor.y - 6, .view_level = 3};
        REQUIRE(station_tool(w.net, w.state, build, false, true).ok());
        const auto row = [&](int r, int j) {
            const Cell at = w.step(w.step(kCursor, a, 2), c, r);
            return j < 2 ? w.step(at, (a + 4) & 7, 2 - j) : w.step(at, a, j - 2);
        };
        CHECK(country_station_mirror(w.net).empty());
        REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());

        const MapLayers shown = drawn(w);
        const int other = 3 - o;  // the opposite orientation: same row direction, opposite track direction
        CHECK(kRow[other] == a);
        CHECK(kTrack[other] == ((c + 4) & 7));
        for (int j = 1; j <= 3; ++j) {
            const Cell src = row(0, j);
            const Cell dst = row(3, 4 - j);  // point mirror: row 0 -> row 3, cell j -> 4 - j
            const int delta = w.sprite(src.x, src.y) - (0xC8 + o);
            const int plain = delta == -2 ? 0 : delta;  // the entrance variant is drawn plain (#374)
            CHECK(shown.cell_sprite(dst.x, dst.y, 3) == 0xC8 + other + plain);
            CHECK(shown.cell_sprite(src.x, src.y, 3) == 0xC8 + o + plain);
        }
        // No footbridge: no entrance piece / sprite is drawn on any cell of rows 0..3 (#391: the near platform cell
        // next to the building too) (the simulation keeps them).
        bool sim_has_entrance = false;
        for (int r = 0; r <= 3; ++r) {
            for (int j = 0; j < 5; ++j) {
                const Cell at = row(r, j);
                const int t = shown.track_sprite(at.x, at.y, 3);
                const int s = shown.cell_sprite(at.x, at.y, 3);
                CHECK(t != 0x81);
                CHECK(t != 0x83);
                CHECK(s != 0xD0);
                CHECK(s != 0xD1);
                const int st = w.net.map.track_sprite(at.x, at.y, 3);
                sim_has_entrance = sim_has_entrance || st == 0x81 || st == 0x83;
            }
        }
        CHECK(sim_has_entrance);
    }
}
