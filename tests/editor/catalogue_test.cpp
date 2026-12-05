// Catalogue manager and painting (src/editor/catalogue, roadmap M9.5): the stack setter with the 1f6e:00aa semantics,
// the invariant "DC = recount, no used row with count 0" after every command, "catalogue full" refusals naming the
// counts, palette sources, find usages, variants, buildings in free mode, factories, piles and subsidiary entries.
// Synthetic data only.
#include "oa4/editor/catalogue.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/sim/city/buildings.hpp"

using namespace oa4::editor;
namespace fs = std::filesystem;
namespace tr = oa4::sim::transport;
namespace ct = oa4::sim::city;
namespace sc = oa4::sim::cmd;
using Catch::Matchers::ContainsSubstring;

namespace {

constexpr int kLevel = 3;

// The construction fixture plus the building tool tables of tests/sim/city_buildings_test.cpp (variant counts,
// prices, a 1 x 1 airport footprint).
Tables building_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    static constexpr std::array<int, 14> kCounts{2, 4, 9, 6, 5, 8, 3, 9, 15, 0, 1, 1, 1, 1};
    for (int tool = 10; tool <= 23; ++tool) {
        t.transport.set_u16(tr::kDsToolPriceCounts + 2 * static_cast<std::uint32_t>(tool),
                            static_cast<std::uint16_t>(kCounts[static_cast<std::size_t>(tool - 10)]));
    }
    for (std::uint32_t index = 16; index < 82; ++index) {
        t.city.set_u16(ct::kDsBuildingPrices + 2 * index, 100);
        t.transport.set_u16(tr::kDsToolPrices + 2 * index, 100);
    }
    t.city.set_u8(ct::kDsFootprints + (0xBA - 0xA8), 0x11);
    t.city.set_u16(ct::kDsPieces, 0xBA);
    t.transport.set_u8(0x1C32 + 0xF0, 0x80 + 12);
    return t;
}

Stack stack_of(std::uint8_t ground, std::uint8_t top = tr::kNoSprite) {
    Stack s{};
    s.fill(tr::kNoSprite);
    s[kLevel] = ground;
    s[kLevel + 1] = top;
    return s;
}

// Runs `c` and checks the catalogue invariants afterwards (the M9.5 acceptance test).
Result run(Document& doc, const Command& c) {
    const Result r = doc.execute(c);
    const std::vector<std::string> problems = catalogue_problems(doc.map());
    INFO(to_string(c) << " -> " << r.message);
    for (const std::string& p : problems) {
        UNSCOPED_INFO(p);
    }
    CHECK(problems.empty());
    return r;
}

Command paint(const Stack& s, int x, int y) {
    return SetCellStack{.x = x, .y = y, .stack = stack_to_hex(s)};
}

}  // namespace

TEST_CASE("catalogue: stack hex round trip and descriptions", "[editor][catalogue]") {
    const Stack s = stack_of(0x01, 0x30);
    const std::string hex = stack_to_hex(s);
    CHECK(hex.size() == 32);
    CHECK(stack_from_hex(hex) == s);
    CHECK_FALSE(stack_from_hex("0011").has_value());
    CHECK_FALSE(stack_from_hex(std::string(32, 'G')).has_value());
    CHECK(describe_stack(s) == "L4 30  L3 01");
    CHECK(sprite_variant(0x31) == SpriteVariant::scatter);
    CHECK(sprite_variant(0xB8) == SpriteVariant::crop);
    CHECK(sprite_variant(0xAE) == SpriteVariant::multi_cell);
    CHECK(sprite_variant(0x01) == SpriteVariant::none);

    std::string error;
    const auto back = from_json(to_json(paint(s, 4, 5)), error);
    REQUIRE(back.has_value());
    CHECK(to_string(*back) == to_string(paint(s, 4, 5)));
}

