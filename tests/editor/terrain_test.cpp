// Terrain tools of the map editor (src/editor/terrain, roadmap M9.4): brush geometry, one test per tool, the corner
// rules of map-editor.md 4.1 (spread <= 4 with propagation, MH bits 6-7 kept, occupied cells refuse), strokes as one
// undo step, journal round trip, and the property test: after any random stroke every cell keeps the corner rule.
#include "oa4/editor/terrain.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor/validator.hpp"

using namespace oa4::editor;
namespace tr = oa4::sim::transport;
using terrain::GridPoint;

namespace {

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

int h(const tr::MapLayers& m, int x, int y) {
    return m.height_raw(x, y) & 0x3F;
}

TerrainEdit edit(const char* tool, int x, int y, int radius, int strength = 4, int height = 12) {
    return {.tool = tool, .x = x, .y = y, .radius = radius, .strength = strength, .height = height};
}

struct Rand {
    std::uint32_t x;
    std::uint32_t next() {
        x ^= x << 13U;
        x ^= x >> 17U;
        x ^= x << 5U;
        return x;
    }
    int in(int lo, int hi) { return lo + static_cast<int>(next() % static_cast<std::uint32_t>(hi - lo + 1)); }
};

}  // namespace

TEST_CASE("terrain brush: round on the ground, clipped to the map", "[editor][terrain]") {
    CHECK(terrain::brush(40, 40, 0) == std::vector<GridPoint>{{40, 40}});
    const auto b = terrain::brush(40, 40, 1);
    CHECK(b.size() == 9);  // centre, 2 in the row, 2 in each neighbour row, 1 two rows up and down
    CHECK(std::ranges::find(b, GridPoint{40, 38}) != b.end());
    CHECK(std::ranges::find(b, GridPoint{39, 41}) != b.end());
    CHECK(std::ranges::find(b, GridPoint{41, 41}) == b.end());
    for (const GridPoint p : terrain::brush(0, 0, 4)) {
        CHECK(tr::MapLayers::inside(p.x, p.y));
    }
    CHECK(terrain::brush(0, 0, 3).size() < terrain::brush(64, 64, 3).size());
}

TEST_CASE("terrain raise and lower: the base follows the peak, nothing else moves", "[editor][terrain]") {
    tr::MapLayers m;
    auto p = terrain::apply(m, edit("raise", 40, 40, 0, 12));
    REQUIRE(p.ok());
    CHECK(h(m, 40, 40) == 24);
    for (const GridPoint c : terrain::cell_corners(40, 40)) {
        CHECK(h(m, c.x, c.y) >= 20);
    }
    CHECK(h(m, 40, 50) == 12);
    CHECK(terrain::spread_violations(m).empty());
    // The pyramid: 24 at the peak, 20 on its neighbours, 16 next, 12 untouched.
    CHECK(p.changes.size() > 4);

    REQUIRE(terrain::apply(m, edit("lower", 40, 40, 0, 16)).ok());
    CHECK(h(m, 40, 40) == 8);
    CHECK(terrain::spread_violations(m).empty());

    // Limits: heights stay within 0..63.
    tr::MapLayers low;
    REQUIRE(terrain::apply(low, edit("lower", 10, 10, 2, 16)).ok());
    CHECK(h(low, 10, 10) == 0);
    REQUIRE(terrain::apply(low, edit("lower", 10, 10, 2, 16)).ok());
    CHECK(h(low, 10, 10) == 0);
    tr::MapLayers high;
    for (int i = 0; i < 5; ++i) {
        REQUIRE(terrain::apply(high, edit("raise", 60, 60, 1, 16)).ok());
    }
    CHECK(h(high, 60, 60) == 63);
    CHECK(terrain::spread_violations(high).empty());
}

