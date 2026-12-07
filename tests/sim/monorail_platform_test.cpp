// S-Bahn (monorail) starts on any platform (issue #199, tweak.monorail_any_platform, transport.md 3.8.2, 3.8.4a): the
// original's platform-5 rule in Classic and with the switch off, the start on tracks 0..3 with the switch on, the drag
// across a station, the station rebuild keeping the S-Bahn track, a monorail that runs and earns on such a platform,
// and set_rule mid-game. Synthetic build fixture, no game data.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "build_test_util.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::BuildWorld;

namespace {

constexpr int kLevel = 5;  // the elevated station's level (S-Bahn needs level >= 4 and free air)
constexpr int kType = 4;   // orientation 0: tracks c = 1, rows along a = 3, station track 0x82 / 0x83
constexpr std::uint8_t kMonoStraight = 0x63;  // S-Bahn straight along 3 / 7
constexpr unsigned kMonorailModel = 31;
const Cell kCursor{60, 60};

// Row r (0..7) cell j (0..4) of the station at kCursor: anchor = cursor + 2a, row = anchor + r c, cell j along a.
Cell row_cell(const BuildWorld& w, int r, int j) {
    const Cell row = w.step(w.step(kCursor, 3, 2), 1, r);
    return j < 2 ? w.step(row, 7, 2 - j) : w.step(row, 3, j - 2);
}

// An elevated type-4 station on level 5 over straight rail, expanded `expands` times (2 = stage 4, five tracks).
void build_station(BuildWorld& w, int expands = 2) {
    w.state.cash = 100'000'000;
    Cell rail = w.step(kCursor, 1);
    for (int i = 0; i < 5; ++i) {
        REQUIRE(w.net.map.set_track_sprite(rail.x, rail.y, kLevel, 0x43));
        rail = w.step(rail, 3);
    }
    const StationRequest build{.bus = false,
                               .type = kType,
                               .remove = false,
                               .x = kCursor.x,
                               .ys = kCursor.y - 2 * kLevel,
                               .view_level = kLevel};
    const StationResult r = station_tool(w.net, w.state, build, false, true);
    REQUIRE(r.ok());
    REQUIRE(r.level == kLevel);
    for (int e = 0; e < expands; ++e) {
        REQUIRE(apply_station_stage(w.net, w.state, 0, true, kLevel).ok());
    }
}

void set_mode(BuildWorld& w, bool modern, bool tweak) {
    w.net.rules.modern_construction = modern;
    w.net.rules.tweak.monorail_any_platform = tweak;
    w.rules = w.net.rules;
}

// A monorail drag from `c` (level 5 on screen) in direction d over `steps` steps.
DragRequest mono_drag(Cell c, int d, int steps) {
    return {.tool = TrackTool::monorail,
            .remove = false,
            .x = c.x,
            .ys = c.y - 2 * kLevel,
            .view_level = kLevel,
            .tunnel_level = 0,
            .dir = d,
            .steps = steps};
}

// Track row r of a station (1, 2, 4, 5, 7) and its track index 0..4 = platform 1..5.
constexpr std::array<int, 5> kTrackRows{1, 2, 4, 5, 7};

}  // namespace

TEST_CASE("S-Bahn any platform: the switch counts only in a Modern run", "[transport][monorail]") {
    RuleOptions r;
    CHECK_FALSE(monorail_any_platform_on(r));
    r.tweak.monorail_any_platform = true;
    CHECK_FALSE(monorail_any_platform_on(r));  // Classic never
    CHECK_FALSE(r.vanilla());
    r.modern_construction = true;
    CHECK(monorail_any_platform_on(r));
}

