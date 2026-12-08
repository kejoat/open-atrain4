// The demolish tool on material piles (#365, transport.md 3.8.5k): a click moves the pile to the nearest free cell,
// Ctrl + click deletes it; both free, journaled and refused in Classic.
#include <catch2/catch_test_macros.hpp>

#include "build_test_util.hpp"
#include "oa4/save/command_json.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/goods.hpp"
#include "oa4/sim/commands/demolish.hpp"
#include "oa4/sim/commands/execute.hpp"

using namespace oa4::sim;
using oa4::sim::test::BuildWorld;
namespace ct = oa4::sim::city;
namespace tr = oa4::sim::transport;

namespace {

constexpr int kLevel = 3;
constexpr tr::Cell kPile{40, 40};

// Own land (ground sprite 0x01) over a square of cells around the pile; one pile of 3 units on kPile.
struct GoodsWorld : BuildWorld {
    explicit GoodsWorld(bool land = true) {
        net.rules.modern_construction = true;
        if (land) {
            for (int y = kPile.y - 8; y <= kPile.y + 8; ++y) {
                for (int x = kPile.x - 8; x <= kPile.x + 8; ++x) {
                    REQUIRE(net.map.set_cell_sprite(x, y, kLevel, 1));
                }
            }
        }
        REQUIRE(net.map.set_cell_sprite(kPile.x, kPile.y, kLevel, 1));
        REQUIRE(net.map.set_track_sprite(kPile.x, kPile.y, kLevel, 0xFD));
    }
    [[nodiscard]] cmd::Target target() {
        return {.state = &state, .rules = &rules, .net = &net, .city = &c, .controls = &controls};
    }
    cmd::Result apply(const cmd::Command& command) { return cmd::apply(command, target()); }
    [[nodiscard]] static cmd::DemolishGoods click(bool remove = false) {
        return {.x = kPile.x, .ys = kPile.y - 2 * kLevel, .view_level = 15, .remove = remove ? 1 : 0};
    }
    cmd::Controls controls;
};

}  // namespace

TEST_CASE("demolish goods: a click moves the pile to the nearest free cell, free of charge", "[sim][cmd][goods]") {
    GoodsWorld w;
    const auto cash = w.state.cash;
    const tr::Cell first = w.step(kPile, 1);  // ring 1, first step of the material walk
    const cmd::Result r = w.apply(GoodsWorld::click());
    REQUIRE(r.ok());
    CHECK(r.amount == 0);
    CHECK(w.state.cash == cash);
    CHECK(w.piece(kPile.x, kPile.y) == tr::kNoSprite);
    CHECK(w.piece(first.x, first.y) == 0xFD);  // the units stay
    CHECK(w.sprite(first.x, first.y) == 1);    // the ground (owner, type) stays
}

TEST_CASE("demolish goods: taken, wrong-ground and reserved cells are passed over in spiral order",
          "[sim][cmd][goods]") {
    GoodsWorld w;
    const tr::Cell a = w.step(kPile, 1);
    const tr::Cell b = w.step(a, 3);
    const tr::Cell c = w.step(b, 5);                              // ring 2 starts with direction 5
    REQUIRE(w.net.map.set_track_sprite(a.x, a.y, kLevel, 0xFE));  // another pile
    REQUIRE(w.net.map.set_cell_sprite(b.x, b.y, kLevel, 0x0B));   // a yard: another kind of ground
    const cmd::Result r = w.apply(GoodsWorld::click());
    REQUIRE(r.ok());
    CHECK(w.piece(kPile.x, kPile.y) == tr::kNoSprite);
    CHECK(w.piece(a.x, a.y) == 0xFE);
    CHECK(w.piece(b.x, b.y) == tr::kNoSprite);
    CHECK(w.piece(c.x, c.y) == 0xFD);
}

