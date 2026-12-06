// Super Projects (docs/spec/super-projects.md) on the synthetic construction world: flat open ground at level 3
// (sprite 0 on level 3), so the level rule gives L = 4 (track on level 5, guideway on level 4).
#include "oa4/sim/transport/super_project.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <limits>

#include "build_test_util.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/commands/execute.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::BuildWorld;

namespace {

constexpr int kSchwebe = kProjectSchwebebahn;

cmd::Target target(BuildWorld& w) {
    return {.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c};
}

// Picks P with flag 1 for project p through the command layer.
cmd::Result pick(BuildWorld& w, int p, int x, int y, int flag = 1) {
    return cmd::apply(cmd::SuperProjectPick{.project = p, .flag = flag, .x = x, .y = y}, target(w));
}

}  // namespace

TEST_CASE("reduced map: the 45 degree line through the cursor starts on the edge (4.2)", "[transport][project]") {
    // flag 1 (d = 5): start (u - w, 0) above the diagonal, (0, w - u) below it.
    auto l = reduced_line(1, 10, 3);
    REQUIRE(l);
    CHECK((l->sx == 7 && l->sy == 0 && l->ex == 127 && l->ey == 120));
    CHECK(reduced_pick(1, 10, 3) == Cell{3, 0});
    CHECK(reduced_pick(1, 0, 50) == Cell{0, 50});
    // flag 0 (d = 3) mirrors x: u = 10 -> u' = 244, start 241 -> 13.
    CHECK(reduced_pick(0, 10, 3) == Cell{6, 0});
    CHECK(reduced_pick(0, 254, 50) == Cell{127, 50});
    CHECK_FALSE(reduced_line(1, 255, 0));
    CHECK_FALSE(reduced_line(1, 0, 121));
    CHECK_FALSE(reduced_line(0, -1, 3));
    // Every cursor inside the map gives a point the dialog can produce.
    for (int flag = 0; flag < 2; ++flag) {
        for (int u = 0; u < kReducedMapW; u += 3) {
            for (int v = 0; v < kReducedMapH; v += 2) {
                const auto p = reduced_pick(flag, u, v);
                REQUIRE(p);
                CHECK(valid_pick_point(flag, p->x, p->y));
            }
        }
    }
    CHECK(valid_pick_point(1, 0, 120));
    CHECK_FALSE(valid_pick_point(1, 127, 5));
    CHECK_FALSE(valid_pick_point(0, 0, 5));
    CHECK_FALSE(valid_pick_point(0, 127, 121));
}

TEST_CASE("cost lines: i16 lines and an i16 sum that turns the total negative (4.4, quirk 2)", "[transport][project]") {
    // The Berlin pick of the spec: n 115, land 587, T 250.
    const ProjectCost h = super_project_cost(0, 115, 587, 250);
    CHECK(h.lines == std::array<std::int16_t, 5>{702, 1725, 15950, 16337, 3400});
    CHECK(h.total == -68'555'000);
    CHECK(super_project_cost(1, 115, 587, 250).total == -88'188'750);
    // The Como catalogue capture: n 33, T 33, land 48.
    const ProjectCost c = super_project_cost(1, 33, 48, 33);
    CHECK(c.lines == std::array<std::int16_t, 5>{81, 990, 2805, 3183, 697});
    CHECK(c.total == 29'085'000);
}

TEST_CASE("pick: level rule, survey from P and the stored words (4.3, 4.4)", "[transport][project]") {
    BuildWorld w;
    CHECK(project_level(w.net, 1, 10, 6) == 4);  // level 3 holds the ground sprite
    const cmd::Result r = pick(w, kSchwebe, 10, 0);
    REQUIRE(r.ok());
    const SuperProject& sp = w.state.super_projects[1];
    CHECK(sp.state == 0);
    CHECK(sp.flag == 1);
    CHECK(sp.level == 4);
    CHECK((sp.px == 10 && sp.py == 0 && sp.hx == 10 && sp.hy == 6));
    // Survey from P (10, 0) down to row 126: 126 open-ground cells, land price 1 each.
    const ProjectSurvey s = project_survey(w.net, 1, 10, 0);
    CHECK((s.n == 126 && s.land == 126 && s.terrain == 126));
    CHECK(sp.lines == std::array<std::int16_t, 5>{252, 3780, 10710, 12096, 2658});
    CHECK(project_total(kSchwebe, sp) == 29'496 * 3'750);
    CHECK(r.amount == 29'496 * 3'750);
    // Direction only: x = -1.
    REQUIRE(pick(w, 0, -1, 0, 0).ok());
    CHECK(w.state.super_projects[0].flag == 0);
    CHECK(w.state.super_projects[0].level == -1);
    // Points the dialog cannot produce are refused.
    CHECK(pick(w, 0, 5, 5).reason == cmd::Reason::invalid_argument);
}

