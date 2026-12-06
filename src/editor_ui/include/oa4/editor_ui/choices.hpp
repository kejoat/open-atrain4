#pragma once
// The named choices of the editor's tool panels (#67): station and bus-stop types, slopes, raw track pieces, towers and
// the grouped building picker, each with its name (German, or the English edition's wording), the raw number as a
// small hint for modders and the commands that build it on the thumbnail map (picture_list.hpp draws the picture).
// Pure: no ImGui, so the value <-> entry mapping is unit-tested.
#include <cstdint>
#include <optional>
#include <string>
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
    std::string hint{};                    // the raw number ("type 5", "0x98")
    std::vector<editor::Command> build{};  // builds it on the thumbnail map; empty = no picture
    editor::Brush brush{};                 // building picker: the brush a click on the map uses
    bool enabled = true;                   // false: shown greyed (needs the format tier)
};

// Index of the choice with `value`, or -1.
[[nodiscard]] int find_choice(const std::vector<Choice>& choices, std::int32_t value) noexcept;

// Train station (bus = false) or bus stop types 0..7: rotation (type & 3), then the large kind (type >= 4).
[[nodiscard]] std::vector<Choice> station_choices(const sim::transport::Tables& tables, bool bus, Lang lang);
// Slope variants 1..4 of the rail (road = false) or road tool.
[[nodiscard]] std::vector<Choice> slope_choices(bool road, Lang lang);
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