TEST_CASE("S-Bahn any platform: start on platforms 1..5 - Classic and switch off refuse 1..4, switch on accepts",
          "[transport][monorail]") {
    struct Mode {
        bool modern;
        bool tweak;
    };
    for (const Mode m : {Mode{false, false}, Mode{false, true}, Mode{true, false}, Mode{true, true}}) {
        const bool on = m.modern && m.tweak;
        for (std::size_t t = 0; t < kTrackRows.size(); ++t) {
            const int row = kTrackRows[t];
            CAPTURE(m.modern, m.tweak, row);
            BuildWorld w;
            build_station(w);
            set_mode(w, m.modern, m.tweak);
            // From the row's first cell along the row, 2 cells past its end.
            const DragRequest req = mono_drag(row_cell(w, row, 0), 3, 6);
            const auto before = w.snapshot();
            const DragResult r = track_drag(w.net, w.state, req, false, true);
            if (row != 7 && !on) {
                CHECK(r.refusal == Message{.a = 0x17, .b = 0x61});  // "Die S-Bahn ist unbedingt an Bahnsteig 5 ..."
                CHECK(w.snapshot() == before);
                CHECK_FALSE(w.net.monorail_station_track_used);
                continue;
            }
            REQUIRE(r.ok());
            CHECK(r.level == kLevel);
            CHECK(r.booked > 0);
            for (int j = 0; j < 5; ++j) {
                CAPTURE(j);
                const Cell c = row_cell(w, row, j);
                CHECK(w.piece(c.x, c.y, kLevel) == kMonoStraight);  // the entrance 0x83 too
            }
            const Cell past = w.step(row_cell(w, row, 4), 3, 2);
            CHECK(w.piece(past.x, past.y, kLevel) == kMonoStraight);
            // The station's other tracks stay rail.
            for (const int other : kTrackRows) {
                if (other != row) {
                    const Cell c = row_cell(w, other, 2);
                    CHECK(w.net.tables.track_kind(w.piece(c.x, c.y, kLevel)) == kKindStation2);
                }
            }
            CHECK(w.net.monorail_station_track_used == (row != 7));
        }
    }
}

TEST_CASE("S-Bahn any platform: a drag across the station leaves tracks 1..4 alone", "[transport][monorail]") {
    BuildWorld w;
    build_station(w);
    set_mode(w, true, true);
    // From the middle of row 7 (platform 5) towards the building row (direction 5 = -c): across every row.
    const DragResult r = track_drag(w.net, w.state, mono_drag(row_cell(w, 7, 2), 5, 6), false, true);
    REQUIRE(r.ok());
    const Cell fifth = row_cell(w, 7, 2);
    CHECK(w.piece(fifth.x, fifth.y, kLevel) == kMonoStraight);  // as the original: the fifth track in any direction
    for (const int row : {1, 2, 4, 5}) {
        CAPTURE(row);
        const Cell c = row_cell(w, row, 2);
        CHECK(w.net.tables.track_kind(w.piece(c.x, c.y, kLevel)) == kKindStation2);
    }
    CHECK_FALSE(w.net.monorail_station_track_used);
}

TEST_CASE("S-Bahn any platform: REDUCE and removal keep the S-Bahn track; EXPAND onto an S-Bahn line",
          "[transport][monorail]") {
    SECTION("platform 2 survives a REDUCE and the station's removal (Modern)") {
        BuildWorld w;
        build_station(w);
        set_mode(w, true, true);
        REQUIRE(track_drag(w.net, w.state, mono_drag(row_cell(w, 2, 0), 3, 4), false, true).ok());
        set_mode(w, true, false);  // the switch off later: the line stays through the rebuild
        REQUIRE(apply_station_stage(w.net, w.state, 0, false, kLevel).ok());  // stage 4 -> rows 0..4
        for (int j = 0; j < 5; ++j) {
            const Cell c = row_cell(w, 2, j);
            CHECK(w.piece(c.x, c.y, kLevel) == kMonoStraight);
        }
        const Cell other = row_cell(w, 1, 2);
        CHECK(w.net.tables.track_kind(w.piece(other.x, other.y, kLevel)) == kKindStation2);
        StationRequest rm{.bus = false,
                          .type = kType,
                          .remove = true,
                          .x = kCursor.x,
                          .ys = kCursor.y - 2 * kLevel,
                          .view_level = kLevel};
        REQUIRE(station_tool(w.net, w.state, rm, false, true).ok());
        CHECK(w.piece(other.x, other.y, kLevel) == 0x43);  // rail track becomes plain rail (quirk 24)
        const Cell mono = row_cell(w, 2, 2);
        CHECK(w.piece(mono.x, mono.y, kLevel) == kMonoStraight);
    }
    SECTION("platform 5 on a REDUCE: plain rail in Classic (the original, #203), kept in Modern") {
        for (const bool modern : {false, true}) {
            CAPTURE(modern);
            BuildWorld w;
            build_station(w);
            set_mode(w, modern, false);
            REQUIRE(track_drag(w.net, w.state, mono_drag(row_cell(w, 7, 0), 3, 4), false, true).ok());
            REQUIRE(apply_station_stage(w.net, w.state, 0, false, kLevel).ok());
            const Cell c = row_cell(w, 7, 2);
            CHECK(w.piece(c.x, c.y, kLevel) == (modern ? kMonoStraight : 0x43));
        }
    }
    SECTION("EXPAND onto S-Bahn track in row 5: refused in Classic, accepted in Modern (#203)") {
        for (const bool modern : {false, true}) {
            CAPTURE(modern);
            BuildWorld w;
            build_station(w, 1);
            set_mode(w, modern, false);
            for (int j = 0; j < 5; ++j) {
                const Cell c = row_cell(w, 5, j);
                REQUIRE(w.net.map.set_track_sprite(c.x, c.y, kLevel, kMonoStraight));
            }
            const ActionResult r = apply_station_stage(w.net, w.state, 0, true, kLevel);
            CHECK(r.ok() == modern);
            const Cell c = row_cell(w, 5, 2);
            CHECK(w.piece(c.x, c.y, kLevel) == kMonoStraight);
        }
    }
}

