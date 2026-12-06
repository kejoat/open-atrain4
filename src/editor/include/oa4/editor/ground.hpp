#pragma once
// Ground types and town houses of the player-facing editor (#71 items 2, 12, 16): the stack of a cell is built from
// what the player chose plus the cell's height, exactly as the shipped maps and the game's own town growth have them
// (surface sprite on the ground level L, soil 0x36 below, whatever lies under the soil - passages, tunnels - stays).
// Only flat cells take a surface; slopes are drawn by the game from the heights. No ImGui: the editor_ui panels turn
// the refusals into sentences.
//
//   const SurfacePlan p = surface_commands(doc.map(), x, y, Surface::forest, 3, {});
//   if (p.ok()) for (const Command& c : p.commands) doc.execute(c);
//   const CellInfo info = describe_cell(doc.map(), x, y);   // "forest, stage 3, level 3, flat"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "oa4/editor/commands.hpp"
#include "oa4/sim/transport/map_layers.hpp"

namespace oa4::editor {

// What the ground tool (open land .. own land) and the town tool (houses, blocks) paint. Sprites (maps.md, #71
// analysis of the shipped maps): 0x00 open land, 0xB3 field, 0xB8 forest (growth stage in MR bits 14-15), 0x01 the
// player's own land, 0xBD small town houses, 0xBC apartment blocks.
enum class Surface : std::uint8_t { open_land, field, forest, own_land, houses, apartments };
inline constexpr std::array<Surface, 4> kGroundSurfaces{Surface::open_land, Surface::field, Surface::forest,
                                                        Surface::own_land};
inline constexpr std::uint8_t kSoil = 0x36;

[[nodiscard]] std::uint8_t surface_sprite(Surface s) noexcept;
[[nodiscard]] std::optional<Surface> surface_of_sprite(std::uint8_t sprite) noexcept;
[[nodiscard]] std::string_view surface_name(Surface s) noexcept;  // English, for logs

// What a cell holds, judged by the top sprite of its stack (the analysis of #71; the Select tool's "what is here").
enum class CellKind : std::uint8_t {
    empty,         // no sprite at all
    open_land,     // 0x00
    field,         // 0xB3
    forest,        // 0xB8
    own_land,      // 0x01
    slope,         // soil on top: a sloped cell, the game draws the terrain
    water,         // 0x34 / 0x35
    other_ground,  // 0x04..0x06, 0x09, 0x0A: ground pictures no shipped map uses (expert mode only)
    houses,        // 0xBD
    apartments,    // 0xBC
    tower,         // office towers and landmarks 0x96..0xA7
    factory,       // 0x38 / 0x3B
    factory_yard,  // 0x0B
    building,      // anything else
};
[[nodiscard]] std::string_view cell_kind_name(CellKind k) noexcept;  // English, for logs

struct CellInfo {
    CellKind kind = CellKind::empty;
    std::int32_t level = 0;      // the cell's ground level L (lowest corner)
    bool flat = false;           // all four corners equal (the game's flat test)
    std::int32_t stage = 0;      // MR bits 14-15 (the forest's growth stage)
    std::uint8_t sprite = 0xFF;  // the top sprite
    std::int32_t top = -1;       // its level, -1 = none
    bool track = false;          // a track, road, station or pile at the ground level
    bool underground = false;    // track pieces below the ground level (tunnels, passages)
    bool elevated = false;       // track pieces above the ground level (bridges, elevated lines)
};
[[nodiscard]] CellInfo describe_cell(const sim::transport::MapLayers& map, int x, int y);
// The game's flat test (all four corner heights equal, city-and-market.md 1.3).
[[nodiscard]] bool flat_cell(const sim::transport::MapLayers& map, int x, int y);

// Why a surface cannot be painted on a cell.
enum class SurfaceRefusal : std::uint8_t {
    none,
    outside,   // outside the map
    not_flat,  // a slope: fields, forests, houses and own land lie only on flat cells
    water,     // water cell (the terrain tool's water makes or removes it)
    building,  // a building, tower, factory or its yard stands there
    track,     // a track, road, station or material pile at the ground level
};

struct SurfaceOptions {
    bool under_track = false;  // expert mode: paint under tracks and roads too
};

struct SurfacePlan {
    std::vector<Command> commands{};  // empty with ok(): nothing to change
    SurfaceRefusal refusal = SurfaceRefusal::none;
    CellInfo cell{};
    [[nodiscard]] bool ok() const noexcept { return refusal == SurfaceRefusal::none; }
};
// The commands that put `s` on cell (x, y): the new stack (SetCellStack) and, for a forest, the growth stage `stage`
// (0..3, SetCropStage). The stack is the cell's own with the surface sprite at its ground level L and soil below
// (empty levels, and old surfaces on levels 3..L-1 of a raised cell; the underground levels 0..2 keep their sprites),
// nothing above. Ground and town houses may replace each other; every other
// sprite at L or above refuses, as do slopes, water and (unless `o.under_track`) a track at level L.
[[nodiscard]] SurfacePlan surface_commands(const sim::transport::MapLayers& map, int x, int y, Surface s,
                                           std::int32_t stage, const SurfaceOptions& o);

// The pipette of the ground and town tools: the surface (and the forest's stage) of the cell, nullopt when it holds
// something else (describe_cell tells what).
struct SurfacePick {
    Surface surface = Surface::open_land;
    std::int32_t stage = 3;
};
[[nodiscard]] std::optional<SurfacePick> pick_surface(const sim::transport::MapLayers& map, int x, int y);

}  // namespace oa4::editor