TEST_CASE("terrain level, set height and smooth", "[editor][terrain]") {
    tr::MapLayers m;
    REQUIRE(terrain::apply(m, edit("set", 64, 64, 3, 4, 30)).ok());
    for (const GridPoint p : terrain::brush(64, 64, 3)) {
        CHECK(h(m, p.x, p.y) == 30);
    }
    CHECK(terrain::spread_violations(m).empty());

    // Level to the height 12 of the stroke start: the plateau goes, the brush is flat.
    REQUIRE(terrain::apply(m, edit("level", 64, 64, 4, 4, 12)).ok());
    for (const GridPoint p : terrain::brush(64, 64, 4)) {
        CHECK(h(m, p.x, p.y) == 12);
    }
    CHECK(terrain::spread_violations(m).empty());

    // Smooth takes a spike down towards its neighbours, by at most `strength` per application.
    REQUIRE(terrain::apply(m, edit("raise", 20, 20, 0, 16)).ok());
    REQUIRE(h(m, 20, 20) == 28);
    REQUIRE(terrain::apply(m, edit("smooth", 20, 20, 0, 2)).ok());
    CHECK(h(m, 20, 20) == 26);
    for (int i = 0; i < 8; ++i) {
        REQUIRE(terrain::apply(m, edit("smooth", 20, 20, 2, 16)).ok());
    }
    CHECK(h(m, 20, 20) <= 24);
    CHECK(terrain::spread_violations(m).empty());
}

TEST_CASE("terrain water: water sprite at level 3, corners below the ground, catalogue kept", "[editor][terrain]") {
    auto doc = Document::create_blank(test_tables(), 1, "WATER");
    REQUIRE(doc->execute(TerrainEdit{edit("water", 50, 50, 2, 4, 8)}).ok());
    const tr::MapLayers& m = doc->map();
    for (const GridPoint c : terrain::brush(50, 50, 2)) {
        CHECK(m.cell_sprite(c.x, c.y, kWaterLevel) == kWaterSprite);
        for (const GridPoint p : terrain::cell_corners(c.x, c.y)) {
            CHECK(h(m, p.x, p.y) <= 8);
        }
    }
    CHECK(m.cell_sprite(50, 60, kWaterLevel) != kWaterSprite);
    CHECK(terrain::spread_violations(m).empty());
    tr::MapLayers recount = m;
    recount.recount();
    CHECK(recount.dc == m.dc);
    // Water corners must stay below the ground (12).
    CHECK(doc->execute(TerrainEdit{edit("water", 50, 50, 2, 4, 12)}).refusal == Refusal::invalid_argument);
}

TEST_CASE("terrain: the ground follows - a slope loses its forest, a levelled slope gets open land",
          "[editor][terrain][ground]") {
    auto doc = Document::create_blank(test_tables(), 1, "FOLLOW");
    const auto plan = surface_commands(doc->map(), 40, 40, Surface::forest, 3, {});
    REQUIRE(plan.ok());
    for (const Command& c : plan.commands) {
        REQUIRE(doc->execute(c).ok());
    }
    REQUIRE(describe_cell(doc->map(), 40, 40).kind == CellKind::forest);
    // A one-cell raise tilts the cell (and its neighbours): no forest on a slope any more.
    REQUIRE(doc->execute(TerrainEdit{edit("raise", 40, 40, 0, 4)}).ok());
    const CellInfo sloped = describe_cell(doc->map(), 40, 40);
    CHECK_FALSE(sloped.flat);
    CHECK(sloped.kind == CellKind::slope);
    // Levelling it again: flat land becomes open land, not the old forest and not bare soil.
    REQUIRE(doc->execute(TerrainEdit{edit("level", 40, 40, 2, 4, 12)}).ok());
    const CellInfo flat = describe_cell(doc->map(), 40, 40);
    CHECK(flat.flat);
    CHECK(flat.kind == CellKind::open_land);
    // A flat forest that is raised together with its whole area keeps its type on the new level.
    const auto again = surface_commands(doc->map(), 60, 60, Surface::field, 3, {});
    REQUIRE(again.ok());
    for (const Command& c : again.commands) {
        REQUIRE(doc->execute(c).ok());
    }
    REQUIRE(doc->execute(TerrainEdit{edit("raise", 60, 60, 3, 4)}).ok());
    const CellInfo raised = describe_cell(doc->map(), 60, 60);
    if (raised.flat) {
        CHECK(raised.kind == CellKind::field);
        CHECK(raised.top == raised.level);
    }
    tr::MapLayers recount = doc->map();
    recount.recount();
    CHECK(recount.dc == doc->map().dc);
}

