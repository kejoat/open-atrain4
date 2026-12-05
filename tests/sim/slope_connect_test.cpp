// Remake extra P3, auto-connect (transport.md 3.8.3a): a slope whose end meets a piece of the tool's own kind without a
// side toward the slope opens that piece first, exactly as the one-step drag and the remove click of a player would.
// Synthetic tables (build_test_util.hpp); the road junction 0x8E routes like the original's (every axis side, a
// junction for the PB choices), which the shared fixture leaves simpler. Piece ids follow the fixture's road sets
// (0x90 = {5, 7}, 0x92 = {1, 3}), not the game's.
#include <catch2/catch_test_macros.hpp>
#include <functional>

#include "build_test_util.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/transport/construction.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::BuildWorld;

namespace {

constexpr Cell kB{.x = 40, .y = 40};  // the low end B of every slope below (map cell at level 3)
constexpr int kD = 1;                 // variant 1 rises in direction 1

void realistic_road_junction(BuildWorld& w) {
    for (int d = 1; d < 8; d += 2) {
        w.net.tables.set_u8(0x3688 + 8 * 0x8E + static_cast<std::uint32_t>(d), static_cast<std::uint8_t>(0x20 | d));
    }
}

DragRequest drag(TrackTool tool, Cell c, int dir, int steps, bool remove = false, int view = 3) {
    return {.tool = tool,
            .remove = remove,
            .x = c.x,
            .ys = c.y - 2 * view,
            .view_level = view,
            .tunnel_level = view,
            .dir = dir,
            .steps = steps};
}

void must_drag(BuildWorld& w, const DragRequest& r) {
    REQUIRE(track_drag(w.net, w.state, r, false, true).ok());
}

// Variant 1 with its four cells B + d .. B + 4d at level 3: the cursor is the fourth cell.
SlopeRequest slope_at(const BuildWorld& w, bool road, bool connect) {
    const Cell cursor = w.step(kB, kD, 4);
    return {.road = road, .variant = 1, .x = cursor.x, .ys = cursor.y - 6, .view_level = 3, .connect = connect};
}

// A road line from the west of B (direction 3 into B), then on from B to the south-east (direction 5): B is the
// corner {5, 7} with no side toward the slope (direction 1).
void road_corner(BuildWorld& w) {
    must_drag(w, drag(TrackTool::road, w.step(kB, 7, 3), 3, 3));
    must_drag(w, drag(TrackTool::road, kB, 5, 2));
}

// A road line crossing B at right angles to the slope ({3, 7} through B).
void road_across(BuildWorld& w) {
    must_drag(w, drag(TrackTool::road, w.step(kB, 7, 2), 3, 4));
}

// Rail from the north (direction 4 into B), then a curve on to direction 5: B = {0, 5}.
void rail_curve(BuildWorld& w) {
    must_drag(w, drag(TrackTool::rail, w.step(kB, 0, 3), 4, 3));
    must_drag(w, drag(TrackTool::rail, kB, 5, 2));
}

// The top end A (past the fourth cell) holds a road corner {1, 3} at level 4 with its two neighbours.
void top_corner(BuildWorld& w) {
    const Cell a = w.step(kB, kD, 5);
    REQUIRE(w.net.map.set_track_sprite(a.x, a.y, 4, 0x92));
    const Cell n1 = w.step(a, 1);
    const Cell n3 = w.step(a, 3);
    REQUIRE(w.net.map.set_track_sprite(n1.x, n1.y, 4, 0x8C));
    REQUIRE(w.net.map.set_track_sprite(n3.x, n3.y, 4, 0x8D));
}

bool slope_built(const BuildWorld& w, bool road) {
    for (int i = 1; i <= 4; ++i) {
        const Cell c = w.step(kB, kD, i);
        if (w.piece(c.x, c.y) != (road ? 0x74 : 0x70)) {
            return false;
        }
    }
    return true;
}

// Runs `setup` in two worlds: the click with auto-connect in one, the player's workaround in the original (a one-step
// drag from the end toward the slope, a remove click on the cell it laid, then the plain slope) in the other.
void same_as_workaround(bool road, const std::function<void(BuildWorld&)>& setup, bool top) {
    const TrackTool tool = road ? TrackTool::road : TrackTool::rail;
    BuildWorld auto_w;
    BuildWorld hand_w;
    for (BuildWorld* w : {&auto_w, &hand_w}) {
        realistic_road_junction(*w);
        setup(*w);
    }
    const SlopeResult r = slope_tool(auto_w.net, auto_w.state, slope_at(auto_w, road, true), false, true);
    REQUIRE(r.ok());
    CHECK(r.connected == (top ? 2 : 1));
    const int view = top ? 4 : 3;
    const Cell end = top ? hand_w.step(kB, kD, 5) : kB;
    const int side = top ? (kD + 4) & 7 : kD;
    must_drag(hand_w, drag(tool, end, side, 1, false, view));
    must_drag(hand_w, drag(tool, hand_w.step(end, side), -1, 0, true, view));
    const SlopeResult plain = slope_tool(hand_w.net, hand_w.state, slope_at(hand_w, road, false), false, true);
    REQUIRE(plain.ok());
    CHECK(auto_w.snapshot() == hand_w.snapshot());  // map, records and money, byte for byte
    CHECK(r.booked == plain.booked + r.connect_cost);
    CHECK(auto_w.net.drag_cells == hand_w.net.drag_cells);
    CHECK(auto_w.net.tool_variant == hand_w.net.tool_variant);
}

}  // namespace

