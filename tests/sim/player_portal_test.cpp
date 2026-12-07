// Player-built map-edge portals (issue #133, transport.md 4.5a): placement rules, fee, removal, the command and a train
// that uses a player portal like a map portal. Synthetic build fixture, no game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "build_test_util.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/portal.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::BuildWorld;

namespace {

constexpr std::uint8_t kStraight37 = 0x43;  // rail straight along directions 3 / 7
constexpr std::uint8_t kStraight15 = 0x41;

void switch_on(BuildWorld& w, bool modern = true, bool tweak = true) {
    w.net.rules.modern_construction = modern;
    w.net.rules.tweak.player_portals = tweak;
}

// A rail line laid by the rail tool from map cell (40, 12) towards the top edge (direction 7) up to row 0.
Cell lay_to_top_edge(BuildWorld& w) {
    const Cell start{40, 12};
    const DragResult r =
        track_drag(w.net, w.state,
                   {.tool = TrackTool::rail, .x = start.x, .ys = start.y - 6, .view_level = 3, .dir = 7, .steps = 12},
                   false, true);
    REQUIRE(r.ok());
    REQUIRE(r.level == 3);
    const Cell end = w.step(start, 7, 12);
    REQUIRE(end.y == 0);
    REQUIRE(w.piece(end.x, end.y) == kStraight37);
    return end;
}

}  // namespace

TEST_CASE("player portals: the switch counts only in a Modern run", "[transport][portal]") {
    RuleOptions r;
    CHECK_FALSE(player_portals_on(r));
    r.tweak.player_portals = true;
    CHECK_FALSE(player_portals_on(r));  // Classic never
    r.modern_construction = true;
    CHECK(player_portals_on(r));
    r.tweak.player_portals = false;
    CHECK_FALSE(player_portals_on(r));
    CHECK(RuleOptions{}.vanilla());
    RuleOptions on;
    on.tweak.player_portals = true;
    CHECK_FALSE(on.vanilla());  // a game with the switch on is no vanilla game
}

TEST_CASE("player portals: placement rules", "[transport][portal]") {
    BuildWorld w;
    const Cell edge = lay_to_top_edge(w);
    CHECK(check_portal_build(w.net, edge.x, edge.y, 3) == PortalCheck::disabled);
    switch_on(w, false, true);
    CHECK(check_portal_build(w.net, edge.x, edge.y, 3) == PortalCheck::disabled);
    switch_on(w);
    CHECK(check_portal_build(w.net, edge.x, edge.y, 3) == PortalCheck::ok);
    // At the top the band reaches the second screen row of level 3 (row 7 = 2L + 1); row 8 is outside.
    const Cell row7 = w.step(edge, 3, 7);
    REQUIRE(row7.y == 7);
    CHECK(check_portal_build(w.net, row7.x, row7.y, 3) == PortalCheck::ok);
    const Cell row8 = w.step(edge, 3, 8);
    CHECK(check_portal_build(w.net, row8.x, row8.y, 3) == PortalCheck::outside);
    CHECK(in_edge_band(0, 64));
    CHECK(in_edge_band(126, 64));
    CHECK(in_edge_band(64, 127));
    CHECK_FALSE(in_edge_band(2, 2));
    CHECK_FALSE(in_edge_band(128, 0));
    // Other levels and pieces.
    CHECK(check_portal_build(w.net, edge.x, edge.y, 4) == PortalCheck::not_straight);  // nothing there
    CHECK(check_portal_build(w.net, edge.x, edge.y, 12) == PortalCheck::outside);
    for (const std::uint8_t other :
         {std::uint8_t{0x48}, std::uint8_t{0x70}, std::uint8_t{0x8C}, std::uint8_t{0x47}, std::uint8_t{0x45}}) {
        REQUIRE(w.net.map.set_track_sprite(70, 0, 3, other));
        CHECK(check_portal_build(w.net, 70, 0, 3) == PortalCheck::not_straight);  // curves, slopes, roads, tunnels
    }
    REQUIRE(w.net.map.set_track_sprite(70, 0, 3, 0x40));  // the diagonal straights qualify too (#218)
    CHECK(check_portal_build(w.net, 70, 0, 3) == PortalCheck::ok);
    // Straights along both axes at every edge.
    for (const Cell c : {Cell{0, 64}, Cell{1, 65}, Cell{127, 64}, Cell{126, 65}, Cell{64, 127}, Cell{65, 126}}) {
        for (const std::uint8_t straight : {kStraight15, kStraight37}) {
            REQUIRE(w.net.map.set_track_sprite(c.x, c.y, 3, straight));
            INFO("cell " << c.x << "," << c.y << " piece " << int{straight});
            CHECK(check_portal_build(w.net, c.x, c.y, 3) == PortalCheck::ok);
        }
    }
    // A vehicle on the cell.
    Vehicle& v = w.net.vehicles[0];
    v.flags = kFlagOnMap;
    v.model = static_cast<std::uint8_t>(test::kTrainModel);
    v.cars_n = 1;
    v.cars[0] = {.x = static_cast<std::uint8_t>(edge.x), .y = static_cast<std::uint8_t>(edge.y), .level = 3};
    CHECK(check_portal_build(w.net, edge.x, edge.y, 3) == PortalCheck::vehicle);
    v = Vehicle{};
    // The drag's offer: its end first, then its start.
    const auto site = drag_portal_site(w.net, {40, 12}, edge, 3);
    REQUIRE(site);
    CHECK(*site == PortalSite{.x = edge.x, .y = edge.y, .level = 3});
    CHECK(drag_portal_site(w.net, edge, {40, 12}, 3) == site);
    CHECK_FALSE(drag_portal_site(w.net, {40, 12}, w.step({40, 12}, 7, 3), 3));
}

