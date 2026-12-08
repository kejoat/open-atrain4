// Building tools and land tool (docs/spec/transport.md 3.8.5) on the synthetic construction fixture: ids and classes,
// validation codes, price, materials, booking, subsidiaries, map changes, free mode and the commands.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>

#include "../../src/sim/src/city/detail.hpp"
#include "build_test_util.hpp"
#include "oa4/core/piece_layer.hpp"
#include "oa4/save/command_json.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/land.hpp"
#include "oa4/sim/city/subsidiaries.hpp"
#include "oa4/sim/city/trading.hpp"
#include "oa4/sim/commands/demolish.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/super_project.hpp"
#include "oa4/sim/transport/transport_world.hpp"

using namespace oa4::sim;
using oa4::sim::test::BuildWorld;
namespace ct = oa4::sim::city;
namespace tr = oa4::sim::transport;

namespace {

constexpr std::int16_t kPrice = 100;  // price word of every building tool variant
constexpr int kLevel = 3;

// BuildWorld plus the building tables: one price word per variant of tools 10..23 (counts as in the original),
// 1x1 footprints with the id as piece for 0xBA (airport), a tower record, the storeys words and one material unit.
struct BuildingWorld : BuildWorld {
    BuildingWorld() {
        static constexpr std::array<int, 14> kCounts{2, 4, 9, 6, 5, 8, 3, 9, 15, 0, 1, 1, 1, 1};
        int index = 16;  // after the 8 + 8 words of tools 3 and 8 (build_test_util)
        for (int tool = 10; tool <= 23; ++tool) {
            net.tables.set_u16(tr::kDsToolPriceCounts + 2 * static_cast<std::uint32_t>(tool),
                               static_cast<std::uint16_t>(kCounts[static_cast<std::size_t>(tool - 10)]));
        }
        for (; index < 82; ++index) {
            c.tables.set_u16(ct::kDsBuildingPrices + 2 * static_cast<std::uint32_t>(index), kPrice);
            net.tables.set_u16(tr::kDsToolPrices + 2 * static_cast<std::uint32_t>(index), kPrice);
        }
        c.tables.set_u8(ct::kDsFootprints + (0xBA - 0xA8), 0x11);  // airport: 1 x 1 here
        c.tables.set_u16(ct::kDsPieces, 0xBA);
        c.tables.set_u8(ct::kDsTowers + 9 * 2, 6);    // tower 0x98: height limit 6
        c.tables.set_u16(0x0EB2 + 2 * 0x98, 4);       // its storeys word
        c.tables.set_u16(0x3E68 + 2 * 7, 0xFFFF);     // ordinary towers: the "extra" cell is the cell itself
        net.tables.set_u8(0x1C32 + 0xF0, 0x80 + 12);  // occupancy class of the tool-12 building
        net.tables.set_u8(0x1C32 + 0x98, 0xFD);
        c.init_from_tables();
    }
    // One pile of 4 units at (x, y) on own land at the ground level.
    void pile(int x, int y) {
        REQUIRE(net.map.set_cell_sprite(x, y, kLevel, 1));
        REQUIRE(net.map.set_track_sprite(x, y, kLevel, 0xFE));
    }
    ct::BuildingResult place(int tool, int variant, int x, int y, bool free = false, int group = 0, int storeys = 0) {
        return ct::building_tool(c, state,
                                 {.tool = tool,
                                  .variant = variant,
                                  .group = group,
                                  .storeys = storeys,
                                  .remove = false,
                                  .x = x,
                                  .ys = y - 2 * kLevel,
                                  .view_level = 15},
                                 free, true);
    }
    ct::BuildingResult remove(int tool, int variant, int x, int y, bool free = false) {
        return ct::building_tool(
            c, state,
            {.tool = tool, .variant = variant, .remove = true, .x = x, .ys = y - 2 * kLevel, .view_level = kLevel},
            free, true);
    }
};

}  // namespace

TEST_CASE("building ids, classes, categories and messages (3.8.5a, d)", "[sim][city][buildings]") {
    BuildingWorld w;
    using C = ct::BuildingClass;
    CHECK(ct::building_kind(w.c, 12, 4, 0).id == 0xEC);
    CHECK(ct::building_kind(w.c, 12, 4, 0).cls == C::single);
    CHECK(ct::building_kind(w.c, 11, 3, 0).cls == C::water_small);
    CHECK(ct::building_kind(w.c, 14, 3, 0).id == 1);
    CHECK(ct::building_kind(w.c, 14, 3, 0).cls == C::ski);
    CHECK(ct::building_kind(w.c, 14, 4, 0).cls == C::water_large);
    CHECK(ct::building_kind(w.c, 15, 5, 0).id == 0xB8);
    CHECK(ct::building_kind(w.c, 15, 7, 0).id == 0xBF);
    CHECK(ct::building_kind(w.c, 16, 2, 0).cls == C::footprint);
    CHECK(ct::building_kind(w.c, 18, 4, 2).id == 0xA6);
    CHECK(ct::building_kind(w.c, 23, 0, 0).cls == C::port);
    CHECK(ct::building_kind(w.c, 12, 9, 0).cls == C::none);  // 9 variants only
    CHECK(ct::building_kind(w.c, 18, 5, 0).cls == C::none);
    CHECK(ct::building_category(0xAD) == 3);
    CHECK(ct::building_category(1) == 10);
    CHECK(ct::building_category(0xA6) == 20);
    CHECK(ct::building_category(0xB4) == -1);
    CHECK(ct::building_message(-4) == tr::Message{.a = 0x14, .b = 0x39});
    CHECK(ct::building_message(-11) == tr::Message{.a = 0x23, .b = 0x0F});
    CHECK(ct::building_message(-16).none());
}

TEST_CASE("single-cell building: price, materials, booking, subsidiary, removal", "[sim][city][buildings]") {
    BuildingWorld w;
    w.pile(42, 40);
    const std::int64_t cash = w.state.cash;
    const ct::BuildingResult r = w.place(12, 0, 40, 40);
    REQUIRE(r.ok());
    CHECK(r.id == 0xF0);
    CHECK(r.level == kLevel);
    CHECK(r.build == 2 * kPrice * 1000);
    CHECK(r.land == 4 * tr::land_price(w.net, 40, 40, 1, 1));
    CHECK(r.materials == 1);
    CHECK(r.booked == r.build + r.land);
    CHECK(w.state.cash == cash - r.booked);
    CHECK(w.sprite(40, 40) == 0xF0);
    CHECK(w.piece(42, 40) == 0xFD);  // one unit taken
    REQUIRE(w.c.state.subs.count[4] == 1);
    CHECK(w.c.state.subs.x[0] == 40);
    CHECK(w.c.state.subs.y[0] == 40);
    CHECK(w.c.state.subs.counter[0] == 2);
    CHECK(w.c.state.subs.last[0] == 100);

    // Removing costs the build price again and leaves own land (sprite 1).
    const std::int64_t before = w.state.cash;
    const ct::BuildingResult rm = w.remove(12, 0, 40, 40);
    REQUIRE(rm.ok());
    CHECK(rm.land == 0);
    CHECK(w.state.cash == before - rm.build);
    CHECK(w.sprite(40, 40) == 1);
    CHECK(w.c.state.subs.count[4] == 0);
    // Nothing there any more: wrong building.
    const ct::BuildingResult again = w.remove(12, 0, 40, 40);
    CHECK(again.code == -7);
    CHECK(again.message == tr::Message{.a = 0x14, .b = 0x28});
}

TEST_CASE("building refusals: occupied cell, no materials, money", "[sim][city][buildings]") {
    BuildingWorld w;
    w.lay({50, 50}, 5, 1, 0x41);  // a rail piece: cell_free refuses
    const ct::BuildingResult occ = w.place(12, 0, 50, 50);
    CHECK(occ.code == -4);
    CHECK(occ.message == tr::Message{.a = 0x14, .b = 0x39});
    CHECK_FALSE(occ.valid);

    const auto snap = w.snapshot();
    const ct::BuildingResult none = w.place(12, 0, 60, 60);  // no material pile anywhere
    CHECK(none.valid);
    CHECK(none.message == tr::Message{.a = 0x14, .b = 0x25});
    CHECK(w.snapshot() == snap);
    CHECK(w.c.state.subs.total() == 0);

    w.pile(62, 60);
    w.state.cash = 10;
    const ct::BuildingResult poor = w.place(12, 0, 60, 60);
    CHECK(poor.refused_cash);
    CHECK(w.sprite(60, 60) == 0x00);
}

TEST_CASE("free building (editor): same checks, no money, no materials", "[sim][city][buildings]") {
    BuildingWorld w;
    const std::int64_t cash = w.state.cash;
    const ct::BuildingResult r = w.place(12, 1, 30, 30, true);  // no pile needed
    REQUIRE(r.ok());
    CHECK(r.booked == 0);
    CHECK(w.state.cash == cash);
    CHECK(w.sprite(30, 30) == 0xF1);
    w.lay({20, 20}, 5, 1, 0x41);
    CHECK(w.place(12, 1, 20, 20, true).code == -4);
}

TEST_CASE("tower: MA target and protection, removal clears it", "[sim][city][buildings]") {
    BuildingWorld w;
    const ct::BuildingResult r = w.place(18, 0, 44, 44, true, 0, 4);
    REQUIRE(r.ok());
    CHECK(r.id == 0x98);
    CHECK(w.sprite(44, 44) == 0x98);
    CHECK(w.net.map.ma[tr::MapLayers::index(44, 44)] == (0x88 | (3 << 4)));
    REQUIRE(w.c.state.subs.count[18] == 1);
    const ct::BuildingResult rm = w.remove(18, 0, 44, 44, true);
    REQUIRE(rm.ok());
    CHECK(w.net.map.ma[tr::MapLayers::index(44, 44)] == 0);
    CHECK(w.sprite(44, 44) == 1);
}

TEST_CASE("airport: flag DS:0x16A0, news 0x39, the second one refused after the booking", "[sim][city][buildings]") {
    BuildingWorld w;
    w.pile(70, 72);
    w.pile(80, 82);
    const ct::BuildingResult a = w.place(ct::kAirportTool, 0, 70, 70);
    REQUIRE(a.ok());
    CHECK(w.c.state.stats.airport == 1);
    REQUIRE(a.news.size() == 1);
    CHECK(a.news[0] == 0x39);
    REQUIRE(a.effects.size() == 1);
    CHECK(a.effects[0].kind == ct::BuildingEffect::Kind::planes_place);
    CHECK(w.sprite(70, 70) == 0xBA);
    const std::int64_t cash = w.state.cash;
    const ct::BuildingResult b = w.place(ct::kAirportTool, 0, 80, 80);
    CHECK(b.code == -14);
    CHECK(b.message == tr::Message{.a = 0x23, .b = 0x75});
    CHECK(b.booked > 0);
    CHECK(w.state.cash == cash - b.booked);  // quirk: the money is gone
    CHECK(w.sprite(80, 80) == 0x00);
    const ct::BuildingResult rm = w.remove(ct::kAirportTool, 0, 70, 70);
    REQUIRE(rm.ok());
    CHECK(w.c.state.stats.airport == 0);
    CHECK(w.sprite(70, 70) == 1);
}

TEST_CASE("land tool: buy and sell a rectangle (3.8.5f)", "[sim][city][buildings]") {
    BuildingWorld w;
    const std::int64_t cash = w.state.cash;
    const ct::LandResult buy = ct::land_tool(
        w.c, w.state, {.sell = false, .x0 = 30, .ys0 = 24, .x1 = 31, .ys1 = 26, .view_level = 15}, false, true);
    REQUIRE(buy.ok());
    CHECK(buy.level == kLevel);
    CHECK(buy.cells > 0);
    CHECK(buy.price > 0);
    CHECK(w.state.cash == cash - buy.price);
    CHECK(w.state.land == buy.price);
    CHECK(w.sprite(30, 30) == 1);
    const ct::LandResult sell = ct::land_tool(
        w.c, w.state, {.sell = true, .x0 = 30, .ys0 = 24, .x1 = 31, .ys1 = 26, .view_level = 15}, false, true);
    REQUIRE(sell.ok());
    CHECK(sell.cells == buy.cells);
    CHECK(sell.price > 0);  // own land (sprite 1) no longer counts in land_price: cheaper than the purchase
    CHECK(w.state.cash == cash - buy.price + sell.price);
    if (sell.price < buy.price / 10 * 8) {
        CHECK(w.state.land == buy.price - sell.price);
    } else {
        CHECK(w.state.land == buy.price / 8);  // quirk: assets / 8
    }
    CHECK(w.sprite(30, 30) == 0x00);
    // Water at the start cell is not ground: message (0x23, 0x39).
    BuildingWorld v;
    v.valley(10, 12, 10, 12);
    const ct::LandResult none = ct::land_tool(
        v.c, v.state, {.sell = false, .x0 = 11, .ys0 = 9, .x1 = 12, .ys1 = 9, .view_level = 1}, false, true);
    CHECK(none.message == tr::Message{.a = 0x23, .b = 0x39});
}

TEST_CASE("land tool: the hover price before a press (2282:17a6)", "[sim][city][buildings]") {
    BuildingWorld w;
    // 4 x land_price(x, ys + 2 l, 1, 1) at the ground pick, on free and on owned land alike.
    const std::optional<std::int32_t> free_land = ct::land_hover_price(w.c, 30, 24, 15);
    REQUIRE(free_land);
    CHECK(*free_land == 4 * tr::land_price(w.net, 30, 24 + 2 * kLevel, 1, 1));
    REQUIRE(ct::land_tool(w.c, w.state, {.sell = false, .x0 = 30, .ys0 = 24, .x1 = 30, .ys1 = 24, .view_level = 15},
                          false, true)
                .ok());
    const std::optional<std::int32_t> owned = ct::land_hover_price(w.c, 30, 24, 15);
    REQUIRE(owned);
    CHECK(*owned == 4 * tr::land_price(w.net, 30, 24 + 2 * kLevel, 1, 1));
    // A road: the building tools' cell test refuses the piece, the box shows "-", although a click buys the cell for
    // the minimum (100 x 5 / 4; verified in the original, Berlin: "-" and 1,250 DM, #189).
    REQUIRE(w.net.map.set_track_sprite(34, 30, kLevel, 0x8C));
    CHECK_FALSE(ct::land_hover_price(w.c, 34, 24, 15));
    const ct::LandResult road = ct::land_tool(
        w.c, w.state, {.sell = false, .x0 = 34, .ys0 = 24, .x1 = 34, .ys1 = 24, .view_level = 15}, false, true);
    REQUIRE(road.ok());
    CHECK(road.cells == 1);
    CHECK(road.price == 125);
    // Water: no ground pick, the box shows "-".
    BuildingWorld v;
    v.valley(10, 12, 10, 12);
    CHECK_FALSE(ct::land_hover_price(v.c, 11, 9, 1));
}

TEST_CASE("land tool: tweak.land_content_surcharge prices fields and town houses higher, Modern only (#190)",
          "[sim][city][buildings][rules]") {
    // The original prices a cell by its district only (verified, Berlin: soil, a field and a town house 7,500 DM each).
    const auto price = [](std::uint8_t sprite, bool tweak, bool modern) {
        BuildingWorld w;
        REQUIRE(w.net.map.set_cell_sprite(30, 30, kLevel, sprite));
        w.net.rules.tweak.land_content_surcharge = tweak;
        w.net.rules.modern_construction = modern;
        const ct::LandResult r = ct::land_tool(
            w.c, w.state, {.sell = false, .x0 = 30, .ys0 = 24, .x1 = 30, .ys1 = 24, .view_level = 15}, false, false);
        REQUIRE(r.ok());
        REQUIRE(r.cells == 1);
        return std::pair{r.price, 2 * tr::land_price(w.net, 30, 30, 1, 1)};
    };
    const auto [plain, base] = price(0x00, false, false);
    REQUIRE(base > 0);
    CHECK(plain == base * 5 / 4);
    for (const std::uint8_t content : {std::uint8_t{0xB3}, std::uint8_t{0xBC}, std::uint8_t{0xBD}}) {
        CAPTURE(content);
        CHECK(price(content, false, true).first == plain);  // off: the original's price
        CHECK(price(content, true, false).first == plain);  // Classic: never
    }
    CHECK(price(0x00, true, true).first == plain);  // empty land keeps its price
    CHECK(price(0xB3, true, true).first == (base + base * 25 / 100) * 5 / 4);
    CHECK(price(0xBC, true, true).first == (base + base * 50 / 100) * 5 / 4);
    CHECK(price(0xBD, true, true).first == (base + base * 50 / 100) * 5 / 4);
}