TEST_CASE("terrain tools keep MH bits 6-7 and refuse occupied cells", "[editor][terrain]") {
    auto doc = Document::create_blank(test_tables(), 1, "LOCKED");
    // A building sprite on (30, 30), a track piece on (70, 30).
    REQUIRE(doc->execute(SetCellSprite{.x = 30, .y = 30, .level = 3, .sprite = 0x40}).ok());
    REQUIRE(doc->execute(SetTrackSprite{.x = 70, .y = 30, .level = 3, .sprite = 0x01}).ok());
    const std::string hash = doc->state_hash();
    const std::size_t steps = doc->history().cursor();
    const Result r = doc->execute(TerrainEdit{edit("raise", 31, 30, 1, 4)});
    CHECK(r.refusal == Refusal::occupied);
    CHECK_THAT(r.message, Catch::Matchers::ContainsSubstring("(30, 30)"));
    CHECK(doc->execute(TerrainEdit{edit("water", 70, 30, 0, 4, 8)}).refusal == Refusal::occupied);
    CHECK(doc->state_hash() == hash);
    CHECK(doc->history().cursor() == steps);
    // Far enough away the propagation does not reach the building: allowed.
    CHECK(doc->execute(TerrainEdit{edit("raise", 40, 30, 1, 4)}).ok());
    // The dry run names the blocked cells for the preview.
    const terrain::Plan p = terrain::plan(doc->map(), edit("raise", 30, 30, 0, 4));
    CHECK(p.outcome == terrain::Outcome::occupied);
    CHECK(std::ranges::find(p.blocked, GridPoint{30, 30}) != p.blocked.end());

    // Bits 6-7 (water frame, slope sub-step) survive every tool.
    tr::MapLayers m;
    m.mh[tr::MapLayers::index(10, 10)] = static_cast<std::uint8_t>(0xC0U | 12U);
    REQUIRE(terrain::apply(m, edit("raise", 10, 10, 1, 8)).ok());
    CHECK((m.height_raw(10, 10) & 0xC0) == 0xC0);
    CHECK(h(m, 10, 10) == 20);

    // Invalid parameters.
    CHECK(terrain::plan(m, edit("dig", 10, 10, 0)).outcome == terrain::Outcome::invalid_argument);
    CHECK(terrain::plan(m, edit("raise", 128, 10, 0)).outcome == terrain::Outcome::invalid_argument);
    CHECK(terrain::plan(m, edit("raise", 10, 10, 9)).outcome == terrain::Outcome::invalid_argument);
    CHECK(terrain::plan(m, edit("raise", 10, 10, 1, 0)).outcome == terrain::Outcome::invalid_argument);
    CHECK(terrain::plan(m, edit("set", 10, 10, 1, 4, 64)).outcome == terrain::Outcome::invalid_argument);
}

TEST_CASE("a terrain stroke is one undo step and replays from the journal", "[editor][terrain]") {
    auto doc = Document::create_blank(test_tables(), 1, "STROKE");
    const std::string start = doc->state_hash();
    doc->begin("terrain raise");
    for (int x = 20; x < 30; ++x) {
        REQUIRE(doc->execute(TerrainEdit{edit("raise", x, 40, 2, 4)}).ok());
    }
    REQUIRE(doc->execute(TerrainEdit{edit("water", 60, 60, 1, 4, 8)}).ok());
    doc->commit();
    CHECK(doc->history().cursor() == 1);
    const std::string after = doc->state_hash();
    CHECK(after != start);
    CHECK(doc->undo());
    CHECK(doc->state_hash() == start);
    CHECK(doc->redo());
    CHECK(doc->state_hash() == after);

    // The command survives the journal's JSON form.
    const Command c = TerrainEdit{edit("smooth", 3, 4, 5, 6, 7)};
    std::string error;
    const auto back = from_json(to_json(c), error);
    REQUIRE(back.has_value());
    CHECK(to_string(*back) == to_string(c));
    CHECK(to_string(c) == "terrain tool=\"smooth\" x=3 y=4 radius=5 strength=6 height=7 smooth=0");
}

