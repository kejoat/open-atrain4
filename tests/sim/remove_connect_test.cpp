// Remake extra auto-connect on removal (transport.md 3.8.3b, issue #228): a piece that pointed into a removed cell
// loses that open side when the option is on; off = the original (the stub stays).
#include <catch2/catch_test_macros.hpp>

#include "build_test_util.hpp"
#include "oa4/sim/transport/construction.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::BuildWorld;

namespace {

constexpr Cell kB{.x = 40, .y = 40};

DragRequest drag(TrackTool tool, Cell c, int dir, int steps, bool remove = false, bool connect = false) {
    return {.tool = tool,
            .remove = remove,
            .x = c.x,
            .ys = c.y - 6,
            .view_level = 3,
            .tunnel_level = 3,
            .dir = dir,
            .steps = steps,
            .connect = connect};
}

void must(BuildWorld& w, const DragRequest& r) {
    REQUIRE(track_drag(w.net, w.state, r, false, true).ok());
}

// A rail line through B (axis 3 / 7) with a one-cell branch from B toward direction 4: B becomes a switch {3, 4, 7}.
void rail_branch(BuildWorld& w) {
    must(w, drag(TrackTool::rail, w.step(kB, 7, 3), 3, 6));
    must(w, drag(TrackTool::rail, kB, 4, 1));
}

// Removes the branch cell again, as a player does with the remove tool pointing back at B.
DragResult remove_branch(BuildWorld& w, bool connect) {
    const Cell branch = w.step(kB, 4, 1);
    return track_drag(w.net, w.state, drag(TrackTool::rail, branch, 0, 0, true, connect), false, true);
}

}  // namespace

TEST_CASE("remove with auto-connect: the switch that lost its branch becomes a plain piece", "[transport][connect]") {
    BuildWorld plain;
    must(plain, drag(TrackTool::rail, plain.step(kB, 7, 3), 3, 6));
    const int straight = plain.piece(kB.x, kB.y);

    BuildWorld off;
    rail_branch(off);
    const int junction = off.piece(kB.x, kB.y);
    REQUIRE(junction != straight);
    const DragResult r_off = remove_branch(off, false);
    CHECK(r_off.cleaned == 0);
    CHECK(off.piece(kB.x, kB.y) == junction);  // the original leaves the stub

    BuildWorld on;
    rail_branch(on);
    const std::int64_t cash = on.state.cash;
    const DragResult r_on = remove_branch(on, true);
    CHECK(r_on.cleaned == 1);
    CHECK(on.piece(kB.x, kB.y) == straight);
    // The cleanup is free: only the removal itself is booked, and it is the same as without the option.
    CHECK(r_on.booked == r_off.booked);
    CHECK(cash - on.state.cash == r_on.booked);
    // The cell of the branch is gone in both worlds.
    const Cell branch = on.step(kB, 4, 1);
    CHECK(on.piece(branch.x, branch.y) == 0xFF);
}

TEST_CASE("remove with auto-connect: the end of a line stays", "[transport][connect]") {
    BuildWorld w;
    must(w, drag(TrackTool::road, w.step(kB, 7, 3), 3, 6));
    const Cell mid = kB;
    const Cell before = w.step(kB, 7, 1);
    const int piece = w.piece(before.x, before.y);
    const DragResult r = track_drag(w.net, w.state, drag(TrackTool::road, mid, 3, 0, true, true), false, true);
    REQUIRE(r.ok());
    CHECK(r.cleaned == 0);  // a straight would become a lone side: it keeps its shape
    CHECK(w.piece(before.x, before.y) == piece);
}