TEST_CASE("refused pick: L = -1 and message; only the Schwebebahn moves P (quirk 3)", "[transport][project]") {
    BuildWorld w;
    // A tower sprite (land class 0xFD, terrain class 4) on the ground level of a cell of both lines.
    const Cell hit = w.step({20, 6}, 5, 10);
    REQUIRE(w.net.map.set_cell_sprite(hit.x, hit.y, 3, 0x96));
    for (int p = 0; p < 2; ++p) {
        SuperProject& sp = w.state.super_projects[static_cast<std::size_t>(p)];
        sp.px = 1;
        sp.py = 0;
        sp.level = 3;
        const cmd::Result r = pick(w, p, 20, 0);
        CHECK(r.reason == cmd::Reason::position_refused);
        CHECK((r.message_a == 0x16 && r.message_b == 0x39));
        CHECK(sp.level == -1);
        CHECK(sp.px == (p == kSchwebe ? 20 : 1));
    }
}

TEST_CASE("ACCEPT: duplicate, cash, level, booking and state (4.5)", "[transport][project]") {
    BuildWorld w;
    // Without a valid pick: the cash test runs first, then L <= 0 refuses.
    w.state.super_projects[0].px = 99;
    cmd::Result r = cmd::apply(cmd::SuperProjectStart{.project = 1}, target(w));
    CHECK((r.reason == cmd::Reason::position_refused && r.message_b == 0x39));
    REQUIRE(pick(w, kSchwebe, 10, 0).ok());
    // The other project with the same flag and P (stale words in state 0 count): refused.
    w.state.super_projects[0].flag = 1;
    w.state.super_projects[0].px = 10;
    w.state.super_projects[0].py = 0;
    r = cmd::apply(cmd::SuperProjectStart{.project = 1}, target(w));
    CHECK(r.reason == cmd::Reason::position_refused);
    w.state.super_projects[0].px = 11;
    // Too little cash: nothing changes.
    w.state.cash = 1'000;
    r = cmd::apply(cmd::SuperProjectStart{.project = 1}, target(w));
    CHECK(r.reason == cmd::Reason::cannot_afford);
    CHECK(w.state.super_projects[1].state == 0);
    CHECK(w.state.cash == 1'000);
    // Enough cash: booked as train expense, state 1.
    w.state.cash = 200'000'000;
    r = cmd::apply(cmd::SuperProjectStart{.project = 1}, target(w));
    REQUIRE(r.ok());
    CHECK(w.state.cash == 200'000'000 - 29'496 * 3'750);
    CHECK(w.state.expense[0][0][0] == 29'496 * 3'750);
    CHECK(w.state.super_projects[1].state == 1);
    // State 1 ignores further input.
    CHECK(pick(w, kSchwebe, 30, 0).reason == cmd::Reason::no_effect);
    CHECK(cmd::apply(cmd::SuperProjectStart{.project = 1}, target(w)).reason == cmd::Reason::no_effect);
}

TEST_CASE("negative total: ACCEPT credits the amount (quirk 2)", "[transport][project]") {
    BuildWorld w;
    REQUIRE(pick(w, 0, 10, 0).ok());
    w.state.super_projects[0].lines = {702, 1725, 15950, 16337, 3400};
    w.state.cash = 0;
    REQUIRE(cmd::apply(cmd::SuperProjectStart{.project = 0}, target(w)).ok());
    CHECK(w.state.cash == 68'555'000);
}

TEST_CASE("project_charge: only the original's own path books a negative total (issue #79)", "[transport][project]") {
    constexpr std::int32_t kMax = std::numeric_limits<std::int32_t>::max();
    constexpr std::int32_t kBerlin = -88'188'750;  // the Schwebebahn's wrapped Berlin total
    // The original (vanilla lines, nothing bought): the total as it is, quirk 2 included.
    CHECK(project_charge(kBerlin, false, false, 0) == kBerlin);
    CHECK(project_charge(29'085'000, false, false, 0) == 29'085'000);
    // A buy-out on a wrapped vanilla total (the owner's case: -105,870,000 + 7,980,500): refused, never a credit.
    CHECK_FALSE(project_charge(-105'870'000, false, true, 7'980'500));
    CHECK_FALSE(project_charge(kBerlin, false, true, 0));
    CHECK(project_charge(29'085'000, false, true, 7'980'500) == 29'085'000 + 7'980'500);
    // The fix option: the largest total, with and without a buy-out; a negative part never books.
    constexpr std::int32_t kWideMax = 100'608 * 3'750;
    CHECK(project_charge(kWideMax, true, false, 0) == kWideMax);
    CHECK(project_charge(kWideMax, true, true, 1'000'000'000) == kWideMax + 1'000'000'000);
    CHECK_FALSE(project_charge(-1, true, false, 0));
    CHECK_FALSE(project_charge(kWideMax, true, true, -1));
    // Sums past 2^31 saturate (above the cash cap: cash_check_afford refuses them).
    CHECK(project_charge(kWideMax, true, true, kMax) == kMax);
    CHECK(project_charge(kMax, true, true, std::numeric_limits<std::int64_t>::max() / 2) == kMax);
    CHECK(project_charge(kMax, false, true, kMax) == kMax);
    STATIC_REQUIRE(kMax > kCashMax);
}

TEST_CASE("ACCEPT never increases cash outside the original's own path (issue #79)", "[transport][project]") {
    struct Lines {
        const char* name;
        std::array<std::int16_t, 5> words;
    };
    const ProjectCost widest = super_project_cost(kSchwebe, 128, 1920, 768, true);
    const std::array<Lines, 3> cases{{{"plain", super_project_cost(kSchwebe, 33, 48, 33).lines},
                                      {"Berlin (wraps in vanilla)", {702, 3450, 16525, 17587, 3755}},
                                      {"largest (fix option)", widest.lines}}};
    for (const bool fix : {false, true}) {
        for (const Lines& l : cases) {
            for (const std::int32_t cash : {0, 100'000'000, 400'000'000, kCashMax}) {
                INFO("fix " << fix << ", lines " << l.name << ", cash " << cash);
                BuildWorld w;
                w.net.rules.fix.super_project_cost = fix;
                REQUIRE(pick(w, kSchwebe, 10, 0).ok());
                SuperProject& sp = w.state.super_projects[1];
                sp.lines = l.words;
                w.state.cash = cash;
                const std::int32_t total = project_total(kSchwebe, sp, fix);
                const cmd::Result r = cmd::apply(cmd::SuperProjectStart{.project = kSchwebe}, target(w));
                if (!fix && total < 0) {
                    REQUIRE(r.ok());  // quirk 2, the original's credit (fix option off)
                    CHECK(w.state.cash == sat_add(cash, -static_cast<std::int64_t>(total)));
                    continue;
                }
                CHECK(total >= 0);
                CHECK(w.state.cash <= cash);
                if (r.ok()) {
                    CHECK(w.state.cash == cash - total);
                } else {
                    CHECK(r.reason == cmd::Reason::cannot_afford);
                    CHECK(w.state.cash == cash);
                    CHECK(sp.state == 0);
                }
            }
        }
    }
}

TEST_CASE("build step, ticks and completion (5, 6)", "[transport][project]") {
    BuildWorld w;
    REQUIRE(pick(w, kSchwebe, 10, 0).ok());
    w.state.cash = 200'000'000;
    REQUIRE(cmd::apply(cmd::SuperProjectStart{.project = 1}, target(w)).ok());
    SuperProject& sp = w.state.super_projects[1];
    // Ticks: Monday 15:00 sub-tick 21 builds, Saturday and other times do not.
    w.state.weekday = 5;
    w.state.hour = 15;
    w.state.sub_tick = 21;
    CHECK(project_tick(w.net, w.state) == -1);
    CHECK((sp.hx == 10 && sp.hy == 6));
    w.state.weekday = 0;
    w.state.sub_tick = 20;
    CHECK(project_tick(w.net, w.state) == -1);
    CHECK(sp.hy == 6);
    w.state.sub_tick = 21;
    CHECK(project_tick(w.net, w.state) == -1);
    CHECK((sp.hx == 10 && sp.hy == 7));
    // The extra track piece behind S (row 5) at L + 1, the marker on the old head, the guideway below it.
    const Cell behind = w.step({10, 6}, 1);
    CHECK(behind.y == 5);
    CHECK(w.piece(behind.x, behind.y, 5) == 0x41);
    CHECK(w.piece(10, 6, 4) == 0x66);
    CHECK(w.piece(10, 6, 5) == 0x1C);
    int days = 1;
    while (sp.state == 1 && days < 400) {
        (void)project_tick(w.net, w.state);
        ++days;
    }
    REQUIRE(sp.state == 2);
    CHECK(sp.hy == 127);
    CHECK(days == 122);  // 121 cells after S, then the call that finds the edge
    // Supports under even rows: pillar 0x37 on level 3, soil 0x0F below, guideway 0x64 over the pillar.
    const Cell even = w.step({10, 6}, 5, 2);
    CHECK(w.piece(even.x, even.y, 3) == 0x37);
    CHECK(w.piece(even.x, even.y, 0) == 0x0F);
    CHECK(w.piece(even.x, even.y, 4) == 0x64);
    CHECK(w.piece(even.x, even.y, 5) == 0x41);
    // Portals at both ends on L + 1; the last cell has no guideway.
    CHECK(w.piece(10, 6, 5) == 0x08);
    CHECK(w.piece(sp.hx, sp.hy, 5) == 0x08);
    CHECK(w.piece(sp.hx, sp.hy, 4) == kNoSprite);
    const Vehicle& v = w.net.vehicles[51];
    CHECK((v.flags == 1 && v.model == 54 && v.cars_n == 5 && v.state == 0));
    for (const Car& c : v.cars) {
        CHECK((c.x == sp.hx && c.y == sp.hy && c.level == 5));
    }
    CHECK(v.dirs == std::array<std::uint8_t, 6>{5, 5, 5, 5, 5, 5});
    // The line guard refuses rail writes on the track level above the guideway, nowhere else.
    CHECK(project_line_guard(w.net, w.state, even.x, even.y, 5));
    CHECK_FALSE(project_line_guard(w.net, w.state, even.x, even.y, 4));
    CHECK_FALSE(project_line_guard(w.net, w.state, 60, 60, 5));
}

TEST_CASE("blocked cell: silent retry, resumes when free; blocked start stalls for good (5.3)",
          "[transport][project]") {
    BuildWorld w;
    REQUIRE(pick(w, kSchwebe, 10, 0).ok());
    SuperProject& sp = w.state.super_projects[1];
    sp.state = 1;
    int hx = sp.hx;
    int hy = sp.hy;
    const Cell n = w.step({10, 6}, 5, 1);
    w.net.map.ma[MapLayers::index(n.x, n.y)] = 1;
    CHECK(project_build_step(w.net, 1, 1, hx, hy, 4) == -1);
    CHECK((hx == 10 && hy == 6));
    w.net.map.ma[MapLayers::index(n.x, n.y)] = 0;
    CHECK(project_build_step(w.net, 1, 1, hx, hy, 4) == 0);
    CHECK((hx == n.x && hy == n.y));
}

TEST_CASE("editor replay equals the step sequence; pick through a cell (9)", "[transport][project]") {
    BuildWorld a;
    BuildWorld b;
    REQUIRE(pick(a, 0, 40, 0, 0).ok());
    REQUIRE(pick(b, 0, 40, 0, 0).ok());
    SuperProject& ra = a.state.super_projects[0];
    int hx = ra.hx;
    int hy = ra.hy;
    for (int k = 0; k < 7; ++k) {
        REQUIRE(project_build_step(a.net, 0, 0, hx, hy, ra.level) == 0);
    }
    SuperProject& rb = b.state.super_projects[0];
    const ReplayResult rep = project_replay(b.net, rb, 0, 7);
    CHECK((rep.built == 7 && !rep.edge && !rep.blocked));
    CHECK((rb.hx == hx && rb.hy == hy));
    CHECK(a.net.map.dr == b.net.map.dr);
    CHECK(a.net.map.mr == b.net.map.mr);
    // Every cell of the line maps back to its pick.
    Cell c{40, 6};
    for (int k = 0; k < 30; ++k) {
        CHECK(pick_through_cell(a.net.tables, 0, c.x, c.y) == Cell{40, 0});
        c = a.step(c, 3);
    }
    CHECK_FALSE(pick_through_cell(a.net.tables, 0, 40, 3));
    CHECK(pick_through_cell(a.net.tables, 1, 0, 50) == Cell{0, 44});
}

TEST_CASE("news of the HGV window and the preview", "[transport][project]") {
    BuildWorld w;
    CHECK(cmd::apply(cmd::SuperProjectOpen{.project = 0}, target(w)).code == 0);
    w.state.super_projects[0].state = 2;
    CHECK(cmd::apply(cmd::SuperProjectOpen{.project = 0}, target(w)).code == 2);
    const PickPreview pv = project_preview(w.net, 1, 1, 10, 0);
    CHECK(pv.level == 4);
    CHECK(pv.cells.size() == 122);
    CHECK(pv.cost.total == 29'496 * 3'750);
    for (const PreviewCell& c : pv.cells) {
        CHECK_FALSE((c.blocked_l || c.blocked_l1 || c.stall));
    }
}

TEST_CASE("SP.4 ghost: the finished line of a pick and the preview level of a refused pick", "[transport][project]") {
    BuildWorld w;
    // A valid pick: replayed to the edge on a copy, completed like the game (slot 51, model 54).
    Network copy = w.net;
    const ReplayResult full = project_finished_line(copy, kSchwebe, 1, 10, 0, 4);
    CHECK((full.edge && !full.blocked && full.built > 100));
    CHECK(copy.vehicles[51].model == 54);
    CHECK(w.net.vehicles[51].model == 0);  // the real network is untouched
    CHECK(project_preview(w.net, kSchwebe, 1, 10, 0).cell_level == 4);
    // With nothing in the way it is exactly the game's replay plus the completion (no rule of its own).
    Network ticks = w.net;
    SuperProject r{};
    r.state = 1;
    r.flag = 1;
    r.px = 10;
    r.py = 0;
    r.level = 4;
    const ReplayResult replay = project_replay(ticks, r, kSchwebe, -1);
    REQUIRE(replay.edge);
    project_complete(ticks, kSchwebe, r);
    CHECK(replay.built == full.built);
    CHECK(ticks.map.dr == copy.map.dr);
    CHECK(ticks.map.mr == copy.map.mr);
    CHECK(ticks.map.db == copy.map.db);

    // A tower on the line: refused; the cells are tested on the level that runs farther (4: level 3 holds the ground),
    // and the replay there stops at the tower.
    const Cell hit = w.step({20, 6}, 5, 10);
    REQUIRE(w.net.map.set_cell_sprite(hit.x, hit.y, 3, 0x96));
    const PickPreview pv = project_preview(w.net, kSchwebe, 1, 20, 0);
    CHECK(pv.level == -1);
    CHECK(pv.cell_level == 4);
    REQUIRE(pv.cells.size() > 10);
    CHECK((pv.cells[10].x == hit.x && pv.cells[10].y == hit.y && pv.cells[10].blocked_l));
    for (int k = 1; k < 10; ++k) {
        CHECK_FALSE(
            (pv.cells[static_cast<std::size_t>(k)].blocked_l || pv.cells[static_cast<std::size_t>(k)].blocked_l1));
    }
    // The finished line (#32) goes on past the tower to the edge; the tower cell keeps its pieces, the cells behind it
    // get the track like the rest, the completion puts the portals at both ends.
    Network part = w.net;
    const ReplayResult line = project_finished_line(part, kSchwebe, 1, 20, 0, pv.cell_level);
    CHECK((line.blocked && line.edge && line.built > 100));
    for (int l = 0; l < kDrLevels; ++l) {
        CHECK(part.map.track_sprite(hit.x, hit.y, l) == w.net.map.track_sprite(hit.x, hit.y, l));
    }
    CHECK(part.map.cell_sprite(hit.x, hit.y, 3) == 0x96);
    const Cell before = w.step(hit, 1);  // the cell ahead of the tower (towards S)
    const Cell after = w.step(hit, 5, 2);
    CHECK(part.map.track_sprite(before.x, before.y, 5) == 0x41);
    CHECK(part.map.track_sprite(after.x, after.y, 5) == 0x41);
    CHECK(part.map.track_sprite(after.x, after.y, 4) != kNoSprite);  // the guideway
    const Cell s = start_of(20, 0);
    CHECK(part.map.track_sprite(s.x, s.y, 5) == 0x08);
    CHECK(part.vehicles[51].model == 54);
    CHECK(w.net.map.track_sprite(after.x, after.y, 5) == kNoSprite);  // the real network is untouched
}