TEST_CASE("player portals: the band at the top and bottom follows the screen rows the view can show",
          "[transport][portal]") {
    // Screen row y - 2L: rows 0, 1 and 113, 114 (kLastScreenRow) are the outermost ones the camera brings into view.
    for (const int level : {0, 3, 6, 11}) {
        INFO("level " << level);
        CHECK(in_portal_band(64, 2 * level + 1, level));
        CHECK_FALSE(in_portal_band(64, 2 * level + 2, level));
        CHECK(in_portal_band(64, 0, level));  // the edge band itself stays
        CHECK(in_portal_band(64, 127, level));
        const int bottom = std::min(113 + 2 * level, 126);
        CHECK(in_portal_band(64, bottom, level));
        CHECK_FALSE(in_portal_band(64, bottom - 1, level));
    }
    CHECK_FALSE(in_portal_band(2, 64, 3));  // left: screen columns 2, 3 (x = 1)
    CHECK(in_portal_band(1, 64, 3));
    CHECK(in_portal_band(1, 65, 3));
    CHECK_FALSE(in_portal_band(64, 128, 3));
    CHECK_FALSE(in_portal_band(-1, 7, 3));

    // Top: a drag at level 3 that ends on map row 7 (screen row 1) offers that cell.
    BuildWorld w;
    switch_on(w);
    w.state.cash = 100'000'000;
    lay_to_top_edge(w);
    const Cell top = w.step({40, 12}, 7, 5);
    REQUIRE(top.y == 7);
    const auto top_site = drag_portal_site(w.net, {40, 12}, top, 3);
    REQUIRE(top_site);
    CHECK(*top_site == PortalSite{.x = top.x, .y = top.y, .level = 3});
    REQUIRE(portal_build(w.net, w.state, top.x, top.y, 3, false, false).ok());
    CHECK(w.piece(top.x, top.y) == kPortalPiece);

    // Bottom: a drag at level 3 from row 100 down to row 119 (screen row 113) offers its end.
    const Cell start{40, 100};
    const DragResult r =
        track_drag(w.net, w.state,
                   {.tool = TrackTool::rail, .x = start.x, .ys = start.y - 6, .view_level = 3, .dir = 5, .steps = 19},
                   false, true);
    REQUIRE(r.ok());
    const Cell bottom = w.step(start, 5, 19);
    REQUIRE(bottom.y == 119);
    REQUIRE(w.piece(bottom.x, bottom.y) == kStraight15);
    const Cell above = w.step(bottom, 1);
    CHECK(check_portal_build(w.net, above.x, above.y, 3) == PortalCheck::outside);  // row 118, screen row 112
    const auto bottom_site = drag_portal_site(w.net, start, bottom, 3);
    REQUIRE(bottom_site);
    CHECK(*bottom_site == PortalSite{.x = bottom.x, .y = bottom.y, .level = 3});
    REQUIRE(portal_build(w.net, w.state, bottom.x, bottom.y, 3, false, false).ok());
    CHECK(w.piece(bottom.x, bottom.y) == kPortalPiece);
    CHECK(portal_axis(w.net, bottom.x, bottom.y, 3) == 1);

    // Off or Classic: nothing changes at the new rows.
    switch_on(w, false, true);
    CHECK(check_portal_build(w.net, above.x, above.y, 3) == PortalCheck::disabled);
    CHECK_FALSE(drag_portal_site(w.net, start, bottom, 3));
}

