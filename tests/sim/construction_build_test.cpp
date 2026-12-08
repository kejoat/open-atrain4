// Map editing of the construction tools (transport.md 3.8.2-3.8.4b) on the synthetic build fixture.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <vector>

#include "build_test_util.hpp"
#include "oa4/sim/transport/construction.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::BuildWorld;

namespace {

// Drag request with the cursor on map cell `c` at level 3 (screen row = y - 6).
DragRequest drag(TrackTool tool, Cell c, int dir, int steps, bool remove = false, int view = 3) {
    return {.tool = tool,
            .remove = remove,
            .x = c.x,
            .ys = c.y - 2 * view,
            .view_level = view,
            .tunnel_level = 0,
            .dir = dir,
            .steps = steps};
}

}  // namespace

TEST_CASE("rail drag on flat ground: pieces, cleared land, foundations, price and booking (3.8.2)",
          "[transport][build]") {
    BuildWorld w;
    const Cell start{.x = 40, .y = 40};
    const DragResult r = track_drag(w.net, w.state, drag(TrackTool::rail, start, 5, 4), false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 3);
    CHECK(r.built == 5);
    CHECK(r.visited == 5);
    CHECK(r.price.cost == 1'000);  // 4 steps x 250
    CHECK(r.price.land == 10);     // 5 cells x (1 + class 1)
    CHECK(r.booked == 1'010);
    CHECK(w.state.cash == 10'000'000 - 1'010);
    CHECK(w.state.expense[0][0][0] == 1'010);
    Cell c = start;
    for (int k = 0; k < 5; ++k) {
        CHECK(w.piece(c.x, c.y) == 0x41);
        CHECK(w.sprite(c.x, c.y) == 1);       // the ground sprite becomes cleared land
        CHECK(w.piece(c.x, c.y, 2) == 0x0F);  // soil below gets the foundation piece
        c = w.step(c, 5);
    }
    // DC stays consistent with the layers.
    std::vector<std::uint16_t> dc = w.net.map.dc;
    w.net.map.recount();
    CHECK(dc == w.net.map.dc);
}

TEST_CASE("rail over a field keeps the field sprite, removing the rail clears it (#234, 3.8.2b step 6)",
          "[transport][build]") {
    // The original (Unicorn, Berlin): a rail drag over four field cells (0xB3) leaves 0xB3 under the rail; removing
    // the rail makes them own land 0x01.
    for (const bool modern : {false, true}) {
        CAPTURE(modern);
        BuildWorld w;
        w.net.rules.modern_construction = modern;
        const Cell start{.x = 40, .y = 40};
        Cell c = start;
        for (int k = 0; k < 4; ++k) {
            REQUIRE(w.net.map.set_cell_sprite(c.x, c.y, 3, 0xB3));
            c = w.step(c, 5);
        }
        REQUIRE(track_drag(w.net, w.state, drag(TrackTool::rail, start, 5, 3), false, true).ok());
        c = start;
        for (int k = 0; k < 4; ++k) {
            CHECK(w.piece(c.x, c.y) == 0x41);
            CHECK(w.sprite(c.x, c.y) == 0xB3);
            c = w.step(c, 5);
        }
        REQUIRE(track_drag(w.net, w.state, drag(TrackTool::rail, start, 5, 3, true), false, true).ok());
        c = start;
        for (int k = 0; k < 4; ++k) {
            CHECK(w.piece(c.x, c.y) == kNoSprite);
            CHECK(w.sprite(c.x, c.y) == 0x01);
            c = w.step(c, 5);
        }
    }
}

TEST_CASE("drag without cash, in free mode and as a dry run", "[transport][build]") {
    BuildWorld w;
    w.state.cash = 1'000;
    const auto before = w.snapshot();
    const DragResult refused = track_drag(w.net, w.state, drag(TrackTool::rail, {40, 40}, 5, 4), false, true);
    CHECK(refused.refused_cash);
    CHECK(w.snapshot() == before);
    const DragResult dry = track_drag(w.net, w.state, drag(TrackTool::rail, {40, 40}, 5, 4), true, false);
    CHECK(dry.ok());
    CHECK(w.snapshot() == before);
    const DragResult free = track_drag(w.net, w.state, drag(TrackTool::rail, {40, 40}, 5, 4), true, true);
    REQUIRE(free.ok());
    CHECK(free.built == 5);
    CHECK(free.booked == 0);
    CHECK(w.state.cash == 1'000);
    CHECK(w.piece(40, 40) == 0x41);
}

TEST_CASE("drag on a full track catalogue books the full price like the original (#159)", "[transport][build]") {
    // track_stack.py against the original (454e:1570 ignores set_piece's result): 3 rail cells on their own unique
    // stacks, 3 / 2 / 1 / 0 free DR rows -> 2 / 1 / 0 / 0 cells written, 518 units booked every time.
    for (const bool modern : {false, true}) {
        for (const int free_rows : {3, 2, 1, 0}) {
            CAPTURE(modern, free_rows);
            BuildWorld w;
            w.net.rules.modern_construction = modern;
            w.net.city.a.fill(0x0F);  // price class 5: land 6 per cell, as on the Berlin test line
            w.net.city.b.fill(0x0C);
            MapLayers& m = w.net.map;
            std::vector<std::size_t> unused;
            for (std::size_t e = 1; e < kTrackEntries; ++e) {
                if (m.dc[kCellTypes + e] == 0) {
                    unused.push_back(e);
                }
            }
            REQUIRE(unused.size() >= 3 + static_cast<std::size_t>(free_rows));
            unused.resize(unused.size() - static_cast<std::size_t>(free_rows));
            for (const std::size_t e : unused) {  // unique unused stacks fill the catalogue
                const auto row = m.dr.begin() + static_cast<std::ptrdiff_t>(e * kDrLevels);
                std::fill_n(row, kDrLevels, kNoSprite);
                row[11] = static_cast<std::uint8_t>(e & 0xFFU);
                row[10] = static_cast<std::uint8_t>(0x10U | (e >> 8U));
                m.dc[kCellTypes + e] = 1;
            }
            const Cell start{.x = 40, .y = 40};
            Cell c = start;
            for (std::size_t k = unused.size() - 3; k < unused.size(); ++k) {  // each cell on its own stack
                std::uint16_t& word = m.mr[MapLayers::index(c.x, c.y)];
                word = static_cast<std::uint16_t>((word & ~0x3FFU) | unused[k]);
                m.dc[kCellTypes + unused[k]] = 2;
                c = w.step(c, 5);
            }
            const auto cash = w.state.cash;
            const DragResult r = track_drag(w.net, w.state, drag(TrackTool::rail, start, 5, 2), false, true);
            REQUIRE(r.ok());
            CHECK(r.price.shown() == 518);
            CHECK(r.built == 3);  // refused stacks still count as built
            CHECK(r.visited == 3);
            CHECK(r.booked == 518);
            CHECK(w.state.cash == cash - 518);
            int written = 0;
            c = start;
            for (int k = 0; k < 3; ++k) {
                written += w.piece(c.x, c.y) == 0x41 ? 1 : 0;
                c = w.step(c, 5);
            }
            CHECK(written == std::max(0, free_rows - 1));
        }
    }
}

TEST_CASE("start checks of the drag", "[transport][build]") {
    BuildWorld w;
    const auto before = w.snapshot();
    // Remove mode on empty ground: k0 none -> (0x14, 0x28).
    DragResult r = track_drag(w.net, w.state, drag(TrackTool::rail, {40, 40}, 5, 2, true), false, true);
    CHECK(r.refusal == Message{.a = 0x14, .b = 0x28});
    // Bridge on ordinary ground: level 3 < 4 -> (0x14, 0x4E).
    r = track_drag(w.net, w.state, drag(TrackTool::bridge_rail, {40, 40}, 5, 2), false, true);
    CHECK(r.refusal == Message{.a = 0x14, .b = 0x4E});
    // Monorail must start on monorail or a station's fifth track -> (0x14, 0x4F).
    r = track_drag(w.net, w.state, drag(TrackTool::monorail, {40, 40}, 5, 2), false, true);
    CHECK(r.refusal == Message{.a = 0x14, .b = 0x4F});
    // Tunnel through flat ground: no cell outside the terrain within 32 steps -> (0x14, 0x28).
    DragRequest tunnel = drag(TrackTool::tunnel_rail, {40, 40}, 5, 0);
    tunnel.tunnel_level = 2;
    r = track_drag(w.net, w.state, tunnel, false, true);
    CHECK(r.level == 2);
    CHECK(r.refusal == Message{.a = 0x14, .b = 0x28});
    // Build mode with the end on the start cell: nothing happens.
    r = track_drag(w.net, w.state, drag(TrackTool::rail, {40, 40}, -1, 0), false, true);
    CHECK(r.ok());
    CHECK(r.built == 0);
    CHECK(w.snapshot() == before);
}

TEST_CASE("tunnel through a ridge between two valleys: extent and pieces (3.8.2)", "[transport][build]") {
    BuildWorld w;
    w.valley(20, 45, 20, 80);
    w.valley(55, 80, 20, 80);
    w.state.cash = 1'500'000'000;
    DragRequest req = drag(TrackTool::tunnel_rail, {50, 50}, 5, 0);
    req.tunnel_level = 2;
    req.ys = 50 - 2 * 2;
    const DragResult r = track_drag(w.net, w.state, req, false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 2);
    CHECK(r.dir == 1);  // from the end found in direction 5 back in direction 1
    CHECK(r.steps > 2);
    CHECK(r.built == r.steps + 1);
    Cell c{.x = r.start_x, .y = r.start_y};
    CHECK(w.net.map.max_corner(c.x, c.y) <= 8);  // the ends lie outside the terrain
    for (int k = 0; k <= r.steps; ++k) {
        CHECK(w.piece(c.x, c.y, 2) == 0x45);
        c = w.step(c, r.dir);
    }
    CHECK(w.piece(c.x, c.y, 2) == kNoSprite);
    CHECK(r.booked == r.price.shown());
}

TEST_CASE("tunnel preview: the line between the extent ends, also where the walks give up (454e:184a)",
          "[transport][build][tunnel]") {
    BuildWorld w;
    w.valley(20, 45, 20, 80);
    w.valley(55, 80, 20, 80);
    DragRequest req = drag(TrackTool::tunnel_rail, {50, 50}, 5, 2);
    req.tunnel_level = 2;
    req.ys = 50 - 2 * 2;
    // The ends of the drag the tool would build: from the end in d (5) over `steps` cells in d + 4.
    const DragResult r = track_drag(w.net, w.state, req, true, false);
    REQUIRE(r.ok());
    const std::optional<TunnelPreview> line = tunnel_preview(w.net, req);
    REQUIRE(line);
    CHECK(line->valid);
    CHECK(line->level == 2);
    CHECK(line->ahead == Cell{.x = r.start_x, .y = r.start_y});
    CHECK(line->back == w.step(line->ahead, r.dir, r.steps));
    // The drag's end and length do not matter, only its direction.
    req.steps = 7;
    CHECK(tunnel_preview(w.net, req)->ahead == line->ahead);
    // d = 1: the same ends, swapped.
    req.dir = 1;
    const std::optional<TunnelPreview> back = tunnel_preview(w.net, req);
    REQUIRE(back);
    CHECK(back->ahead == line->back);
    CHECK(back->back == line->ahead);
    // No direction, another tool, or a refused start (level 4: corners 12 < 16): no line.
    req.dir = -1;
    CHECK_FALSE(tunnel_preview(w.net, req));
    req.dir = 5;
    req.tool = TrackTool::rail;
    CHECK_FALSE(tunnel_preview(w.net, req));
    req.tool = TrackTool::tunnel_rail;
    req.tunnel_level = 4;
    req.ys = 50 - 2 * 4;
    CHECK_FALSE(tunnel_preview(w.net, req));

    // Flat ground everywhere: no end within 32 tests or the area 8..120; the line ends where the walks gave up and
    // the drag itself is refused (0x14, 0x28).
    BuildWorld flat;
    DragRequest f = drag(TrackTool::tunnel_rail, {50, 20}, 5, 2);
    f.tunnel_level = 2;
    f.ys = 20 - 2 * 2;
    const std::optional<TunnelPreview> open = tunnel_preview(flat.net, f);
    REQUIRE(open);
    CHECK_FALSE(open->valid);
    CHECK(open->ahead == flat.step({50, 20}, 5, 32));  // 32 tests and steps, still inside 8..120
    CHECK(open->back.y == 7);                          // the step that left the area (row 20 - 13)
    const DragResult refused = track_drag(flat.net, flat.state, f, true, false);
    CHECK(refused.refusal.b == 0x28);
    // The preview still prices that line (#322: Goeteborg level 3, 192,375,000 DM = 57 steps): 32 + 13 steps here.
    CHECK(refused.price.cost ==
          drag_price(TrackTool::tunnel_rail, false, 45, 0, 2, false, false, flat.net.rules.params).cost);
    CHECK(refused.price.shown() > 0);
    CHECK(refused.booked == 0);
}

namespace {

// The owner's ground of #202 (Göteborg): the build area is a plateau at level 4 (corners 16; cell type 2 = soil on
// levels 0..3, ground sprite 0 on level 4) with a hill (corners 32, level 8) over columns hx0..hx1 of rows hy0..hy1.
void plateau_with_hill(BuildWorld& w, int hx0, int hx1, int hy0, int hy1) {
    for (std::size_t lv = 0; lv < 4; ++lv) {
        w.net.map.db[32 + lv] = 0x36;
    }
    w.net.map.db[32 + 4] = 0x00;
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 128; ++x) {
            const std::size_t i = MapLayers::index(x, y);
            const bool hill = x >= hx0 && x <= hx1 && y >= hy0 && y <= hy1;
            w.net.map.mh[i] = hill ? 32 : 16;
            w.net.map.mb[i] = 2;
        }
    }
    w.net.map.recount();
    w.state.cash = 1'500'000'000;
}

// A tunnel drag at level `level` with the cursor on map cell `c` (screen row y - 2L); `view` = the window's level
// (15: the view above ground).
DragRequest tunnel_drag(Cell c, int dir, int steps, int level, int view, bool remove = false) {
    return {.tool = TrackTool::tunnel_rail,
            .remove = remove,
            .x = c.x,
            .ys = c.y - 2 * level,
            .view_level = view,
            .tunnel_level = std::min(view, 11),
            .dir = dir,
            .steps = steps};
}

// The first cell from `c` along `d` with a corner above 4L (where the drag line enters the hill).
Cell entry_of(const BuildWorld& w, Cell c, int d, int level) {
    for (int k = 0; k < 128 && w.net.map.max_corner(c.x, c.y) <= 4 * level; ++k) {
        c = w.step(c, d);
    }
    return c;
}

void flexible(BuildWorld& w, bool modern, bool on) {
    w.net.rules.modern_construction = modern;
    w.net.rules.tweak.flexible_tunnels = on;
}

constexpr Cell kFoot{.x = 60, .y = 76};  // on the plateau, six rows in front of the hill (rows 50..70)

}  // namespace

TEST_CASE("the owner's tunnel (#202): a drag from the foot of the hill is refused as in the original",
          "[transport][build][tunnel]") {
    BuildWorld w;
    plateau_with_hill(w, 30, 90, 50, 70);
    const auto before = w.snapshot();
    // Cut view at level 4, pressed on the plateau and dragged through the hill: the clicked cell lies outside the
    // terrain, so both extent walks stop on it at once (454e:184a) and the drag is refused (0x14, 0x28).
    const DragRequest owner = tunnel_drag(kFoot, 1, 20, 4, 4);
    CHECK(track_drag(w.net, w.state, owner, false, true).refusal == Message{.a = 0x14, .b = 0x28});
    flexible(w, true, false);  // Modern without the switch
    CHECK(track_drag(w.net, w.state, owner, false, true).refusal == Message{.a = 0x14, .b = 0x28});
    flexible(w, false, true);  // the switch counts only in a Modern run: Classic unchanged
    CHECK(track_drag(w.net, w.state, owner, false, true).refusal == Message{.a = 0x14, .b = 0x28});
    // Above ground the tunnel tool works on level 11 (the command's cap): the hill is not that high (0x14, 0x39).
    CHECK(track_drag(w.net, w.state, tunnel_drag(kFoot, 1, 20, 4, 15), false, true).refusal ==
          Message{.a = 0x14, .b = 0x39});
    CHECK(w.snapshot() == before);

    // Pressed on the hill itself the original builds: from the first cell outside on the far side back to the
    // cell in front of the entry.
    flexible(w, false, false);
    const Cell entry = entry_of(w, kFoot, 1, 4);
    const DragResult r = track_drag(w.net, w.state, tunnel_drag(entry, 1, 0, 4, 4), false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 4);
    CHECK(r.dir == 5);
    CHECK(r.built == r.steps + 1);
    CHECK(w.step({.x = r.start_x, .y = r.start_y}, 5, r.steps) == w.step(entry, 5));
    CHECK(w.piece(entry.x, entry.y, 4) == 0x45);
}

TEST_CASE("flexible tunnels (#202): from the foot of the hill the same tunnel the original builds from the hill",
          "[transport][build][tunnel]") {
    BuildWorld original;
    plateau_with_hill(original, 30, 90, 50, 70);
    const Cell entry = entry_of(original, kFoot, 1, 4);
    const DragResult o = track_drag(original.net, original.state, tunnel_drag(entry, 1, 0, 4, 4), false, true);
    REQUIRE(o.ok());

    BuildWorld w;
    plateau_with_hill(w, 30, 90, 50, 70);
    flexible(w, true, true);
    // The drag must reach the hill: two cells from the foot stay on the plateau.
    const DragRequest shorter = tunnel_drag(kFoot, 1, 2, 4, 4);
    const auto before = w.snapshot();
    CHECK(track_drag(w.net, w.state, shorter, false, true).refusal == Message{.a = 0x14, .b = 0x28});
    CHECK(w.snapshot() == before);
    const std::optional<TunnelPreview> none = tunnel_preview(w.net, shorter);
    REQUIRE(none);
    CHECK_FALSE(none->valid);
    CHECK(none->back == kFoot);
    CHECK(none->ahead == w.step(kFoot, 1, 2));

    // Cut view: pieces, records, price and booking equal the original's tunnel.
    const DragRequest owner = tunnel_drag(kFoot, 1, 20, 4, 4);
    const std::optional<TunnelPreview> line = tunnel_preview(w.net, owner);
    REQUIRE(line);
    CHECK(line->valid);
    CHECK(line->back == w.step(entry, 5));
    const DragResult r = track_drag(w.net, w.state, owner, false, true);
    REQUIRE(r.ok());
    CHECK(r.start_x == o.start_x);
    CHECK(r.start_y == o.start_y);
    CHECK(r.steps == o.steps);
    CHECK(r.booked == o.booked);
    CHECK(w.snapshot() == original.snapshot());

    // The view above ground: the level is the ground's under the press (4), the same tunnel again.
    BuildWorld above;
    plateau_with_hill(above, 30, 90, 50, 70);
    flexible(above, true, true);
    const DragResult a = track_drag(above.net, above.state, tunnel_drag(kFoot, 1, 20, 4, 15), false, true);
    REQUIRE(a.ok());
    CHECK(a.level == 4);
    CHECK(above.snapshot() == original.snapshot());

    // Removal from the near mouth through the hill, above ground: every tunnel piece goes (the original refuses a
    // removal that starts on a mouth: the clicked cell lies outside the terrain).
    const Cell mouth = w.step(entry, 5);
    REQUIRE(above.piece(mouth.x, mouth.y, 4) == 0x45);
    flexible(above, true, false);
    CHECK(track_drag(above.net, above.state, tunnel_drag(mouth, 1, 3, 4, 4, true), false, true).refusal ==
          Message{.a = 0x14, .b = 0x28});
    flexible(above, true, true);
    const DragResult gone = track_drag(above.net, above.state, tunnel_drag(mouth, 1, 3, 4, 15, true), false, true);
    REQUIRE(gone.ok());
    CHECK(gone.built == a.built);
    Cell c{.x = a.start_x, .y = a.start_y};
    for (int k = 0; k <= a.steps; ++k) {
        CHECK(above.piece(c.x, c.y, 4) == kNoSprite);
        c = above.step(c, a.dir);
    }
}

TEST_CASE("flexible tunnels (#202): no 31-cell limit either side", "[transport][build][tunnel]") {
    // A hill over the whole width, rows 15..110: from its middle the plateau is 48 rows away on either side.
    BuildWorld w;
    plateau_with_hill(w, 8, 120, 15, 110);
    const Cell middle{.x = 64, .y = 62};
    const auto before = w.snapshot();
    CHECK(track_drag(w.net, w.state, tunnel_drag(middle, 1, 0, 4, 4), false, true).refusal ==
          Message{.a = 0x14, .b = 0x28});
    CHECK(w.snapshot() == before);
    flexible(w, true, true);
    const DragResult r = track_drag(w.net, w.state, tunnel_drag(middle, 1, 0, 4, 4), false, true);
    REQUIRE(r.ok());
    CHECK(r.steps > 63);
    CHECK(r.built == r.steps + 1);
    Cell c{.x = r.start_x, .y = r.start_y};
    CHECK(w.net.map.max_corner(c.x, c.y) <= 16);  // both mouths stand on the plateau
    for (int k = 0; k < r.steps; ++k) {
        CHECK(w.piece(c.x, c.y, 4) == 0x45);
        c = w.step(c, r.dir);
    }
    CHECK(w.piece(c.x, c.y, 4) == 0x45);
    CHECK(w.net.map.max_corner(c.x, c.y) <= 16);
}

TEST_CASE("flexible tunnels (#202): a switch of the catalogue, Modern only, changeable in a running game",
          "[transport][build][tunnel]") {
    RuleOptions r;
    CHECK_FALSE(flexible_tunnels_on(r));
    r.tweak.flexible_tunnels = true;
    CHECK_FALSE(flexible_tunnels_on(r));  // Classic never
    r.modern_construction = true;
    CHECK(flexible_tunnels_on(r));
    CHECK(set_option(r, "tweak.flexible_tunnels", false));
    CHECK_FALSE(r.tweak.flexible_tunnels);
    CHECK(option_mid_game("tweak.flexible_tunnels") == MidGame::allowed);
}

TEST_CASE("road across rail makes a level crossing, removing the road restores the rail (3.8.2)",
          "[transport][build]") {
    BuildWorld w;
    const Cell r0{.x = 40, .y = 40};
    REQUIRE(track_drag(w.net, w.state, drag(TrackTool::rail, r0, 5, 4), false, true).ok());
    const Cell rail = w.step(r0, 5, 2);
    const Cell road_start = w.step(rail, 7);
    const DragResult road = track_drag(w.net, w.state, drag(TrackTool::road, road_start, 3, 2), false, true);
    REQUIRE(road.ok());
    CHECK(road.built == 3);
    CHECK(w.piece(road_start.x, road_start.y) == 0x8D);
    CHECK(w.piece(rail.x, rail.y) == 0x85);
    const Cell road_end = w.step(rail, 3);
    CHECK(w.piece(road_end.x, road_end.y) == 0x8D);
    CHECK(road.booked > 0);
    CHECK(w.state.expense[1][0][0] == road.booked);  // road family books category 1
    // Remove the road with the road tool: the crossing (d = 3) becomes rail 0x41 again.
    const DragResult removed = track_drag(w.net, w.state, drag(TrackTool::road, road_start, 3, 2, true), false, true);
    REQUIRE(removed.ok());
    CHECK(w.piece(rail.x, rail.y) == 0x41);
    CHECK(w.piece(road_start.x, road_start.y) == kNoSprite);
    CHECK(removed.price.cost == 500 / 5);  // removing costs a fifth
}

TEST_CASE("a branch makes a switch with an AP record; removing it deletes the record (3.8.2a)", "[transport][build]") {
    BuildWorld w;
    const Cell r0{.x = 40, .y = 40};
    REQUIRE(track_drag(w.net, w.state, drag(TrackTool::rail, r0, 5, 4), false, true).ok());
    const Cell mid = w.step(r0, 5, 2);
    const DragResult branch = track_drag(w.net, w.state, drag(TrackTool::rail, mid, 0, 1), false, true);
    REQUIRE(branch.ok());
    // {1, 5} + branch 0 = switch {0, 1, 5}: index 23 of the synthetic table -> 0x57.
    CHECK(w.piece(mid.x, mid.y) == 0x57);
    const Cell end = w.step(mid, 0);
    CHECK(w.piece(end.x, end.y) == 0x40);
    CHECK(w.net.ap[0] == mid.x);
    CHECK(w.net.ap[1] == mid.y);
    CHECK(w.net.ap[2] == 3);
    CHECK(w.net.ap[7] == 0);
    CHECK(branch.price.cost == 250);
    CHECK(branch.booked == 254);
    // A second drag over the switch does not change the cell (its record exists, quirk 20).
    const DragResult again = track_drag(w.net, w.state, drag(TrackTool::rail, mid, 0, 1), false, true);
    REQUIRE(again.ok());
    CHECK(w.piece(mid.x, mid.y) == 0x57);
    // Remove the branch: the switch falls back to the straight, the record goes, the end cell is cleared.
    const DragResult removed = track_drag(w.net, w.state, drag(TrackTool::rail, mid, 0, 1, true), false, true);
    REQUIRE(removed.ok());
    CHECK(w.piece(mid.x, mid.y) == 0x41);
    CHECK(w.piece(end.x, end.y) == kNoSprite);
    CHECK(w.piece(end.x, end.y, 2) == kNoSprite);  // foundation removed with the piece
    CHECK(w.net.ap[0] == 0);
}

TEST_CASE("junction records: append, exists, full, delete shifts", "[transport][build]") {
    BuildWorld w;
    CHECK(junction_insert(w.net, false, 10, 11, 3) == RecordInsert::inserted);
    CHECK(junction_insert(w.net, false, 12, 13, 3) == RecordInsert::inserted);
    CHECK(junction_insert(w.net, false, 10, 11, 3) == RecordInsert::exists);
    CHECK(junction_delete(w.net, false, 10, 11, 3));
    CHECK(w.net.ap[0] == 12);
    CHECK(w.net.ap[7] == 0);
    CHECK_FALSE(junction_delete(w.net, false, 10, 11, 3));
    for (int i = 0; i < 149; ++i) {
        REQUIRE(junction_insert(w.net, true, 1 + i % 120, 1 + i / 120, 3) == RecordInsert::inserted);
    }
    CHECK(junction_insert(w.net, true, 100, 100, 3) == RecordInsert::inserted);
    CHECK(junction_insert(w.net, true, 101, 100, 3) == RecordInsert::full);
}

TEST_CASE("bridge over a valley: elevated start, pillars under two of three cells (3.8.2b)", "[transport][build]") {
    BuildWorld w;
    w.valley(30, 90, 30, 90);
    const Cell start{.x = 50, .y = 50};
    REQUIRE(w.net.map.set_track_sprite(start.x, start.y, 4, 0x41));  // seeded elevated piece
    const DragResult r = track_drag(w.net, w.state, drag(TrackTool::bridge_rail, start, 5, 5, false, 4), false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 4);
    CHECK(r.built == 6);
    CHECK(r.price.cost == 5 * 12'500);
    Cell c = start;
    for (int k = 0; k <= 5; ++k) {
        CHECK(w.piece(c.x, c.y, 4) == (k == 0 ? 0x41 : 0x7D));
        const bool pillar = (k + 1) % 3 != 2;  // running count k + 1
        CHECK((w.piece(c.x, c.y, 3) == 0x3D) == pillar);
        CHECK(w.piece(c.x, c.y, 0) == 0x0F);  // soil levels get 0x0F under every cell, pillar or not
        c = w.step(c, 5);
    }
    CHECK(w.net.drag_cells == 6);
    // The running count restarts with every drag (454e:02fe): a second bridge has the same pillar pattern.
    const Cell start2{.x = 50, .y = 60};
    REQUIRE(w.net.map.set_track_sprite(start2.x, start2.y, 4, 0x41));
    REQUIRE(track_drag(w.net, w.state, drag(TrackTool::bridge_rail, start2, 5, 5, false, 4), false, true).ok());
    c = start2;
    for (int k = 0; k <= 5; ++k) {
        CHECK((w.piece(c.x, c.y, 3) == 0x3D) == ((k + 1) % 3 != 2));
        c = w.step(c, 5);
    }
    CHECK(w.net.drag_cells == 6);
}

TEST_CASE("bridge from the end of an elevated line on the shore, on screen axes and diagonals (#194)",
          "[transport][build][i194]") {
    // The owner's case: a rail line at level 4 over land ends on the last land cell before the water; the bridge
    // tool drags from that end out over the water. The original (454e:0006 in the oracle on SEATTLE, every direction)
    // accepts the press on the track end at any length >= 1 and builds only over the low cells; it refuses with
    // (0x14, 0x4E) "the bridge must be elevated and over water" when the press reads the ground instead: the view
    // below the line, or the cursor on the ground or the water below the deck (the deck is drawn 16 pixels higher).
    // Not the screen-vertical directions 0 and 4: there the screen column under the end meets the deck of the line's
    // own neighbour cell, so a press on the ground below the end already finds elevated track.
    for (const int d : {1, 3, 5, 7, 2, 6}) {
        INFO("direction " << d);
        BuildWorld w;
        const Cell shore{.x = 40, .y = 60};
        // Water from the second cell on; the cell between gets the low corners of its neighbours (a beach) or not,
        // by the direction, so the expectations below ask each cell's ground level.
        for (int k = 2; k <= 7; ++k) {
            const Cell c = w.step(shore, d, k);
            w.valley(c.x, c.x, c.y, c.y);
        }
        const auto low = [&w](Cell c) { return w.net.map.ground_level(c.x, c.y) < 3; };
        const Cell back = w.step(shore, d + 4, 3);
        REQUIRE(w.net.map.ground_level(shore.x, shore.y) == 3);
        REQUIRE(w.net.map.ground_level(back.x, back.y) == 3);
        // The elevated line: one piece at level 4 (a slope's top end in the game), then rail dragged at level 4.
        REQUIRE(w.net.map.set_track_sprite(back.x, back.y, 4, static_cast<std::uint8_t>(0x40 + (d & 3))));
        REQUIRE(track_drag(w.net, w.state, drag(TrackTool::rail, back, d, 3, false, 4), false, true).ok());
        REQUIRE(w.piece(shore.x, shore.y, 4) == 0x40 + (d & 3));
        CHECK(w.piece(shore.x, shore.y, 3) == 0x3F);  // the last pillar stands on land
        const auto elevated = w.snapshot();
        // A bridge drag with the cursor on the screen cell of map cell `c` at level 4 (where its deck is drawn).
        const auto deck = [](Cell c, int dir, int steps, int view) {
            DragRequest q = drag(TrackTool::bridge_rail, c, dir, steps, false, view);
            q.ys = c.y - 2 * 4;
            return q;
        };

        // Pressed on the ground under the end (the screen cell of level 3), or with the view at the ground: refused.
        DragRequest ground = drag(TrackTool::bridge_rail, shore, d, 4, false, 11);
        ground.ys = shore.y - 2 * 3;
        DragResult r = track_drag(w.net, w.state, ground, false, true);
        CHECK(r.level == 3);
        CHECK(r.refusal == Message{.a = 0x14, .b = 0x4E});
        r = track_drag(w.net, w.state, drag(TrackTool::bridge_rail, shore, d, 4, false, 3), false, true);
        CHECK(r.refusal == Message{.a = 0x14, .b = 0x4E});
        // Pressed on a water cell at level 4 (no track there): refused as well.
        r = track_drag(w.net, w.state, deck(w.step(shore, d, 2), d, 3, 11), false, true);
        CHECK_FALSE(r.ok());
        CHECK(w.snapshot() == elevated);

        // Pressed on the track end (view at the line's level or above): the bridge goes out over the water. Odd
        // directions lay bridge pieces, even ones the plain diagonal rail (DS:0x4B36); pillars under two of three
        // cells, counted from the start cell; the land cell itself is skipped (ground level 3).
        for (const int view : {4, 11}) {
            INFO("view " << view);
            const DragResult b = track_drag(w.net, w.state, deck(shore, d, 4, view), false, true);
            INFO("refusal " << int{b.refusal.a} << "/" << int{b.refusal.b} << " level " << b.level);
            REQUIRE(b.ok());
            CHECK(b.level == 4);
            CHECK(b.visited == 5);
            int lows = 0;
            for (int k = 1; k <= 4; ++k) {
                lows += low(w.step(shore, d, k)) ? 1 : 0;
            }
            CHECK(lows >= 3);
            CHECK(b.built == lows);
            // The shown price covers all five cells (cost of four steps x 50 x (4 - 3)); only built cells are booked.
            CHECK(b.price.cost == 4 * 12'500);
            CHECK(b.booked == b.price.shown() * lows / 5);
            const int bridge_piece = (d & 1) != 0 ? ((d == 1 || d == 5) ? 0x7D : 0x7F) : 0x40 + (d & 2);
            for (int k = 1; k <= 4; ++k) {
                INFO("cell " << k);
                const Cell c = w.step(shore, d, k);
                if (low(c)) {
                    CHECK(w.piece(c.x, c.y, 4) == bridge_piece);
                    CHECK((w.piece(c.x, c.y, 3) == 0x3D) == ((k + 1) % 3 != 2));
                } else {
                    CHECK(w.piece(c.x, c.y, 4) == kNoSprite);  // land: skipped
                }
            }
            const Cell past = w.step(shore, d, 5);
            CHECK(w.piece(past.x, past.y, 4) == kNoSprite);
            // One cell long is enough.
            const DragResult one = track_drag(w.net, w.state, deck(w.step(shore, d, 4), d, 1, view), false, true);
            CHECK(one.ok());
            CHECK(w.piece(past.x, past.y, 4) == bridge_piece);
            // Back to the elevated line for the next view.
            for (int k = 1; k <= 5; ++k) {
                const Cell c = w.step(shore, d, k);
                for (int l = 0; l <= 4; ++l) {
                    REQUIRE(w.net.map.set_track_sprite(c.x, c.y, l, kNoSprite));
                }
            }
            REQUIRE(w.net.map.set_track_sprite(shore.x, shore.y, 4, static_cast<std::uint8_t>(0x40 + (d & 3))));
        }
    }
}

TEST_CASE("drag price of a line ending on its start: the one cell, nothing built (#194)", "[transport][build][i194]") {
    BuildWorld w;
    const auto before = w.snapshot();
    const DragResult r = track_drag(w.net, w.state, drag(TrackTool::rail, {40, 40}, -1, 0), false, true);
    REQUIRE(r.ok());
    CHECK(r.built == 0);
    CHECK(r.booked == 0);
    CHECK(r.price.cost == 0);
    CHECK(r.price.land == 2);  // 1 + land class 1 of the one cell
    CHECK(w.snapshot() == before);
}

TEST_CASE("station tool: checks, build, expand, reduce, remove (3.8.4a-b)", "[transport][build]") {
    BuildWorld w;
    const int type = 1;  // orientation 1: rows along a = 5, tracks along c = 7
    const Cell cursor{.x = 40, .y = 40};
    const StationRequest build{
        .bus = false, .type = type, .remove = false, .x = cursor.x, .ys = cursor.y - 6, .view_level = 3};
    // No track at the cursor + c: level -1.
    CHECK(station_tool(w.net, w.state, build, false, false).code == -1);
    w.lay(w.step(cursor, 7), 5, 5, 0x41);
    // A wrong straight (0x43) in the track row -> -5.
    REQUIRE(w.net.map.set_track_sprite(w.step(w.step(cursor, 7), 5, 2).x, w.step(w.step(cursor, 7), 5, 2).y, 3, 0x43));
    CHECK(station_tool(w.net, w.state, build, false, false).code == -5);
    w.lay(w.step(cursor, 7), 5, 5, 0x41);
    // Track in the building row -> -6.
    REQUIRE(w.net.map.set_track_sprite(w.step(cursor, 5, 4).x, w.step(cursor, 5, 4).y, 3, 0x41));
    CHECK(station_tool(w.net, w.state, build, false, false).code == -6);
    REQUIRE(w.net.map.set_track_sprite(w.step(cursor, 5, 4).x, w.step(cursor, 5, 4).y, 3, kNoSprite));

    const StationResult r = station_tool(w.net, w.state, build, false, true);
    REQUIRE(r.ok());
    CHECK(r.level == 3);
    CHECK(r.price == 120'000);
    CHECK(r.land == 300 / 4);
    CHECK(r.booked == 120'075);
    CHECK(w.state.expense[0][0][0] == 120'075);
    CHECK(r.stage == 1);
    REQUIRE(r.record == 0);
    const Cell anchor = w.step(cursor, 5, 2);
    CHECK(w.net.stations.x(0) == anchor.x);
    CHECK(w.net.stations.y(0) == anchor.y);
    CHECK(w.net.stations.level(0) == 3);
    CHECK(w.net.stations.byte(0, kStopKind) == 0x17);
    CHECK(w.net.stations.byte(0, kStationTrack) == 0x01);
    CHECK(w.net.stations.byte(0, kStopNibbles) == 0xEE);
    CHECK(w.net.stations.byte(0, 0x10 + 9) == '0');
    CHECK(w.net.stations.byte(0, 0x10 + 10) == '1');
    CHECK(w.state.stations[0].active);
    // Row 0: building template; row 1: station track 0x80 over the old rails.
    CHECK(w.sprite(cursor.x, cursor.y) == 0xD2);
    CHECK(w.sprite(w.step(cursor, 5, 2).x, w.step(cursor, 5, 2).y) == 0xC8);
    for (int j = 0; j < 5; ++j) {
        const Cell t = w.step(w.step(cursor, 7), 5, j);
        CHECK(w.piece(t.x, t.y) == 0x80);
    }

    // EXPAND: stage 3 (rows 2..4), entrance cells j = 3 in rows 0..3.
    const std::int32_t land = station_land(w.net, 0);
    const ActionResult ex = apply_station_stage(w.net, w.state, 0, true, 3);
    REQUIRE(ex.ok());
    CHECK(ex.amount == (400'000 + land) / 4);
    CHECK(w.net.stations.byte(0, kStationTrack) == 0x75);
    const Cell row1_j3 = w.step(w.step(cursor, 7), 5, 3);
    CHECK(w.piece(row1_j3.x, row1_j3.y) == 0x81);
    CHECK(w.sprite(w.step(cursor, 5, 3).x, w.step(cursor, 5, 3).y) == 0xCB - 2);
    const Cell row3_j0 = w.step(cursor, 7, 3);
    CHECK(w.sprite(row3_j0.x, row3_j0.y) == 0xD3);
    const Cell row4_j0 = w.step(cursor, 7, 4);
    CHECK(w.piece(row4_j0.x, row4_j0.y) == 0x80);

    // REDUCE: stage 6 (4 -> 1): rows 2..4 removed, their track becomes plain rail 0x41.
    const ActionResult red = apply_station_stage(w.net, w.state, 0, false, 3);
    REQUIRE(red.ok());
    CHECK(red.amount == 80'000 / 4);
    CHECK(w.net.stations.byte(0, kStationTrack) == 0x01);
    CHECK(w.piece(row4_j0.x, row4_j0.y) == 0x41);
    CHECK(w.sprite(row3_j0.x, row3_j0.y) == 1);
    CHECK(w.piece(row1_j3.x, row1_j3.y) == 0x80);  // no entrance any more

    // Remove: stage 2, the record goes, plain rail stays (quirk 24).
    StationRequest rm = build;
    rm.remove = true;
    const StationResult removed = station_tool(w.net, w.state, rm, false, true);
    REQUIRE(removed.ok());
    CHECK(removed.booked == 120'000 / 5);
    CHECK_FALSE(w.net.stations.active(0));
    CHECK(w.piece(row1_j3.x, row1_j3.y) == 0x41);
    CHECK(w.sprite(cursor.x, cursor.y) == 1);
    // Removing again: no record -> -12.
    CHECK(station_tool(w.net, w.state, rm, false, false).code == -12);
}

TEST_CASE("station stage refusals: full, nothing to reduce, catalogue nearly full", "[transport][build]") {
    BuildWorld w;
    const Cell cursor{.x = 40, .y = 40};
    w.lay(w.step(cursor, 7), 5, 5, 0x41);
    const StationRequest build{.bus = false, .type = 1, .remove = false, .x = 40, .ys = 34, .view_level = 3};
    REQUIRE(station_tool(w.net, w.state, build, false, true).ok());
    CHECK(station_stage(w.net, 0, 3, 3) == -24);  // stage 1 cannot be reduced
    CHECK(apply_station_stage(w.net, w.state, 0, false, 3).refusal == Refusal::stage_refused);
    REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());
    REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());  // stage 4
    CHECK(w.net.stations.byte(0, kStationTrack + 1) == 0x1D);
    CHECK(station_stage(w.net, 0, 2, 3) == -23);
    w.state.cash = 0;
    CHECK(apply_station_stage(w.net, w.state, 0, false, 3).refusal == Refusal::cannot_afford);
    w.state.cash = 10'000'000;
    for (std::size_t e = 1; e < 509; ++e) {
        if (w.net.map.dc[e] == 0) {
            w.net.map.dc[e] = 1;
        }
    }
    CHECK(apply_station_stage(w.net, w.state, 0, false, 3).refusal == Refusal::catalogue_full);
}

TEST_CASE("bus stop tool: build and remove", "[transport][build]") {
    BuildWorld w;
    const Cell cursor{.x = 40, .y = 40};
    const Cell road = w.step(cursor, 7);
    REQUIRE(w.net.map.set_track_sprite(road.x, road.y, 3, 0x8C));
    const StationRequest build{.bus = true, .type = 1, .remove = false, .x = 40, .ys = 34, .view_level = 3};
    const StationResult r = station_tool(w.net, w.state, build, false, true);
    REQUIRE(r.ok());
    CHECK(r.record == 0);
    CHECK(w.sprite(cursor.x, cursor.y) == 0xD9);
    CHECK(w.net.bus_stops.byte(0, kStopKind) == 0x17);
    CHECK(w.net.bus_stops.byte(0, 0x10 + 10) == '1');
    CHECK(w.state.expense[1][0][0] == r.booked);
    StationRequest rm = build;
    rm.remove = true;
    REQUIRE(station_tool(w.net, w.state, rm, false, true).ok());
    CHECK_FALSE(w.net.bus_stops.active(0));
    CHECK(w.sprite(cursor.x, cursor.y) == 1);
    // A rail piece instead of road -> -4.
    REQUIRE(w.net.map.set_track_sprite(road.x, road.y, 3, 0x41));
    CHECK(station_tool(w.net, w.state, build, false, false).code == -4);
}

TEST_CASE("occupancy, clearance and platform lookup", "[transport][build]") {
    BuildWorld w;
    CHECK(occupancy(w.net, 40, 40, 3) == 0x80);
    CHECK(occupancy(w.net, 40, 40, 2) == 0x82);
    CHECK(occupancy(w.net, 40, 40, 4) == 0);
    CHECK(clearance(w.net, 40, 40, 3) == 0);
    CHECK(clearance(w.net, 40, 40, 5) > 0);
    const Cell cursor{.x = 40, .y = 40};
    w.lay(w.step(cursor, 7), 5, 5, 0x41);
    const StationRequest build{.bus = false, .type = 1, .remove = false, .x = 40, .ys = 34, .view_level = 3};
    REQUIRE(station_tool(w.net, w.state, build, false, true).ok());
    const PlatformCell building = platform_lookup(w.net, cursor.x, cursor.y, 3);
    CHECK(building.station == 0);
    CHECK(building.kind == 0);
    const Cell track = w.step(w.step(cursor, 7), 5, 2);
    const PlatformCell t = platform_lookup(w.net, track.x, track.y, 3);
    CHECK(t.kind == 2);
    CHECK(t.index == 0);
    CHECK(platform_lookup(w.net, 10, 10, 3).station == -1);
}

// --- Modern rule #141: EXPAND refuses new rows over water or off the map; the original builds them ---

namespace {

// Station of type 1 (rows along a = 5, tracks along c = 7) with the cursor at `cursor` on level 3, built at stage 1.
void build_station(BuildWorld& w, Cell cursor) {
    w.lay(w.step(cursor, 7), 5, 5, 0x41);
    const StationRequest build{
        .bus = false, .type = 1, .remove = false, .x = cursor.x, .ys = cursor.y - 6, .view_level = 3};
    REQUIRE(station_tool(w.net, w.state, build, false, true).ok());
}

// Cell j (0..4) of row r of the station whose cursor is `cursor`: anchor (cursor + 2 a) + r c + (j - 2) a.
Cell row_cell(const BuildWorld& w, Cell cursor, int r, int j) {
    const Cell row = w.step(w.step(cursor, 5, 2), 7, r);
    return j < 2 ? w.step(row, 1, 2 - j) : w.step(row, 5, j - 2);
}

// The cells of rows 5..7 become water (ground level 1, water on level 1: the valley cell type). Before the station is
// built: the catalogue gives an unused cell type to the next new cell stack (3.6a), so type 1 must be in use first.
void flood_rows_5_to_7(BuildWorld& w, Cell cursor) {
    for (int r = 5; r <= 7; ++r) {
        for (int j = 0; j < 5; ++j) {
            const Cell c = row_cell(w, cursor, r, j);
            const std::size_t i = MapLayers::index(c.x, c.y);
            w.net.map.mh[i] = 4;
            w.net.map.mb[i] = 1;
        }
    }
    w.net.map.recount();
}

}  // namespace

TEST_CASE("station EXPAND over water: the original builds the rows, Modern refuses (#141)", "[transport][build]") {
    for (const bool modern : {false, true}) {
        BuildWorld w;
        w.net.rules.modern_construction = modern;
        flood_rows_5_to_7(w, {40, 40});
        build_station(w, {40, 40});
        REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());  // rows 2..4 on land: both
        const auto before = w.snapshot();
        const ActionResult second = apply_station_stage(w.net, w.state, 0, true, 3);
        if (!modern) {
            REQUIRE(second.ok());  // the original: platform 6 and track 7 stand over the water, without supports
            CHECK(w.net.stations.byte(0, kStationTrack + 1) == 0x1D);
            const Cell platform = row_cell(w, {40, 40}, 6, 0);
            CHECK(w.sprite(platform.x, platform.y) == 0xD3);
        } else {
            CHECK(second.refusal == Refusal::rebuild_failed);
            CHECK(station_stage(w.net, 0, 2, 3) == -21);
            CHECK(w.snapshot() == before);
            CHECK(w.net.stations.byte(0, kStationTrack + 1) == 0x00);
        }
    }
}

TEST_CASE("station EXPAND off the map edge: Modern refuses (#141)", "[transport][build]") {
    // A cursor whose rows 0..4 lie inside the map and row 7 partly outside (tracks run towards direction 7).
    std::optional<Cell> site;
    {
        BuildWorld probe;
        for (int y = 2; y < 126 && !site; ++y) {
            const Cell cursor{40, y};
            const Cell anchor = probe.step(cursor, 5, 2);
            bool inner = true;
            for (int r = 0; r <= 4; ++r) {
                for (int j = -2; j <= 2; ++j) {
                    const Cell row = probe.step(anchor, 7, r);
                    const Cell c = j < 0 ? probe.step(row, 1, -j) : probe.step(row, 5, j);
                    inner = inner && MapLayers::inside(c.x, c.y);
                }
            }
            const Cell far = probe.step(probe.step(anchor, 7, 7), 1, 2);
            if (inner && !MapLayers::inside(far.x, far.y)) {
                site = cursor;
            }
        }
    }
    REQUIRE(site);
    BuildWorld w;
    w.net.rules.modern_construction = true;
    build_station(w, *site);
    REQUIRE(apply_station_stage(w.net, w.state, 0, true, 3).ok());  // rows 2..4 inside
    const auto before = w.snapshot();
    CHECK(apply_station_stage(w.net, w.state, 0, true, 3).refusal == Refusal::rebuild_failed);
    CHECK(w.snapshot() == before);
}

// --- remake extra station rails (transport.md 3.8.4d, #116): the missing straight rails are laid with the station ---

namespace {

// A type-1 station request at `cursor` (level 3) with the extra on or off.
StationRequest rails_request(Cell cursor, bool rails) {
    return {.bus = false,
            .type = 1,
            .remove = false,
            .x = cursor.x,
            .ys = cursor.y - 6,
            .view_level = 3,
            .prices = {},
            .rails = rails};
}

}  // namespace

TEST_CASE("station rails: off, a site without rails is refused as in the original (-1)", "[transport][build][rails]") {
    BuildWorld w;
    const auto before = w.snapshot();
    const StationResult r = station_tool(w.net, w.state, rails_request({40, 40}, false), false, true);
    CHECK(r.code == -1);
    CHECK(w.snapshot() == before);
}

TEST_CASE("station rails: on bare ground the rail drag and the station are built, booked as their sum",
          "[transport][build][rails]") {
    const Cell cursor{.x = 40, .y = 40};
    // What a player does by hand: the rail tool's drag over the track row (cursor + c, four steps along a), then the
    // station.
    BuildWorld manual;
    const DragResult laid =
        track_drag(manual.net, manual.state, drag(TrackTool::rail, manual.step(cursor, 7), 5, 4), false, true);
    REQUIRE(laid.ok());
    REQUIRE(laid.built == 5);
    const StationResult station = station_tool(manual.net, manual.state, rails_request(cursor, false), false, true);
    REQUIRE(station.ok());

    BuildWorld w;
    const auto before = w.snapshot();
    // The check (no apply) gives the same total and changes nothing.
    const StationResult dry = station_tool(w.net, w.state, rails_request(cursor, true), false, false);
    REQUIRE(dry.ok());
    CHECK(dry.booked == laid.booked + station.booked);
    CHECK(w.snapshot() == before);

    const StationResult r = station_tool(w.net, w.state, rails_request(cursor, true), false, true);
    REQUIRE(r.ok());
    CHECK(r.rails_built == 5);
    CHECK(r.rails_cost == laid.booked);
    CHECK(r.booked == laid.booked + station.booked);
    CHECK(r.price == station.price);
    CHECK(r.land == station.land);
    CHECK(r.level == 3);
    CHECK(r.stage == 1);
    CHECK(w.state.cash == 10'000'000 - laid.booked - station.booked);
    CHECK(w.snapshot() == manual.snapshot());
    for (int j = 0; j < 5; ++j) {
        const Cell t = w.step(w.step(cursor, 7), 5, j);
        CHECK(w.piece(t.x, t.y) == 0x80);  // station track over the laid rails
    }
}

TEST_CASE("station rails: a full row lays nothing; a partial row costs what the drag over it books",
          "[transport][build][rails]") {
    const Cell cursor{.x = 40, .y = 40};
    {
        BuildWorld w;
        w.lay(w.step(cursor, 7), 5, 5, 0x41);
        BuildWorld plain;
        plain.lay(plain.step(cursor, 7), 5, 5, 0x41);
        const StationResult want = station_tool(plain.net, plain.state, rails_request(cursor, false), false, true);
        const StationResult r = station_tool(w.net, w.state, rails_request(cursor, true), false, true);
        REQUIRE(r.ok());
        CHECK(r.rails_built == 0);
        CHECK(r.booked == want.booked);
        CHECK(w.snapshot() == plain.snapshot());
    }
    {
        BuildWorld manual;
        manual.lay(manual.step(cursor, 7), 5, 2, 0x41);
        const DragResult laid =
            track_drag(manual.net, manual.state, drag(TrackTool::rail, manual.step(cursor, 7), 5, 4), false, true);
        REQUIRE(laid.ok());
        const StationResult station = station_tool(manual.net, manual.state, rails_request(cursor, false), false, true);
        REQUIRE(station.ok());

        BuildWorld w;
        w.lay(w.step(cursor, 7), 5, 2, 0x41);
        const StationResult r = station_tool(w.net, w.state, rails_request(cursor, true), false, true);
        REQUIRE(r.ok());
        CHECK(r.rails_built == laid.built);
        CHECK(r.booked == laid.booked + station.booked);
        CHECK(w.snapshot() == manual.snapshot());
    }
}

TEST_CASE("station rails: a refused part refuses the whole and changes nothing", "[transport][build][rails]") {
    const Cell cursor{.x = 40, .y = 40};
    SECTION("track in the building row (-6)") {
        BuildWorld w;
        REQUIRE(w.net.map.set_track_sprite(w.step(cursor, 5, 4).x, w.step(cursor, 5, 4).y, 3, 0x41));
        const auto before = w.snapshot();
        const StationResult r = station_tool(w.net, w.state, rails_request(cursor, true), false, true);
        CHECK(r.code == -6);
        CHECK(r.booked == 0);
        CHECK(w.snapshot() == before);
    }
    SECTION("a crossing rail in the track row stays a switch (-5)") {
        BuildWorld w;
        // A rail across the track row's middle cell: the drag makes a switch there, which no station takes.
        const Cell middle = w.step(w.step(cursor, 7), 5, 2);
        REQUIRE(track_drag(w.net, w.state, drag(TrackTool::rail, w.step(middle, 7, 2), 3, 4), false, true).ok());
        const auto before = w.snapshot();
        const StationResult r = station_tool(w.net, w.state, rails_request(cursor, true), false, true);
        CHECK_FALSE(r.ok());
        CHECK(w.snapshot() == before);
    }
    SECTION("water under the track row") {
        BuildWorld w;
        for (int j = 0; j < 5; ++j) {
            const Cell t = w.step(w.step(cursor, 7), 5, j);
            const std::size_t i = MapLayers::index(t.x, t.y);
            w.net.map.mh[i] = 4;
            w.net.map.mb[i] = 1;
        }
        w.net.map.recount();
        const auto before = w.snapshot();
        const StationResult r = station_tool(w.net, w.state, rails_request(cursor, true), false, true);
        CHECK_FALSE(r.ok());
        CHECK(w.snapshot() == before);
    }
    SECTION("cash for the rails but not for the station") {
        BuildWorld probe;
        const DragResult laid =
            track_drag(probe.net, probe.state, drag(TrackTool::rail, probe.step(cursor, 7), 5, 4), false, true);
        REQUIRE(laid.ok());
        BuildWorld w;
        w.state.cash = laid.booked + 100;
        const auto before = w.snapshot();
        const StationResult r = station_tool(w.net, w.state, rails_request(cursor, true), false, true);
        CHECK(r.refused_cash);
        CHECK(r.code == 0);
        CHECK(r.booked == 0);
        CHECK(w.snapshot() == before);
    }
    SECTION("no cash for the rails") {
        BuildWorld w;
        w.state.cash = 0;
        const auto before = w.snapshot();
        const StationResult r = station_tool(w.net, w.state, rails_request(cursor, true), false, true);
        CHECK(r.refused_cash);
        CHECK(w.snapshot() == before);
    }
    SECTION("catalogue nearly full after the rails") {
        BuildWorld w;
        for (std::size_t e = 1; e < 509; ++e) {
            if (w.net.map.dc[e] == 0) {
                w.net.map.dc[e] = 1;
            }
        }
        const auto before = w.snapshot();
        const StationResult r = station_tool(w.net, w.state, rails_request(cursor, true), false, true);
        CHECK_FALSE(r.ok());
        CHECK(w.snapshot() == before);
    }
}

TEST_CASE("station rails: bus stops and removal ignore the extra", "[transport][build][rails]") {
    BuildWorld w;
    StationRequest bus = rails_request({40, 40}, true);
    bus.bus = true;
    const auto before = w.snapshot();
    CHECK(station_tool(w.net, w.state, bus, false, true).code == -1);  // no road is laid
    StationRequest rm = rails_request({40, 40}, true);
    rm.remove = true;
    CHECK(station_tool(w.net, w.state, rm, false, true).code == -11);
    CHECK(w.snapshot() == before);
}
