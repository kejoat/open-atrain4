#pragma once
// The named choices of the editor's tool panels (#67): station and bus-stop types, slopes, raw track pieces, towers and
// the grouped building picker, each with its name (German, or the English edition's wording), the raw number as a
// small hint for modders and the commands that build it on the thumbnail map (picture_list.hpp draws the picture).
// Pure: no ImGui, so the value <-> entry mapping is unit-tested.
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/transport/tables.hpp"

namespace oa4::editor_ui {

// The cell and level the thumbnail commands build on (a blank map, flat ground at level 3).
inline constexpr editor::MapCell kThumbCell{11, 34};
inline constexpr std::int32_t kThumbLevel = 3;

struct Choice {
    std::int32_t value = 0;                // what the panel stores (type, variant, sprite, piece)
    std::string name{};                    // UTF-8 in the panel language
    std::string hint{};                    // the raw number ("type 5", "0x98"); shown in expert mode only
    std::vector<editor::Command> build{};  // builds it on the thumbnail map; empty = no picture
    editor::Brush brush{};                 // building picker: the brush a click on the map uses
    bool enabled = true;                   // false: shown greyed (needs the format tier)
    std::string tip{};                     // a plain sentence for the tooltip (#71)
    std::int32_t arrow = -1;               // game direction 1/3/5/7 drawn as an arrow on the tile (#93); -1 = none
};

// A diagonal game direction in the player's words as seen on the screen: 1 upper left, 3 lower left, 5 lower right,
// 7 upper right ("links oben" / "upper left"); other values give an empty string.
[[nodiscard]] std::string direction_label(std::int32_t direction, Lang lang);
// The screen vector of the arrow of a game direction (x right, y down, isometric 2:1); (0, 0) for other values.
[[nodiscard]] std::pair<float, float> direction_vector(std::int32_t direction) noexcept;

// Index of the choice with `value`, or -1.
[[nodiscard]] int find_choice(const std::vector<Choice>& choices, std::int32_t value) noexcept;
// Simple mode (#71 item 1): no raw numbers on the tiles.
void hide_numbers(std::vector<Choice>& choices) noexcept;

// The ground tool's types (#71 item 2): open land, field, forest (with `forest_stage` for the picture), own land.
// value = editor::Surface.
[[nodiscard]] std::vector<Choice> ground_choices(Lang lang, std::int32_t forest_stage = 3);
// The forest's growth stages 0..3 as pictures (value = stage).
[[nodiscard]] std::vector<Choice> forest_stage_choices(Lang lang);
// The town tool's choices (#71 item 12): small houses and apartment blocks (value = kTownHouses / kTownApartments),
// then the town high-rises (value = sprite): 0x98..0x9F, in `expert` mode also 0xA0, 0xA1, 0xA7 and the landmarks.
inline constexpr std::int32_t kTownHouses = 1;
inline constexpr std::int32_t kTownApartments = 2;
[[nodiscard]] std::vector<Choice> town_choices(Lang lang, bool expert, std::int32_t storeys = 3);

// Train station (bus = false) or bus stop types 0..7: rotation (type & 3), then the large kind (type >= 4).
[[nodiscard]] std::vector<Choice> station_choices(const sim::transport::Tables& tables, bool bus, Lang lang);
// Slope variants 1..4 of the rail (road = false) or road tool.
[[nodiscard]] std::vector<Choice> slope_choices(bool road, Lang lang);
// The two Super Projects (#93): value 0 = high-speed rail, 1 = Schwebebahn / maglev, each with a picture of its
// first cells (empty on a map the preview cannot build on).
[[nodiscard]] std::vector<Choice> super_project_choices(const sim::transport::Tables& tables, Lang lang);
// The two line directions (value = the tool's flag 0 / 1 for direction 3 / 5) as an arrow each; the names say where
// the line runs on the screen.
[[nodiscard]] std::vector<Choice> super_direction_choices(Lang lang);
// Raw track pieces 0x00..0xFE of the format tier's piece mode.
[[nodiscard]] std::vector<Choice> piece_choices(Lang lang);
// Tower sprites of the tower tool (0x96..0xA1, 0xA7) with `storeys` for the picture.
[[nodiscard]] std::vector<Choice> tower_choices(Lang lang, std::int32_t storeys = 3);

// Subsidiary category names 0..20 (German game names; the English edition's in English).
[[nodiscard]] std::string category_name(int category, Lang lang);

// The building picker (#67): player buildings (the game's building tools, landmarks included), town high-rises,
// factories, material piles, subsidiary entries.
struct ChoiceGroup {
    std::string title{};
    std::vector<Choice> choices{};
};
[[nodiscard]] std::vector<ChoiceGroup> building_groups(const sim::city::City& city, editor::Strictness strictness,
                                                       Lang lang);

}  // namespace oa4::editor_ui