TEST_CASE("smooth hill: a dome with even slopes instead of a wall; off by default", "[editor][terrain]") {
    tr::MapLayers plain;
    tr::MapLayers dome;
    TerrainEdit e = edit("raise", 40, 40, 4, 8);
    REQUIRE(terrain::apply(plain, e).ok());
    e.smooth = 1;
    REQUIRE(terrain::apply(dome, e).ok());
    CHECK(terrain::spread_violations(dome).empty());

    // Classic: a plateau of +8 (one wall of 8 quarters spread by the propagation, the plateau is flat).
    CHECK(h(plain, 40, 40) == h(plain, 41, 40));
    // Smooth: peak is the full strength, the slope falls monotonically away from the centre, a quarter or two a cell.
    CHECK(h(dome, 40, 40) == 20);
    int prev = h(dome, 40, 40);
    for (int x = 41; x <= 46; ++x) {
        const int v = h(dome, x, 40);
        CHECK(v <= prev);
        CHECK(prev - v <= 2);
        prev = v;
    }
    CHECK(h(dome, 46, 40) == 12);
    // No cell of the dome is steeper than 2 quarters (the classic hill has a wall of up to 4).
    for (int y = 30; y < 51; ++y) {
        for (int x = 30; x < 51; ++x) {
            CHECK(terrain::cell_spread(dome, x, y) <= 3);
        }
    }

    // Lowering mirrors it; a tiny brush with a high strength still keeps the corner rule.
    tr::MapLayers pit;
    e.tool = "lower";
    REQUIRE(terrain::apply(pit, e).ok());
    CHECK(h(pit, 40, 40) == 4);
    CHECK(terrain::spread_violations(pit).empty());
    tr::MapLayers spike;
    REQUIRE(
        terrain::apply(spike, TerrainEdit{.tool = "raise", .x = 40, .y = 40, .radius = 1, .strength = 16, .smooth = 1})
            .ok());
    CHECK(terrain::spread_violations(spike).empty());
    CHECK(h(spike, 40, 40) > 12);

    // Other tools ignore the flag; a value outside 0/1 is refused.
    CHECK_FALSE(terrain::plan(plain, TerrainEdit{.tool = "raise", .x = 40, .y = 40, .smooth = 2}).ok());
}

TEST_CASE("smooth hill: occupied cells still refuse, the stroke is one undo step and replays", "[editor][terrain]") {
    auto doc = Document::create_blank(test_tables(), 1, "DOME");
    const std::string start = doc->state_hash();
    doc->begin("terrain raise");
    for (int x = 30; x < 36; ++x) {
        REQUIRE(
            doc->execute(TerrainEdit{.tool = "raise", .x = x, .y = 40, .radius = 3, .strength = 4, .smooth = 1}).ok());
    }
    doc->commit();
    CHECK(terrain::spread_violations(doc->map()).empty());
    CHECK(doc->undo());
    CHECK(doc->state_hash() == start);

    const Command c = TerrainEdit{.tool = "raise", .x = 3, .y = 4, .radius = 2, .strength = 4, .smooth = 1};
    std::string error;
    const auto back = from_json(to_json(c), error);
    REQUIRE(back.has_value());
    CHECK(to_string(*back) == to_string(c));
    // An old journal line without the field replays as the classic tool.
    const auto old = from_json(oa4::save::Json::parse(R"({"cmd":"terrain","tool":"raise","x":3,"y":4})"), error);
    REQUIRE(old.has_value());
    CHECK(to_string(*old).ends_with("smooth=0"));
}