TEST_CASE("catalogue: DC equals the recount after every command", "[editor][catalogue]") {
    auto doc = Document::create_blank(building_tables(), 1, "CATALOGUE");
    REQUIRE(catalogue_problems(doc->map()).empty());
    const CatalogueUsage start = catalogue_usage(doc->map());

    // Stacks: new rows, reuse of an equal row, release of a row whose last cell is repainted.
    REQUIRE(run(*doc, paint(stack_of(0x01), 10, 10)).ok());
    REQUIRE(run(*doc, paint(stack_of(0x01), 11, 10)).ok());
    CHECK(doc->map().cell_type(10, 10) == doc->map().cell_type(11, 10));
    REQUIRE(run(*doc, paint(stack_of(0x31, 0x40), 12, 10)).ok());
    const std::uint16_t row = doc->map().cell_type(12, 10);
    CHECK(doc->map().dc[row] == 1);
    REQUIRE(run(*doc, paint(stack_of(0x01), 12, 10)).ok());
    CHECK(doc->map().dc[row] == 0);  // released
    CHECK(catalogue_usage(doc->map()).db_used <= start.db_used + 1);
    CHECK(cells_using(doc->map(), doc->map().cell_type(10, 10)).size() >= 3);

    // Single-level setter, crop stage, material piles.
    REQUIRE(run(*doc, SetCellSprite{.x = 20, .y = 20, .level = kLevel, .sprite = 0xB8}).ok());
    REQUIRE(run(*doc, SetCropStage{.x = 20, .y = 20, .stage = 2}).ok());
    CHECK((doc->map().mr[tr::MapLayers::index(20, 20)] >> 14U) == 2U);
    REQUIRE(run(*doc, SetMaterialPile{.x = 10, .y = 10, .level = kLevel, .units = 3}).ok());
    CHECK(doc->map().track_sprite(10, 10, kLevel) == 0xFD);
    REQUIRE(run(*doc, SetMaterialPile{.x = 10, .y = 10, .level = kLevel, .units = 0}).ok());
    CHECK(doc->map().track_sprite(10, 10, kLevel) == tr::kNoSprite);
    const Result pile = run(*doc, SetMaterialPile{.x = 20, .y = 20, .level = kLevel, .units = 1});
    CHECK(pile.refusal == Refusal::invalid_argument);  // 0xB8 is no pile ground

    // Factory and subsidiary entries.
    REQUIRE(run(*doc, PlaceFactory{.x = 30, .y = 30, .large = 1}).ok());
    CHECK(doc->map().cell_sprite(30, 30, doc->map().ground_level(30, 30)) == 0x3B);
    CHECK(doc->city().state.subs.count[0] == 1);
    CHECK(run(*doc, PlaceFactory{.x = 30, .y = 30, .large = 0}).refusal == Refusal::invalid_argument);
    REQUIRE(run(*doc, AddSubsidiary{.category = 5, .x = 31, .y = 31}).ok());
    REQUIRE(run(*doc, AddSubsidiary{.category = 3, .x = 32, .y = 31}).ok());
    CHECK(doc->city().state.subs.first(5) == 2);  // sorted by category: 0, 3, 5
    CHECK(run(*doc, RemoveSubsidiary{.category = 5, .x = 1, .y = 1}).refusal == Refusal::invalid_argument);
    REQUIRE(run(*doc, RemoveSubsidiary{.category = 5, .x = 31, .y = 31}).ok());
    CHECK(doc->city().state.subs.total() == 2);

    // Buildings of the game's tools in free mode (single cell and the airport's pieces) through the brush.
    const auto choices = building_choices(doc->city());
    REQUIRE_FALSE(choices.empty());
    Brush b;
    b.kind = Brush::Kind::building;
    b.building = {.tool = 12, .variant = 0, .group = 0, .id = 0xF0, .cls = ct::BuildingClass::single};
    for (const Command& c : paint_commands(b, doc->map(), 40, 40, std::nullopt)) {
        const Result r = run(*doc, c);
        INFO(r.message);
        CHECK(r.ok());
    }
    CHECK(doc->map().cell_sprite(40, 40, kLevel) == 0xF0);
    CHECK(doc->city().state.subs.count[4] == 1);
    REQUIRE(run(*doc, SimCommand{sc::Demolish{.x = 40, .y = 40, .level = kLevel}}).ok());
    CHECK(doc->city().state.subs.count[4] == 0);

    // Undo and redo go through the byte diffs: still consistent.
    while (doc->undo()) {
        CHECK(catalogue_problems(doc->map()).empty());
    }
    while (doc->redo()) {
        CHECK(catalogue_problems(doc->map()).empty());
    }
}

TEST_CASE("catalogue: a full catalogue refuses with the counts and changes nothing", "[editor][catalogue]") {
    auto doc = Document::create_blank(building_tables(), 1, "FULL");
    // 511 distinct stacks in use (some rows may already be used by the template).
    int n = 0;
    for (int i = 0; catalogue_usage(doc->map()).db_used < kDbUsable; ++i) {
        // The varying sprite on top: a tower sprite (0x96..0xA7) may have nothing above it (F-TOWER-STACK).
        Stack s = stack_of(static_cast<std::uint8_t>(0x10 + (i >> 8)), static_cast<std::uint8_t>(i & 0xFF));
        const int x = i % 128;
        const int y = 2 + i / 128;
        REQUIRE(doc->execute(paint(s, x, y)).ok());
        ++n;
        REQUIRE(n < 600);
    }
    REQUIRE(catalogue_problems(doc->map()).empty());
    const std::string hash = doc->state_hash();
    const std::size_t steps = doc->history().cursor();

    const Result r = run(*doc, paint(stack_of(0x77, 0x77), 100, 100));
    CHECK(r.refusal == Refusal::catalogue_full);
    CHECK_THAT(r.message, ContainsSubstring("511 of 511"));
    CHECK(doc->state_hash() == hash);
    CHECK(doc->history().cursor() == steps);

    const Result f = run(*doc, PlaceFactory{.x = 100, .y = 100, .large = 0});
    CHECK(f.refusal == Refusal::catalogue_full);
    CHECK_THAT(f.message, ContainsSubstring("511 of 511"));
    CHECK(doc->city().state.subs.total() == 0);

    // A stack that is already in use is still paintable.
    CHECK(run(*doc, paint(cell_stack(doc->map(), 0, 2), 100, 100)).ok());
}

