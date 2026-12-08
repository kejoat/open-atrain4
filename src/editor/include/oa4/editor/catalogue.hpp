#pragma once
// The DB cell catalogue and painting (roadmap M9.5; docs/design/map-editor.md 4.2, 4.3; saves.md 8): stacks, usage
// counts, the invariant "DC = recount", the stack setter with the 1f6e:00aa semantics, palette sources (this map, other
// maps of the player, read-only) and the brush that turns a paint click into editor commands. No ImGui: the panel in
// editor_ui only draws what this computes.
//
//   const auto rows = catalogue_entries(doc.map());              // the palette of this map
//   Brush b{.kind = Brush::Kind::stack, .stack = rows[0].sprites};
//   for (const Command& c : paint_commands(b, doc.map(), x, y, std::nullopt)) doc.execute(c);
//   assert(catalogue_problems(doc.map()).empty());

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/editor/catalogue_commands.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/transport/map_layers.hpp"

namespace oa4::editor {

inline constexpr unsigned kDbRows = 512;    // DB.DAT rows (the meter's capacity)
inline constexpr unsigned kDrRows = 1024;   // DR.DAT entries
inline constexpr unsigned kDbUsable = 511;  // row 0 is the void row: at most 511 distinct stacks in use
inline constexpr unsigned kDrUsable = 1023;

using Stack = std::array<std::uint8_t, 16>;  // DB sprites of levels 0..15, 0xFF = nothing

// 32 upper-case hex digits, level 0 first.
[[nodiscard]] std::string stack_to_hex(const Stack& s);
// nullopt unless exactly 32 hex digits.
[[nodiscard]] std::optional<Stack> stack_from_hex(std::string_view hex);
// "L3 01  L2 36" (levels with a sprite, highest first) for lists and tooltips; "empty" without sprites.
[[nodiscard]] std::string describe_stack(const Stack& s);

[[nodiscard]] Stack row_stack(const sim::transport::MapLayers& map, std::size_t row);
[[nodiscard]] Stack cell_stack(const sim::transport::MapLayers& map, int x, int y);

// Rows >= 1 with DC != 0 (the meters, the "catalogue full" test 2142:135e counts the same).
struct CatalogueUsage {
    unsigned db_used = 0;
    unsigned dr_used = 0;
};
[[nodiscard]] CatalogueUsage catalogue_usage(const sim::transport::MapLayers& map);

struct CatalogueEntry {
    std::uint16_t row = 0;
    Stack sprites{};
    std::uint16_t count = 0;  // DC
};
// The used rows >= 1 of this map, in row order.
[[nodiscard]] std::vector<CatalogueEntry> catalogue_entries(const sim::transport::MapLayers& map);
// The used rows of another map or save folder (a read-only palette source). File problems are in `report`; a folder
// without DB/DC gives an empty list.
[[nodiscard]] std::vector<CatalogueEntry> read_catalogue(const std::filesystem::path& folder, save::IoReport& report);

struct CellPos {
    std::int32_t x = 0;
    std::int32_t y = 0;
    bool operator==(const CellPos&) const = default;
};
// "Find cells using entry": every cell whose type is `row`, row-major.
[[nodiscard]] std::vector<CellPos> cells_using(const sim::transport::MapLayers& map, std::uint16_t row);

// The format invariants of 4.2 (F tier): every cell type < 512 (MR bit 13 clear), DC of DB and DR equal to the
// recount, no row referenced by a cell with count 0. Empty when all hold; else one line per problem (at most 20).
[[nodiscard]] std::vector<std::string> catalogue_problems(const sim::transport::MapLayers& map);

// The row the 1f6e:00aa lookup picks for `stack`: an equal row among row 0 and the used rows, else the lowest free
// row >= 1. nullopt when the catalogue is full. `fresh` tells whether the row is new.
[[nodiscard]] std::optional<std::size_t> plan_row(const sim::transport::MapLayers& map, const Stack& stack,
                                                  bool* fresh = nullptr);
// The refusal text naming the counts: "<what>: the cell catalogue is full (511 of 511 stacks in use, DB 512 rows)".
[[nodiscard]] std::string catalogue_full_message(const sim::transport::MapLayers& map, std::string_view what);
// The whole stack of cell (x, y) with the setter semantics (row chosen before the old one is released; a released row
// below count 1 gets its first 12 sprites set to 0xFF, the quirk of 1f6e:00aa). False (nothing changed) outside the
// map or when the catalogue is full.
bool set_cell_stack(sim::transport::MapLayers& map, int x, int y, const Stack& stack);

// How a sprite chooses its picture (maps.md "Sprite selection"): placing the id is enough except for multi-cell
// buildings (whole footprint) and the forest 0xB8 (growth stage in MR bits 14-15; the enum keeps its old name "crop").
enum class SpriteVariant : std::uint8_t { none, scatter, coordinate, crop, multi_cell };
[[nodiscard]] SpriteVariant sprite_variant(std::uint8_t sprite) noexcept;
[[nodiscard]] std::string_view variant_name(SpriteVariant v) noexcept;

// A building the game's tools build (tool / variant / group, transport.md 3.8.5a): painted with building_place in
// free mode, so multi-cell buildings get their whole footprint and subsidiaries their table entry. The clicked cell is
// snapped like the game tool's cursor (`snap`, ui.md 16.3), so buildings drawn piece by position come out whole.
struct BuildingChoice {
    std::int32_t tool = 10;
    std::int32_t variant = 0;
    std::int32_t group = 0;
    std::int32_t id = -1;
    sim::city::BuildingClass cls = sim::city::BuildingClass::none;
    sim::city::CursorSnap snap{};
};
[[nodiscard]] std::vector<BuildingChoice> building_choices(const sim::city::City& city);

// The terrain a building of this choice needs under its click cell (x, y) on flat ground: a pond of the building's
// size (aquarium 2 x 2, marina 4 x 4, port 3 x 3) or a slope of one level per cell (ski resort), so the picture of
// the choice and the tests can show / place it (#309). Empty for the other classes. `y` is the map cell the click
// resolves to (paint_commands passes it through paint_commands' own snap, so the cell is the anchor).
[[nodiscard]] std::vector<Command> site_commands(const sim::city::City& city, const BuildingChoice& b, int x, int y);
// The level the click on cell (x, y) of the prepared site resolves to (paint_commands' working level).
[[nodiscard]] std::int32_t site_level(const BuildingChoice& b) noexcept;

// What a paint click does.
struct Brush {
    enum class Kind : std::uint8_t { stack, building, factory, pile, subsidiary_add, subsidiary_remove, tower };
    Kind kind = Kind::stack;
    Stack stack{};               // stack: the DB stack
    std::int32_t crop = -1;      // stack: MR bits 14-15 (forest stage) after painting (0..3), -1 = keep
    BuildingChoice building{};   // building
    std::int32_t storeys = 0;    // building, tool 18: 0 = the table value
    bool large = false;          // factory
    std::int32_t units = 4;      // pile: 0..4
    std::int32_t category = 0;   // subsidiary_add / _remove
    std::int32_t sprite = 0x98;  // tower: a town high-rise (SetTower, finished: built = target = storeys - 1)
};
// The commands of one paint click on cell (x, y). `level` = the working level; without one the cell's ground level
// L0 is used (buildings, piles). Empty when nothing would change (the stack is already there).
[[nodiscard]] std::vector<Command> paint_commands(const Brush& brush, const sim::transport::MapLayers& map, int x,
                                                  int y, std::optional<std::int32_t> level);

// Execution of the catalogue commands (Document::execute calls these; `city.net->map` is the document's map).
namespace detail {
Result run_catalogue(const SetCellStack& c, sim::city::City& city);
Result run_catalogue(const SetCropStage& c, sim::city::City& city);
Result run_catalogue(const SetMaterialPile& c, sim::city::City& city);
Result run_catalogue(const PlaceFactory& c, sim::city::City& city);
Result run_catalogue(const AddSubsidiary& c, sim::city::City& city);
Result run_catalogue(const RemoveSubsidiary& c, sim::city::City& city);
}  // namespace detail

}  // namespace oa4::editor