TEST_CASE("auto-connect off: the original's refusal (0x14, 0x48 + class) and nothing changes",
          "[transport][build][p3]") {
    for (const bool road : {true, false}) {
        BuildWorld w;
        realistic_road_junction(w);
        road ? road_corner(w) : rail_curve(w);
        const auto before = w.snapshot();
        const SlopeResult r = slope_tool(w.net, w.state, slope_at(w, road, false), false, true);
        CHECK(r.refusal == Message{.a = 0x14, .b = static_cast<std::uint8_t>(0x48 + (road ? 1 : 0))});
        CHECK(w.snapshot() == before);
    }
}

TEST_CASE("auto-connect: a road corner at the low end becomes a junction with its PB record",
          "[transport][build][p3]") {
    BuildWorld w;
    realistic_road_junction(w);
    road_corner(w);
    CHECK(static_cast<int>(w.piece(kB.x, kB.y)) == 0x90);
    const std::int32_t cash = w.state.cash;
    const SlopeResult r = slope_tool(w.net, w.state, slope_at(w, true, true), false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 3);
    CHECK(r.connected == 1);
    CHECK(r.connect_cost > 0);
    CHECK(r.booked == 10'000 + r.connect_cost);
    CHECK(w.state.cash == cash - r.booked);
    CHECK(w.piece(kB.x, kB.y) == 0x8E);
    CHECK(w.net.pb[0] == kB.x);
    CHECK(w.net.pb[1] == kB.y);
    CHECK(slope_built(w, true));
}

TEST_CASE("auto-connect equals the player's drag + remove click + slope in the original", "[transport][build][p3]") {
    same_as_workaround(true, road_corner, false);
    same_as_workaround(true, road_across, false);
    same_as_workaround(false, rail_curve, false);
    same_as_workaround(true, top_corner, true);
}

TEST_CASE("auto-connect: a road crossing B at right angles becomes a T junction", "[transport][build][p3]") {
    BuildWorld w;
    realistic_road_junction(w);
    road_across(w);
    const SlopeResult r = slope_tool(w.net, w.state, slope_at(w, true, true), false, true);
    REQUIRE(r.ok());
    CHECK(w.piece(kB.x, kB.y) == 0x8E);
    CHECK(slope_built(w, true));
}

TEST_CASE("auto-connect: a rail curve at the low end becomes a switch with its AP record", "[transport][build][p3]") {
    BuildWorld w;
    rail_curve(w);
    const std::uint8_t curve = w.piece(kB.x, kB.y);
    REQUIRE(curve >= 0x48);
    REQUIRE(curve <= 0x4F);
    const SlopeResult r = slope_tool(w.net, w.state, slope_at(w, false, true), false, true);
    REQUIRE(r.ok());
    const std::uint8_t sw = w.piece(kB.x, kB.y);
    CHECK(sw >= 0x50);
    CHECK(sw <= 0x5F);
    CHECK(w.net.ap[0] == kB.x);
    CHECK(slope_built(w, false));
}

TEST_CASE("auto-connect: the top end at level L + 1 is opened too", "[transport][build][p3]") {
    BuildWorld w;
    realistic_road_junction(w);
    top_corner(w);
    const Cell a = w.step(kB, kD, 5);
    const SlopeResult r = slope_tool(w.net, w.state, slope_at(w, true, true), false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 3);
    CHECK(r.connected == 2);
    CHECK(w.piece(a.x, a.y, 4) == 0x8E);
    CHECK(slope_built(w, true));
}

TEST_CASE("auto-connect: when the original builds, only the other end at the same level is added",
          "[transport][build][p3]") {
    BuildWorld w;
    realistic_road_junction(w);
    must_drag(w, drag(TrackTool::road, w.step(kB, 5, 3), 1, 3));  // a road ending at B along the slope
    top_corner(w);
    BuildWorld plain;
    realistic_road_junction(plain);
    must_drag(plain, drag(TrackTool::road, plain.step(kB, 5, 3), 1, 3));
    top_corner(plain);
    const SlopeResult r = slope_tool(w.net, w.state, slope_at(w, true, true), false, true);
    const SlopeResult v = slope_tool(plain.net, plain.state, slope_at(plain, true, false), false, true);
    REQUIRE(r.ok());
    REQUIRE(v.ok());
    CHECK(r.level == v.level);
    CHECK(r.connected == 2);
    CHECK(w.piece(kB.x, kB.y) == plain.piece(kB.x, kB.y));  // B already routed: untouched
}

TEST_CASE("auto-connect is a no-op where nothing blocks (vanilla identity)", "[transport][build][p3]") {
    BuildWorld on;
    BuildWorld off;
    for (BuildWorld* w : {&on, &off}) {
        must_drag(*w, drag(TrackTool::rail, w->step(kB, 5, 3), 1, 3));
    }
    const SlopeResult a = slope_tool(on.net, on.state, slope_at(on, false, true), false, true);
    const SlopeResult b = slope_tool(off.net, off.state, slope_at(off, false, false), false, true);
    REQUIRE(a.ok());
    CHECK(a.connected == 0);
    CHECK(a.booked == b.booked);
    CHECK(on.snapshot() == off.snapshot());
    // Removing goes the original's way with the option on, too.
    SlopeRequest rm = slope_at(on, false, true);
    rm.remove = true;
    SlopeRequest rm_off = slope_at(off, false, false);
    rm_off.remove = true;
    REQUIRE(slope_tool(on.net, on.state, rm, false, true).ok());
    REQUIRE(slope_tool(off.net, off.state, rm_off, false, true).ok());
    CHECK(on.snapshot() == off.snapshot());
}

TEST_CASE("auto-connect keeps the refusals that are not about an end piece", "[transport][build][p3]") {
    SECTION("a dead-end diagonal rail cannot reach an axis slope: no switch joins them") {
        BuildWorld w;
        must_drag(w, drag(TrackTool::rail, w.step(kB, 0, 3), 4, 3));  // ends at B with only side 0 linked
        const auto before = w.snapshot();
        CHECK(slope_tool(w.net, w.state, slope_at(w, false, true), false, true).refusal ==
              Message{.a = 0x14, .b = 0x48});
        CHECK(w.snapshot() == before);
    }
    SECTION("a level crossing, a piece of the other tool or nothing at all") {
        BuildWorld w;
        REQUIRE(w.net.map.set_track_sprite(kB.x, kB.y, 3, 0x85));
        CHECK(slope_tool(w.net, w.state, slope_at(w, true, true), false, true).refusal ==
              Message{.a = 0x14, .b = 0x49});
        REQUIRE(w.net.map.set_track_sprite(kB.x, kB.y, 3, 0x41));
        CHECK(slope_tool(w.net, w.state, slope_at(w, true, true), false, true).refusal ==
              Message{.a = 0x14, .b = 0x49});
        REQUIRE(w.net.map.set_track_sprite(kB.x, kB.y, 3, kNoSprite));
        CHECK(slope_tool(w.net, w.state, slope_at(w, true, true), false, true).refusal ==
              Message{.a = 0x14, .b = 0x49});
    }
    SECTION("a slope cell that is not free: its own refusal, nothing opened") {
        BuildWorld w;
        realistic_road_junction(w);
        road_corner(w);
        const Cell third = w.step(kB, kD, 3);
        REQUIRE(w.net.map.set_cell_sprite(third.x, third.y, 3, 0x96));  // a tower: not buildable
        const auto before = w.snapshot();
        CHECK(slope_tool(w.net, w.state, slope_at(w, true, true), false, true).refusal ==
              Message{.a = 0x14, .b = 0x7C});
        CHECK(w.snapshot() == before);
    }
    SECTION("not enough money for the end and the slope: nothing changes") {
        BuildWorld w;
        realistic_road_junction(w);
        road_corner(w);
        w.state.cash = 100;
        const auto before = w.snapshot();
        const SlopeResult r = slope_tool(w.net, w.state, slope_at(w, true, true), false, true);
        CHECK(r.refused_cash);
        CHECK(w.snapshot() == before);
    }
}

TEST_CASE("track_slope command: connect field, the opened ends in the result's index", "[transport][build][p3]") {
    BuildWorld w;
    realistic_road_junction(w);
    road_corner(w);
    const SlopeRequest s = slope_at(w, true, true);
    const cmd::TrackSlope c{.road = 1, .variant = 1, .x = s.x, .ys = s.ys, .view_level = 3, .connect = 1};
    const cmd::Target t{.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c};
    const cmd::Result check = cmd::validate(c, t);
    REQUIRE(check.ok());
    CHECK(check.index == 1);
    CHECK(static_cast<int>(w.piece(kB.x, kB.y)) == 0x90);  // validate changes nothing
    const cmd::Result done = cmd::apply(c, t);
    CHECK(done == check);
    CHECK(w.piece(kB.x, kB.y) == 0x8E);
    cmd::TrackSlope bad = c;
    bad.connect = 2;
    CHECK(cmd::apply(bad, t).reason == cmd::Reason::invalid_argument);
}
