#pragma once
// Office towers and the MA byte (roadmap M9.6; docs/design/map-editor.md 4.4; maps.md "Office towers";
// city-and-market.md 1.5, 1.6, 3.1). The MA layout, the tower <-> subsidiary link and the execution of SetTower /
// RemoveTower.
//
//   doc.execute(SetTower{.x = 5, .y = 7, .sprite = 0x98, .built = 1, .target = 4, .protect = 1});
//   assert(tower_problems(doc.map(), doc.city()).empty());

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "oa4/editor/document.hpp"
#include "oa4/editor/tower_commands.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/transport/map_layers.hpp"

namespace oa4::editor {

inline constexpr std::uint8_t kTowerFirst = 0x96;
inline constexpr std::uint8_t kTowerLast = 0xA7;

// The decoded MA byte of a tower cell.
struct TowerState {
    int built = 0;         // bits 0-2: storeys built - 1
    int target = 0;        // bits 4-6: target storeys - 1
    bool growing = false;  // bit 7
    bool protect = false;  // bit 3
    bool operator==(const TowerState&) const = default;
};
[[nodiscard]] TowerState tower_state(std::uint8_t ma) noexcept;
[[nodiscard]] std::uint8_t tower_ma(const TowerState& s) noexcept;

[[nodiscard]] constexpr bool is_tower_sprite(std::uint8_t s) noexcept {
    return s >= kTowerFirst && s <= kTowerLast;
}
// Sprites 0xA2..0xA6 cover extra cells; the editor's tower tool leaves them to the building tool.
[[nodiscard]] constexpr bool is_multi_cell_tower(std::uint8_t s) noexcept {
    return s >= 0xA2 && s <= 0xA6;
}
// The subsidiary category of a tower sprite (12, 13, 18, 19, 20) or -1 (0xA7).
[[nodiscard]] int tower_category(std::uint8_t sprite) noexcept;

// The landmarks 0x96 (TURM / TOWER) and 0x97 (WAHRZEICHEN / MONUMENTS) of tool 16: the game builds them with a fixed
// height, built = target (5 and 3 storeys on every shipped map).
[[nodiscard]] constexpr bool is_landmark(std::uint8_t s) noexcept {
    return s == 0x96 || s == 0x97;
}

// The storeys (1..8, MA target + 1) the tower tool offers for `sprite` (#69). Landmarks: the fixed height of the game's
// table (DS:0x0EB2), in both tiers, since no shipped map has another; built = target. Other towers: "format only"
// 1..8; "game rules" up to the most the game builds or grows (tool 18's limit, the town growth's tower flag), 8 when
// the tables are missing.
struct TowerStoreys {
    int min = 1;
    int max = 8;
    bool fixed = false;  // landmark: built = target = max
};
[[nodiscard]] TowerStoreys tower_storeys(const sim::city::City& city, std::uint8_t sprite, Strictness s);
// `t` brought into the range of tower_storeys (built <= target kept).
[[nodiscard]] SetTower clamp_tower(const sim::city::City& city, SetTower t, Strictness s);

// Level of the tower sprite of cell (x, y), nullopt without one.
[[nodiscard]] std::optional<int> tower_level(const sim::transport::MapLayers& map, int x, int y);

// Consistency of the towers with the subsidiary table (4.4): a tower cell with MA bit 3 has an entry of its category
// and no other tower category; a tower cell without the bit has no tower entry; entries of the tower categories 18..20
// sit on tower cells of that category. At most 20 lines.
[[nodiscard]] std::vector<std::string> tower_problems(const sim::transport::MapLayers& map,
                                                      const sim::city::Subsidiaries& subs);

namespace detail {
Result run_tower(const SetTower& c, sim::city::City& city);
Result run_tower(const RemoveTower& c, sim::city::City& city);
}  // namespace detail

}  // namespace oa4::editor
