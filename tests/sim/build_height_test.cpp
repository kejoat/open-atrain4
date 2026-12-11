// Remake, Modern only (#400, transport.md 3.8.2 "Build at a chosen height"): the rail and road drag at a level the
// player chose. The drag starts there when the press finds no track of the tool's kinds; everything after the start
// (pieces, supports, crossings, price, booking) is the original's elevated drag. Synthetic build fixture.
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "build_test_util.hpp"
#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/transport/construction.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::BuildWorld;

namespace {

// Rail / road drag with the cursor on the screen cell under which map cell `c` lies at `level`, the view above ground.
DragRequest at_height(TrackTool tool, Cell c, int level, int height, int dir, int steps) {
    return {.tool = tool,
            .remove = false,
            .x = c.x,
            .ys = c.y - 2 * level,
            .view_level = 15,
            .tunnel_level = 0,
            .dir = dir,
            .steps = steps,
            .height = height};
}

void modern(BuildWorld& w) {
    w.net.rules.modern_construction = true;
}

// Every piece of the line at `level`, the support piece under it at ground level 3 and the foundation 0x0F in the soil.
void check_line(const BuildWorld& w, Cell from, int dir, int steps, int level, std::uint8_t piece,
                std::uint8_t support) {
    Cell c = from;
    for (int k = 0; k <= steps; ++k) {
        INFO("cell " << k << " at (" << c.x << ", " << c.y << ")");
        CHECK(w.piece(c.x, c.y, level) == piece);
        for (int l = 3; l < level; ++l) {
            CHECK(w.piece(c.x, c.y, l) == support);
        }
        CHECK(w.piece(c.x, c.y, 2) == 0x0F);
        c = w.step(c, dir);
    }
}

}  // namespace

