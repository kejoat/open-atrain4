// Ground types and town houses of the player-facing editor (#71 items 2, 12, 16): the stack comes from the type and
// the cell's height (surface on the ground level, soil below, what lies under the soil stays), only flat cells take a
// surface, buildings, water and tracks refuse, the pipette reads the type back. Synthetic data only.
#include "oa4/editor/ground.hpp"

#include <catch2/catch_test_macros.hpp>

#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/document.hpp"

using namespace oa4::editor;
namespace tr = oa4::sim::transport;

namespace {

Stack ground_stack(std::uint8_t surface, int level = 3) {
    Stack s{};
    s.fill(tr::kNoSprite);
    for (int l = 0; l < level; ++l) {
        s[static_cast<std::size_t>(l)] = kSoil;
    }
    s[static_cast<std::size_t>(level)] = surface;
    return s;
}

void run(Document& doc, const SurfacePlan& p) {
    REQUIRE(p.ok());
    for (const Command& c : p.commands) {
        REQUIRE(doc.execute(c).ok());
    }
}

}  // namespace

TEST_CASE("ground types: the stack follows the type and the cell's height", "[editor][ground]") {
    auto doc = Document::create_blank(Tables{});
    const tr::MapLayers& map = doc->map();
    // The blank map: open land on level 3, soil below (the shipped maps' most common stack).
    CHECK(cell_stack(map, 20, 20) == ground_stack(0x00));
    CHECK(pick_surface(map, 20, 20)->surface == Surface::open_land);

    run(*doc, surface_commands(map, 20, 20, Surface::field, 3, {}));
    CHECK(cell_stack(map, 20, 20) == ground_stack(0xB3));
    run(*doc, surface_commands(map, 21, 20, Surface::own_land, 3, {}));
    CHECK(cell_stack(map, 21, 20) == ground_stack(0x01));

    // Forest: 0xB8 plus the growth stage in MR bits 14-15; the pipette reads both back.
    run(*doc, surface_commands(map, 22, 20, Surface::forest, 1, {}));
    CHECK(cell_stack(map, 22, 20) == ground_stack(0xB8));
    CHECK((map.mr[tr::MapLayers::index(22, 20)] >> 14) == 1);
    const auto picked = pick_surface(map, 22, 20);
    REQUIRE(picked);
    CHECK(picked->surface == Surface::forest);
    CHECK(picked->stage == 1);
    // Only the stage differs: one command.
    const SurfacePlan stage = surface_commands(map, 22, 20, Surface::forest, 3, {});
    CHECK(stage.commands.size() == 1);
    // Already there: nothing to do.
    CHECK(surface_commands(map, 20, 20, Surface::field, 3, {}).commands.empty());

    // Town houses and ground replace each other.
    run(*doc, surface_commands(map, 20, 20, Surface::houses, 3, {}));
    CHECK(cell_stack(map, 20, 20) == ground_stack(0xBD));
    CHECK(describe_cell(map, 20, 20).kind == CellKind::houses);
    run(*doc, surface_commands(map, 20, 20, Surface::open_land, 3, {}));
    CHECK(cell_stack(map, 20, 20) == ground_stack(0x00));
    CHECK(catalogue_problems(map).empty());
}

TEST_CASE("ground types: a higher cell gets its stack on its own level, passages below stay", "[editor][ground]") {
    auto doc = Document::create_blank(Tables{});
    const tr::MapLayers& map = doc->map();
    // Lift the four corner points of cell (30, 30) to level 5 (quarter levels 20).
    const int x = 30;
    const int y = 30;
    const int xs = x + (y & 1);
    for (const auto& [px, py] : {std::pair{xs, y - 1}, std::pair{x, y}, std::pair{x + 1, y}, std::pair{xs, y + 1}}) {
        REQUIRE(doc->execute(SetHeight{.x = px, .y = py, .height = 20}).ok());
    }
    REQUIRE(flat_cell(map, x, y));
    REQUIRE(map.ground_level(x, y) == 5);
    // An underground passage at level 1 (sprite 0x01 there, like the shipped maps' "L1:01") stays.
    Stack old = ground_stack(0x00);
    old[1] = 0x01;
    REQUIRE(doc->execute(SetCellStack{.x = x, .y = y, .stack = stack_to_hex(old)}).ok());
    run(*doc, surface_commands(map, x, y, Surface::field, 3, {}));
    Stack want = ground_stack(0xB3, 5);
    want[1] = 0x01;
    CHECK(cell_stack(map, x, y) == want);
}

TEST_CASE("ground types: slopes, water, buildings and tracks refuse", "[editor][ground]") {
    auto doc = Document::create_blank(Tables{});
    const tr::MapLayers& map = doc->map();

    // A slope: one corner point higher.
    REQUIRE(doc->execute(SetHeight{.x = 41, .y = 40, .height = 16}).ok());
    REQUIRE_FALSE(flat_cell(map, 40, 40));
    CHECK(surface_commands(map, 40, 40, Surface::field, 3, {}).refusal == SurfaceRefusal::not_flat);
    CHECK_FALSE(describe_cell(map, 40, 40).flat);

    // Water.
    Stack water{};
    water.fill(tr::kNoSprite);
    water[3] = 0x34;
    water[0] = kSoil;
    REQUIRE(doc->execute(SetCellStack{.x = 50, .y = 50, .stack = stack_to_hex(water)}).ok());
    CHECK(surface_commands(map, 50, 50, Surface::open_land, 3, {}).refusal == SurfaceRefusal::water);
    CHECK(describe_cell(map, 50, 50).kind == CellKind::water);
    CHECK_FALSE(pick_surface(map, 50, 50));

    // A building of the build menu (0x93) and a high-rise.
    REQUIRE(doc->execute(SetCellStack{.x = 52, .y = 50, .stack = stack_to_hex(ground_stack(0x93))}).ok());
    const SurfacePlan b = surface_commands(map, 52, 50, Surface::forest, 3, {});
    CHECK(b.refusal == SurfaceRefusal::building);
    CHECK(b.cell.kind == CellKind::building);
    REQUIRE(doc->execute(SetTower{.x = 54, .y = 50, .sprite = 0x98, .built = 1, .target = 2, .growing = 1}).ok());
    CHECK(surface_commands(map, 54, 50, Surface::open_land, 3, {}).refusal == SurfaceRefusal::building);
    CHECK(describe_cell(map, 54, 50).kind == CellKind::tower);

    // A track piece on the ground level: refused, unless the expert asks for ground under tracks.
    REQUIRE(doc->execute(SetTrackSprite{.x = 60, .y = 60, .level = 3, .sprite = 0x40}).ok());
    CHECK(describe_cell(map, 60, 60).track);
    CHECK(surface_commands(map, 60, 60, Surface::field, 3, {}).refusal == SurfaceRefusal::track);
    const SurfacePlan under = surface_commands(map, 60, 60, Surface::field, 3, {.under_track = true});
    CHECK(under.ok());
    CHECK_FALSE(under.commands.empty());
    // Painting what is already there under a track is no refusal (nothing changes).
    CHECK(surface_commands(map, 60, 60, Surface::open_land, 3, {}).ok());

    CHECK(surface_commands(map, -1, 3, Surface::field, 3, {}).refusal == SurfaceRefusal::outside);
}