// --- #203: the original turns a station's S-Bahn track into plain rail when the station goes and refuses a station on
// S-Bahn track (verified: oracle, Unicorn on the original's 3c1f routines); Modern keeps the line and allows it ---

TEST_CASE("S-Bahn and station removal: Classic leaves plain rail, Modern keeps the S-Bahn track (#203)",
          "[transport][monorail]") {
    for (const bool modern : {false, true}) {
        CAPTURE(modern);
        BuildWorld w;
        build_station(w);
        set_mode(w, modern, false);
        // The line along platform 5 and two cells past the station's end, as the oracle run.
        REQUIRE(track_drag(w.net, w.state, mono_drag(row_cell(w, 7, 0), 3, 6), false, true).ok());
        const Cell past = w.step(row_cell(w, 7, 4), 3, 1);
        REQUIRE(w.piece(past.x, past.y, kLevel) == kMonoStraight);
        const StationRequest rm{.bus = false,
                                .type = kType,
                                .remove = true,
                                .x = kCursor.x,
                                .ys = kCursor.y - 2 * kLevel,
                                .view_level = kLevel};
        REQUIRE(station_tool(w.net, w.state, rm, false, true).ok());
        CHECK_FALSE(w.net.stations.active(0));
        for (int j = 0; j < 5; ++j) {
            CAPTURE(j);
            const Cell s = row_cell(w, 7, j);
            CHECK(w.piece(s.x, s.y, kLevel) == (modern ? kMonoStraight : 0x43));
            const Cell r1 = row_cell(w, 1, j);
            CHECK(w.piece(r1.x, r1.y, kLevel) == 0x43);  // rail track: plain rail in both (quirk 24)
        }
        CHECK(w.piece(past.x, past.y, kLevel) == kMonoStraight);
        CHECK_FALSE(w.net.monorail_station_track_used);
    }
}

TEST_CASE("S-Bahn and station building: Classic refuses -4, Modern builds onto a straight S-Bahn line (#203)",
          "[transport][monorail]") {
    for (const bool modern : {false, true}) {
        CAPTURE(modern);
        BuildWorld w;
        set_mode(w, modern, false);
        w.state.cash = 100'000'000;
        Cell t = w.step(kCursor, 1);
        for (int i = 0; i < 5; ++i) {
            REQUIRE(w.net.map.set_track_sprite(t.x, t.y, kLevel, kMonoStraight));
            t = w.step(t, 3);
        }
        const StationRequest build{.bus = false,
                                   .type = kType,
                                   .remove = false,
                                   .x = kCursor.x,
                                   .ys = kCursor.y - 2 * kLevel,
                                   .view_level = kLevel};
        const auto before = w.snapshot();
        const StationResult r = station_tool(w.net, w.state, build, false, true);
        if (!modern) {
            CHECK(r.code == -4);  // the original (oracle): no station on S-Bahn track
            CHECK(w.snapshot() == before);
            continue;
        }
        REQUIRE(r.ok());
        CHECK(r.on_monorail);
        CHECK(w.net.stations.active(0));
        CHECK(w.net.stations.byte(0, kStationTrack) == 0x01);
        for (int j = 0; j < 5; ++j) {
            const Cell c = row_cell(w, 1, j);
            CHECK(w.piece(c.x, c.y, kLevel) == kMonoStraight);  // platform 1 is S-Bahn track
        }
        CHECK(w.sprite(kCursor.x, kCursor.y, kLevel) != kNoSprite);  // the building row stands
        CHECK(w.net.monorail_station_track_used);                    // remake-only save
        // It expands like any station, the S-Bahn row stays.
        REQUIRE(apply_station_stage(w.net, w.state, 0, true, kLevel).ok());
        REQUIRE(apply_station_stage(w.net, w.state, 0, true, kLevel).ok());
        const Cell mid = row_cell(w, 1, 2);
        CHECK(w.piece(mid.x, mid.y, kLevel) == kMonoStraight);
        const Cell r2 = row_cell(w, 2, 2);
        CHECK(w.net.tables.track_kind(w.piece(r2.x, r2.y, kLevel)) == kKindStation2);
        // Half rail, half S-Bahn is no straight track row: -5.
        BuildWorld m;
        set_mode(m, true, false);
        Cell u = m.step(kCursor, 1);
        for (int i = 0; i < 5; ++i) {
            REQUIRE(m.net.map.set_track_sprite(u.x, u.y, kLevel, i < 2 ? kMonoStraight : 0x43));
            u = m.step(u, 3);
        }
        CHECK(station_tool(m.net, m.state, build, false, false).code == -5);
    }
}