TEST_CASE("property: after any random terrain stroke every cell keeps the corner rule", "[editor][terrain]") {
    tr::MapLayers m;
    Rand r{0x9E3779B9U};
    // Occupied cells and per-cell bits 6-7 scattered over the map; both must survive.
    std::vector<GridPoint> occupied;
    for (int i = 0; i < 40; ++i) {
        const GridPoint c{r.in(0, 127), r.in(0, 127)};
        REQUIRE(m.set_cell_sprite(c.x, c.y, 3, 0x40));
        occupied.push_back(c);
    }
    for (int i = 0; i < 400; ++i) {
        std::uint8_t& v = m.mh[tr::MapLayers::index(r.in(0, 127), r.in(0, 127))];
        v = static_cast<std::uint8_t>((v & 0x3FU) | (static_cast<unsigned>(r.in(1, 3)) << 6U));
    }
    const std::vector<std::uint8_t> flags = [&] {
        std::vector<std::uint8_t> f;
        for (const std::uint8_t v : m.mh) {
            f.push_back(static_cast<std::uint8_t>(v & 0xC0U));
        }
        return f;
    }();
    const auto locked_heights = [&] {
        std::vector<int> out;
        for (const GridPoint c : occupied) {
            for (const GridPoint p : terrain::cell_corners(c.x, c.y)) {
                out.push_back(h(m, p.x, p.y));
            }
        }
        return out;
    };
    const std::vector<int> locked = locked_heights();
    constexpr std::array<const char*, 6> kTools{"raise", "lower", "level", "smooth", "set", "water"};
    int applied = 0;
    int refused = 0;
    for (int stroke = 0; stroke < 300; ++stroke) {
        const char* tool = kTools[static_cast<std::size_t>(r.in(0, 5))];
        const int radius = r.in(0, 6);
        const int strength = r.in(1, 16);
        const int height = std::string_view{tool} == "water" ? r.in(0, 11) : r.in(0, 63);
        int x = r.in(0, 127);
        int y = r.in(0, 127);
        for (int step = r.in(1, 6); step > 0; --step) {
            const terrain::Plan p = terrain::apply(m, edit(tool, x, y, radius, strength, height));
            (p.ok() ? applied : refused) += 1;
            INFO(p.message);
            REQUIRE(
                (p.ok() || p.outcome == terrain::Outcome::occupied || p.outcome == terrain::Outcome::catalogue_full));
            x = std::clamp(x + r.in(-2, 2), 0, 127);
            y = std::clamp(y + r.in(-2, 2), 0, 127);
        }
        INFO("stroke " << stroke << " tool " << tool << " radius " << radius);
        REQUIRE(terrain::spread_violations(m).empty());
    }
    CHECK(locked_heights() == locked);
    for (std::size_t i = 0; i < m.mh.size(); ++i) {
        REQUIRE((m.mh[i] & 0xC0U) == flags[i]);
    }
    CHECK(applied > 300);
    CHECK(refused > 0);
}

TEST_CASE("property: random terrain strokes in a document keep the validator's terrain rule green",
          "[editor][terrain]") {
    auto doc = Document::create_blank(test_tables(), 1, "PROPERTY");
    Rand r{12345U};
    constexpr std::array<const char*, 6> kTools{"raise", "lower", "level", "smooth", "set", "water"};
    for (int stroke = 0; stroke < 25; ++stroke) {
        const char* tool = kTools[static_cast<std::size_t>(r.in(0, 5))];
        const int height = std::string_view{tool} == "water" ? r.in(0, 11) : r.in(0, 63);
        doc->begin(tool);
        for (int step = r.in(1, 3); step > 0; --step) {
            static_cast<void>(
                doc->execute(TerrainEdit{edit(tool, r.in(0, 127), r.in(0, 127), r.in(0, 5), r.in(1, 16), height)}));
        }
        doc->commit();
        for (const Finding& f : validate(*doc)) {
            INFO(f.message);
            REQUIRE(f.rule != "F-TERRAIN-SPREAD");
        }
    }
    // Every stroke is one undo step: undoing all of them restores the blank map.
    auto blank = Document::create_blank(test_tables(), 1, "PROPERTY");
    while (doc->undo()) {
    }
    CHECK(doc->state_hash() == blank->state_hash());
}