TEST_CASE("player portals: the fee, the booking, the removal and the command", "[transport][portal]") {
    RuleOptions p;
    CHECK(portal_fee(p, 0) == 500'000);  // 5 million DM
    CHECK(portal_fee(p, 4) == 1'500'000);
    CHECK(portal_fee(p, 9) == 1'500'000);  // the class is 0..4
    CHECK(portal_removal_fee(p, 4) == 300'000);
    std::string error;
    REQUIRE(set_option_number(p, "tweak.player_portals.amount", 100'000'000, &error));
    REQUIRE(set_option_number(p, "tweak.player_portals.class.amount", 100'000'000, &error));
    CHECK(portal_fee(p, 4) == 500'000'000);
    CHECK_FALSE(set_option_number(p, "tweak.player_portals.amount", 100'000'001, &error));
    p.tweak.portal_base_fee = 2'000'000'000;
    p.tweak.portal_class_fee = 2'000'000'000;
    CHECK(portal_fee(p, 4) == 2'147'483'647);  // saturates

    BuildWorld w;
    const Cell edge = lay_to_top_edge(w);
    switch_on(w);
    w.net.city.size_class = 2;
    const std::int32_t fee = 500'000 + 2 * 250'000;
    // Not enough cash: nothing changes.
    w.state.cash = fee - 1;
    const auto before = w.snapshot();
    PortalResult r = portal_build(w.net, w.state, edge.x, edge.y, 3, false, false);
    CHECK(r.refused_cash);
    CHECK(w.snapshot() == before);
    CHECK_FALSE(w.net.player_portals_used);
    // Built: piece 0x08, the fee booked as a rail construction expense, the save marker set.
    w.state.cash = 10'000'000;
    const std::int32_t expense = w.state.expense[0][0][0];
    r = portal_build(w.net, w.state, edge.x, edge.y, 3, false, false);
    REQUIRE(r.ok());
    CHECK(r.price == fee);
    CHECK(r.booked == fee);
    CHECK(w.piece(edge.x, edge.y) == kPortalPiece);
    CHECK(w.state.cash == 10'000'000 - fee);
    CHECK(w.state.expense[0][0][0] == expense + fee);
    CHECK(w.net.player_portals_used);
    CHECK(portal_axis(w.net, edge.x, edge.y, 3) == 3);
    CHECK(check_portal_build(w.net, edge.x, edge.y, 3) == PortalCheck::not_straight);  // already a portal
    // Removal: the fee / 5, the straight piece of the line comes back.
    CHECK(check_portal_remove(w.net, 70, 0, 3) == PortalCheck::no_portal);
    r = portal_build(w.net, w.state, edge.x, edge.y, 3, true, false);
    REQUIRE(r.ok());
    CHECK(r.booked == fee / 5);
    CHECK(w.piece(edge.x, edge.y) == kStraight37);
    CHECK(w.state.cash == 10'000'000 - fee - fee / 5);
    // Free (editor): no booking, no marker.
    BuildWorld f;
    const Cell e2 = lay_to_top_edge(f);
    switch_on(f);
    f.state.cash = 0;
    r = portal_build(f.net, f.state, e2.x, e2.y, 3, false, true);
    REQUIRE(r.ok());
    CHECK(r.booked == 0);
    CHECK(f.state.cash == 0);
    CHECK_FALSE(f.net.player_portals_used);

    // The command: refused while the switch is off, the same rules through apply / validate.
    BuildWorld c;
    const Cell e3 = lay_to_top_edge(c);
    const cmd::Target t{.state = &c.state, .rules = &c.rules, .net = &c.net, .city = &c.c};
    const cmd::PortalBuild build{.x = e3.x, .y = e3.y, .level = 3, .remove = 0};
    CHECK(cmd::apply(build, t).reason == cmd::Reason::unavailable);
    switch_on(c);
    const auto untouched = c.snapshot();
    const cmd::Result check = cmd::validate(build, t);
    CHECK(check.ok());
    CHECK(check.amount == 500'000);  // size class 0
    CHECK(c.snapshot() == untouched);
    CHECK(cmd::apply(cmd::PortalBuild{.x = e3.x, .y = e3.y, .level = 3, .remove = 2}, t).reason ==
          cmd::Reason::invalid_argument);
    const cmd::Result done = cmd::apply(build, t);
    REQUIRE(done.ok());
    CHECK(done.amount == 500'000);
    CHECK(c.piece(e3.x, e3.y) == kPortalPiece);
    const cmd::Result again = cmd::apply(build, t);
    CHECK(again.reason == cmd::Reason::wrong_piece);
    CHECK(again.message_a == 0x14);
    CHECK(again.message_b == 0x4F);
    c.state.cash = 0;
    const cmd::Result poor = cmd::apply(cmd::PortalBuild{.x = e3.x, .y = e3.y, .level = 3, .remove = 1}, t);
    CHECK(poor.reason == cmd::Reason::cannot_afford);
    CHECK(poor.message_b == 0x0C);
    CHECK(poor.amount == 100'000);
}

TEST_CASE("player portals: a train drains into a player portal, waits outside and comes back loaded",
          "[transport][portal]") {
    BuildWorld w;
    const Cell edge = lay_to_top_edge(w);
    switch_on(w);
    w.net.city.size_class = 4;
    REQUIRE(portal_build(w.net, w.state, edge.x, edge.y, 3, false, false).ok());
    // A two-car train two cells before the portal, heading for it (direction 7).
    const Cell head = w.step(edge, 3, 2);
    const Cell tail = w.step(edge, 3, 3);
    Vehicle& v = w.net.vehicles[0];
    v = Vehicle{};
    v.flags = kFlagOnMap;
    v.model = static_cast<std::uint8_t>(test::kTrainModel);
    v.cars_n = 2;
    v.state = 2;
    v.cars[0] = {.x = static_cast<std::uint8_t>(head.x), .y = static_cast<std::uint8_t>(head.y), .level = 3};
    v.cars[1] = {.x = static_cast<std::uint8_t>(tail.x), .y = static_cast<std::uint8_t>(tail.y), .level = 3};
    v.dirs.fill(std::uint8_t{7});
    for (int i = 0; i < 4 && w.net.counters.portal_arrivals == 0; ++i) {
        vehicle_step(w.net, w.state, 0);
    }
    REQUIRE(w.net.counters.portal_arrivals == 1);
    CHECK((v.flags & kFlagOutside) != 0);
    CHECK(v.last_x == edge.x);
    CHECK(v.last_y == edge.y);
    CHECK(v.countdown == 128 / 5 + 127);  // the map portal's wait by city size (4.5)
    CHECK(check_portal_remove(w.net, edge.x, edge.y, 3) == PortalCheck::vehicle);  // a train waits in it
    for (int i = 0; i < 160 && (v.flags & kFlagOutside) != 0; ++i) {
        vehicle_step(w.net, w.state, 0);
    }
    CHECK((v.flags & kFlagOutside) == 0);
    CHECK(v.cars[0].y > edge.y);  // back on the line, heading inland
    CHECK(v.dirs[0] == 3);
}

namespace {

// The cells of a line from `start` in direction d at `level` up to the last one the view can show (or the last one in
// the map), laid as the flat straight 0x40 + (d & 3).
std::vector<Cell> lay_to_view_edge(BuildWorld& w, Cell start, int d, int level) {
    std::vector<Cell> cells{start};
    for (;;) {
        const Cell next = w.step(cells.back(), d);
        if (!MapLayers::inside(next.x, next.y) || !screen_visible(next.x, next.y, level)) {
            break;
        }
        cells.push_back(next);
    }
    for (const Cell c : cells) {
        REQUIRE(w.net.map.set_track_sprite(c.x, c.y, level, static_cast<std::uint8_t>(0x40 + (d & 3))));
    }
    return cells;
}

}  // namespace

TEST_CASE("player portals: what the view can show and the band on the four edges (#218)", "[transport][portal]") {
    // Screen column 2x + (y & 1) in 2..250, screen row y - 2L in 0..114 (map pixels x 32..3999, y 0..911).
    CHECK(screen_visible(1, 64, 3));        // column 2: the right half of the diamond
    CHECK_FALSE(screen_visible(0, 65, 3));  // column 1
    CHECK(screen_visible(125, 64, 3));      // column 250: the left half
    CHECK_FALSE(screen_visible(125, 65, 3));
    CHECK(screen_visible(124, 65, 3));  // column 249
    for (const int level : {0, 3, 6, 11}) {
        INFO("level " << level);
        CHECK(screen_visible(64, 2 * level, level));
        CHECK_FALSE(screen_visible(64, 2 * level - 1, level));
        if (114 + 2 * level < kMapSize) {
            CHECK(screen_visible(64, 114 + 2 * level, level));
            CHECK_FALSE(screen_visible(64, 115 + 2 * level, level));
        }
        // Right: columns 249 and 250 (x 124 on an odd row, x 125 on an even one) and everything beyond.
        CHECK(in_portal_band(124, 65, level));
        CHECK(in_portal_band(125, 64, level));
        CHECK_FALSE(in_portal_band(124, 64, level));  // column 248
        CHECK_FALSE(in_portal_band(123, 65, level));  // column 247
        CHECK(in_portal_band(127, 64, level));
        // Left: columns 2, 3 (x = 1) and beyond.
        CHECK(in_portal_band(1, 64, level));
        CHECK(in_portal_band(0, 64, level));
        CHECK_FALSE(in_portal_band(2, 64, level));
    }
}

TEST_CASE(
    "player portals: straight and diagonal lines are offered at the last cells the view shows, every edge "
    "and level (#218)",
    "[transport][portal]") {
    struct Line {
        const char* edge;
        Cell start;
        int dir;
    };
    for (const int level : {0, 3, 7, 11}) {
        const int mid = 2 * level + 50;  // a row in the middle of the view at this level
        for (const Line& l :
             {Line{"top", {64, mid}, 1}, Line{"top", {64, mid}, 7}, Line{"top", {64, mid}, 0},
              Line{"bottom", {64, mid}, 3}, Line{"bottom", {64, mid}, 5}, Line{"bottom", {64, mid}, 4},
              Line{"left", {12, mid}, 1}, Line{"left", {12, mid}, 3}, Line{"left", {40, mid}, 2},
              Line{"right", {116, mid}, 5}, Line{"right", {116, mid}, 7}, Line{"right", {90, mid}, 6}}) {
            INFO("level " << level << ", " << l.edge << " edge, direction " << l.dir);
            BuildWorld w;
            switch_on(w);
            const std::vector<Cell> cells = lay_to_view_edge(w, l.start, l.dir, level);
            REQUIRE(cells.size() >= 4);
            const Cell last = cells.back();
            const Cell second = cells[cells.size() - 2];
            const Cell third = cells[cells.size() - 3];
            // The line ends on the last cell the player can reach: offered there.
            CHECK(check_portal_build(w.net, last.x, last.y, level) == PortalCheck::ok);
            const auto site = drag_portal_site(w.net, l.start, last, level);
            REQUIRE(site);
            CHECK(*site == PortalSite{.x = last.x, .y = last.y, .level = level});
            // Along an axis a step moves one screen row or column: the last two cells qualify, the third does not.
            // A diagonal step moves two: only the last one.
            const bool axis = (l.dir & 1) != 0;
            CHECK((check_portal_build(w.net, second.x, second.y, level) == PortalCheck::ok) == axis);
            CHECK(check_portal_build(w.net, third.x, third.y, level) != PortalCheck::ok);
            CHECK_FALSE(drag_portal_site(w.net, l.start, third, level));
            // Built: the portal, and its removal gives the line's straight back.
            REQUIRE(portal_build(w.net, w.state, last.x, last.y, level, false, false).ok());
            CHECK(w.piece(last.x, last.y, level) == kPortalPiece);
            CHECK(portal_axis(w.net, last.x, last.y, level) == (l.dir & 3));
            REQUIRE(portal_build(w.net, w.state, last.x, last.y, level, true, false).ok());
            CHECK(w.piece(last.x, last.y, level) == 0x40 + (l.dir & 3));
        }
    }
}

TEST_CASE("player portals: a diagonal along the edge band does not leave the map there (#218)", "[transport][portal]") {
    BuildWorld w;
    switch_on(w);
    // Level 3: screen row 1 is map row 7; a line across the top edge (direction 2 / 6) stays in view.
    w.lay({60, 7}, 6, 6, 0x42);
    CHECK(check_portal_build(w.net, 62, 7, 3) == PortalCheck::no_exit);
    // Column 3 (x = 1, odd row): a line along the left edge (direction 0 / 4).
    w.lay({1, 61}, 4, 4, 0x40);
    CHECK(check_portal_build(w.net, 1, 63, 3) == PortalCheck::no_exit);
}

TEST_CASE("player portals: a train on a diagonal line drains into its portal and comes back (#218)",
          "[transport][portal]") {
    BuildWorld w;
    switch_on(w);
    w.net.city.size_class = 4;
    // Straight down (direction 4, piece 0x40) to the bottom edge of level 3: the last row the view shows is 120.
    const std::vector<Cell> cells = lay_to_view_edge(w, {40, 100}, 4, 3);
    const Cell edge = cells.back();
    REQUIRE(edge == Cell{40, 120});
    REQUIRE(portal_build(w.net, w.state, edge.x, edge.y, 3, false, false).ok());
    Vehicle& v = w.net.vehicles[0];
    v = Vehicle{};
    v.flags = kFlagOnMap;
    v.model = static_cast<std::uint8_t>(test::kTrainModel);
    v.cars_n = 2;
    v.state = 2;
    v.cars[0] = {.x = 40, .y = 116, .level = 3};
    v.cars[1] = {.x = 40, .y = 114, .level = 3};
    v.dirs.fill(std::uint8_t{4});
    for (int i = 0; i < 6 && w.net.counters.portal_arrivals == 0; ++i) {
        vehicle_step(w.net, w.state, 0);
    }
    REQUIRE(w.net.counters.portal_arrivals == 1);
    CHECK((v.flags & kFlagOutside) != 0);
    CHECK(v.last_x == edge.x);
    CHECK(v.last_y == edge.y);
    for (int i = 0; i < 160 && (v.flags & kFlagOutside) != 0; ++i) {
        vehicle_step(w.net, w.state, 0);
    }
    CHECK((v.flags & kFlagOutside) == 0);
    CHECK(v.cars[0].y < edge.y);  // back on the line, heading inland
    CHECK(v.dirs[0] == 0);
}