TEST_CASE("S-Bahn any platform: a monorail on platform 2 stops at the station and earns", "[transport][monorail]") {
    BuildWorld w;
    build_station(w);
    set_mode(w, true, true);
    REQUIRE(track_drag(w.net, w.state, mono_drag(row_cell(w, 2, 0), 3, 6), false, true).ok());
    // Monorail route entries for the straight along 3 / 7 and the model's data.
    w.net.tables.set_u8(0x36D8 + 8 * kMonoStraight + 3, 3);
    w.net.tables.set_u8(0x36D8 + 8 * kMonoStraight + 7, 7);
    w.net.tables.set_u16(0x00EA + 2 * kMonorailModel, 8000);
    w.net.tables.set_u16(0x0158 + 2 * kMonorailModel, 600);
    w.net.tables.set_u8(0x01C6 + kMonorailModel, 200);
    w.net.tables.set_u8(0x00B2 + 0, 1);
    // One car past the row's end heading back into the station (direction 7), loaded, from far away.
    const Cell start = w.step(row_cell(w, 2, 4), 3, 2);
    Vehicle& v = w.net.vehicles[0];
    v = Vehicle{};
    v.flags = kFlagOnMap;
    v.model = static_cast<std::uint8_t>(kMonorailModel);
    v.cars_n = 1;
    v.state = 2;
    v.load = 40;
    v.cars[0] = {.x = static_cast<std::uint8_t>(start.x), .y = static_cast<std::uint8_t>(start.y), .level = kLevel};
    v.dirs.fill(std::uint8_t{7});
    v.last_x = 10;
    v.last_y = 10;
    const std::int32_t income = w.state.income[0][0][0];
    for (int i = 0; i < 8 && w.net.counters.arrivals == 0; ++i) {
        vehicle_step(w.net, w.state, 0);
    }
    REQUIRE(w.net.counters.arrivals == 1);
    const Cell centre = row_cell(w, 2, 2);
    CHECK(v.cars[0].x == centre.x);
    CHECK(v.cars[0].y == centre.y);
    CHECK(v.station == 0);
    CHECK(v.load == 0);
    CHECK(w.state.income[0][0][0] > income);  // trains category: the fare of the 40 passengers
}

TEST_CASE("S-Bahn any platform: set_rule switches it mid-game, deterministically", "[transport][monorail]") {
    const auto run = [](std::vector<std::uint8_t>& out) {
        BuildWorld w;
        build_station(w);
        w.net.rules.modern_construction = true;
        w.rules = w.net.rules;
        const cmd::Target t{.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c, .edit_rules = &w.rules};
        const Cell s = row_cell(w, 1, 0);
        const cmd::TrackDrag drag{.tool = static_cast<std::int32_t>(TrackTool::monorail),
                                  .x = s.x,
                                  .ys = s.y - 2 * kLevel,
                                  .view_level = kLevel,
                                  .dir = 3,
                                  .steps = 6};
        const cmd::Result refused = cmd::apply(drag, t);
        CHECK(refused.message_a == 0x17);
        CHECK(refused.message_b == 0x61);
        REQUIRE(cmd::apply(cmd::make_set_rule("tweak.monorail_any_platform", 1), t).ok());
        CHECK(w.net.rules.tweak.monorail_any_platform);
        REQUIRE(cmd::apply(drag, t).ok());
        CHECK(w.piece(s.x, s.y, kLevel) == kMonoStraight);
        CHECK(w.net.monorail_station_track_used);
        REQUIRE(cmd::apply(cmd::make_set_rule("tweak.monorail_any_platform", 0), t).ok());
        const Cell s2 = row_cell(w, 2, 0);
        CHECK(
            cmd::apply(
                cmd::TrackDrag{
                    .tool = drag.tool, .x = s2.x, .ys = s2.y - 2 * kLevel, .view_level = kLevel, .dir = 3, .steps = 6},
                t)
                .message_b == 0x61);
        out = w.snapshot();
    };
    std::vector<std::uint8_t> a;
    std::vector<std::uint8_t> b;
    run(a);
    run(b);
    CHECK(a == b);
}