TEST_CASE("building and land commands, demolish", "[sim][city][buildings][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    const cmd::Target t{.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c, .controls = &controls};
    w.pile(42, 40);
    const cmd::Result r =
        cmd::apply(cmd::BuildingPlace{.tool = 12, .variant = 0, .x = 40, .ys = 40 - 2 * kLevel, .view_level = 15}, t);
    REQUIRE(r.ok());
    CHECK(r.amount > 0);
    CHECK(r.index == 0);
    const cmd::Result none =
        cmd::apply(cmd::BuildingPlace{.tool = 12, .variant = 0, .x = 60, .ys = 60 - 2 * kLevel, .view_level = 15}, t);
    CHECK(none.reason == cmd::Reason::no_materials);
    CHECK(cmd::apply(cmd::BuildingPlace{.tool = 19}, t).reason == cmd::Reason::invalid_argument);
    CHECK(cmd::apply(cmd::BuildingPlace{.tool = 12, .variant = 9}, t).reason == cmd::Reason::invalid_argument);
    const cmd::Result occ =
        cmd::apply(cmd::BuildingPlace{.tool = 12, .variant = 0, .x = 40, .ys = 40 - 2 * kLevel, .view_level = 15}, t);
    CHECK(occ.reason == cmd::Reason::building_refused);
    CHECK(occ.code == -6);  // the ground pick does not accept a building cell
    // Demolish finds tool 12 variant 0 from the sprite.
    const cmd::Result d = cmd::apply(cmd::Demolish{.x = 40, .y = 40, .level = kLevel}, t);
    REQUIRE(d.ok());
    CHECK(w.sprite(40, 40) == 1);
    CHECK(cmd::apply(cmd::Demolish{.x = 40, .y = 40, .level = kLevel}, t).code == -7);
    // Land: buy, then the validate() copy changes nothing.
    const cmd::Result buy = cmd::apply(cmd::LandBuy{.x0 = 30, .ys0 = 24, .x1 = 31, .ys1 = 26, .view_level = 15}, t);
    REQUIRE(buy.ok());
    CHECK(buy.amount < 0);
    const auto snap = w.snapshot();
    CHECK(cmd::validate(cmd::LandSell{.x0 = 30, .ys0 = 24, .x1 = 31, .ys1 = 26, .view_level = 15}, t).ok());
    CHECK(w.snapshot() == snap);
    CHECK(cmd::apply(cmd::LandSell{.x0 = 30, .ys0 = 24, .x1 = 31, .ys1 = 26, .view_level = 15}, t, true).ok());
    CHECK(cmd::apply(cmd::LandSell{.x0 = 300}, t).reason == cmd::Reason::invalid_argument);
}

TEST_CASE("land overview: the four counts of the BAULAND window add up to the whole map", "[sim][city][buildings]") {
    BuildingWorld w;
    ct::LandOverview o = ct::land_overview(w.c);
    CHECK(o.own + o.open + o.hills + o.farmland == 128 * 128);
    const int own_before = o.own;
    // Own land is counted as own: buying a cell moves it from the open count.
    REQUIRE(w.net.map.set_cell_sprite(40, 40, kLevel, 1));
    o = ct::land_overview(w.c);
    CHECK(o.own == own_before + 1);
    // The same routine as the Filialen LAND panel.
    const std::array<std::int32_t, 4> counts = ct::land_counts(w.c);
    CHECK(counts == std::array<std::int32_t, 4>{o.own, o.open, o.hills, o.farmland});
}

TEST_CASE("land overview: scenario 5 shows no hills (1177:3630)", "[sim][city][buildings]") {
    BuildingWorld w;
    // A corner higher than its neighbours: the cells around it are hills.
    w.net.map.mh[static_cast<std::size_t>(50 * 128 + 50)] = 16;
    const ct::LandOverview normal = ct::land_overview(w.c);
    REQUIRE(normal.hills > 0);
    w.c.state.scenario = 5;
    const ct::LandOverview five = ct::land_overview(w.c);
    CHECK(five.hills == 0);
    CHECK(five.own == normal.own);
    CHECK(five.open == normal.open);
    CHECK(five.farmland == normal.farmland);
}

// --- remake extra build_over (transport.md 3.8.5g) ---

namespace {

// A city building (no subsidiary, MA bit 3 clear) at (x, y) on the ground level.
void city_building(BuildingWorld& w, int x, int y, std::uint8_t id, std::uint8_t ma = 0) {
    REQUIRE(w.net.map.set_cell_sprite(x, y, kLevel, id));
    w.net.map.ma[tr::MapLayers::index(x, y)] = ma;
}

ct::BuildingRequest request(int tool, int variant, int x, int y, int group = 0, int storeys = 0) {
    return {.tool = tool,
            .variant = variant,
            .group = group,
            .storeys = storeys,
            .remove = false,
            .x = x,
            .ys = y - 2 * kLevel,
            .view_level = 15};
}

cmd::BuildingReplace replace_cmd(int tool, int variant, int x, int y) {
    return {.tool = tool, .variant = variant, .x = x, .ys = y - 2 * kLevel, .view_level = 15};
}

}  // namespace

TEST_CASE("build over: which sprites can be replaced", "[sim][city][buildings][build_over]") {
    for (const int s : {0x93, 0x95, 0x96, 0x97, 0x98, 0xA1, 0xE0, 0xE5, 0xE8, 0xED, 0xF0, 0xF5, 0xF8, 0xFA}) {
        CHECK(ct::replaceable_sprite(s));
    }
    // Multi-cell buildings, the big towers, tool-15 objects, the airport, stations, ground and houses (buildable
    // anyway).
    for (const int s : {0x00, 0x01, 0xA2, 0xA6, 0xA7, 0xA8, 0xAA, 0xAC, 0xAE, 0xB2, 0xB4,
                        0xBA, 0xBC, 0xBD, 0xBE, 0xC8, 0xD8, 0xE6, 0xF6, 0xFB, 0x34, 0x36}) {
        CHECK_FALSE(ct::replaceable_sprite(s));
    }
}

TEST_CASE("build over: a city hotel is bought at its market value, removed and replaced",
          "[sim][city][buildings][build_over]") {
    BuildingWorld w;
    w.c.tables.set_u8(ct::kDsCategoryValue + 2 * 4, 10);  // category 4 (hotels) has a value
    city_building(w, 40, 40, 0xF1);
    w.pile(42, 40);
    // Vanilla refuses the occupied cell.
    CHECK(w.place(12, 0, 40, 40).code == -6);
    CHECK(w.sprite(40, 40) == 0xF1);

    const ct::OfferFigures f = ct::cell_offer_figures(w.c, w.state, 40, 40, 4);
    REQUIRE(f.value > 0);
    const std::int64_t cash = w.state.cash;
    const std::int32_t fees = w.state.expense_fees;
    const ct::ReplaceResult r = ct::building_replace(w.c, w.state, request(12, 0, 40, 40));
    REQUIRE(r.ok());
    REQUIRE(r.replaced.size() == 1);
    CHECK(r.replaced[0].sprite == 0xF1);
    CHECK(r.replaced[0].category == 4);
    CHECK(r.purchase == (f.value + f.commission) * 100);
    CHECK(r.replaced[0].commission == f.commission * 100);
    CHECK(r.removal == 2 * kPrice * 1000);  // the remove click of tool 12 variant 1
    CHECK(r.build.build == 2 * kPrice * 1000);
    CHECK(r.total == r.build.build + r.build.land + r.purchase + r.removal);
    CHECK(r.booked == r.total);
    CHECK(w.state.cash == cash - r.total);
    CHECK(w.state.expense_fees == fees + f.commission * 100);
    CHECK(w.sprite(40, 40) == 0xF0);
    REQUIRE(w.c.state.subs.count[4] == 1);  // the new hotel is the player's
    CHECK(w.c.state.subs.x[0] == 40);
    CHECK(w.c.state.build_over_used);
}

TEST_CASE("build over: the land price counts the replaced cell as own land", "[sim][city][buildings][build_over]") {
    BuildingWorld a;
    BuildingWorld b;
    a.pile(42, 40);
    b.pile(42, 40);
    REQUIRE(a.net.map.set_cell_sprite(40, 40, kLevel, 1));  // own land: the price the replacement must use
    city_building(b, 40, 40, 0xF1);
    const ct::BuildingResult own = a.place(12, 0, 40, 40);
    const ct::ReplaceResult over = ct::building_replace(b.c, b.state, request(12, 0, 40, 40));
    REQUIRE(own.ok());
    REQUIRE(over.ok());
    CHECK(over.build.land == own.land);
    CHECK(over.build.build == own.build);
}

TEST_CASE("build over: a city tower's removal is scaled to its storeys, MA is cleared",
          "[sim][city][buildings][build_over]") {
    BuildingWorld w;
    city_building(w, 44, 44, 0x98, 0x80 | (3 << 4) | 2);  // target 4 storeys, 3 built, not the player's
    w.pile(46, 44);
    const ct::ReplaceResult r = ct::building_replace(w.c, w.state, request(12, 0, 44, 44));
    REQUIRE(r.ok());
    REQUIRE(r.replaced.size() == 1);
    CHECK(r.replaced[0].category == 18);
    // Price word 100 x 4 x 3 storeys / (4 x height limit 6) = 50; x 1000 x 2.
    CHECK(r.removal == 2 * 50 * 1000);
    CHECK(w.sprite(44, 44) == 0xF0);
    CHECK(w.net.map.ma[tr::MapLayers::index(44, 44)] == 0);
}