TEST_CASE("catalogue: other maps as read-only palette sources", "[editor][catalogue]") {
    const fs::path dir = oa4::test::unique_root("oa4-editor-test") / "catalogue-source";
    fs::remove_all(dir);
    auto doc = Document::create_blank(building_tables(), 2, "SOURCE");
    REQUIRE(doc->execute(paint(stack_of(0x21), 5, 5)).ok());
    REQUIRE(doc->execute(paint(stack_of(0x26, 0x30), 6, 5)).ok());
    const auto report = doc->write_copy(dir / "MAP02");
    REQUIRE(report.ok());

    oa4::save::IoReport read;
    const std::vector<CatalogueEntry> other = read_catalogue(dir / "MAP02", read);
    const std::vector<CatalogueEntry> own = catalogue_entries(doc->map());
    REQUIRE(other.size() == own.size());
    for (std::size_t i = 0; i < own.size(); ++i) {
        CHECK(other[i].row == own[i].row);
        CHECK(other[i].sprites == own[i].sprites);
        CHECK(other[i].count == own[i].count);
    }

    // Painting a stack of the other map into a new document takes a row of its own catalogue.
    auto target = Document::create_blank(building_tables(), 3, "TARGET");
    for (const CatalogueEntry& e : other) {
        CHECK(run(*target, paint(e.sprites, 50, 50)).ok());
        CHECK(cell_stack(target->map(), 50, 50) == e.sprites);
    }
    fs::remove_all(dir);
}

TEST_CASE("catalogue: brush commands and the crop variant", "[editor][catalogue]") {
    auto doc = Document::create_blank(building_tables(), 1, "BRUSH");
    Brush b;
    b.stack = stack_of(0xB8);
    b.crop = 3;
    const auto cmds = paint_commands(b, doc->map(), 7, 8, std::nullopt);
    REQUIRE(cmds.size() == 2);
    for (const Command& c : cmds) {
        CHECK(run(*doc, c).ok());
    }
    CHECK((doc->map().mr[tr::MapLayers::index(7, 8)] >> 14U) == 3U);
    CHECK(paint_commands(b, doc->map(), 7, 8, std::nullopt).empty());  // already there
    CHECK(paint_commands(b, doc->map(), 200, 8, std::nullopt).empty());

    b.kind = Brush::Kind::pile;
    b.units = 2;
    const auto pile = paint_commands(b, doc->map(), 7, 8, std::nullopt);
    REQUIRE(pile.size() == 1);
    CHECK(std::holds_alternative<SetMaterialPile>(pile[0]));
}

TEST_CASE("catalogue: painting keeps the tower format rules (F-TOWER-STACK, F-TOWER-RANGE)", "[editor][catalogue]") {
    auto doc = Document::create_blank(building_tables(), 1, "TOWERS");
    const std::string hash = doc->state_hash();
    // A tower sprite with a sprite above it would be drawn 16 pixels too low in the original: refused.
    const Result above = run(*doc, paint(stack_of(0x98, 0x01), 10, 10));
    CHECK(above.refusal == Refusal::invalid_argument);
    CHECK_THAT(above.message, ContainsSubstring("F-TOWER-STACK"));
    CHECK(doc->state_hash() == hash);
    // A tower at level 12 with the cell's 4 storeys (MA 0x33) would put the roof above level 15: refused.
    REQUIRE(doc->execute(SetBuildingState{.x = 11, .y = 10, .value = 0x33}).ok());
    Stack high{};
    high.fill(tr::kNoSprite);
    high[12] = 0x98;
    const std::string before = doc->state_hash();
    const Result roof = run(*doc, SetCellStack{.x = 11, .y = 10, .stack = stack_to_hex(high)});
    CHECK(roof.refusal == Refusal::invalid_argument);
    CHECK_THAT(roof.message, ContainsSubstring("F-TOWER-RANGE"));
    CHECK(doc->state_hash() == before);
    // The same tower on a cell with one storey fits; a tower with nothing above it paints as before.
    CHECK(run(*doc, SetCellStack{.x = 12, .y = 10, .stack = stack_to_hex(high)}).ok());
    CHECK(run(*doc, paint(stack_of(0x01, 0x98), 13, 10)).ok());
    CHECK(count_severity(validate(*doc), Severity::error) == 0);
}