TEST_CASE("build height (#400): rail at every level L01..L08 with supports, the original's elevated price",
          "[transport][build][i400]") {
    for (int level = kFirstBuildHeight; level <= kLastBuildHeight; ++level) {
        BuildWorld w;
        modern(w);
        const Cell start{.x = 40, .y = 40};
        const DragResult r =
            track_drag(w.net, w.state, at_height(TrackTool::rail, start, level, level, 5, 4), false, true);
        INFO("level " << level);
        REQUIRE(r.ok());
        CHECK(r.level == level);
        CHECK(r.built == 5);
        CHECK(r.price.cost == 1'000 * (level - 3));  // 4 steps x 250, x (L - 3) above ground (3.8.2 price)
        CHECK(r.price.land == 10 * (level - 3));     // 5 cells x 2 (cell_free), x (L - 3) like the cost
        CHECK(r.booked == r.price.shown());
        check_line(w, start, 5, 4, level, 0x41, 0x3F);
        CHECK(w.sprite(start.x, start.y) == 0);  // the ground under the pillars stays as it was
    }
}

TEST_CASE("build height (#400): road at a height, and the same drag in Classic is the original's ground road",
          "[transport][build][i400]") {
    BuildWorld w;
    modern(w);
    const Cell start{.x = 40, .y = 40};
    REQUIRE(track_drag(w.net, w.state, at_height(TrackTool::road, start, 6, 6, 5, 3), false, true).ok());
    check_line(w, start, 5, 3, 6, 0x8C, 0x3E);

    BuildWorld classic;  // modern_construction off: the height is ignored, the start search finds the ground
    const DragResult r =
        track_drag(classic.net, classic.state, at_height(TrackTool::road, start, 3, 6, 5, 3), false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 3);
    CHECK(classic.piece(start.x, start.y, 3) == 0x8C);
    CHECK(classic.piece(start.x, start.y, 6) == 0xFF);
}

TEST_CASE("build height (#400): ignored for removal, other tools, a hidden level and out-of-range values",
          "[transport][build][i400]") {
    RuleOptions rules;
    rules.modern_construction = true;
    DragRequest req{.tool = TrackTool::rail, .view_level = 15, .height = 5};
    CHECK(chosen_build_height(rules, req) == 5);
    req.view_level = 4;  // the cut view does not show level 5
    CHECK(chosen_build_height(rules, req) == -1);
    req.view_level = 15;
    req.remove = true;
    CHECK(chosen_build_height(rules, req) == -1);
    req.remove = false;
    for (const TrackTool t : {TrackTool::bridge_rail, TrackTool::bridge_road}) {
        req.tool = t;
        CHECK(chosen_build_height(rules, req) == 5);
    }
    for (const TrackTool t : {TrackTool::tunnel_rail, TrackTool::tunnel_road, TrackTool::monorail}) {
        req.tool = t;
        CHECK(chosen_build_height(rules, req) == -1);
    }
    req.tool = TrackTool::road;
    for (const int h : {-1, 0, 3, 12}) {
        req.height = h;
        CHECK(chosen_build_height(rules, req) == -1);
    }
    rules.modern_construction = false;
    req.height = 5;
    CHECK(chosen_build_height(rules, req) == -1);
}

TEST_CASE("build height (#400): a press on track snaps to that track's level, as in the original",
          "[transport][build][i400]") {
    BuildWorld w;
    modern(w);
    const Cell start{.x = 40, .y = 40};
    // Elevated rail at level 7 seeded at the start cell: the chosen level 5 gives way to it.
    REQUIRE(w.net.map.set_track_sprite(start.x, start.y, 7, 0x41));
    const DragResult r = track_drag(w.net, w.state, at_height(TrackTool::rail, start, 7, 5, 5, 2), false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 7);
    check_line(w, start, 5, 2, 7, 0x41, 0x3F);
    // Ground rail under the cursor: the drag continues it on the ground.
    BuildWorld g;
    modern(g);
    g.lay(start, 5, 2, 0x41);
    const DragResult on_ground =
        track_drag(g.net, g.state, at_height(TrackTool::rail, w.step(start, 5, 1), 3, 6, 5, 3), false, true);
    REQUIRE(on_ground.ok());
    CHECK(on_ground.level == 3);
    CHECK(g.piece(start.x, start.y, 6) == 0xFF);
}

TEST_CASE("build height (#400): an elevated station's track is a start like elevated rail",
          "[transport][build][i400]") {
    BuildWorld w;
    modern(w);
    const Cell start{.x = 40, .y = 40};
    REQUIRE(w.net.map.set_track_sprite(start.x, start.y, 5, 0x80));  // a station track piece (kind 10) at level 5
    const DragResult r = track_drag(w.net, w.state, at_height(TrackTool::rail, start, 5, 8, 5, 3), false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 5);
    Cell c = w.step(start, 5);
    for (int k = 1; k <= 3; ++k) {
        CHECK(w.piece(c.x, c.y, 5) == 0x41);
        c = w.step(c, 5);
    }
}

TEST_CASE("build height (#400): refusals - inside a hill, another tool's piece, low ground, the map edge",
          "[transport][build][i400]") {
    BuildWorld w;
    modern(w);
    // A hill of ground level 6 around (60, 60): level 5 lies inside the terrain.
    for (int y = 57; y <= 63; ++y) {
        for (int x = 57; x <= 63; ++x) {
            w.net.map.mh[MapLayers::index(x, y)] = 24;
        }
    }
    w.net.map.recount();
    const Cell hill{.x = 60, .y = 60};
    DragResult r = track_drag(w.net, w.state, at_height(TrackTool::rail, hill, 5, 5, 5, 2), false, true);
    CHECK(r.refusal.a == 0x14);
    CHECK(r.refusal.b == 0x39);
    // A road at the chosen level under the rail tool: the original's (0x14, 0x4F).
    const Cell road{.x = 40, .y = 40};
    REQUIRE(w.net.map.set_track_sprite(road.x, road.y, 5, 0x8C));
    r = track_drag(w.net, w.state, at_height(TrackTool::rail, road, 5, 5, 5, 2), false, true);
    CHECK(r.refusal.b == 0x4F);
    // Elevated rail over low ground is refused cell by cell (3.8.2b: use a bridge); nothing is built or booked.
    w.valley(70, 90, 70, 90);
    const std::int64_t cash = w.state.cash;
    r = track_drag(w.net, w.state, at_height(TrackTool::rail, {.x = 80, .y = 80}, 5, 5, 5, 3), false, true);
    REQUIRE(r.ok());
    CHECK(r.built == 0);
    CHECK(w.state.cash == cash);
    // A level whose map row lies past the edge.
    r = track_drag(w.net, w.state, at_height(TrackTool::rail, {.x = 40, .y = 126}, 0, 8, 5, 1), false, true);
    CHECK(r.refusal.b == 0x39);
}

TEST_CASE("build height (#400): a ramp joins the elevated end to the ground (3.8.3)", "[transport][build][i400]") {
    BuildWorld w;
    modern(w);
    const Cell end{.x = 40, .y = 40};
    REQUIRE(track_drag(w.net, w.state, at_height(TrackTool::rail, end, 4, 4, 5, 4), false, true).ok());
    // Variant 3 rises in direction 5 toward the line; its top end A is the line's first cell, so the cursor is A
    // stepped back four cells (454e:0b5b, n = 4). The four slope pieces lie at level 3.
    const Cell cursor = w.step(end, 1, 4);
    const SlopeResult s =
        slope_tool(w.net, w.state, {.road = false, .variant = 3, .x = cursor.x, .ys = cursor.y - 6, .view_level = 15},
                   false, true);
    REQUIRE(s.ok());
    CHECK(s.level == 3);
    Cell c = w.step(end, 1, 4);
    for (int k = 0; k < 4; ++k) {
        CHECK(w.net.tables.track_kind(w.piece(c.x, c.y, 3)) == 4);  // rail slope pieces
        c = w.step(c, 5);
    }
    CHECK(w.piece(end.x, end.y, 4) == 0x41);
    // A ground drag ending at the ramp's foot joins it like any line (the original's own rules).
    const Cell foot = w.step(end, 1, 5);
    REQUIRE(track_drag(w.net, w.state, at_height(TrackTool::rail, w.step(foot, 1, 3), 3, -1, 5, 3), false, true).ok());
    CHECK(w.piece(foot.x, foot.y, 3) == 0x41);
}

TEST_CASE("build height (#400): the command carries the height, records without it keep auto",
          "[transport][build][i400][cmd]") {
    namespace c = oa4::sim::cmd;
    const c::Command drag =
        c::TrackDrag{.tool = 0, .x = 40, .ys = 30, .view_level = 15, .dir = 5, .steps = 4, .height = 6};
    c::CommandRecord rec = c::to_record(drag);
    std::string error;
    const std::optional<c::Command> back = c::from_record(rec, error);
    REQUIRE(back);
    CHECK(std::get<c::TrackDrag>(*back).height == 6);
    std::erase_if(rec.fields, [](const auto& f) { return f.first == "height"; });  // a journal of an older build
    const std::optional<c::Command> old = c::from_record(rec, error);
    REQUIRE(old);
    CHECK(std::get<c::TrackDrag>(*old).height == -1);
}

TEST_CASE("build height (#400): a bridge from the shore at a chosen level, joined by elevated rail at that level",
          "[transport][build][i400]") {
    BuildWorld w;
    modern(w);
    w.state.cash = 1'000'000'000;
    w.valley(30, 90, 30, 90);  // low ground (water)
    // The shore: the first land cell from the middle of the water in direction 1. The original's bridge would need an
    // elevated line ending there first.
    Cell shore{.x = 50, .y = 50};
    while (w.net.map.ground_level(shore.x, shore.y) < 3) {
        shore = w.step(shore, 1);
    }
    DragRequest req = at_height(TrackTool::bridge_rail, shore, 5, -1, 5, 6);
    DragResult r = track_drag(w.net, w.state, req, false, false);
    CHECK(r.refusal.b == 0x4E);  // auto: no free air at a level >= 4 under the press (the original's refusal)
    req.height = 5;
    const std::int64_t cash = w.state.cash;
    r = track_drag(w.net, w.state, req, false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 5);
    // The land cell is skipped (bridge cells only over low ground), the water cells get bridge pieces with pillars
    // under two of three, all at the original's price for level 5.
    Cell c = shore;
    int bridged = 0;
    for (int k = 0; k <= 6; ++k) {
        const bool water = w.net.map.ground_level(c.x, c.y) < 3;
        CHECK(w.piece(c.x, c.y, 5) == (water ? 0x7D : kNoSprite));
        bridged += water ? 1 : 0;
        c = w.step(c, 5);
    }
    CHECK(r.built == bridged);
    CHECK(bridged >= 5);
    CHECK(r.price.cost == 6 * 12'500 * 2);  // 50 x 250 per step, x (L - 3)
    CHECK(w.state.cash == cash - r.booked);
    // Elevated rail at level 5 from inland up to the shore cell joins the first bridge piece.
    const Cell inland = w.step(shore, 1, 3);
    REQUIRE(track_drag(w.net, w.state, at_height(TrackTool::rail, inland, 5, 5, 5, 3), false, true).ok());
    CHECK(w.piece(shore.x, shore.y, 5) == 0x41);
    CHECK(w.piece(shore.x, shore.y, 4) == 0x3F);  // with its pillar on the land
    // Continuing the bridge later from its far end needs no level any more: the press finds the bridge piece.
    const Cell far = w.step(shore, 5, 6);
    r = track_drag(w.net, w.state, at_height(TrackTool::bridge_rail, far, 5, -1, 5, 2), false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 5);
}

TEST_CASE("build height (#400): a tunnel above the outside ground goes on as elevated rail from its mouth",
          "[transport][build][i400]") {
    BuildWorld w;
    modern(w);
    w.state.cash = 2'000'000'000;
    // A hill of ground level 7 (cells 45..55 both ways) in the flat level-3 land.
    for (int y = 45; y <= 55; ++y) {
        for (int x = 45; x <= 55; ++x) {
            w.net.map.mh[MapLayers::index(x, y)] = 28;
        }
    }
    w.net.map.recount();
    DragRequest t = at_height(TrackTool::tunnel_rail, {.x = 50, .y = 50}, 5, -1, 5, 0);
    t.view_level = 5;  // the tunnel works on the cut view's level (the build level steps it in the tunnel tool)
    t.tunnel_level = 5;
    const DragResult tunnel = track_drag(w.net, w.state, t, false, true);
    REQUIRE(tunnel.ok());
    CHECK(tunnel.level == 5);
    const Cell mouth{.x = tunnel.start_x, .y = tunnel.start_y};  // the end in direction 5, outside the ridge
    REQUIRE(w.net.tables.track_kind(w.piece(mouth.x, mouth.y, 5)) == 5);
    // The rail tool on the mouth snaps to it (no build level needed) and goes on at level 5 with pillars.
    const DragResult rail =
        track_drag(w.net, w.state, at_height(TrackTool::rail, mouth, 5, -1, (tunnel.dir + 4) & 7, 3), false, true);
    REQUIRE(rail.ok());
    CHECK(rail.level == 5);
    CHECK(rail.built == 3);  // the mouth stays a tunnel piece
    Cell c = w.step(mouth, (tunnel.dir + 4) & 7);
    for (int k = 1; k <= 3; ++k) {
        CHECK(w.net.tables.track_kind(w.piece(c.x, c.y, 5)) == 1);
        CHECK(w.piece(c.x, c.y, 4) == 0x3F);
        c = w.step(c, (tunnel.dir + 4) & 7);
    }
}

namespace {

// Variant 1 (rising in direction 1): the cursor is the fourth cell B + 4d, the map cell of B at ground level 3.
SlopeRequest ramp_at(const BuildWorld& w, int height, int view = 15, int cursor_level = -1) {
    const Cell b{.x = 40, .y = 40};
    const Cell cursor = w.step(b, 1, 4);
    return {.road = false,
            .variant = 1,
            .x = cursor.x,
            .ys = cursor.y - 2 * (cursor_level < 0 ? std::max(height, 3) : cursor_level),
            .view_level = view,
            .height = height};
}

}  // namespace

TEST_CASE("build height (#401): a ramp starts on the chosen level when no end finds track; the original refuses",
          "[transport][build][i401]") {
    BuildWorld w;
    modern(w);
    w.state.cash = 1'000'000'000;
    // Without a height the original's refusal: no connecting track at either end (0x48 for rail).
    SlopeResult r = slope_tool(w.net, w.state, ramp_at(w, -1), false, false);
    CHECK(r.refusal.b == 0x48);
    // The same click with a level builds the four ramp cells there, supports below, at the original's price.
    for (int level = kFirstBuildHeight; level <= 10; ++level) {
        BuildWorld v;
        modern(v);
        v.state.cash = 1'000'000'000;
        const std::int64_t cash = v.state.cash;
        r = slope_tool(v.net, v.state, ramp_at(v, level), false, true);
        INFO("level " << level);
        REQUIRE(r.ok());
        CHECK(r.level == level);
        CHECK(r.written == 4);
        CHECK(r.price.cost == slope_price(level, false));  // x (L - 3), the original's slope price
        CHECK(v.state.cash == cash - r.booked);
        Cell c{.x = 40, .y = 40};
        for (int k = 1; k <= 4; ++k) {
            c = v.step(c, 1);
            CHECK(v.net.tables.track_kind(v.piece(c.x, c.y, level)) == 4);  // the rail slope kind
            CHECK(v.piece(c.x, c.y, level - 1) == 0x3F);                    // pillar under it
        }
        // Elevated rail at that level, ending at the ramp's low cell, joins it (#400 plus #401).
        CHECK(
            track_drag(v.net, v.state, at_height(TrackTool::rail, {.x = 40, .y = 40}, level, level, 1, 0), false, true)
                .ok());
    }
}

TEST_CASE("build height (#401): Classic, a hidden level, an existing end and an impossible spot keep the original",
          "[transport][build][i401]") {
    BuildWorld w;  // Classic: height ignored
    SlopeResult r = slope_tool(w.net, w.state, ramp_at(w, 5), false, false);
    CHECK(r.refusal.b == 0x48);
    modern(w);
    r = slope_tool(w.net, w.state, ramp_at(w, 5, 4), false, false);  // view shows level 4 only
    CHECK(r.refusal.b == 0x48);
    r = slope_tool(w.net, w.state, ramp_at(w, 11), false, false);  // the top would be level 12
    CHECK(r.refusal.b == 0x64);
    SlopeRequest rm = ramp_at(w, 5);
    rm.remove = true;
    CHECK(slope_tool(w.net, w.state, rm, false, false).refusal.b == 0x39);  // removal ignores the height
    // An end that exists wins: rail ending at B (level 3) makes the ramp start at 3 whatever the height says.
    REQUIRE(track_drag(w.net, w.state, at_height(TrackTool::rail, w.step({.x = 40, .y = 40}, 5, 2), 3, -1, 1, 2), false,
                       true)
                .ok());
    r = slope_tool(w.net, w.state, ramp_at(w, 7, 15, 3), false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 3);
    // Over the hill (ground 7) a ramp at level 5 has no free air; over water it is refused too.
    BuildWorld h;
    modern(h);
    h.state.cash = 1'000'000'000;
    for (int y = 30; y <= 50; ++y) {
        for (int x = 30; x <= 50; ++x) {
            h.net.map.mh[MapLayers::index(x, y)] = 28;
        }
    }
    h.net.map.recount();
    CHECK_FALSE(slope_tool(h.net, h.state, ramp_at(h, 5), false, true).ok());
    BuildWorld sea;
    modern(sea);
    sea.valley(30, 50, 30, 50);
    const SlopeResult wet = slope_tool(sea.net, sea.state, ramp_at(sea, 5), false, true);
    CHECK_FALSE(wet.ok());
    CHECK((wet.refusal.b == 0x60 || wet.refusal.b == 0x7C));  // water / no free ground for the cell
}

TEST_CASE("build height (#401): the preview asks the same as the click, a blocked support cell refuses both",
          "[transport][build][i401]") {
    BuildWorld w;
    modern(w);
    w.state.cash = 1'000'000'000;
    // An elevated track on the ramp's second cell and level: the ramp piece cannot be written there.
    const Cell mid = w.step({.x = 40, .y = 40}, 1, 2);
    REQUIRE(track_drag(w.net, w.state, at_height(TrackTool::rail, mid, 5, 5, 3, 1), false, true).ok());
    const SlopeRequest req = ramp_at(w, 5);
    const SlopeResult preview = slope_tool(w.net, w.state, req, false, false);
    const SlopeResult click = slope_tool(w.net, w.state, req, false, true);
    CHECK_FALSE(click.ok());
    CHECK(preview.refusal.a == click.refusal.a);
    CHECK(preview.refusal.b == click.refusal.b);
    CHECK(preview.ok() == click.ok());
}

TEST_CASE("build height (#420): a free-standing ramp can be removed again, map and money restored",
          "[transport][build][i420]") {
    for (const int level : {4, 5, 7}) {
        BuildWorld w;
        modern(w);
        w.state.cash = 1'000'000'000;
        const auto before = w.net.map.mh;
        SlopeResult built = slope_tool(w.net, w.state, ramp_at(w, level), false, true);
        REQUIRE(built.ok());
        INFO("level " << level);
        // Click each of the four ramp cells with the remove tool (cursor row = cell row minus 2 * level).
        Cell c{.x = 40, .y = 40};
        c = w.step(c, 1, 4);
        SlopeRequest rm = ramp_at(w, level);
        rm.remove = true;
        rm.x = c.x;
        rm.ys = c.y - 2 * level;
        // Other track higher up in the same screen column must not hide the ramp (the original picks the topmost).
        const int hidden_y = c.y + 2 * 2;
        std::uint8_t other = 0;
        while (w.net.tables.track_kind(other) != 1) {
            REQUIRE(++other < 0xF0);
        }
        REQUIRE(w.net.map.set_track_sprite(c.x, hidden_y, level + 2, other));
        const std::int64_t cash = w.state.cash;
        const SlopeResult r = slope_tool(w.net, w.state, rm, false, true);
        INFO("refusal " << static_cast<int>(r.refusal.a) << "/" << static_cast<int>(r.refusal.b));
        REQUIRE(r.ok());
        CHECK(r.written == 4);
        CHECK(w.state.cash <= cash);
        Cell t{.x = 40, .y = 40};
        for (int k = 1; k <= 4; ++k) {
            t = w.step(t, 1);
            CHECK(w.net.tables.track_kind(w.piece(t.x, t.y, level)) == 0);
        }
        CHECK(w.net.map.track_sprite(c.x, hidden_y, level + 2) == other);  // the other track stays
        CHECK(w.net.map.mh == before);
    }
}

TEST_CASE("build height (#401): a ramp joins an existing elevated track at its level, whatever height the box says",
          "[transport][build][i401]") {
    BuildWorld w;
    modern(w);
    w.state.cash = 1'000'000'000;
    // Elevated rail at level 4 starting at the ramp's top end A = B + 5d (variant 1 rises in direction 1).
    const Cell a = w.step({.x = 40, .y = 40}, 1, 5);
    REQUIRE(track_drag(w.net, w.state, at_height(TrackTool::rail, a, 4, 4, 1, 2), false, true).ok());
    const SlopeResult r = slope_tool(w.net, w.state, ramp_at(w, 9, 15, 3), false,
                                     true);  // the box says L09, the mouse is over the ground track
    REQUIRE(r.ok());
    CHECK(r.level == 3);  // the end search wins: the ramp starts on the ground, not on the box's level
    CHECK(r.written == 4);
    Cell c{.x = 40, .y = 40};
    for (int k = 1; k <= 4; ++k) {
        c = w.step(c, 1);
        CHECK(w.net.tables.track_kind(w.piece(c.x, c.y, 3)) == 4);
        CHECK(w.net.tables.track_kind(w.piece(c.x, c.y, 9)) == 0);  // nothing at the box's level
    }
}

TEST_CASE("build height (#401): a track at the end that does not connect keeps the original's refusal",
          "[transport][build][i401]") {
    BuildWorld w;
    modern(w);
    w.state.cash = 1'000'000'000;
    // Ground rail across B (direction 7, one cell either side): a track is found there, but no end joins the ramp.
    REQUIRE(track_drag(w.net, w.state, at_height(TrackTool::rail, w.step({.x = 40, .y = 40}, 3, 1), 3, -1, 7, 2), false,
                       true)
                .ok());
    const auto mh = w.net.map.mh;
    const std::int64_t cash = w.state.cash;
    const SlopeResult original = slope_tool(w.net, w.state, ramp_at(w, -1), false, false);
    REQUIRE_FALSE(original.ok());
    CHECK((original.refusal.b == 0x48 || original.refusal.b == 0x49));
    for (const bool apply : {false, true}) {
        const SlopeResult r = slope_tool(w.net, w.state, ramp_at(w, 6, 15, 3), false, apply);
        CHECK_FALSE(r.ok());
        CHECK(r.refusal.a == original.refusal.a);  // the original's message, not a new one
        CHECK(r.refusal.b == original.refusal.b);
    }
    CHECK(w.net.map.mh == mh);
    CHECK(w.state.cash == cash);
}
