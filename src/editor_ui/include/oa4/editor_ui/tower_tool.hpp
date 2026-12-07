#pragma once
// The town tool of the editor shell ("Stadt", #71 item 12; the tower tool of roadmap M9.6, docs/design/map-editor.md
// 4.4): what the town builds by itself. Small houses and apartment blocks are painted with the brush (the shell turns
// them into editor::surface_commands); left click places the office tower of the settings (sprite, storeys built and
// target, growing and protected bits), right click removes it. The storey
// preview draws the tower through the game's map renderer on a synthetic one-cell map, so the picture is exactly what
// the map view would show for that MA byte (storeys, growing or finished roof).
#include <cstdint>
#include <optional>
#include <vector>

#include "oa4/editor/ground.hpp"
#include "oa4/editor/tower.hpp"
#include "oa4/editor/tower_commands.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/map_view.hpp"

namespace oa4::editor_ui {

class ThumbnailCache;

struct TowerSettings {
    // #71 item 12, the town tool: 0 = a high-rise (`sprite`), kTownHouses / kTownApartments (choices.hpp) = small
    // houses / apartment blocks painted with the brush.
    std::int32_t town = 0;
    std::int32_t sprite = 0x98;  // 0x96..0xA1, 0xA7 (0xA2..0xA6 belong to the building tool)
    std::int32_t built = 0;      // 0..7: storeys built - 1
    std::int32_t target = 3;     // 0..7: target storeys - 1
    bool growing = true;         // MA bit 7
    bool protect = false;        // MA bit 3: the player owns it (subsidiary entry)
};

// One sprite the renderer draws for the tower cell, bottom to top.
struct TowerPart {
    std::int32_t level = 0;
    std::uint16_t id = 0;
    bool operator==(const TowerPart&) const = default;
};

// The sprites the map view draws for the tower with MA byte `ma` and DB sprite `sprite` on ground level 3, as seen at
// map cell (x, y) (the roof variants depend on (x + y) % 9 and % 11). The picture is drawn into a scratch framebuffer;
// `renderer` is the shell's (its trace is restored).
[[nodiscard]] std::vector<TowerPart> preview_tower(render::MapRenderer& renderer, std::uint8_t sprite, std::uint8_t ma,
                                                   std::int32_t x, std::int32_t y);

class TowerTool {
public:
    [[nodiscard]] TowerSettings& settings() noexcept { return settings_; }
    [[nodiscard]] const TowerSettings& settings() const noexcept { return settings_; }

    [[nodiscard]] editor::SetTower place_command(render::Point cell) const;
    [[nodiscard]] static editor::RemoveTower remove_command(render::Point cell);
    [[nodiscard]] std::uint8_t ma() const noexcept;
    // Brings the settings into the storeys the tier allows for the chosen sprite (editor::tower_storeys, #69):
    // landmarks get their fixed height. The shell calls it before a click and before the panel.
    void apply_rules(const sim::city::City& city, editor::Strictness s);
    [[nodiscard]] const editor::TowerStoreys& storeys() const noexcept { return storeys_; }

    // The town houses or apartment blocks the brush paints, nullopt while a high-rise is chosen.
    [[nodiscard]] std::optional<editor::Surface> town_surface() const noexcept;

    // Chooses a town choice (choices.hpp town_choices value: kTownHouses, kTownApartments or a high-rise sprite);
    // what a click on its picture does, also the hook of the editor scripts.
    void choose(std::int32_t value);

    // The settings panel (ImGui; call inside a window): the town's buildings as pictures, the storeys of a high-rise
    // and, in `expert` mode, the MA byte and the storey preview `parts` (preview_tower of the current settings).
    void ui_panel(Lang lang, const std::vector<TowerPart>& parts, ThumbnailCache* thumbs = nullptr, bool expert = true);

private:
    TowerSettings settings_{};
    editor::TowerStoreys storeys_{};
};

}  // namespace oa4::editor_ui