TEST_CASE("demolish goods: the plan names the target and the Ctrl delete; nothing free refuses with a reason",
          "[sim][cmd][goods][demolish]") {
    GoodsWorld w;
    const cmd::Target t = w.target();
    const auto check = [&t](const cmd::Command& command) { return cmd::validate(command, t); };
    cmd::DemolishPlan plan = cmd::plan_demolish(w.net, &w.c, w.state, kPile.x, kPile.y - 2 * kLevel, 15,
                                                cmd::DemolishScope::everything, check);
    CHECK(plan.kind == cmd::DemolishKind::goods);
    CHECK(plan.ok());
    REQUIRE(plan.goods_target.has_value());
    CHECK(plan.goods_target->x == w.step(kPile, 1).x);
    CHECK(plan.goods_target->y == w.step(kPile, 1).y);
    REQUIRE(plan.goods_delete.has_value());
    CHECK(cmd::to_string(*plan.goods_delete) == cmd::to_string(GoodsWorld::click(true)));
    // The build tools' hover only offers the player's own buildings.
    CHECK(cmd::plan_demolish(w.net, &w.c, w.state, kPile.x, kPile.y - 2 * kLevel, 15, cmd::DemolishScope::own_buildings,
                             check)
              .kind == cmd::DemolishKind::none);

    GoodsWorld lone(false);  // only the pile's own cell is land: nowhere to go
    const cmd::Target lt = lone.target();
    plan = cmd::plan_demolish(lone.net, &lone.c, lone.state, kPile.x, kPile.y - 2 * kLevel, 15,
                              cmd::DemolishScope::everything,
                              [&lt](const cmd::Command& command) { return cmd::validate(command, lt); });
    CHECK(plan.kind == cmd::DemolishKind::goods);
    CHECK_FALSE(plan.command.has_value());
    CHECK(plan.result.reason == cmd::Reason::no_goods_room);
    CHECK(plan.goods_delete.has_value());  // Ctrl + click still works
    const auto before = lone.snapshot();
    CHECK(lone.apply(GoodsWorld::click()).reason == cmd::Reason::no_goods_room);
    CHECK(lone.snapshot() == before);
}

TEST_CASE("demolish goods: a pile on land the building search takes for a foreign building is still found (#389)",
          "[sim][cmd][goods][demolish]") {
    GoodsWorld w;
    // Like a real map's tables: a building kind whose piece is the land sprite 1 (the airport's pieces entry here), so
    // demolish_target answers "not the player's" (-9) for the pile's cell.
    w.net.tables.set_u16(tr::kDsToolPriceCounts + 2 * ct::kAirportTool, 1);
    w.c.tables.set_u8(ct::kDsFootprints + (0xBA - 0xA8), 0x11);
    w.c.tables.set_u16(ct::kDsPieces, 1);
    w.c.init_from_tables();
    const auto building = ct::demolish_target(w.c, w.state, kPile.x, kPile.y - 2 * kLevel, 15);
    REQUIRE(building.code == ct::kRemoveNotOwned);  // the premise: the building search refuses this cell
    const cmd::Target t = w.target();
    const cmd::DemolishPlan plan =
        cmd::plan_demolish(w.net, &w.c, w.state, kPile.x, kPile.y - 2 * kLevel, 15, cmd::DemolishScope::everything,
                           [&t](const cmd::Command& command) { return cmd::validate(command, t); });
    CHECK(plan.kind == cmd::DemolishKind::goods);
    CHECK(plan.ok());
    CHECK(plan.goods_delete.has_value());
}

TEST_CASE("demolish goods: Ctrl + click deletes the pile and nothing else", "[sim][cmd][goods]") {
    GoodsWorld w;
    const auto cash = w.state.cash;
    const tr::Cell first = w.step(kPile, 1);
    REQUIRE(w.apply(GoodsWorld::click(true)).ok());
    CHECK(w.piece(kPile.x, kPile.y) == tr::kNoSprite);
    CHECK(w.piece(first.x, first.y) == tr::kNoSprite);
    CHECK(w.sprite(kPile.x, kPile.y) == 1);
    CHECK(w.state.cash == cash);
    // Nothing left to delete: the tool's usual "nothing here" refusal.
    const auto before = w.snapshot();
    CHECK_FALSE(w.apply(GoodsWorld::click(true)).ok());
    CHECK(w.snapshot() == before);
}

TEST_CASE("demolish goods: Classic keeps the original's rules", "[sim][cmd][goods]") {
    GoodsWorld w;
    w.net.rules.modern_construction = false;
    const auto before = w.snapshot();
    CHECK(w.apply(GoodsWorld::click()).reason == cmd::Reason::rules_classic);
    CHECK(w.apply(GoodsWorld::click(true)).reason == cmd::Reason::rules_classic);
    CHECK(w.snapshot() == before);
}

TEST_CASE("demolish goods: the journal replays to the same map", "[sim][cmd][goods]") {
    const std::vector<cmd::Command> commands{
        GoodsWorld::click(), cmd::DemolishGoods{.x = 41, .ys = 34, .view_level = 15}, GoodsWorld::click(true)};
    GoodsWorld live;
    GoodsWorld replay;
    REQUIRE(live.net.map.set_track_sprite(41, 40, kLevel, 0xFC));
    REQUIRE(replay.net.map.set_track_sprite(41, 40, kLevel, 0xFC));
    std::vector<cmd::Issued> journal;
    std::uint64_t tick = 0;
    for (const cmd::Command& c : commands) {
        (void)live.apply(c);
        journal.push_back({.tick = tick++, .command = c});
    }
    for (const cmd::Issued& i : oa4::save::parse_commands(oa4::save::commands_to_json(journal).dump())) {
        (void)replay.apply(i.command);
    }
    CHECK(replay.snapshot() == live.snapshot());
}
