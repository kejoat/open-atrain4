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