TEST_CASE("build over: own buildings, track, protected objects, money and materials refuse; nothing changes",
          "[sim][city][buildings][build_over][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    const cmd::Target t{.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c, .controls = &controls};
    // The player's own hotel.
    w.pile(52, 50);
    REQUIRE(w.place(12, 0, 50, 50).ok());
    // A city hotel under a track piece, a marked (own) tower, a station sprite, a hotel without materials nearby.
    city_building(w, 60, 60, 0xF2);
    REQUIRE(w.net.map.set_track_sprite(60, 60, kLevel, 0x41));
    city_building(w, 64, 64, 0x99, 0x88);
    city_building(w, 70, 70, 0xC8);
    city_building(w, 100, 100, 0xF2);  // far from the pile at (52, 50)
    const auto snap = w.snapshot();
    const std::int64_t cash = w.state.cash;

    const cmd::Result own = cmd::apply(replace_cmd(13, 0, 50, 50), t);
    CHECK(own.reason == cmd::Reason::building_refused);
    CHECK(own.code == ct::kReplaceOwn);
    CHECK(own.message_a == 0x14);
    CHECK(own.message_b == 0x39);
    CHECK(cmd::apply(replace_cmd(13, 0, 60, 60), t).code == ct::kReplaceTrack);
    CHECK(cmd::apply(replace_cmd(13, 0, 64, 64), t).code == ct::kReplaceOwn);
    CHECK(cmd::apply(replace_cmd(13, 0, 70, 70), t).code == -6);  // not replaceable: the vanilla refusal
    CHECK(cmd::apply(replace_cmd(13, 0, 100, 100), t).reason == cmd::Reason::no_materials);
    CHECK(w.snapshot() == snap);  // the cleared cell is back: the click ran on a copy first
    CHECK(w.state.cash == cash);
    w.pile(102, 100);
    const auto with_pile = w.snapshot();
    w.state.cash = 250'000;  // enough for the building, not for building + purchase + removal
    const cmd::Result poor = cmd::apply(replace_cmd(13, 0, 100, 100), t);
    CHECK(poor.reason == cmd::Reason::cannot_afford);
    CHECK(poor.amount > 250'000);
    CHECK(w.state.cash == 250'000);
    w.state.cash = cash;
    CHECK(w.snapshot() == with_pile);
    CHECK_FALSE(w.c.state.build_over_used);
    // The editor places with its own tools.
    CHECK(cmd::apply(replace_cmd(13, 0, 100, 100), t, true).reason == cmd::Reason::invalid_argument);
    // validate() changes nothing; then the click goes through.
    const cmd::Result preview = cmd::validate(replace_cmd(13, 0, 100, 100), t);
    REQUIRE(preview.ok());
    CHECK(w.snapshot() == with_pile);
    const cmd::Result done = cmd::apply(replace_cmd(13, 0, 100, 100), t);
    REQUIRE(done.ok());
    CHECK(done.amount == preview.amount);
    CHECK(w.state.cash == cash - done.amount);
    CHECK(w.sprite(100, 100) == 0xF3);
    CHECK(w.c.state.build_over_used);
}

TEST_CASE("build over: without anything to replace it is building_place (vanilla identity)",
          "[sim][city][buildings][build_over][cmd]") {
    BuildingWorld a;
    BuildingWorld b;
    cmd::Controls ca;
    cmd::Controls cb;
    const cmd::Target ta{.state = &a.state, .rules = &a.rules, .net = &a.net, .city = &a.c, .controls = &ca};
    const cmd::Target tb{.state = &b.state, .rules = &b.rules, .net = &b.net, .city = &b.c, .controls = &cb};
    a.pile(42, 40);
    b.pile(42, 40);
    const cmd::Result place =
        cmd::apply(cmd::BuildingPlace{.tool = 12, .variant = 2, .x = 40, .ys = 40 - 2 * kLevel, .view_level = 15}, ta);
    const cmd::Result over = cmd::apply(replace_cmd(12, 2, 40, 40), tb);
    REQUIRE(place.ok());
    CHECK(over == place);
    CHECK(a.snapshot() == b.snapshot());
    CHECK(a.state.cash == b.state.cash);
    CHECK_FALSE(b.c.state.build_over_used);
    // Refusals too: the same code and message on an occupied cell that is not replaceable.
    a.lay({50, 50}, 5, 1, 0x41);
    b.lay({50, 50}, 5, 1, 0x41);
    const cmd::Result p2 =
        cmd::apply(cmd::BuildingPlace{.tool = 12, .variant = 0, .x = 50, .ys = 50 - 2 * kLevel, .view_level = 15}, ta);
    CHECK(cmd::apply(replace_cmd(12, 0, 50, 50), tb) == p2);
}

// --- remake extra P2: the sketch of a refused building (ghost-preview.md, issue #78) ---

TEST_CASE("building sketch: the building as if its site were clear, without money or materials",
          "[sim][city][buildings][ghost]") {
    BuildingWorld w;
    city_building(w, 40, 40, 0xF1);                            // a town hotel
    city_building(w, 44, 44, 0x99, 0x88);                      // the player's own tower (MA bit 3)
    city_building(w, 48, 48, 0xC8);                            // a station sprite
    w.net.tables.set_u8(0x1C32 + 0xBC, 0x84);                  // occupancy class of a house (transport.md 3.8.5g)
    REQUIRE(w.net.map.set_cell_sprite(52, 52, kLevel, 0xBC));  // a house: the build mode keeps it
    const std::int64_t cash = w.state.cash;
    // Vanilla and the editor's free click refuse the occupied cell; the sketch puts the office tower there.
    CHECK(w.place(18, 0, 40, 40, true, 0, 4).code == -6);
    const ct::BuildingResult r = ct::building_sketch(w.c, w.state, request(18, 0, 40, 40, 0, 4));
    REQUIRE(r.ok());
    CHECK(r.booked == 0);
    CHECK(w.state.cash == cash);
    CHECK(w.sprite(40, 40) == 0x98);
    CHECK(w.net.map.ma[tr::MapLayers::index(40, 40)] == (0x88 | (3 << 4)));
    // A tower there loses its storeys first; a station is cleared like any other sprite the pick does not keep.
    REQUIRE(ct::building_sketch(w.c, w.state, request(12, 0, 44, 44)).ok());
    CHECK(w.sprite(44, 44) == 0xF0);
    CHECK(w.net.map.ma[tr::MapLayers::index(44, 44)] == 0);
    REQUIRE(ct::building_sketch(w.c, w.state, request(12, 0, 48, 48)).ok());
    CHECK(w.sprite(48, 48) == 0xF0);
    // A house stays what the vanilla click replaces anyway; the result equals the free click.
    BuildingWorld v;
    v.net.tables.set_u8(0x1C32 + 0xBC, 0x84);
    REQUIRE(v.net.map.set_cell_sprite(52, 52, kLevel, 0xBC));
    REQUIRE(ct::building_sketch(w.c, w.state, request(12, 0, 52, 52)).ok());
    REQUIRE(v.place(12, 0, 52, 52, true).ok());
    CHECK(w.sprite(52, 52) == v.sprite(52, 52));
    // Track on the level still refuses: no picture.
    w.lay({60, 60}, 5, 1, 0x41);
    CHECK(ct::building_sketch(w.c, w.state, request(12, 0, 60, 60)).code == -4);
    CHECK(w.state.cash == cash);
}

// --- remake extra sp_build_over (super-projects.md 12, issue #33) ---

namespace {

constexpr int kMaglev = tr::kProjectSchwebebahn;
constexpr tr::Cell kStart{20, 6};  // S of the pick P (20, 0) with flag 1 (d = 5); the line runs to row 127

cmd::SuperProjectPick sp_pick(int build_over) {
    return {.project = kMaglev, .flag = 1, .x = 20, .y = 0, .build_over = build_over};
}

cmd::SuperProjectStart sp_start(int build_over) {
    return {.project = kMaglev, .build_over = build_over};
}

cmd::Target sp_target(BuildingWorld& w, cmd::Controls& controls) {
    return {.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c, .controls = &controls};
}

// Every cell of the line of sp_pick already own land of the player.
void own_line(BuildingWorld& w) {
    for (const tr::Cell c : tr::project_cells(w.net.tables, 1, 20, 0)) {
        REQUIRE(w.net.map.set_cell_sprite(c.x, c.y, kLevel, 1));
    }
}

}  // namespace

TEST_CASE("sp build over: the pick buys out the city's buildings on the line, ACCEPT books and clears them",
          "[sim][city][buildings][sp_build_over][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    const cmd::Target t = sp_target(w, controls);
    w.c.tables.set_u8(ct::kDsCategoryValue + 2 * 4, 10);  // hotels have a value
    w.state.cash = 500'000'000;
    const tr::Cell hotel = w.step(kStart, 5, 10);
    const tr::Cell tower = w.step(kStart, 5, 20);
    city_building(w, hotel.x, hotel.y, 0xF0);
    city_building(w, tower.x, tower.y, 0x98, 0x80 | (3 << 4) | 2);  // 3 storeys built
    const tr::Cell beside = w.step(hotel, 3, 2);  // two cells off the line (the other diagonal): not bought
    city_building(w, beside.x, beside.y, 0xF0);

    // The original refuses the line (terrain class 4 on two cells).
    const cmd::Result vanilla = cmd::apply(sp_pick(0), t);
    CHECK(vanilla.reason == cmd::Reason::position_refused);
    CHECK((vanilla.message_a == 0x16 && vanilla.message_b == 0x39));
    CHECK(w.state.super_projects[1].level == -1);

    const ct::LineBuyOut b = ct::project_line_buy_out(w.c, w.state, 1, 20, 0);
    REQUIRE(b.replaced.size() == 2);
    const ct::OfferFigures f = ct::cell_offer_figures(w.c, w.state, hotel.x, hotel.y, 4);
    REQUIRE(f.value > 0);
    CHECK((b.replaced[0].x == hotel.x && b.replaced[0].y == hotel.y && b.replaced[0].level == kLevel));
    CHECK(b.replaced[0].category == 4);
    CHECK(b.replaced[0].purchase == (f.value + f.commission) * 100);
    CHECK(b.replaced[0].removal == 2 * kPrice * 1000);  // the remove click of tool 12 variant 0
    CHECK((b.replaced[1].x == tower.x && b.replaced[1].y == tower.y && b.replaced[1].category == 18));
    CHECK(b.replaced[1].removal == 2 * 50 * 1000);  // scaled to its 3 storeys, as building_replace prices it
    CHECK(b.buildings == b.purchase + b.removal);
    CHECK(b.buildings ==
          b.replaced[0].purchase + b.replaced[0].removal + b.replaced[1].purchase + b.replaced[1].removal);
    CHECK(b.total == b.buildings + b.land.price);  // #42: the empty cells of the line join the buy-out

    // With the extra the pick is accepted; the amount is the window's total plus the buy-out; nothing is bought yet.
    const auto before = w.snapshot();
    const cmd::Result pick = cmd::apply(sp_pick(1), t);
    REQUIRE(pick.ok());
    const SuperProject& sp = w.state.super_projects[1];
    CHECK(sp.level == 4);
    CHECK(pick.amount == tr::project_total(kMaglev, sp) + b.total);
    CHECK(w.snapshot() == before);
    CHECK_FALSE(w.c.state.sp_build_over_used);

    // ACCEPT books the five lines (trains) and the buy-out like building_replace, and clears the cells.
    const std::int64_t cash = w.state.cash;
    const std::int32_t fees = w.state.expense_fees;
    const cmd::Result accept = cmd::apply(sp_start(1), t);
    REQUIRE(accept.ok());
    CHECK(accept.amount == pick.amount);
    CHECK(w.state.cash == cash - accept.amount);
    CHECK(w.state.expense_fees == fees + b.replaced[0].commission + b.replaced[1].commission);
    CHECK(sp.state == 1);
    CHECK(w.sprite(hotel.x, hotel.y) == 1);  // own land, as after buying and removing it
    CHECK(w.sprite(tower.x, tower.y) == 1);
    CHECK(w.net.map.ma[tr::MapLayers::index(tower.x, tower.y)] == 0);
    CHECK(w.sprite(beside.x, beside.y) == 0xF0);
    CHECK(w.c.state.sp_build_over_used);
    CHECK_FALSE(w.c.state.build_over_used);
}

TEST_CASE(
    "sp build over: construction runs over the bought cells; a building that grows later waits as in the original",
    "[sim][city][buildings][sp_build_over]") {
    BuildingWorld w;
    cmd::Controls controls;
    const cmd::Target t = sp_target(w, controls);
    w.state.cash = 500'000'000;
    const tr::Cell hotel = w.step(kStart, 5, 3);
    city_building(w, hotel.x, hotel.y, 0xF0);
    REQUIRE(cmd::apply(sp_pick(1), t).ok());
    REQUIRE(cmd::apply(sp_start(1), t).ok());
    const SuperProject& sp = w.state.super_projects[1];
    // After ACCEPT a building stands on a later cell of the line anyway (the bought own land keeps the town's growth
    // away, 1.3; here it is set directly).
    const tr::Cell late = w.step(kStart, 5, 8);
    city_building(w, late.x, late.y, 0xF0);
    int hx = sp.hx;
    int hy = sp.hy;
    int built = 0;
    int res = 0;
    for (int day = 0; day < 20 && (res = tr::project_build_step(w.net, kMaglev, 1, hx, hy, sp.level)) == 0; ++day) {
        ++built;
    }
    CHECK(built == 7);  // through the bought cell 3, up to the cell before the new building
    CHECK(res == -1);
    CHECK(w.step(kStart, 5, 7) == tr::Cell{hx, hy});
    CHECK(w.piece(hotel.x, hotel.y, 4) != tr::kNoSprite);  // the guideway over the bought cell
    const tr::Cell land = w.step(kStart, 5, 5);            // a bought empty cell (#42): built over, still own land
    CHECK(w.piece(land.x, land.y, 4) != tr::kNoSprite);
    CHECK(w.sprite(land.x, land.y) == 1);
}

TEST_CASE("sp build over: protected objects on the line still refuse the pick; nothing is bought",
          "[sim][city][buildings][sp_build_over][cmd]") {
    enum class Obstacle { own_hotel, track, station, multi_cell, own_tower };
    for (const Obstacle o :
         {Obstacle::own_hotel, Obstacle::track, Obstacle::station, Obstacle::multi_cell, Obstacle::own_tower}) {
        INFO("obstacle " << static_cast<int>(o));
        BuildingWorld w;
        cmd::Controls controls;
        const cmd::Target t = sp_target(w, controls);
        w.state.cash = 500'000'000;
        const tr::Cell hotel = w.step(kStart, 5, 5);  // buyable
        city_building(w, hotel.x, hotel.y, 0xF0);
        const tr::Cell p = w.step(kStart, 5, 12);
        switch (o) {
            case Obstacle::own_hotel:
                w.pile(p.x + 2, p.y);
                REQUIRE(w.place(12, 0, p.x, p.y).ok());  // the player's: a subsidiary at the cell
                break;
            case Obstacle::track:
                city_building(w, p.x, p.y, 0xF0);
                REQUIRE(w.net.map.set_track_sprite(p.x, p.y, kLevel, 0x41));
                break;
            case Obstacle::station:
                city_building(w, p.x, p.y, 0xC8);
                break;
            case Obstacle::multi_cell:
                w.net.tables.set_u8(0x1C32 + 0xAA, 0x8B);  // a tool-11 piece (land class of the original)
                city_building(w, p.x, p.y, 0xAA);
                break;
            case Obstacle::own_tower:
                city_building(w, p.x, p.y, 0x99, 0x88);  // MA bit 3: built or bought by the player
                break;
        }
        const ct::LineBuyOut b = ct::project_line_buy_out(w.c, w.state, 1, 20, 0);
        REQUIRE(b.replaced.size() == 1);  // only the city's hotel
        CHECK(b.replaced[0].x == hotel.x);
        const auto before = w.snapshot();
        const cmd::Result pick = cmd::apply(sp_pick(1), t);
        CHECK(pick.reason == cmd::Reason::position_refused);
        CHECK((pick.message_a == 0x16 && pick.message_b == 0x39));
        CHECK(w.state.super_projects[1].level == -1);
        // ACCEPT after the refused pick: the original's refusal, nothing bought or booked.
        const cmd::Result accept = cmd::apply(sp_start(1), t);
        CHECK(accept.reason == cmd::Reason::position_refused);
        CHECK(w.snapshot() == before);
        CHECK(w.state.super_projects[1].state == 0);
        CHECK_FALSE(w.c.state.sp_build_over_used);
    }
}

TEST_CASE("sp build over: without buildings or empty land on the line the extra is the original's pick and ACCEPT",
          "[sim][city][buildings][sp_build_over][cmd]") {
    BuildingWorld a;
    BuildingWorld b;
    cmd::Controls ca;
    cmd::Controls cb;
    const cmd::Target ta = sp_target(a, ca);
    const cmd::Target tb = sp_target(b, cb);
    for (BuildingWorld* w : {&a, &b}) {
        w->state.cash = 500'000'000;
        own_line(*w);                                                // nothing left to buy (#42)
        const tr::Cell off = w->step(w->step(kStart, 5, 10), 3, 3);  // a city hotel beside the line
        city_building(*w, off.x, off.y, 0xF0);
    }
    const cmd::Result pa = cmd::apply(sp_pick(0), ta);
    const cmd::Result pb = cmd::apply(sp_pick(1), tb);
    REQUIRE(pa.ok());
    CHECK(pb == pa);
    CHECK(b.state.super_projects == a.state.super_projects);
    const cmd::Result sa = cmd::apply(sp_start(0), ta);
    const cmd::Result sb = cmd::apply(sp_start(1), tb);
    REQUIRE(sa.ok());
    CHECK(sb == sa);
    CHECK(b.snapshot() == a.snapshot());
    CHECK(b.state.super_projects == a.state.super_projects);
    CHECK_FALSE(b.c.state.sp_build_over_used);
    // A refusal for a protected object is the original's too.
    BuildingWorld c;
    BuildingWorld d;
    cmd::Controls cc;
    cmd::Controls cd;
    for (BuildingWorld* w : {&c, &d}) {
        const tr::Cell p = w->step(kStart, 5, 9);
        city_building(*w, p.x, p.y, 0xC8);
    }
    CHECK(cmd::apply(sp_pick(1), sp_target(d, cd)) == cmd::apply(sp_pick(0), sp_target(c, cc)));
    CHECK(d.state.super_projects == c.state.super_projects);
    // The editor's free commands have no extra; the direction buttons alone take it like the pick.
    CHECK(cmd::apply(sp_pick(1), tb, true).reason == cmd::Reason::invalid_argument);
    CHECK(cmd::apply(sp_start(1), tb, true).reason == cmd::Reason::invalid_argument);
    CHECK(cmd::apply(cmd::SuperProjectPick{.project = 0, .flag = 1, .build_over = 2}, tb).reason ==
          cmd::Reason::invalid_argument);
    const cmd::Target no_city{.state = &b.state, .rules = &b.rules, .net = &b.net, .controls = &cb};
    CHECK(
        cmd::apply(cmd::SuperProjectPick{.project = 0, .flag = 1, .x = 20, .y = 0, .build_over = 1}, no_city).reason ==
        cmd::Reason::unavailable);
}

TEST_CASE("sp build over: the buy-out joins the total; a wrapped vanilla total is refused, never credited (#79)",
          "[sim][city][buildings][sp_build_over][cmd]") {
    for (const bool fix : {false, true}) {
        INFO("fix.construction.super_project_cost " << fix);
        BuildingWorld w;
        cmd::Controls controls;
        const cmd::Target t = sp_target(w, controls);
        w.net.rules.fix.super_project_cost = fix;
        w.c.tables.set_u8(ct::kDsCategoryValue + 2 * 4, 10);
        w.state.cash = 1'000'000'000;
        const tr::Cell hotel = w.step(kStart, 5, 10);
        city_building(w, hotel.x, hotel.y, 0xF0);
        REQUIRE(cmd::apply(sp_pick(1), t).ok());
        // The Berlin lines (super-projects.md 4.4): their i16 sum 42,019 wraps in the original.
        SuperProject& sp = w.state.super_projects[1];
        sp.lines = {702, 3450, 16525, 17587, 3755};
        const std::int32_t lines = tr::project_total(kMaglev, sp, fix);
        CHECK(lines == (fix ? 42'019 * 3'750 : -88'188'750));
        const ct::LineBuyOut b = ct::project_line_buy_out(w.c, w.state, 1, 20, 0);
        REQUIRE(b.total > 0);
        const std::int64_t cash = w.state.cash;
        const auto before = w.snapshot();
        const cmd::Result accept = cmd::apply(sp_start(1), t);
        if (!fix) {
            // The owner's case of issue #79: -88,188,750 + buy-out booked as a credit of about 850 million DM.
            CHECK(accept.reason == cmd::Reason::position_refused);
            CHECK((accept.message_a == 0x16 && accept.message_b == 0x39));
            CHECK(w.state.cash == cash);
            CHECK(sp.state == 0);
            CHECK(w.snapshot() == before);  // nothing bought or cleared
            CHECK_FALSE(w.c.state.sp_build_over_used);
            continue;
        }
        REQUIRE(accept.ok());
        CHECK(accept.amount == lines + b.total);
        CHECK(w.state.cash == cash - accept.amount);
    }
}

TEST_CASE("sp build over: ACCEPT never increases cash, for every fix option / extra / buy-out combination (#79)",
          "[sim][city][buildings][sp_build_over][cmd]") {
    const std::array<std::array<std::int16_t, 5>, 3> line_sets{{
        {81, 990, 2805, 3183, 697},                                   // Como capture: no wrap
        {702, 3450, 16525, 17587, 3755},                              // Berlin: the i16 sum wraps
        tr::super_project_cost(kMaglev, 128, 1920, 768, true).lines,  // the largest lines of the fix option
    }};
    for (const bool fix : {false, true}) {
        for (const int extra : {0, 1}) {
            for (const bool building : {false, true}) {
                for (const bool land : {false, true}) {  // #42: the line's empty cells are bought too
                    for (std::size_t k = 0; k < line_sets.size(); ++k) {
                        for (const std::int32_t start : {0, 50'000'000, 1'000'000'000, kCashMax}) {
                            INFO("fix " << fix << ", extra " << extra << ", building " << building << ", land " << land
                                        << ", lines " << k << ", cash " << start);
                            BuildingWorld w;
                            cmd::Controls controls;
                            const cmd::Target t = sp_target(w, controls);
                            w.net.rules.fix.super_project_cost = fix;
                            w.c.tables.set_u8(ct::kDsCategoryValue + 2 * 4, 10);
                            if (!land) {
                                own_line(w);
                            }
                            if (building) {
                                const tr::Cell hotel = w.step(kStart, 5, 10);
                                city_building(w, hotel.x, hotel.y, 0xF0);
                            }
                            const cmd::Result picked = cmd::apply(sp_pick(extra), t);
                            if (!picked.ok()) {
                                CHECK((building && extra == 0));  // the original refuses the line with the hotel
                                continue;
                            }
                            SuperProject& sp = w.state.super_projects[1];
                            sp.lines = line_sets[k];
                            w.state.cash = start;
                            const std::int32_t land_before = w.state.land;
                            const std::int32_t lines = tr::project_total(kMaglev, sp, fix);
                            const city::LineBuyOut b = city::project_line_buy_out(w.c, w.state, 1, 20, 0);
                            CHECK(b.land.cells.empty() == !land);
                            CHECK((b.buildings >= 0 && b.land.price >= 0 && b.total == b.buildings + b.land.price));
                            const bool bought = extra != 0 && !b.empty();
                            const cmd::Result accept = cmd::apply(sp_start(extra), t);
                            if (!fix && !bought && lines < 0) {
                                REQUIRE(accept.ok());  // the original's quirk 2 (fix option off, nothing bought)
                                CHECK(w.state.cash == sat_add(start, -static_cast<std::int64_t>(lines)));
                                continue;
                            }
                            CHECK(w.state.cash <= start);
                            if (accept.ok()) {
                                CHECK(accept.amount >= 0);
                                CHECK(w.state.cash == start - accept.amount);
                                CHECK(w.c.state.sp_build_over_used == bought);
                                // The booked parts (lines, buildings, land) add up to the charge.
                                CHECK(accept.amount == lines + (bought ? b.total : 0));
                                CHECK(w.state.land == land_before + (bought ? b.land.price : 0));
                            } else {
                                CHECK(w.state.cash == start);
                                CHECK(sp.state == 0);
                                CHECK_FALSE(w.c.state.sp_build_over_used);
                            }
                        }
                    }
                }
            }
        }
    }
}

// --- issue #42: sp_build_over also buys the empty cells of the line ---

TEST_CASE("sp build over: ACCEPT buys the line's empty cells as own land at the land tool's price",
          "[sim][city][buildings][sp_build_over][sp_land][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    const cmd::Target t = sp_target(w, controls);
    w.state.cash = 500'000'000;
    w.state.land = 1'000;
    const tr::Cell hotel = w.step(kStart, 5, 10);  // a building: bought by the building part, not as land
    city_building(w, hotel.x, hotel.y, 0xF0);
    const tr::Cell house = w.step(kStart, 5, 4);  // small houses: not empty, left as they are
    city_building(w, house.x, house.y, 0xBD);
    const tr::Cell tracked = w.step(kStart, 5, 6);  // track on the ground level: not empty
    REQUIRE(w.net.map.set_track_sprite(tracked.x, tracked.y, kLevel, 0x41));
    const tr::Cell owned = w.step(kStart, 5, 8);  // already own land
    REQUIRE(w.net.map.set_cell_sprite(owned.x, owned.y, kLevel, 1));

    // The expected cells and the land tool's price (transport.md 3.8.5f) as one drag over them.
    std::vector<ct::LandCell> want;
    std::int32_t sum = 0;
    for (const tr::Cell c : tr::project_cells(w.net.tables, 1, 20, 0)) {
        if (c == hotel || c == house || c == tracked || c == owned) {
            continue;
        }
        want.push_back({.x = c.x, .y = c.y, .level = kLevel});
        sum += 2 * ct::land_price(w.c, c.x, c.y, 1, 1);
    }
    REQUIRE(want.size() > 100);
    const std::int32_t price = (sum <= 0 ? 100 : sum) * 5 / 4;
    const ct::LineBuyOut b = ct::project_line_buy_out(w.c, w.state, 1, 20, 0);
    CHECK(b.land.cells == want);
    CHECK(b.land.price == price);
    CHECK(ct::project_line_land(w.c, w.state, 1, 20, 0).cells == want);
    REQUIRE(b.replaced.size() == 1);
    CHECK(b.total == b.buildings + price);

    // The pick shows it in the amount, buys nothing yet.
    const auto before = w.snapshot();
    const cmd::Result pick = cmd::apply(sp_pick(1), t);
    REQUIRE(pick.ok());
    const SuperProject& sp = w.state.super_projects[1];
    CHECK(pick.amount == tr::project_total(kMaglev, sp) + b.buildings + price);
    CHECK(w.snapshot() == before);
    CHECK(w.state.land == 1'000);

    // ACCEPT books the land like the land tool (cash and land assets) and makes the cells own land.
    const std::int64_t cash = w.state.cash;
    const cmd::Result accept = cmd::apply(sp_start(1), t);
    REQUIRE(accept.ok());
    CHECK(accept.amount == pick.amount);
    CHECK(w.state.cash == cash - accept.amount);
    CHECK(w.state.land == 1'000 + price);
    for (const ct::LandCell& c : want) {
        REQUIRE(w.sprite(c.x, c.y) == 1);
    }
    CHECK(w.sprite(hotel.x, hotel.y) == 1);
    CHECK(w.sprite(house.x, house.y) == 0xBD);
    CHECK(w.sprite(tracked.x, tracked.y) == 0);
    CHECK(w.piece(tracked.x, tracked.y) == 0x41);
    CHECK(ct::project_line_land(w.c, w.state, 1, 20, 0).cells.empty());  // nothing left to buy
    CHECK(w.c.state.sp_build_over_used);
}

TEST_CASE("sp build over: a line with only empty land buys it and marks the game; the extra off buys nothing",
          "[sim][city][buildings][sp_build_over][sp_land][cmd]") {
    BuildingWorld a;  // extra off: the original
    BuildingWorld b;  // extra on
    cmd::Controls ca;
    cmd::Controls cb;
    const cmd::Target ta = sp_target(a, ca);
    const cmd::Target tb = sp_target(b, cb);
    a.state.cash = b.state.cash = 500'000'000;
    const ct::LineLand land = ct::project_line_land(b.c, b.state, 1, 20, 0);
    REQUIRE_FALSE(land.cells.empty());
    REQUIRE(land.price > 0);
    const cmd::Result pa = cmd::apply(sp_pick(0), ta);
    const cmd::Result pb = cmd::apply(sp_pick(1), tb);
    REQUIRE(pa.ok());
    REQUIRE(pb.ok());
    CHECK(b.state.super_projects == a.state.super_projects);  // the level rule and the cost lines are the original's
    CHECK(pb.amount == pa.amount + land.price);
    const cmd::Result sa = cmd::apply(sp_start(0), ta);
    const cmd::Result sb = cmd::apply(sp_start(1), tb);
    REQUIRE(sa.ok());
    REQUIRE(sb.ok());
    CHECK(sa.amount == tr::project_total(kMaglev, a.state.super_projects[1]));
    CHECK(sb.amount == sa.amount + land.price);
    CHECK(b.state.cash == a.state.cash - land.price);
    CHECK(b.state.land == a.state.land + land.price);
    // Vanilla: the line's cells stay as they were, no land assets, the game not marked.
    for (const ct::LandCell& c : land.cells) {
        REQUIRE(a.sprite(c.x, c.y) == 0);
    }
    CHECK(a.state.land == 0);
    CHECK_FALSE(a.c.state.sp_build_over_used);
    CHECK(b.c.state.sp_build_over_used);
    CHECK(b.sprite(land.cells.front().x, land.cells.front().y) == 1);
    // ACCEPT tests the cash with the land: GESAMT alone fits, GESAMT + land does not.
    BuildingWorld c;
    cmd::Controls cc;
    const cmd::Target tc = sp_target(c, cc);
    REQUIRE(cmd::apply(sp_pick(1), tc).ok());
    c.state.cash = tr::project_total(kMaglev, c.state.super_projects[1]) + land.price - 1;
    const auto c_before = c.snapshot();
    CHECK(cmd::apply(sp_start(1), tc).reason == cmd::Reason::cannot_afford);
    CHECK(c.snapshot() == c_before);
    CHECK(c.state.super_projects[1].state == 0);
}

TEST_CASE("sp build over: the player's own object on the bought line stops the construction as in the original",
          "[sim][city][buildings][sp_build_over][sp_land]") {
    BuildingWorld w;
    cmd::Controls controls;
    const cmd::Target t = sp_target(w, controls);
    w.state.cash = 500'000'000;
    REQUIRE(cmd::apply(sp_pick(1), t).ok());
    REQUIRE(cmd::apply(sp_start(1), t).ok());
    const SuperProject& sp = w.state.super_projects[1];
    // The player builds a hotel on a bought cell ahead of the head (own land: the vanilla building tool takes it).
    const tr::Cell p = w.step(kStart, 5, 6);
    REQUIRE(w.sprite(p.x, p.y) == 1);
    w.pile(p.x + 2, p.y);
    REQUIRE(w.place(12, 0, p.x, p.y).ok());
    int hx = sp.hx;
    int hy = sp.hy;
    int res = 0;
    int built = 0;
    for (int day = 0; day < 20 && (res = tr::project_build_step(w.net, kMaglev, 1, hx, hy, sp.level)) == 0; ++day) {
        ++built;
    }
    CHECK(built == 5);  // up to the cell before the hotel
    CHECK(res == -1);   // the halt of 5.3: no change, tried again on the next working day
    CHECK(w.step(kStart, 5, 5) == tr::Cell{hx, hy});
    CHECK(tr::project_build_step(w.net, kMaglev, 1, hx, hy, sp.level) == -1);
    // Removed again, the construction resumes by itself.
    REQUIRE(w.remove(12, 0, p.x, p.y).ok());
    CHECK(tr::project_build_step(w.net, kMaglev, 1, hx, hy, sp.level) == 0);
    CHECK(w.step(kStart, 5, 6) == tr::Cell{hx, hy});
}

// --- the remake's demolish tool (transport.md 3.8.5h, issue #81) ---

namespace {

cmd::BuildingDemolish demolish_cmd(int x, int y) {
    return {.x = x, .ys = y - 2 * kLevel, .view_level = 15};
}

cmd::Target demolish_target(BuildingWorld& w, cmd::Controls& controls) {
    return {.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c, .controls = &controls};
}

}  // namespace

TEST_CASE("demolish: the player's own hotel goes with its own tool's ENTFERNEN price",
          "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    BuildingWorld v;  // the same game, removed with the hotel tool's ENTFERNEN
    for (BuildingWorld* x : {&w, &v}) {
        x->pile(42, 40);
        REQUIRE(x->place(12, 0, 40, 40).ok());
    }
    const ct::BuildingResult vanilla = v.remove(12, 0, 40, 40);
    REQUIRE(vanilla.ok());
    REQUIRE(vanilla.booked > 0);
    cmd::Controls controls;
    const cmd::Target t = demolish_target(w, controls);
    const ct::DemolishResult plan = ct::demolish_target(w.c, w.state, 40, 40 - 2 * kLevel, 15);
    CHECK(plan.target == ct::DemolishTarget::own);
    CHECK(plan.total == vanilla.booked);
    REQUIRE(plan.cells.size() == 1);
    CHECK(plan.cells[0] == tr::Cell{40, 40});
    const cmd::Result r = cmd::apply(demolish_cmd(40, 40), t);
    REQUIRE(r.ok());
    CHECK(r.amount == vanilla.booked);
    CHECK(w.state.cash == v.state.cash);
    CHECK(w.sprite(40, 40) == 1);  // own land, as after ENTFERNEN
    CHECK(w.c.state.subs.count[4] == 0);
    CHECK(w.snapshot() == v.snapshot());
    CHECK_FALSE(w.c.state.demolish_used);  // the original's own removal: no remake marking
}

TEST_CASE("demolish: a two-by-two airport goes from any of its cells", "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    w.c.tables.set_u8(ct::kDsFootprints + (0xBA - 0xA8), 0x22);
    static constexpr std::array<std::uint16_t, 4> kPieces{0xBA, 0xC0, 0xC1, 0xC2};  // pieces no tool names alone
    for (std::uint32_t i = 0; i < kPieces.size(); ++i) {
        w.c.tables.set_u16(ct::kDsPieces + 2 * i, kPieces[i]);
    }
    w.pile(76, 70);
    REQUIRE(w.place(ct::kAirportTool, 0, 70, 70).ok());
    const tr::Cell far = w.step(w.step({70, 70}, 5), 3);
    REQUIRE(w.sprite(far.x, far.y) == 0xC2);
    cmd::Controls controls;
    const std::int64_t cash = w.state.cash;
    const cmd::Result r = cmd::apply(demolish_cmd(far.x, far.y), demolish_target(w, controls));
    REQUIRE(r.ok());
    CHECK(r.amount > 0);
    CHECK(w.state.cash == cash - r.amount);
    CHECK(w.c.state.stats.airport == 0);
    for (const tr::Cell c : {tr::Cell{70, 70}, w.step({70, 70}, 3), w.step({70, 70}, 5), far}) {
        CHECK(w.sprite(c.x, c.y) == 1);
    }
}

TEST_CASE("demolish: a town hotel is bought out at the build-over price and removed",
          "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    w.c.tables.set_u8(ct::kDsCategoryValue + 2 * 4, 10);  // category 4 (hotels) has a value
    city_building(w, 40, 40, 0xF1);
    const ct::OfferFigures f = ct::cell_offer_figures(w.c, w.state, 40, 40, 4);
    REQUIRE(f.value > 0);
    const std::int64_t cash = w.state.cash;
    const std::int32_t fees = w.state.expense_fees;
    cmd::Controls controls;
    const cmd::Target t = demolish_target(w, controls);
    // The price the tool shows before the click: the same as validate() and building_replace's parts.
    const cmd::Result preview = cmd::validate(demolish_cmd(40, 40), t);
    REQUIRE(preview.ok());
    const std::int32_t purchase = (f.value + f.commission) * 100;
    const std::int32_t removal = 2 * kPrice * 1000;  // the remove click of tool 12 variant 1
    CHECK(preview.amount == purchase + removal);
    CHECK(w.sprite(40, 40) == 0xF1);
    const cmd::Result r = cmd::apply(demolish_cmd(40, 40), t);
    REQUIRE(r.ok());
    CHECK(r.amount == purchase + removal);
    CHECK(w.state.cash == cash - r.amount);
    CHECK(w.state.expense_fees == fees + f.commission * 100);
    CHECK(w.sprite(40, 40) == 1);  // own land now
    CHECK(w.c.state.subs.count[4] == 0);
    CHECK(w.c.state.demolish_used);
    CHECK_FALSE(w.c.state.build_over_used);
}

TEST_CASE("demolish: track, ground, stations, other kinds and short cash refuse with the original's messages",
          "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    const cmd::Target t = demolish_target(w, controls);
    city_building(w, 60, 60, 0xF2);
    REQUIRE(w.net.map.set_track_sprite(60, 60, kLevel, 0x41));
    city_building(w, 70, 70, 0xC8);  // a station sprite
    city_building(w, 80, 80, 0xF2);
    REQUIRE(w.net.map.set_cell_sprite(90, 90, kLevel, 0xAA));  // an amusement park nobody owns
    const auto snap = w.snapshot();
    const std::int64_t cash = w.state.cash;

    const cmd::Result track = cmd::apply(demolish_cmd(60, 60), t);
    CHECK(track.reason == cmd::Reason::building_refused);
    CHECK(track.code == ct::kReplaceTrack);
    CHECK(track.message_a == 0x14);
    CHECK(track.message_b == 0x39);
    for (const int xy : {70, 100}) {  // a station; plain ground
        const cmd::Result r = cmd::apply(demolish_cmd(xy, xy), t);
        CHECK(r.reason == cmd::Reason::building_refused);
        CHECK(r.message_a == 0x14);
        CHECK(r.message_b == 0x28);
    }
    const cmd::Result park = cmd::apply(demolish_cmd(90, 90), t);
    CHECK(park.reason == cmd::Reason::building_refused);
    CHECK(park.message_b == 0x2E);  // the remove click's own refusal (no subsidiary there)
    CHECK(w.snapshot() == snap);
    CHECK(w.state.cash == cash);

    w.state.cash = 1'000;
    const auto poor_snap = w.snapshot();
    const cmd::Result poor = cmd::apply(demolish_cmd(80, 80), t);
    CHECK(poor.reason == cmd::Reason::cannot_afford);
    CHECK(poor.amount > 1'000);  // the price, shown in the box also on a cash refusal
    CHECK(w.snapshot() == poor_snap);
    CHECK_FALSE(w.c.state.demolish_used);
}

// --- tweak.demolish_town (issue #191): the town's houses, fields and buildings nobody owns ---

namespace {

void demolish_town(BuildingWorld& w, bool modern = true, bool on = true) {
    w.net.rules.modern_construction = modern;
    w.net.rules.tweak.demolish_town = on;
}

// The land tool's price of one drag over `cells` (transport.md 3.8.5f; no mod filter in these worlds).
std::int32_t land_price_of(BuildingWorld& w, const std::vector<tr::Cell>& cells) {
    std::int64_t sum = 0;
    for (const tr::Cell c : cells) {
        sum += 2 * static_cast<std::int64_t>(tr::land_price(w.net, c.x, c.y, 1, 1));
    }
    return static_cast<std::int32_t>((sum <= 0 ? 100 : sum) * 5 / 4);
}

// The town's figures as the load-time rebuild counts them from the map (city-and-market.md 1.9).
struct TownFigures {
    std::uint16_t population = 0;
    std::uint16_t farming = 0;  // distribution percentage of the fields (c4)
};
TownFigures town_figures(BuildingWorld& w) {
    ct::rebuild_on_load(w.c, w.state);
    return {.population = w.c.state.stats.population, .farming = w.c.state.stats.distribution[0]};
}

// A factory of the map nobody owns: tool 10 variant 0, 2 x 2 pieces anchored at (x, y), no subsidiary.
std::vector<tr::Cell> map_factory(BuildingWorld& w, int x, int y) {
    w.c.tables.set_u8(ct::kDsFootprints + 0, 0x22);
    static constexpr std::array<std::uint16_t, 4> kPieces{0xA8, 0x10, 0x11, 0x37};
    for (std::uint32_t i = 0; i < kPieces.size(); ++i) {
        w.c.tables.set_u16(ct::kDsPieces + 2 * i, kPieces[i]);
    }
    w.c.tables.set_u16(ct::kDsPieces + 2 * 4, 0xBA);  // the airport's piece moves behind the factory's four
    const tr::Cell a{x, y};
    const std::vector<tr::Cell> cells{a, w.step(a, 3), w.step(a, 5), w.step(w.step(a, 5), 3)};
    for (std::size_t i = 0; i < cells.size(); ++i) {
        REQUIRE(w.net.map.set_cell_sprite(cells[i].x, cells[i].y, kLevel, static_cast<std::uint8_t>(kPieces[i])));
    }
    return cells;
}

}  // namespace

TEST_CASE("demolish town: Classic and the switch off keep the original refusal",
          "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    city_building(w, 40, 40, 0xBD);
    city_building(w, 50, 50, 0xB3);
    const std::vector<tr::Cell> factory = map_factory(w, 70, 70);
    cmd::Controls controls;
    const cmd::Target t = demolish_target(w, controls);
    const auto snap = w.snapshot();
    const std::int64_t cash = w.state.cash;
    for (const auto& [modern, on] : {std::pair{false, false}, std::pair{false, true}, std::pair{true, false}}) {
        CAPTURE(modern, on);
        demolish_town(w, modern, on);
        CHECK_FALSE(ct::demolish_town_on(w.net.rules));
        for (const int xy : {40, 50}) {
            const cmd::Result r = cmd::apply(demolish_cmd(xy, xy), t);
            CHECK(r.reason == cmd::Reason::building_refused);
            CHECK(r.message_a == 0x14);
            CHECK(r.message_b == 0x28);  // BEDAURE, DIESE OPERATION KÖNNEN SIE NICHT DURCHFÜHREN
            CHECK(ct::demolish_target(w.c, w.state, xy, xy - 2 * kLevel, 15).target == ct::DemolishTarget::none);
        }
        const cmd::Result f = cmd::apply(demolish_cmd(factory[0].x, factory[0].y), t);
        CHECK(f.reason == cmd::Reason::building_refused);
        CHECK(f.message_b == 0x2E);  // the remove click's own refusal: not the player's
    }
    CHECK(w.snapshot() == snap);
    CHECK(w.state.cash == cash);
    CHECK_FALSE(w.c.state.demolish_town_used);
}

TEST_CASE("demolish town: a house goes for its land price plus the house removal, the town loses its residents",
          "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    demolish_town(w);
    w.c.tables.set_u8(ct::kDsBlockWeights + 0xBD, 19);  // a small house counts as housing c0
    w.c.tables.set_u8(ct::kDsBlockWeights + 0xBC, 19);
    city_building(w, 40, 40, 0xBD);
    city_building(w, 46, 40, 0xBC);
    const TownFigures before = town_figures(w);
    REQUIRE(before.population > 0);
    cmd::Controls controls;
    const cmd::Target t = demolish_target(w, controls);
    for (const int x : {40, 46}) {
        CAPTURE(x);
        const std::int32_t land = land_price_of(w, {{x, 40}});
        const std::int32_t removal = 2 * kPrice * 1000;  // the remove click of tool 17 (Häuser 1 / 3)
        const ct::DemolishResult plan = ct::demolish_target(w.c, w.state, x, 40 - 2 * kLevel, 15);
        CHECK(plan.target == ct::DemolishTarget::neutral);
        CHECK(plan.cells == std::vector<tr::Cell>{{x, 40}});
        CHECK(plan.total == land + removal);
        const cmd::Result preview = cmd::validate(demolish_cmd(x, 40), t);
        REQUIRE(preview.ok());
        CHECK(preview.amount == land + removal);
        const std::int64_t cash = w.state.cash;
        const std::int32_t land_assets = w.state.land;
        const cmd::Result r = cmd::apply(demolish_cmd(x, 40), t);
        REQUIRE(r.ok());
        CHECK(r.amount == preview.amount);
        CHECK(w.state.cash == cash - preview.amount);
        CHECK(w.state.land == land_assets + land);
        CHECK(w.sprite(x, 40) == 1);  // plain flat land, now the player's
    }
    CHECK(town_figures(w).population < before.population);
    CHECK(town_figures(w).population == 0);
    CHECK(w.c.state.demolish_town_used);
    CHECK_FALSE(w.c.state.demolish_used);
    CHECK_FALSE(w.c.state.build_over_used);
}

TEST_CASE("demolish town: a field goes for its land price, the farming share drops",
          "[sim][city][buildings][demolish]") {
    BuildingWorld w;
    demolish_town(w);
    w.c.tables.set_u8(ct::kDsBlockWeights + 0xB3, 255);  // agriculture c4, the most one cell gives
    city_building(w, 50, 50, 0xB3);
    const TownFigures before = town_figures(w);
    REQUIRE(before.farming > 0);
    const std::int32_t land = land_price_of(w, {{50, 50}});
    const std::int64_t cash = w.state.cash;
    const ct::DemolishResult r = ct::building_demolish(w.c, w.state, 50, 50 - 2 * kLevel, 15, false);
    REQUIRE(r.ok());
    CHECK(r.target == ct::DemolishTarget::neutral);
    CHECK(r.land == land);
    CHECK(r.bought.removal == 0);  // nothing stands on a field
    CHECK(r.booked == land);
    CHECK(w.state.cash == cash - land);
    CHECK(w.sprite(50, 50) == 1);
    CHECK(town_figures(w).farming == 0);
}

TEST_CASE("demolish town: a map factory goes whole from any of its cells", "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    const std::vector<tr::Cell> cells = map_factory(w, 70, 70);
    for (const std::uint32_t s : {0xA8U, 0x10U, 0x11U, 0x37U}) {
        w.c.tables.set_u8(ct::kDsBlockWeights + s, 40 + 19);  // business / transport c2
    }
    demolish_town(w);
    const TownFigures before = town_figures(w);
    REQUIRE(before.population > 0);
    cmd::Controls controls;
    const cmd::Target t = demolish_target(w, controls);
    const ct::DemolishResult plan = ct::demolish_target(w.c, w.state, cells[3].x, cells[3].y - 2 * kLevel, 15);
    REQUIRE(plan.target == ct::DemolishTarget::neutral);
    CHECK(plan.cells == cells);
    const std::int32_t land = land_price_of(w, cells);
    const std::int32_t removal = 2 * kPrice * 1000;  // the factory's own remove click, once
    CHECK(plan.total == land + removal);
    const cmd::Result preview = cmd::validate(demolish_cmd(cells[3].x, cells[3].y), t);
    REQUIRE(preview.ok());
    CHECK(preview.amount == land + removal);
    const std::int64_t cash = w.state.cash;
    const cmd::Result r = cmd::apply(demolish_cmd(cells[3].x, cells[3].y), t);
    REQUIRE(r.ok());
    CHECK(r.amount == preview.amount);
    CHECK(w.state.cash == cash - preview.amount);
    for (const tr::Cell c : cells) {
        CHECK(w.sprite(c.x, c.y) == 1);
    }
    CHECK(w.c.state.subs.count[0] == 0);
    CHECK(town_figures(w).population == 0);
    CHECK(w.c.state.demolish_town_used);
}

TEST_CASE("demolish town: track, the player's buildings, short cash and the free run",
          "[sim][city][buildings][demolish]") {
    BuildingWorld w;
    demolish_town(w);
    city_building(w, 40, 40, 0xBD);
    REQUIRE(w.net.map.set_track_sprite(40, 40, kLevel, 0x41));
    city_building(w, 50, 50, 0xBC);
    w.pile(62, 60);
    REQUIRE(w.place(12, 0, 60, 60).ok());  // the player's hotel: its own ENTFERNEN, not the switch
    w.state.cash = 1'000;
    const auto snap = w.snapshot();

    const ct::DemolishResult track = ct::building_demolish(w.c, w.state, 40, 40 - 2 * kLevel, 15, false);
    CHECK(track.target == ct::DemolishTarget::neutral);
    CHECK(track.code == ct::kReplaceTrack);
    CHECK(track.message == tr::Message{.a = 0x14, .b = 0x39});
    CHECK(ct::demolish_target(w.c, w.state, 60, 60 - 2 * kLevel, 15).target == ct::DemolishTarget::own);

    const ct::DemolishResult poor = ct::building_demolish(w.c, w.state, 50, 50 - 2 * kLevel, 15, false);
    CHECK(poor.refused_cash);
    CHECK(poor.total > 1'000);
    CHECK(w.snapshot() == snap);

    // The ghost's free run clears the cell and books nothing.
    const ct::DemolishResult free = ct::building_demolish(w.c, w.state, 50, 50 - 2 * kLevel, 15, true);
    REQUIRE(free.ok());
    CHECK(free.booked == 0);
    CHECK(w.state.cash == 1'000);
    CHECK(w.sprite(50, 50) == 1);
    CHECK_FALSE(w.c.state.demolish_town_used);
}

// --- the demolish plan: every object with its own tool's remove click (issue #119) and the build tools' hover (#117)

namespace {

cmd::DemolishPlan plan_at(BuildingWorld& w, cmd::Controls& controls, tr::Cell c,
                          cmd::DemolishScope scope = cmd::DemolishScope::everything) {
    const cmd::Target t = demolish_target(w, controls);
    return cmd::plan_demolish(w.net, &w.c, w.state, c.x, c.y - 2 * kLevel, 15, scope,
                              [&t](const cmd::Command& command) { return cmd::validate(command, t); });
}

}  // namespace

TEST_CASE("demolish plan: a straight rail piece goes alone with the rail tool's one-cell remove drag",
          "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    w.lay({40, 40}, 5, 3, 0x41);
    const tr::Cell mid = w.step({40, 40}, 5);
    const tr::Cell end = w.step({40, 40}, 5, 2);
    const cmd::DemolishPlan plan = plan_at(w, controls, mid);
    CHECK(plan.kind == cmd::DemolishKind::track);
    CHECK(plan.level == kLevel);
    CHECK_FALSE(plan.own);
    REQUIRE(plan.ok());
    const auto* drag = std::get_if<cmd::TrackDrag>(&*plan.command);
    REQUIRE(drag != nullptr);
    CHECK(drag->tool == static_cast<std::int32_t>(tr::TrackTool::rail));
    CHECK(drag->remove == 1);
    CHECK(drag->steps == 0);
    const std::int64_t cash = w.state.cash;
    const cmd::Result r = cmd::apply(*plan.command, demolish_target(w, controls));
    REQUIRE(r.ok());
    CHECK(r.amount == plan.result.amount);
    CHECK(w.state.cash == cash - r.amount);
    CHECK(w.piece(mid.x, mid.y) == tr::kNoSprite);
    CHECK(w.piece(40, 40) == 0x41);  // the neighbours keep their pieces
    CHECK(w.piece(end.x, end.y) == 0x41);
    // The build tools' hover offers no track.
    CHECK(plan_at(w, controls, {40, 40}, cmd::DemolishScope::own_buildings).kind == cmd::DemolishKind::none);
}

TEST_CASE("demolish plan: a road piece goes with the road tool", "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    w.lay({50, 50}, 3, 2, 0x8D);
    const cmd::DemolishPlan plan = plan_at(w, controls, {50, 50});
    REQUIRE(plan.ok());
    const auto* drag = std::get_if<cmd::TrackDrag>(&*plan.command);
    REQUIRE(drag != nullptr);
    CHECK(drag->tool == static_cast<std::int32_t>(tr::TrackTool::road));
    REQUIRE(cmd::apply(*plan.command, demolish_target(w, controls)).ok());
    CHECK(w.piece(50, 50) == tr::kNoSprite);
    const tr::Cell next = w.step({50, 50}, 3);
    CHECK(w.piece(next.x, next.y) == 0x8D);
}

TEST_CASE("demolish plan: a station goes from any of its cells, a bus stop from its cell",
          "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    const cmd::Target t = demolish_target(w, controls);
    w.lay(w.step({70, 70}, 7), 5, 5, 0x41);
    REQUIRE(cmd::apply(
                cmd::StationTool{.bus = 0, .type = 1, .remove = 0, .x = 70, .ys = 70 - 2 * kLevel, .view_level = 15}, t)
                .ok());
    REQUIRE(w.net.stations.active(0));
    // A cell of the track row, two cells along the station from the building row's first cell.
    const tr::Cell track_cell = w.step(w.step({70, 70}, 7), 5, 2);
    const cmd::DemolishPlan plan = plan_at(w, controls, track_cell);
    CHECK(plan.kind == cmd::DemolishKind::station);
    CHECK(plan.own);
    CHECK(plan.cells.size() >= 10);  // the building row and the track row
    REQUIRE(plan.ok());
    const auto* station = std::get_if<cmd::StationTool>(&*plan.command);
    REQUIRE(station != nullptr);
    CHECK(station->remove == 1);
    CHECK(station->bus == 0);
    CHECK(plan.tool == 3);  // the station tool's kind (#226)
    CHECK(plan_at(w, controls, {70, 70}, cmd::DemolishScope::own_buildings).kind == cmd::DemolishKind::station);
    const std::int64_t cash = w.state.cash;
    const cmd::Result r = cmd::apply(*plan.command, t);
    REQUIRE(r.ok());
    CHECK(w.state.cash == cash - plan.result.amount);
    CHECK_FALSE(w.net.stations.active(0));

    // A bus stop: a road straight on the track row (cursor + c, c = 1 for type 0).
    const tr::Cell stop{90, 90};
    w.lay(w.step(stop, 1), 3, 1, 0x8C);
    REQUIRE(cmd::apply(
                cmd::StationTool{
                    .bus = 1, .type = 0, .remove = 0, .x = stop.x, .ys = stop.y - 2 * kLevel, .view_level = 15},
                t)
                .ok());
    REQUIRE(w.net.bus_stops.active(0));
    const cmd::DemolishPlan bus = plan_at(w, controls, stop);
    CHECK(bus.kind == cmd::DemolishKind::bus_stop);
    CHECK(bus.tool == 8);
    REQUIRE(bus.ok());
    REQUIRE(cmd::apply(*bus.command, t).ok());
    CHECK_FALSE(w.net.bus_stops.active(0));
}

TEST_CASE("demolish plan: buildings, refusals and the own-buildings scope", "[sim][city][buildings][demolish][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    w.pile(42, 40);
    REQUIRE(w.place(12, 0, 40, 40).ok());
    city_building(w, 60, 60, 0xF1);                            // a town hotel: bought out
    REQUIRE(w.net.map.set_cell_sprite(90, 90, kLevel, 0xAA));  // an amusement park nobody owns

    const cmd::DemolishPlan own = plan_at(w, controls, {40, 40});
    CHECK(own.kind == cmd::DemolishKind::building);
    CHECK(own.own);
    REQUIRE(own.ok());
    CHECK(std::holds_alternative<cmd::BuildingDemolish>(*own.command));
    CHECK(own.tool == 12);  // the hotel tool's kind (#226)
    CHECK(plan_at(w, controls, {40, 40}, cmd::DemolishScope::own_buildings).ok());

    const cmd::DemolishPlan town = plan_at(w, controls, {60, 60});
    CHECK(town.kind == cmd::DemolishKind::building);
    CHECK_FALSE(town.own);
    CHECK(town.tool == -1);
    CHECK(town.command.has_value());
    CHECK(plan_at(w, controls, {60, 60}, cmd::DemolishScope::own_buildings).kind == cmd::DemolishKind::none);

    // Not the player's and not for sale: the remove click's "not ours" message, no command.
    const cmd::DemolishPlan park = plan_at(w, controls, {90, 90});
    CHECK(park.kind == cmd::DemolishKind::building);
    CHECK_FALSE(park.command.has_value());
    CHECK(park.result.message_a == 0x14);
    CHECK(park.result.message_b == 0x2E);
    CHECK(plan_at(w, controls, {90, 90}, cmd::DemolishScope::own_buildings).kind == cmd::DemolishKind::none);

    // Plain ground: nothing, the original's (0x14, 0x28).
    const cmd::DemolishPlan ground = plan_at(w, controls, {100, 100});
    CHECK(ground.kind == cmd::DemolishKind::none);
    CHECK_FALSE(ground.command.has_value());
    CHECK(ground.result.message_a == 0x14);
    CHECK(ground.result.message_b == 0x28);
}

// Issue #118 / #139: the building tools' cursor cell (1e54:0818, ui.md 16.3). Synthetic size table: the original's
// shape (8 counts, then two words per variant), with the sizes of tools 11 and 14 of the German build.
TEST_CASE("building tools snap the cursor cell to the building's size (1e54:0818)", "[sim][city][buildings][snap]") {
    BuildingWorld w;
    static constexpr std::array<int, 8> kSizeCounts{2, 4, 9, 6, 6, 8, 3, 9};
    std::uint32_t at = ct::kDsToolSizes;
    for (int k = 0; k < 8; ++k) {
        w.c.tables.set_u16(ct::kDsToolSizeCounts + 2 * static_cast<std::uint32_t>(k),
                           static_cast<std::uint16_t>(kSizeCounts[static_cast<std::size_t>(k)]));
        for (int v = 0; v < kSizeCounts[static_cast<std::size_t>(k)]; ++v, at += 4) {
            const int tool = 10 + k;
            // first word (v snap) / second word (u snap): tool 14 V0 (4, 2), V5 (4, 4), the rest (2, 2) or (1, 1)
            int first = tool == 11 || tool == 15 || (tool == 16 && v == 2) ? 2 : 1;
            int second = first;
            if (tool == 14) {
                first = v == 0 || v >= 4 ? 4 : 2;
                second = v == 1 || v >= 4 ? 4 : 2;
            }
            if (tool == 10) {
                first = 3;
                second = 2 + v;
            }
            w.c.tables.set_u16(at, static_cast<std::uint16_t>(first));
            w.c.tables.set_u16(at + 2, static_cast<std::uint16_t>(second));
        }
    }
    using S = ct::CursorSnap;
    CHECK(ct::cursor_snap(w.c, 11, 0) == S{.u = 2, .v = 2});
    CHECK(ct::cursor_snap(w.c, 11, 1) == S{.u = 2, .v = 2});
    CHECK(ct::cursor_snap(w.c, 14, 0) == S{.u = 2, .v = 4});  // 0xAE: 2 rows (u) of 4 cells (v)
    CHECK(ct::cursor_snap(w.c, 14, 1) == S{.u = 4, .v = 2});
    CHECK(ct::cursor_snap(w.c, 14, 5) == S{.u = 4, .v = 4});
    CHECK(ct::cursor_snap(w.c, 16, 2) == S{.u = 2, .v = 2});
    CHECK(ct::cursor_snap(w.c, 15, 6) == S{.u = 2, .v = 2});
    // Kept on the mouse cell (2142:0345..0487): pieces written per cell, water, ski slopes, towers, airport, port.
    for (const auto& [tool, variant] : std::array<std::pair<int, int>, 11>{
             {{10, 0}, {10, 1}, {11, 3}, {14, 2}, {14, 3}, {14, 4}, {15, 0}, {15, 3}, {18, 0}, {22, 0}, {23, 0}}}) {
        INFO(tool << " / " << variant);
        CHECK(ct::cursor_snap(w.c, tool, variant) == S{});
    }
    CHECK(ct::cursor_snap(w.c, 12, 0) == S{});
    CHECK(ct::cursor_snap(w.c, 11, 9) == S{});  // past the tool's pairs
    CHECK(ct::cursor_snap(w.c, 3, 0) == S{});

    // Verified in the original (headless DOSBox, Berlin, VERGNUEGUNG 2 x 2): the XOR outline stood on screen cells
    // (13, 10), (14, 12), (15, 14) for every mouse cell of their 2 x 2 blocks; u = x + ys - ys / 2 and v = ys - u are
    // even there. Negative v is rounded toward zero, like idiv.
    const auto snap = [](int x, int ys) {
        const tr::Cell c = ct::snap_cursor(x, ys, {.u = 2, .v = 2});
        return std::pair{c.x, c.y};
    };
    CHECK(snap(14, 12) == std::pair{14, 12});
    CHECK(snap(15, 12) == std::pair{14, 12});  // u 21 -> 20, v -9 -> -8
    CHECK(snap(14, 13) == std::pair{14, 12});  // u 21, v -8
    CHECK(snap(14, 11) == std::pair{14, 12});  // u 20, v -9 -> -8
    CHECK(snap(13, 10) == std::pair{13, 10});
    CHECK(snap(15, 14) == std::pair{15, 14});
    for (int ys = 0; ys < 60; ++ys) {
        for (int x = 0; x < 40; ++x) {
            const auto [sx, sy] = snap(x, ys);
            const int u = sx + sy - sy / 2;
            const int v = sy - u;
            CHECK(u % 2 == 0);
            CHECK(v % 2 == 0);
        }
    }
    const tr::Cell big = ct::snap_cursor(21, 40, {.u = 2, .v = 4});  // u 41 -> 40, v -1 -> 0
    CHECK(big.x == 20);
    CHECK(big.y == 40);
    const tr::Cell same = ct::snap_cursor(21, 40, {});
    CHECK(same.x == 21);
    CHECK(same.y == 40);
}

// --- remake extra P1b: multi-cell town buildings bought whole (issue #22, transport.md 3.8.5g) ---

namespace {

// The cursor size table (ui.md 16.3) and the footprints of the class-0 buildings with a market category: Vergnügung
// 0xAA / 0xAB 2 x 2 (tool 11 / 0, 1), Stadion 0xAC 3 x 3 (11 / 2), leisure 0xAE 2 rows of 4 cells (14 / 0, snap u 2,
// v 4 as in the German build), Messehalle 0xB2 2 x 2 (16 / 2). Every other variant keeps the mouse cell.
void multi_cell_tables(BuildingWorld& w) {
    static constexpr std::array<int, 8> kSizeCounts{2, 4, 9, 6, 6, 8, 3, 9};
    std::uint32_t at = ct::kDsToolSizes;
    for (int k = 0; k < 8; ++k) {
        w.c.tables.set_u16(ct::kDsToolSizeCounts + 2 * static_cast<std::uint32_t>(k),
                           static_cast<std::uint16_t>(kSizeCounts[static_cast<std::size_t>(k)]));
        for (int v = 0; v < kSizeCounts[static_cast<std::size_t>(k)]; ++v, at += 4) {
            const int tool = 10 + k;
            int first = 1;   // v snap
            int second = 1;  // u snap
            if ((tool == 11 && v < 2) || (tool == 16 && v == 2)) {
                first = second = 2;
            } else if (tool == 11 && v == 2) {
                first = second = 3;
            } else if (tool == 14 && v == 0) {
                first = 4;
                second = 2;
            }
            w.c.tables.set_u16(at, static_cast<std::uint16_t>(first));
            w.c.tables.set_u16(at + 2, static_cast<std::uint16_t>(second));
        }
    }
    for (const auto& [id, rc] : std::array<std::pair<int, std::uint8_t>, 5>{
             {{0xAA, 0x22}, {0xAB, 0x22}, {0xAC, 0x33}, {0xAE, 0x42}, {0xB2, 0x22}}}) {
        w.c.tables.set_u8(ct::kDsFootprints + static_cast<std::uint32_t>(id - 0xA8), rc);
    }
    w.c.tables.set_u8(ct::kDsCategoryValue + 2 * 1, 10);  // categories 1 and 2 have a market value
    w.c.tables.set_u8(ct::kDsCategoryValue + 2 * 2, 12);
    w.c.tables.set_u8(ct::kDsCategoryValue + 2 * 4, 10);  // hotels too
}

// A town building of `tool` / `variant` (every cell the id `id`, nobody's subsidiary) on the cursor grid, as the
// original's tools and the editor put it, from the block of map cell (x, y): its cells, anchor first.
std::vector<tr::Cell> town_block(BuildingWorld& w, int tool, int variant, std::uint8_t id, int x, int y) {
    const tr::Cell a = ct::snap_cursor(x, y - 2 * kLevel, ct::cursor_snap(w.c, tool, variant));
    const tr::Cell anchor{a.x, a.y + 2 * kLevel};
    const std::uint8_t rc = w.c.tables.u8(ct::kDsFootprints + static_cast<std::uint32_t>(id - 0xA8));
    std::vector<tr::Cell> cells;
    tr::Cell row = anchor;
    for (int r = 0; r < (rc & 0x0F); ++r, row = w.step(row, 5)) {
        tr::Cell c = row;
        for (int k = 0; k < (rc >> 4); ++k, c = w.step(c, 3)) {
            REQUIRE(w.net.map.set_cell_sprite(c.x, c.y, kLevel, id));
            cells.push_back(c);
        }
    }
    return cells;
}

bool contains(const std::vector<tr::Cell>& cells, tr::Cell c) {
    return std::ranges::find(cells, c) != cells.end();
}

// (value + commission) x 100 and commission x 100 of a market offer, summed over `cells` (P1's price per cell).
std::pair<std::int32_t, std::int32_t> offer_sum(const BuildingWorld& w, const std::vector<tr::Cell>& cells,
                                                unsigned category) {
    std::int32_t purchase = 0;
    std::int32_t commission = 0;
    for (const tr::Cell c : cells) {
        const ct::OfferFigures f = ct::cell_offer_figures(w.c, w.state, c.x, c.y, category);
        purchase += (f.value + f.commission) * 100;
        commission += f.commission * 100;
    }
    return {purchase, commission};
}

}  // namespace

TEST_CASE("build over P1b: footprint_cells finds a whole multi-cell building from any of its cells",
          "[sim][city][buildings][build_over][p1b]") {
    BuildingWorld w;
    multi_cell_tables(w);
    CHECK(ct::replaceable_multi_sprite(0xAA));
    CHECK(ct::replaceable_multi_sprite(0xAC));
    CHECK(ct::replaceable_multi_sprite(0xB2));
    for (const int s : {0xA2, 0xA8, 0xAD, 0xB4, 0xB8, 0xBA, 0xF0}) {  // big towers, factories, water, tool 15, airport
        CHECK_FALSE(ct::replaceable_multi_sprite(s));
    }
    const std::vector<tr::Cell> park = town_block(w, 11, 0, 0xAA, 40, 42);
    const std::vector<tr::Cell> stadium = town_block(w, 11, 2, 0xAC, 70, 60);
    const std::vector<tr::Cell> leisure = town_block(w, 14, 0, 0xAE, 40, 80);
    REQUIRE(park.size() == 4);
    REQUIRE(stadium.size() == 9);
    REQUIRE(leisure.size() == 8);
    for (const std::vector<tr::Cell>* b : {&park, &stadium, &leisure}) {
        for (const tr::Cell c : *b) {
            INFO(c.x << ", " << c.y);
            CHECK(ct::footprint_cells(w.c, c.x, c.y, kLevel) == *b);
        }
    }
    // A broken building (one cell of a park) and plain ground: nothing.
    REQUIRE(w.net.map.set_cell_sprite(90, 90, kLevel, 0xAA));
    CHECK(ct::footprint_cells(w.c, 90, 90, kLevel).empty());
    CHECK(ct::footprint_cells(w.c, 100, 100, kLevel).empty());
    // A park shifted off the cursor grid by one cell: the map does not say which cells belong to it.
    BuildingWorld s;
    multi_cell_tables(s);
    const std::vector<tr::Cell> grid = town_block(s, 11, 0, 0xAA, 40, 42);
    for (const tr::Cell c : grid) {
        REQUIRE(s.net.map.set_cell_sprite(c.x, c.y, kLevel, 0));
    }
    std::vector<tr::Cell> shifted;
    for (const tr::Cell c : grid) {
        const tr::Cell n = s.step(c, 3);
        REQUIRE(s.net.map.set_cell_sprite(n.x, n.y, kLevel, 0xAA));
        shifted.push_back(n);
    }
    CHECK(ct::footprint_cells(s.c, shifted[1].x, shifted[1].y, kLevel).empty());
}

TEST_CASE("build over P1b: a 2 x 2 town park is bought whole for a hotel on one of its cells",
          "[sim][city][buildings][build_over][p1b]") {
    BuildingWorld w;
    multi_cell_tables(w);
    const std::vector<tr::Cell> park = town_block(w, 11, 0, 0xAA, 40, 42);
    REQUIRE(park.front() == tr::Cell{40, 42});
    w.pile(44, 40);
    const tr::Cell site = park.back();                 // not the anchor
    CHECK(w.place(12, 0, site.x, site.y).code == -6);  // vanilla refuses the occupied cell

    const auto [purchase, commission] = offer_sum(w, park, 1);
    REQUIRE(purchase > 0);
    const std::int64_t cash = w.state.cash;
    const std::int32_t fees = w.state.expense_fees;
    const ct::ReplaceResult r = ct::building_replace(w.c, w.state, request(12, 0, site.x, site.y));
    REQUIRE(r.ok());
    REQUIRE(r.replaced.size() == 1);
    const ct::ReplacedBuilding& b = r.replaced.front();
    CHECK(b.x == 40);
    CHECK(b.y == 42);
    CHECK(b.sprite == 0xAA);
    CHECK(b.category == 1);
    CHECK(b.cells == park);
    // P1's price over the whole building: the market offer of every cell, the remove click of tool 11 / 0 once.
    CHECK(b.purchase == purchase);
    CHECK(b.commission == commission);
    CHECK(b.removal == 2 * kPrice * 1000);
    CHECK(r.purchase == purchase);
    CHECK(r.removal == 2 * kPrice * 1000);
    CHECK(r.total == r.build.build + r.build.land + purchase + r.removal);
    CHECK(r.booked == r.total);
    CHECK(w.state.cash == cash - r.total);
    CHECK(w.state.expense_fees == fees + commission);
    CHECK(w.sprite(site.x, site.y) == 0xF0);
    for (const tr::Cell c : park) {
        if (!(c == site)) {
            CHECK(w.sprite(c.x, c.y) == 1);  // own land: the whole park went
        }
    }
    CHECK(w.c.state.subs.count[1] == 0);
    CHECK(w.c.state.subs.count[4] == 1);
    CHECK(w.c.state.build_over_used);
}

TEST_CASE("build over P1b: a park over a 3 x 3 stadium and a hotel buys both; the price is their sum",
          "[sim][city][buildings][build_over][p1b]") {
    BuildingWorld w;
    multi_cell_tables(w);
    const std::vector<tr::Cell> stadium = town_block(w, 11, 2, 0xAC, 60, 60);
    // A park cursor whose 2 x 2 area takes some of the stadium's cells and some plain ground.
    std::vector<tr::Cell> area;
    tr::Cell cursor{};
    for (int y = 54; y <= 70 && area.empty(); ++y) {
        for (int x = 54; x <= 66 && area.empty(); ++x) {
            const tr::Cell a = ct::snap_cursor(x, y - 2 * kLevel, ct::cursor_snap(w.c, 11, 0));
            const tr::Cell anchor{a.x, a.y + 2 * kLevel};
            const std::vector<tr::Cell> cells{anchor, w.step(anchor, 3), w.step(anchor, 5),
                                              w.step(w.step(anchor, 5), 3)};
            const auto in = std::ranges::count_if(cells, [&](tr::Cell c) { return contains(stadium, c); });
            if (in > 0 && in < 4) {
                area = cells;
                cursor = anchor;
            }
        }
    }
    REQUIRE(area.size() == 4);
    const auto free = std::ranges::find_if(area, [&](tr::Cell c) { return !contains(stadium, c); });
    REQUIRE(free != area.end());
    const tr::Cell hotel = *free;
    city_building(w, hotel.x, hotel.y, 0xF1);
    w.pile(cursor.x + 12, cursor.y);

    const auto [stadium_price, stadium_fees] = offer_sum(w, stadium, 2);
    const auto [hotel_price, hotel_fees] = offer_sum(w, {hotel}, 4);
    const std::int64_t cash = w.state.cash;
    const ct::ReplaceResult r = ct::building_replace(w.c, w.state, request(11, 0, cursor.x, cursor.y));
    REQUIRE(r.ok());
    REQUIRE(r.replaced.size() == 2);
    const auto bought = [&](int sprite) {
        return std::ranges::find_if(r.replaced, [&](const ct::ReplacedBuilding& b) { return b.sprite == sprite; });
    };
    REQUIRE(bought(0xAC) != r.replaced.end());
    REQUIRE(bought(0xF1) != r.replaced.end());
    CHECK(bought(0xAC)->cells == stadium);
    CHECK(bought(0xAC)->purchase == stadium_price);
    CHECK(bought(0xAC)->removal == 2 * kPrice * 1000);  // once for the whole stadium
    CHECK(bought(0xF1)->cells.empty());                 // a single cell, as in P1
    CHECK(r.purchase == stadium_price + hotel_price);
    CHECK(r.removal == 2 * 2 * kPrice * 1000);
    CHECK(r.total == r.build.build + r.build.land + r.purchase + r.removal);
    CHECK(w.state.cash == cash - r.total);
    for (const tr::Cell c : area) {
        CHECK(w.sprite(c.x, c.y) == 0xAA);  // the new park
    }
    for (const tr::Cell c : stadium) {
        if (!contains(area, c)) {
            CHECK(w.sprite(c.x, c.y) == 1);  // the stadium's cells outside the park are own land
        }
    }
}

TEST_CASE("build over P1b: an owned or tracked multi-cell building refuses, a broken one is the original's refusal",
          "[sim][city][buildings][build_over][p1b][cmd]") {
    BuildingWorld w;
    multi_cell_tables(w);
    cmd::Controls controls;
    const cmd::Target t{.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c, .controls = &controls};
    // A stadium the player bought on the market: the subsidiary stands on a cell that is not the anchor.
    const std::vector<tr::Cell> owned = town_block(w, 11, 2, 0xAC, 40, 40);
    REQUIRE(w.c.state.subs.alloc(2, static_cast<std::uint8_t>(owned[4].x), static_cast<std::uint8_t>(owned[4].y)) >= 0);
    // A town park with a track piece on a cell the hotel does not need.
    const std::vector<tr::Cell> tracked = town_block(w, 11, 0, 0xAA, 70, 70);
    REQUIRE(w.net.map.set_track_sprite(tracked.back().x, tracked.back().y, kLevel, 0x41));
    // One cell of a park: no whole building.
    REQUIRE(w.net.map.set_cell_sprite(90, 90, kLevel, 0xAA));
    w.pile(42, 50);
    w.pile(72, 76);
    w.pile(92, 96);
    const auto snap = w.snapshot();
    const std::int64_t cash = w.state.cash;

    const cmd::Result own = cmd::apply(replace_cmd(12, 0, owned[0].x, owned[0].y), t);
    CHECK(own.reason == cmd::Reason::building_refused);
    CHECK(own.code == ct::kReplaceOwn);
    CHECK(own.message_b == 0x39);
    const cmd::Result track = cmd::apply(replace_cmd(12, 0, tracked[0].x, tracked[0].y), t);
    CHECK(track.reason == cmd::Reason::building_refused);
    CHECK(track.code == ct::kReplaceTrack);
    const ct::ReplaceResult broken = ct::building_replace(w.c, w.state, request(12, 0, 90, 90));
    CHECK(broken.replaced.empty());
    CHECK(broken.build.code == -6);  // the vanilla level pick refuses the occupied cell
    CHECK(w.snapshot() == snap);
    CHECK(w.state.cash == cash);
    CHECK_FALSE(w.c.state.build_over_used);
}

TEST_CASE("build over P1b: the sketch clears a whole multi-cell building (the ghost shows it gone)",
          "[sim][city][buildings][build_over][p1b][ghost]") {
    BuildingWorld w;
    multi_cell_tables(w);
    const std::vector<tr::Cell> park = town_block(w, 11, 0, 0xAA, 40, 42);
    const tr::Cell site = park.back();
    const ct::BuildingResult r = ct::building_sketch(w.c, w.state, request(12, 0, site.x, site.y));
    REQUIRE(r.ok());
    for (const tr::Cell c : park) {
        CHECK(w.sprite(c.x, c.y) == (c == site ? 0xF0 : 1));
    }
}

TEST_CASE("demolish P1b: a town stadium goes whole from any of its cells at the summed build-over price",
          "[sim][city][buildings][demolish][p1b][cmd]") {
    BuildingWorld w;
    multi_cell_tables(w);
    const std::vector<tr::Cell> stadium = town_block(w, 11, 2, 0xAC, 40, 40);
    const tr::Cell from = stadium.back();
    const auto [purchase, commission] = offer_sum(w, stadium, 2);
    const ct::DemolishResult plan = ct::demolish_target(w.c, w.state, from.x, from.y - 2 * kLevel, 15);
    REQUIRE(plan.target == ct::DemolishTarget::town);
    CHECK(plan.cells == stadium);  // the ghost and the outline: the whole stadium
    CHECK(plan.bought.cells == stadium);
    CHECK(plan.total == purchase + 2 * kPrice * 1000);
    cmd::Controls controls;
    const std::int64_t cash = w.state.cash;
    const std::int32_t fees = w.state.expense_fees;
    const cmd::Result r = cmd::apply(demolish_cmd(from.x, from.y), demolish_target(w, controls));
    REQUIRE(r.ok());
    CHECK(r.amount == plan.total);
    CHECK(w.state.cash == cash - plan.total);
    CHECK(w.state.expense_fees == fees + commission);
    for (const tr::Cell c : stadium) {
        CHECK(w.sprite(c.x, c.y) == 1);
    }
    CHECK(w.c.state.demolish_used);

    // Bought on the market (a subsidiary on one of its cells): the remove click's own refusal, nothing changes.
    const std::vector<tr::Cell> owned = town_block(w, 11, 2, 0xAC, 70, 70);
    REQUIRE(w.c.state.subs.alloc(2, static_cast<std::uint8_t>(owned[4].x), static_cast<std::uint8_t>(owned[4].y)) >= 0);
    const auto snap = w.snapshot();
    const cmd::Result mine = cmd::apply(demolish_cmd(owned[0].x, owned[0].y), demolish_target(w, controls));
    CHECK(mine.reason == cmd::Reason::building_refused);
    CHECK(mine.message_b == 0x2E);
    CHECK(w.snapshot() == snap);
}

// --- remake extra free building placement (tweak.free_building_placement, transport.md 3.8.5a; issue #195) ---

namespace {

namespace pc = oa4::core::pieces;

// Piece words of the class-0 buildings of multi_cell_tables (0xA8 / 0xA9 have no footprint there): 0xAA 0x1F0.. (its
// first piece is the one the turnover reads), 0xAB 0x1F4.., 0xAC 0x1EC then 0x1E0..; every piece differs.
void piece_tables(BuildingWorld& w) {
    std::uint32_t i = 0;
    for (std::uint16_t p = 0x1F0; p < 0x1F8; ++p) {
        w.c.tables.set_u16(ct::kDsPieces + 2 * i++, p);
    }
    w.c.tables.set_u16(ct::kDsPieces + 2 * i++, 0x1EC);
    for (std::uint16_t p = 0x1E0; p < 0x1E8; ++p) {
        w.c.tables.set_u16(ct::kDsPieces + 2 * i++, p);
    }
}

void free_on(BuildingWorld& w, bool on = true) {
    w.net.rules.modern_construction = true;
    w.net.rules.tweak.free_building_placement = on;
    w.rules = w.net.rules;
}

// The map cell (level kLevel) of diagonal coordinates (u, v).
tr::Cell at_uv(int u, int v) {
    const pc::ScreenCell s = pc::from_diagonal(u, v);
    return {.x = s.x, .y = s.ys + 2 * kLevel};
}

// The cells of a rows x n area from anchor a in walk order (rows in direction 5, cells in direction 3).
std::vector<tr::Cell> area_of(const BuildingWorld& w, tr::Cell a, int rows, int n) {
    std::vector<tr::Cell> out;
    tr::Cell row = a;
    for (int r = 0; r < rows; ++r, row = w.step(row, 5)) {
        tr::Cell c = row;
        for (int k = 0; k < n; ++k, c = w.step(c, 3)) {
            out.push_back(c);
        }
    }
    return out;
}

// The piece the map view and the turnover take for cell c (the position rule, moved by the cell's piece entry).
std::uint16_t piece_of(const BuildingWorld& w, tr::Cell c) {
    const std::uint8_t s = w.sprite(c.x, c.y);
    const pc::MapCell r = pc::rule_cell(c.x, c.y, kLevel, w.net.map.piece_entry(c.x, c.y, kLevel));
    return w.c.tables.building_piece(s - 0xA8U, r.x, r.y, kLevel);
}

std::vector<std::uint16_t> pieces_of(const BuildingWorld& w, const std::vector<tr::Cell>& cells) {
    std::vector<std::uint16_t> out;
    for (const tr::Cell c : cells) {
        out.push_back(piece_of(w, c));
    }
    return out;
}

}  // namespace

// --- remake extra: reserve buildings (transport.md 3.8.5i, issue #230) ---

namespace {

cmd::BuildingReserve reserve_cmd(int tool, int variant, int x, int y) {
    return {.tool = tool, .variant = variant, .x = x, .ys = y - 2 * kLevel, .view_level = 15};
}

cmd::BuildingPlace place_cmd(int tool, int variant, int x, int y) {
    return {.tool = tool, .variant = variant, .x = x, .ys = y - 2 * kLevel, .view_level = 15};
}

void own_land(BuildingWorld& w, int x, int y) {
    REQUIRE(w.net.map.set_cell_sprite(x, y, kLevel, 1));
}

}  // namespace

TEST_CASE("free placement: 2 x 2 and 3 x 3 off the grid show every piece where an aligned one does",
          "[sim][city][buildings][free_placement]") {
    struct Kind {
        int variant;
        std::uint8_t id;
        int side;
    };
    for (const Kind k : {Kind{0, 0xAA, 2}, Kind{2, 0xAC, 3}}) {
        CAPTURE(k.id);
        BuildingWorld w;
        multi_cell_tables(w);
        piece_tables(w);
        free_on(w);
        // On the grid: the original's picture, no entry.
        const tr::Cell ref = at_uv(72, -18);
        REQUIRE(w.place(11, k.variant, ref.x, ref.y, true).ok());
        CHECK_FALSE(w.net.map.has_piece_entries());
        const std::vector<std::uint16_t> want = pieces_of(w, area_of(w, ref, k.side, k.side));
        REQUIRE(want.front() == (k.id == 0xAA ? 0x1F0 : 0x1EC));
        std::vector<std::uint16_t> sorted = want;
        std::ranges::sort(sorted);
        CHECK(std::ranges::adjacent_find(sorted) == sorted.end());  // a whole picture: every piece once
        // Every offset off the grid: the same pieces in the same walk order, each cell with the anchor's shift.
        int slot = 0;
        for (int su = 0; su < k.side; ++su) {
            for (int sv = 0; sv < k.side; ++sv) {
                if (su == 0 && sv == 0) {
                    continue;
                }
                CAPTURE(su, sv);
                const tr::Cell a = at_uv(84 + 6 * (slot % 3) + su, -12 + 6 * (slot / 3) + sv);
                ++slot;
                const ct::BuildingResult r = w.place(11, k.variant, a.x, a.y, true);
                REQUIRE(r.ok());
                const std::vector<tr::Cell> cells = area_of(w, a, k.side, k.side);
                for (const tr::Cell c : cells) {
                    CHECK(w.sprite(c.x, c.y) == k.id);
                    CHECK(w.net.map.piece_entry(c.x, c.y) == pc::make_entry(kLevel, su, sv));
                }
                CHECK(pieces_of(w, cells) == want);
                CHECK(ct::footprint_cells(w.c, cells.back().x, cells.back().y, kLevel) == cells);
            }
        }
    }
}

TEST_CASE("free placement: switch off or Classic keeps the original's position rule (no entries)",
          "[sim][city][buildings][free_placement]") {
    for (const bool modern : {false, true}) {
        BuildingWorld w;
        multi_cell_tables(w);
        piece_tables(w);
        w.net.rules.modern_construction = modern;
        w.net.rules.tweak.free_building_placement = !modern;  // Classic with the switch, Modern without it
        const tr::Cell a = at_uv(85, -11);
        REQUIRE(w.place(11, 0, a.x, a.y, true).ok());
        CHECK_FALSE(w.net.map.has_piece_entries());
        // The original's picture of an off-grid building: the pieces cyclically shifted.
        CHECK(piece_of(w, a) != 0x1F0);
        CHECK(ct::footprint_cells(w.c, a.x, a.y, kLevel).empty());
        // The tool keeps the original's snap.
        const tr::Cell snapped = ct::snap_cursor(a.x, a.y - 2 * kLevel, ct::cursor_snap(w.c, 11, 0));
        CHECK(ct::tool_cursor(w.c, 11, 0, false, a.x, a.y - 2 * kLevel, 15) == snapped);
    }
}

TEST_CASE("free placement: neighbours of one id are told apart; only the anchor earns, like an aligned building",
          "[sim][city][buildings][free_placement]") {
    BuildingWorld w;
    multi_cell_tables(w);
    piece_tables(w);
    free_on(w);
    // A (shift 1, 1), B right behind it along u (shift 1, 0), C aligned in front of A along v.
    const tr::Cell a = at_uv(81, -15);
    const tr::Cell b = at_uv(83, -14);
    const tr::Cell c = at_uv(80, -18);
    for (const tr::Cell p : {a, b, c}) {
        REQUIRE(w.place(11, 0, p.x, p.y, true).ok());
    }
    const std::vector<tr::Cell> ca = area_of(w, a, 2, 2);
    const std::vector<tr::Cell> cb = area_of(w, b, 2, 2);
    const std::vector<tr::Cell> cc = area_of(w, c, 2, 2);
    for (const std::vector<tr::Cell>* cells : {&ca, &cb, &cc}) {
        for (const tr::Cell p : *cells) {
            CAPTURE(p.x, p.y);
            CHECK(ct::footprint_cells(w.c, p.x, p.y, kLevel) == *cells);
        }
    }
    CHECK(w.net.map.piece_entry(c.x, c.y) == 0);  // the aligned one needs none
    // The turnover reads the subsidiary piece at the anchor: each anchor earns as an aligned park does, no other cell.
    const ct::CategoryInfo aligned = ct::classify(w.c, c.x, c.y);
    REQUIRE(aligned.category == 1);
    for (const tr::Cell p : {a, b}) {
        const ct::CategoryInfo i = ct::classify(w.c, p.x, p.y);
        CHECK(i.category == aligned.category);
        CHECK(i.factor == aligned.factor);
    }
    for (std::size_t i = 1; i < ca.size(); ++i) {
        CHECK(ct::classify(w.c, ca[i].x, ca[i].y).category < 0);
    }
    int ka = 0;
    int kc = 0;
    CHECK(ct::turnover(w.c, w.state, a.x, a.y, ka) == ct::turnover(w.c, w.state, c.x, c.y, kc));
    CHECK(ka == kc);
}

TEST_CASE("free placement: the tool keeps the mouse cell; remove mode goes to the anchor",
          "[sim][city][buildings][free_placement]") {
    BuildingWorld w;
    multi_cell_tables(w);
    piece_tables(w);
    free_on(w);
    const tr::Cell a = at_uv(85, -11);
    const int ys = a.y - 2 * kLevel;
    CHECK(ct::tool_cursor(w.c, 11, 0, false, a.x, ys, 15) == tr::Cell{a.x, ys});
    CHECK(ct::tool_cursor(w.c, 12, 0, false, a.x, ys, 15) == tr::Cell{a.x, ys});  // one cell: unchanged
    REQUIRE(w.place(11, 0, a.x, a.y, true).ok());
    const tr::Cell last = area_of(w, a, 2, 2).back();
    CHECK(ct::tool_cursor(w.c, 11, 0, true, last.x, last.y - 2 * kLevel, 15) == tr::Cell{a.x, ys});
    // The remove click at that cell takes the whole park away, entries included.
    const ct::BuildingResult r = w.remove(11, 0, a.x, a.y, true);
    REQUIRE(r.ok());
    for (const tr::Cell p : area_of(w, a, 2, 2)) {
        CHECK(w.sprite(p.x, p.y) == 1);
    }
    CHECK_FALSE(w.net.map.has_piece_entries());
}

TEST_CASE("free placement: demolish and the build-over buy-out take a freely placed building whole",
          "[sim][city][buildings][free_placement][demolish][build_over]") {
    BuildingWorld w;
    multi_cell_tables(w);
    piece_tables(w);
    free_on(w);
    // The player's own park off the grid: the demolish tool removes it from any cell.
    const tr::Cell own = at_uv(85, -11);
    REQUIRE(w.place(11, 0, own.x, own.y, true).ok());
    const std::vector<tr::Cell> own_cells = area_of(w, own, 2, 2);
    cmd::Controls controls;
    const tr::Cell from = own_cells.back();
    const ct::DemolishResult plan = ct::demolish_target(w.c, w.state, from.x, from.y - 2 * kLevel, 15);
    REQUIRE(plan.target == ct::DemolishTarget::own);
    CHECK(plan.cells == own_cells);
    REQUIRE(cmd::apply(demolish_cmd(from.x, from.y), demolish_target(w, controls)).ok());
    for (const tr::Cell p : own_cells) {
        CHECK(w.sprite(p.x, p.y) == 1);
    }
    CHECK_FALSE(w.net.map.has_piece_entries());

    // A town stadium off the grid (nobody's subsidiary): bought whole by demolish and by build over.
    const auto town = [&w](tr::Cell a) {
        const std::vector<tr::Cell> cells = area_of(w, a, 3, 3);
        const auto e = pc::anchor_entry(a.x, a.y - 2 * kLevel, kLevel, 3, 3);
        REQUIRE(e != 0);
        for (const tr::Cell p : cells) {
            REQUIRE(w.net.map.set_cell_sprite(p.x, p.y, kLevel, 0xAC));
            REQUIRE(w.net.map.set_piece_entry(p.x, p.y, e));
        }
        return cells;
    };
    const std::vector<tr::Cell> stadium = town(at_uv(85, -11));
    const ct::DemolishResult bought = ct::demolish_target(w.c, w.state, stadium[4].x, stadium[4].y - 2 * kLevel, 15);
    REQUIRE(bought.target == ct::DemolishTarget::town);
    CHECK(bought.cells == stadium);
    REQUIRE(cmd::apply(demolish_cmd(stadium[4].x, stadium[4].y), demolish_target(w, controls)).ok());
    for (const tr::Cell p : stadium) {
        CHECK(w.sprite(p.x, p.y) == 1);
    }
    CHECK_FALSE(w.net.map.has_piece_entries());

    const std::vector<tr::Cell> second = town(at_uv(91, -10));
    w.pile(second[8].x + 2, second[8].y);
    const ct::ReplaceResult r = ct::building_replace(w.c, w.state, request(12, 0, second[5].x, second[5].y));
    REQUIRE(r.ok());
    REQUIRE(r.replaced.size() == 1);
    CHECK(r.replaced.front().cells == second);
    CHECK(w.sprite(second[5].x, second[5].y) == 0xF0);
    CHECK_FALSE(w.net.map.has_piece_entries());
}

TEST_CASE("free placement: the switch locks while a freely placed building stands (set_rule, #148)",
          "[sim][city][buildings][free_placement][cmd][rules]") {
    BuildingWorld w;
    multi_cell_tables(w);
    piece_tables(w);
    w.rules.modern_construction = true;
    w.net.rules = w.rules;
    cmd::Controls controls;
    cmd::Target t = demolish_target(w, controls);
    t.edit_rules = &w.rules;
    const auto lock = [&](std::int32_t v) {
        return cmd::rule_lock(cmd::make_set_rule("tweak.free_building_placement", v), t);
    };
    REQUIRE(cmd::apply(cmd::make_set_rule("tweak.free_building_placement", 1), t).ok());
    CHECK(w.net.rules.tweak.free_building_placement);
    CHECK(lock(0) == cmd::RuleLock::none);  // nothing placed yet: free to change
    // An aligned park needs no entry: still free.
    const tr::Cell aligned = at_uv(72, -18);
    REQUIRE(cmd::apply(
                cmd::BuildingPlace{
                    .tool = 11, .variant = 0, .x = aligned.x, .ys = aligned.y - 2 * kLevel, .view_level = 15},
                t, true)
                .ok());
    CHECK(lock(0) == cmd::RuleLock::none);
    // Off the grid: locked, set_rule refused with the lock, the switch stays on.
    const tr::Cell a = at_uv(85, -11);
    REQUIRE(cmd::apply(cmd::BuildingPlace{.tool = 11, .variant = 0, .x = a.x, .ys = a.y - 2 * kLevel, .view_level = 15},
                       t, true)
                .ok());
    REQUIRE(w.net.map.has_piece_entries());
    CHECK(lock(0) == cmd::RuleLock::free_placed);
    CHECK(cmd::rule_lock_name(cmd::RuleLock::free_placed) == "free_placed");
    const cmd::Result off = cmd::apply(cmd::make_set_rule("tweak.free_building_placement", 0), t);
    CHECK(off.reason == cmd::Reason::rule_locked);
    CHECK(off.code == static_cast<std::int32_t>(cmd::RuleLock::free_placed));
    CHECK(w.rules.tweak.free_building_placement);
    CHECK(option_mid_game("tweak.free_building_placement") == MidGame::unless_free_placed);
    // Demolished: the lock is lifted and the switch goes off.
    REQUIRE(cmd::apply(demolish_cmd(a.x, a.y), t).ok());
    CHECK_FALSE(w.net.map.has_piece_entries());
    CHECK(lock(0) == cmd::RuleLock::none);
    REQUIRE(cmd::apply(cmd::make_set_rule("tweak.free_building_placement", 0), t).ok());
    CHECK_FALSE(w.rules.tweak.free_building_placement);
}

TEST_CASE("reserve: a ghost on own land costs nothing and builds nothing", "[sim][city][buildings][reserve][cmd]") {
    BuildingWorld w;
    own_land(w, 40, 40);
    cmd::Controls controls;
    const cmd::Target t = demolish_target(w, controls);
    const std::vector<std::uint8_t> before = w.snapshot();
    const std::int64_t cash = w.state.cash;
    const cmd::Result r = cmd::apply(reserve_cmd(12, 0, 40, 40), t);
    REQUIRE(r.ok());
    CHECK(r.amount == 0);
    CHECK(w.state.cash == cash);
    CHECK(w.snapshot() == before);  // not one map byte, subsidiary or booking changed
    CHECK(w.c.state.subs.count[4] == 0);
    REQUIRE(w.c.state.reservations.size() == 1);
    CHECK(w.c.state.reservations_used);
    CHECK(w.c.state.reservations[0].cells == std::vector<tr::Cell>{{40, 40}});
    CHECK(w.c.state.reservations[0].level == kLevel);
    CHECK(ct::reserved(w.c, 40, 40));
    CHECK_FALSE(ct::reserved(w.c, 41, 40));
    CHECK(ct::find_reservation(w.c, 40, 40 - 2 * kLevel) == 0);
    CHECK(w.sprite(40, 40) == 1);
}

TEST_CASE("reserve: refusals - not own land, twice, wrong kind, no building", "[sim][city][buildings][reserve][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    const cmd::Target t = demolish_target(w, controls);
    // Open land is not the player's: the code and the message of "not buildable".
    cmd::Result r = cmd::apply(reserve_cmd(12, 0, 40, 40), t);
    CHECK(r.reason == cmd::Reason::building_refused);
    CHECK(r.code == ct::kReserveNotOwned);
    CHECK(r.message_a == 0x14);
    CHECK(r.message_b == 0x39);
    own_land(w, 40, 40);
    REQUIRE(cmd::apply(reserve_cmd(12, 0, 40, 40), t).ok());
    CHECK(cmd::apply(reserve_cmd(12, 0, 40, 40), t).code == ct::kReservedSite);  // the same site again
    CHECK(cmd::apply(reserve_cmd(13, 0, 40, 40), t).code == ct::kReservedSite);  // another building on it
    CHECK(w.c.state.reservations.size() == 1);
    // Ski slopes, water projects and ports are not reserved.
    CHECK(cmd::apply(reserve_cmd(14, 3, 60, 60), t).code == ct::kReserveClass);
    CHECK(cmd::apply(reserve_cmd(ct::kPortTool, 0, 60, 60), t).code == ct::kReserveClass);
    CHECK(cmd::apply(reserve_cmd(12, 9, 60, 60), t).reason == cmd::Reason::invalid_argument);  // no such variant
    // The map editor's free commands do not reserve.
    CHECK(cmd::apply(reserve_cmd(12, 0, 50, 50), t, true).reason == cmd::Reason::invalid_argument);
    CHECK(w.c.state.reservations.size() == 1);
}

TEST_CASE("material cell: the second level gets the remainder of the first (#276)", "[sim][city][buildings]") {
    BuildingWorld w;
    // Deposit: level 1 holds a full pile, level 2 is own land: all 3 units go to level 2.
    REQUIRE(w.net.map.set_cell_sprite(50, 50, 1, 1));
    REQUIRE(w.net.map.set_track_sprite(50, 50, 1, 0xFE));
    REQUIRE(w.net.map.set_cell_sprite(50, 50, 2, 1));
    CHECK(ct::detail::material_cell(w.c, 50, 50, 1, 3, false, 1, true) == 3);  // dry run changes nothing
    CHECK(ct::detail::material_cell(w.c, 50, 50, 1, 3, false, 1, false) == 3);
    CHECK(w.net.map.track_sprite(50, 50, 1) == 0xFE);
    CHECK(w.net.map.track_sprite(50, 50, 2) == 0xFD);
    // Take: 1 unit on level 1, 3 on level 2; asking for 4 moves both.
    REQUIRE(w.net.map.set_cell_sprite(51, 50, 1, 1));
    REQUIRE(w.net.map.set_track_sprite(51, 50, 1, 0xFB));
    REQUIRE(w.net.map.set_cell_sprite(51, 50, 2, 1));
    REQUIRE(w.net.map.set_track_sprite(51, 50, 2, 0xFD));
    CHECK(ct::detail::material_cell(w.c, 51, 50, 1, 4, true, 1, false) == 4);
    CHECK(w.net.map.track_sprite(51, 50, 1) == 0xFF);
    CHECK(w.net.map.track_sprite(51, 50, 2) == 0xFF);
    // A track piece on the first level leaves everything to the second one.
    REQUIRE(w.net.map.set_cell_sprite(52, 50, 1, 1));
    REQUIRE(w.net.map.set_track_sprite(52, 50, 1, 0x41));
    REQUIRE(w.net.map.set_cell_sprite(52, 50, 2, 1));
    CHECK(ct::detail::material_cell(w.c, 52, 50, 1, 2, false, 1, false) == 2);
    CHECK(w.net.map.track_sprite(52, 50, 2) == 0xFC);
}

TEST_CASE("reserve: the site gets no material pile and no other building", "[sim][city][buildings][reserve]") {
    BuildingWorld w;
    own_land(w, 40, 40);
    own_land(w, 41, 40);
    // Deposit mode puts units on own land (sprite 1): both cells take one before the reservation.
    BuildingWorld plain;
    own_land(plain, 40, 40);
    CHECK(ct::detail::material_cell(plain.c, 40, 40, kLevel, 2, false, 1, false) == 2);
    cmd::Controls controls;
    REQUIRE(cmd::apply(reserve_cmd(12, 0, 40, 40), demolish_target(w, controls)).ok());
    CHECK(ct::detail::material_cell(w.c, 40, 40, kLevel, 2, false, 1, false) == 0);  // blocked
    CHECK(w.piece(40, 40) == 0xFF);
    CHECK(ct::detail::material_cell(w.c, 41, 40, kLevel, 2, false, 1, false) == 2);  // the next cell is not
    // Taking from a reserved cell's pile is not affected (there is none; the ring goes on).
    w.pile(60, 60);
    CHECK(ct::detail::material_cell(w.c, 60, 60, kLevel, 1, true, 1, false) == 1);
    // Another building tool, or the same tool with another variant, does not build there; money and map stay.
    w.state.cash = 100'000'000;
    w.pile(42, 40);
    const std::vector<std::uint8_t> before = w.snapshot();
    const ct::BuildingResult other = w.place(12, 1, 40, 40);
    CHECK(other.code == ct::kReservedSite);
    CHECK(other.message == tr::Message{.a = 0x14, .b = 0x39});
    CHECK(w.place(13, 0, 40, 40).code == ct::kReservedSite);
    CHECK(w.snapshot() == before);
    // The very site builds, pays and drops the reservation.
    const std::int64_t cash = w.state.cash;
    const ct::BuildingResult built = w.place(12, 0, 40, 40);
    REQUIRE(built.ok());
    CHECK(w.state.cash == cash - built.booked);
    CHECK(built.booked > 0);
    CHECK(w.sprite(40, 40) == 0xF0);
    CHECK(w.c.state.reservations.empty());
    CHECK(w.c.state.reservations_used);  // the game stays marked
}

TEST_CASE("reserve: a multi-cell site blocks every cell of its footprint", "[sim][city][buildings][reserve]") {
    BuildingWorld w;
    w.c.tables.set_u8(ct::kDsFootprints + (0xBA - 0xA8), 0x22);
    static constexpr std::array<std::uint16_t, 4> kPieces{0xBA, 0xC0, 0xC1, 0xC2};
    for (std::uint32_t i = 0; i < kPieces.size(); ++i) {
        w.c.tables.set_u16(ct::kDsPieces + 2 * i, kPieces[i]);
    }
    const tr::Cell cells[4] = {{70, 70}, w.step({70, 70}, 3), w.step({70, 70}, 5), w.step(w.step({70, 70}, 5), 3)};
    for (const tr::Cell c : cells) {
        own_land(w, c.x, c.y);
    }
    cmd::Controls controls;
    REQUIRE(cmd::apply(reserve_cmd(ct::kAirportTool, 0, 70, 70), demolish_target(w, controls)).ok());
    REQUIRE(w.c.state.reservations.size() == 1);
    CHECK(w.c.state.reservations[0].cells.size() == 4);
    for (const tr::Cell c : cells) {
        CHECK(ct::reserved(w.c, c.x, c.y));
    }
    // One cell of the footprint not own: no reservation.
    BuildingWorld v;
    v.c.tables.set_u8(ct::kDsFootprints + (0xBA - 0xA8), 0x22);
    for (std::uint32_t i = 0; i < kPieces.size(); ++i) {
        v.c.tables.set_u16(ct::kDsPieces + 2 * i, kPieces[i]);
    }
    own_land(v, 70, 70);
    CHECK(cmd::apply(reserve_cmd(ct::kAirportTool, 0, 70, 70), demolish_target(v, controls)).code ==
          ct::kReserveNotOwned);
}

TEST_CASE("reserve: removal takes the ghost away for nothing (tool, demolish tool)",
          "[sim][city][buildings][reserve][demolish][cmd]") {
    BuildingWorld w;
    cmd::Controls controls;
    const cmd::Target t = demolish_target(w, controls);
    for (const cmd::Command& removal :
         {cmd::Command{cmd::BuildingRemove{.tool = 12, .variant = 0, .x = 40, .ys = 40 - 2 * kLevel, .view_level = 15}},
          cmd::Command{demolish_cmd(40, 40)}}) {
        own_land(w, 40, 40);
        REQUIRE(cmd::apply(reserve_cmd(12, 0, 40, 40), t).ok());
        const std::int64_t cash = w.state.cash;
        const std::vector<std::uint8_t> before = w.snapshot();
        const ct::DemolishResult plan_unused = ct::demolish_target(w.c, w.state, 40, 40 - 2 * kLevel, 15);
        (void)plan_unused;
        // The demolish tool's plan offers the removal and shows the ghost's cells.
        const cmd::DemolishPlan plan =
            cmd::plan_demolish(w.net, &w.c, w.state, 40, 40 - 2 * kLevel, 15, cmd::DemolishScope::own_buildings,
                               [&](const cmd::Command& c) { return cmd::validate(c, t); });
        REQUIRE(plan.command.has_value());
        CHECK(plan.cells == std::vector<tr::Cell>{{40, 40}});
        CHECK(plan.result.ok());
        CHECK(plan.result.amount == 0);
        const cmd::Result r = cmd::apply(removal, t);
        REQUIRE(r.ok());
        CHECK(r.amount == 0);
        CHECK(w.state.cash == cash);
        CHECK(w.snapshot() == before);
        CHECK(w.c.state.reservations.empty());
        CHECK_FALSE(ct::reserved(w.c, 40, 40));
    }
    // Without a reservation the remove click is the original's refusal (nothing built there).
    CHECK(cmd::apply(cmd::BuildingRemove{.tool = 12, .variant = 0, .x = 40, .ys = 40 - 2 * kLevel, .view_level = 15}, t)
              .code == -7);
}

TEST_CASE("reserve: the validation checks run on copies, the city is the same without reservations",
          "[sim][city][buildings][reserve]") {
    // Switch off = no command: a world that never reserves behaves exactly as before (same snapshot, same results).
    BuildingWorld a;
    BuildingWorld b;
    for (BuildingWorld* x : {&a, &b}) {
        x->pile(42, 40);
        own_land(*x, 40, 40);
    }
    CHECK(a.place(12, 0, 40, 40).booked == b.place(12, 0, 40, 40).booked);
    CHECK(a.snapshot() == b.snapshot());
    CHECK(a.c.state.reservations.empty());
    CHECK_FALSE(a.c.state.reservations_used);
    // sketch_reservations draws them on a copy and keeps the list.
    BuildingWorld w;
    own_land(w, 40, 40);
    cmd::Controls controls;
    REQUIRE(cmd::apply(reserve_cmd(12, 0, 40, 40), demolish_target(w, controls)).ok());
    tr::Network net_copy = w.net;  // as the app does: the picture is drawn on copies of the network and the city
    ct::City copy = w.c;
    copy.net = &net_copy;
    GameState state = w.state;
    ct::sketch_reservations(copy, state);
    CHECK(copy.state.reservations.size() == 1);
    CHECK(net_copy.map.cell_sprite(40, 40, kLevel) == 0xF0);  // built on the copy
    CHECK(w.sprite(40, 40) == 1);                             // not on the game's map
}

namespace {

// A simulation on a building world with the commands scheduled up front.
struct ReserveRun {
    BuildingWorld w;
    tr::TransportWorld world{w.net};
    Simulation sim{w.state, world, Rng{}, w.rules};
    ReserveRun() {
        own_land(w, 40, 40);
        own_land(w, 44, 40);
        own_land(w, 48, 40);
        w.pile(42, 40);  // the material the first building takes
        w.state.cash = 500'000'000;
        sim.attach(&w.net, &w.c);
        w.c.rng = &sim.rng();
    }
    [[nodiscard]] std::vector<std::uint8_t> bytes() {
        w.state = sim.state();
        std::vector<std::uint8_t> out = w.snapshot();
        for (const ct::Reservation& r : w.c.state.reservations) {
            out.push_back(static_cast<std::uint8_t>(r.tool));
            out.push_back(static_cast<std::uint8_t>(r.cells.size()));
            for (const tr::Cell c : r.cells) {
                out.push_back(static_cast<std::uint8_t>(c.x));
                out.push_back(static_cast<std::uint8_t>(c.y));
            }
        }
        out.push_back(w.c.state.reservations_used ? 1 : 0);
        return out;
    }
};

std::vector<cmd::Issued> reserve_scenario() {
    return {
        {.tick = 0, .free = false, .command = reserve_cmd(12, 0, 40, 40)},
        {.tick = 1, .free = false, .command = reserve_cmd(13, 0, 44, 40)},
        {.tick = 2, .free = false, .command = reserve_cmd(12, 0, 48, 40)},
        {.tick = 5, .free = false, .command = place_cmd(12, 0, 40, 40)},  // builds the first
        {.tick = 6, .free = false, .command = place_cmd(12, 1, 44, 40)},  // refused: another variant
        {.tick = 9, .free = false, .command = cmd::BuildingDemolish{.x = 48, .ys = 40 - 2 * kLevel, .view_level = 15}}};
}

}  // namespace

TEST_CASE("reserve: placing and removing are journal commands - the same list, the same state, replayable",
          "[sim][city][buildings][reserve][cmd]") {
    constexpr std::uint64_t kTicks = 400;
    ReserveRun a;
    ReserveRun b;
    for (const cmd::Issued& i : reserve_scenario()) {
        REQUIRE(a.sim.schedule(i));
        REQUIRE(b.sim.schedule(i));
    }
    (void)a.sim.run_ticks(kTicks);
    (void)b.sim.run_ticks(kTicks);
    CHECK(a.bytes() == b.bytes());
    CHECK(a.w.c.state.reservations.size() == 1);  // the second site: tool 13 at (44, 40)
    CHECK(a.w.sprite(40, 40) == 0xF0);
    CHECK(a.w.sprite(44, 40) == 1);
    CHECK(a.w.sprite(48, 40) == 1);
    CHECK(a.sim.journal().size() == reserve_scenario().size());
    // The journal through JSON replays to the same bytes.
    const auto replayed = oa4::save::parse_commands(oa4::save::commands_to_json(a.sim.journal()).dump());
    ReserveRun c;
    for (const cmd::Issued& i : replayed) {
        REQUIRE(c.sim.schedule(i));
    }
    (void)c.sim.run_ticks(kTicks);
    CHECK(c.bytes() == a.bytes());
}

// --- count limits (issue #363, transport.md 3.8.5j) ---

TEST_CASE("more airports: off the second airport is refused, on every airport gets its own pair of planes",
          "[sim][city][buildings][limits]") {
    BuildingWorld w;
    for (const int x : {70, 80, 90}) {
        w.pile(x, x + 2);
    }
    REQUIRE(w.place(ct::kAirportTool, 0, 70, 70).ok());
    CHECK(w.place(ct::kAirportTool, 0, 80, 80).code == -14);  // the original's rule while the switch is off
    CHECK_FALSE(ct::airports_over_limit(w.c));

    w.net.rules.tweak.more_airports = true;
    const ct::BuildingResult b = w.place(ct::kAirportTool, 0, 80, 80);
    REQUIRE(b.ok());
    CHECK(b.news.empty());  // news 0x39 only for the first airport
    REQUIRE(w.place(ct::kAirportTool, 0, 90, 90).ok());
    CHECK(w.c.state.stats.airport == 3);
    REQUIRE(w.state.planes.records.size() == 6);
    CHECK(ct::airports_over_limit(w.c));
    const auto home_of = [&w](std::size_t i) {
        return std::pair{w.state.planes.records[i].home_x, w.state.planes.records[i].home_y};
    };
    const auto first = home_of(0);
    const auto third = home_of(4);
    CHECK(first != home_of(2));
    // The middle one goes: its pair is erased, the others keep theirs.
    REQUIRE(w.remove(ct::kAirportTool, 0, 80, 80).ok());
    CHECK(w.c.state.stats.airport == 2);
    REQUIRE(w.state.planes.records.size() == 4);
    CHECK(home_of(0) == first);
    CHECK(home_of(2) == third);
    // The first goes: the last airport's pair becomes records 0 and 1 (the ones AV.DAT holds).
    REQUIRE(w.remove(ct::kAirportTool, 0, 70, 70).ok());
    CHECK(w.c.state.stats.airport == 1);
    REQUIRE(w.state.planes.records.size() == 2);
    CHECK(home_of(0) == third);
    CHECK(w.state.planes.records[0].active == 1);
    // The last one: the original's removal.
    REQUIRE(w.remove(ct::kAirportTool, 0, 90, 90).ok());
    CHECK(w.c.state.stats.airport == 0);
    CHECK(w.state.planes.records.size() == 2);
    CHECK(w.state.planes.records[0].active == 0);
}

TEST_CASE("more airports: set_rule off is locked while more than one airport stands; journal replays the same",
          "[sim][city][buildings][limits][cmd][rules]") {
    const auto run = [](BuildingWorld& w) {
        cmd::Controls controls;
        w.rules.modern_construction = true;  // set_rule runs in a Modern game only
        w.net.rules = w.rules;
        cmd::Target t = demolish_target(w, controls);
        t.edit_rules = &w.rules;
        w.pile(70, 72);
        w.pile(80, 82);
        REQUIRE(cmd::apply(cmd::make_set_rule("tweak.more_airports", 1), t).ok());
        REQUIRE(w.net.rules.tweak.more_airports);
        REQUIRE(cmd::apply(place_cmd(ct::kAirportTool, 0, 70, 70), t).ok());
        CHECK(cmd::rule_lock(cmd::make_set_rule("tweak.more_airports", 0), t) == cmd::RuleLock::none);
        REQUIRE(cmd::apply(place_cmd(ct::kAirportTool, 0, 80, 80), t).ok());
        CHECK(cmd::rule_lock(cmd::make_set_rule("tweak.more_airports", 0), t) == cmd::RuleLock::over_limit);
        const cmd::Result off = cmd::apply(cmd::make_set_rule("tweak.more_airports", 0), t);
        CHECK(off.reason == cmd::Reason::rule_locked);
        CHECK(off.code == static_cast<std::int32_t>(cmd::RuleLock::over_limit));
        CHECK(w.rules.tweak.more_airports);
        // Another rule's lock is not touched by it.
        CHECK(cmd::rule_lock(cmd::make_set_rule("tweak.more_ports", 0), t) == cmd::RuleLock::none);
        REQUIRE(cmd::apply(
                    cmd::BuildingRemove{
                        .tool = ct::kAirportTool, .variant = 0, .x = 80, .ys = 80 - 2 * kLevel, .view_level = kLevel},
                    t)
                    .ok());
        CHECK(cmd::rule_lock(cmd::make_set_rule("tweak.more_airports", 0), t) == cmd::RuleLock::none);
    };
    BuildingWorld a;
    BuildingWorld b;
    run(a);
    run(b);
    CHECK(a.state.planes == b.state.planes);
    CHECK(a.state.cash == b.state.cash);
    CHECK(a.c.state.stats.airport == b.c.state.stats.airport);
    CHECK(a.snapshot() == b.snapshot());
    CHECK(cmd::rule_lock_name(cmd::RuleLock::over_limit) == "over_limit");
    CHECK(option_mid_game("tweak.more_airports") == MidGame::unless_over_limit);
    CHECK(option_mid_game("tweak.more_ports") == MidGame::unless_over_limit);
}
