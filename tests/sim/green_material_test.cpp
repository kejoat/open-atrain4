// Remake rule #224 (tweak.green_without_material, transport.md 3.8.5d) on the synthetic construction fixture: parks and
// woods without building material, every other building unchanged, set_rule determinism and the save round trip.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "build_test_util.hpp"
#include "oa4/save/sidecar.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/commands/execute.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::BuildWorld;
namespace ct = oa4::sim::city;

namespace {

constexpr int kLevel = 3;

// BuildWorld plus the price words and 1 x 1 footprints of building tool 15 (parks 0xB4..0xB7 from the piece table,
// woods 0xB8, church 0xBE).
struct GreenWorld : BuildWorld {
    GreenWorld() {
        static constexpr std::array<int, 14> kCounts{2, 4, 9, 6, 5, 8, 3, 9, 15, 0, 1, 1, 1, 1};
        for (int tool = 10; tool <= 23; ++tool) {
            net.tables.set_u16(kDsToolPriceCounts + 2 * static_cast<std::uint32_t>(tool),
                               static_cast<std::uint16_t>(kCounts[static_cast<std::size_t>(tool - 10)]));
        }
        for (int index = 16; index < 82; ++index) {
            c.tables.set_u16(ct::kDsBuildingPrices + 2 * static_cast<std::uint32_t>(index), 10);
            net.tables.set_u16(kDsToolPrices + 2 * static_cast<std::uint32_t>(index), 10);
        }
        for (const int id : {0xB4, 0xB8, 0xBE}) {
            c.tables.set_u8(ct::kDsFootprints + static_cast<std::uint32_t>(id - 0xA8), 0x11);
        }
        c.tables.set_u16(ct::kDsPieces, 0xB4);  // the park's one piece (the first piece-table entry)
        c.init_from_tables();
    }
    // One pile of 4 units at (x, y) on own land at the ground level.
    void pile(int x, int y) {
        REQUIRE(net.map.set_cell_sprite(x, y, kLevel, 1));
        REQUIRE(net.map.set_track_sprite(x, y, kLevel, 0xFE));
    }
    ct::BuildingResult place(int variant, int x, int y) {
        return ct::building_tool(
            c, state, {.tool = 15, .variant = variant, .remove = false, .x = x, .ys = y - 2 * kLevel, .view_level = 15},
            false, true);
    }
};

}  // namespace

TEST_CASE("green without material: which buildings (#224)", "[sim][city][buildings][green]") {
    RuleOptions r;
    for (int id = 0xB4; id <= 0xB8; ++id) {
        CHECK_FALSE(ct::material_free(r, 15, id));
    }
    r.tweak.green_without_material = true;
    for (int id = 0xB4; id <= 0xB8; ++id) {
        CHECK(ct::material_free(r, 15, id));  // four parks and the woods
    }
    CHECK_FALSE(ct::material_free(r, 15, 0xBE));  // church / school
    CHECK_FALSE(ct::material_free(r, 15, 0xBF));
    CHECK_FALSE(ct::material_free(r, 12, 0xF0));  // a hotel
    CHECK_FALSE(ct::material_free(r, 14, 0xB4));  // another tool with that number
}

TEST_CASE("green without material: parks and woods build without a pile, other buildings still need one (#224)",
          "[sim][city][buildings][green]") {
    for (const bool on : {false, true}) {
        CAPTURE(on);
        GreenWorld w;
        w.net.rules.tweak.green_without_material = on;
        const ct::BuildingResult woods = w.place(4, 60, 60);
        const ct::BuildingResult park = w.place(0, 70, 70);
        const ct::BuildingResult church = w.place(6, 80, 80);
        CHECK(church.message == Message{.a = 0x14, .b = 0x25});  // always: no material within 32 blocks
        CHECK(w.sprite(80, 80) == 0x00);
        if (on) {
            REQUIRE(woods.ok());
            CHECK(woods.message.none());
            CHECK(w.sprite(60, 60) == 0xB8);
            CHECK(woods.booked == woods.build + woods.land);  // the price is unchanged
            REQUIRE(park.ok());
            CHECK(w.sprite(70, 70) == 0xB4);
        } else {
            CHECK(woods.message == Message{.a = 0x14, .b = 0x25});
            CHECK(park.message == Message{.a = 0x14, .b = 0x25});
            CHECK(w.sprite(60, 60) == 0x00);
            CHECK(w.sprite(70, 70) == 0x00);
        }
    }
    // With a pile nearby the woods take its unit only while the switch is off.
    for (const bool on : {false, true}) {
        CAPTURE(on);
        GreenWorld w;
        w.net.rules.tweak.green_without_material = on;
        w.pile(62, 60);
        REQUIRE(w.place(4, 60, 60).ok());
        CHECK(w.piece(62, 60) == (on ? 0xFE : 0xFD));
    }
}

TEST_CASE("green without material: set_rule mid-game gives the same game as the rule from the start (#224)",
          "[sim][city][buildings][green][cmd]") {
    std::vector<std::uint8_t> from_start;
    for (const bool mid_game : {false, true}) {
        CAPTURE(mid_game);
        GreenWorld w;
        w.rules.modern_construction = true;
        w.rules.tweak.green_without_material = !mid_game;
        w.net.rules = w.rules;
        cmd::Controls controls;
        cmd::Target t{.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c, .controls = &controls};
        t.edit_rules = &w.rules;
        const cmd::BuildingPlace woods{.tool = 15, .variant = 5, .x = 60, .ys = 60 - 2 * kLevel, .view_level = 15};
        if (mid_game) {
            CHECK(cmd::apply(woods, t).reason == cmd::Reason::no_materials);  // still the original's rule
            REQUIRE(cmd::apply(cmd::make_set_rule("tweak.green_without_material", 1), t).ok());
        }
        REQUIRE(cmd::apply(woods, t).ok());
        if (mid_game) {
            CHECK(w.snapshot() == from_start);
            // Off again: the original's rule at once.
            REQUIRE(cmd::apply(cmd::make_set_rule("tweak.green_without_material", 0), t).ok());
            const cmd::BuildingPlace more{.tool = 15, .variant = 4, .x = 70, .ys = 70 - 2 * kLevel, .view_level = 15};
            CHECK(cmd::apply(more, t).reason == cmd::Reason::no_materials);
        } else {
            from_start = w.snapshot();
        }
    }
}

TEST_CASE("green without material: the switch survives save and load (#224)", "[sim][city][buildings][green][save]") {
    RuleOptions r;
    r.tweak.green_without_material = true;
    const oa4::save::Json json = oa4::save::options_to_json(r);
    CHECK(json.keys() == std::vector<std::string>{"tweak.green_without_material"});
    const RuleOptions read = oa4::save::options_from_json(json);
    CHECK(read == r);
    CHECK_FALSE(read.vanilla());
}
