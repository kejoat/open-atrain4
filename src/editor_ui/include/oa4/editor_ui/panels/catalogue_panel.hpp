#pragma once
// The catalogue panel of the map editor (roadmap M9.5, docs/design/map-editor.md 8): capacity meters (DB 512 / DR
// 1024), the palette of DB stacks (this map, another map of the player as a read-only source, a custom stack built
// sprite by sprite), "find cells using entry", the forest stage variant, and the building side (game buildings through
// building_place in free mode, factories, material piles, subsidiary entries). It only chooses the brushes; the shell
// turns clicks into commands with editor::paint_commands.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/editor_ui/choices.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/editor_ui/tools.hpp"
#include "oa4/render/map_view.hpp"

namespace oa4::editor_ui {

struct KnownMap;
class ThumbnailCache;

class CataloguePanel {
public:
    enum class Source : std::uint8_t { this_map, other_map, custom };

    CataloguePanel() {
        ground_.stack.fill(sim::transport::kNoSprite);
        building_.kind = editor::Brush::Kind::building;
    }

    // Draws the panel's content (inside an ImGui window): the meters and the ground stacks. Returns the cells to mark
    // after "find cells using entry".
    std::optional<std::vector<render::Point>> draw(const editor::Document& doc, const std::vector<KnownMap>& maps,
                                                   Lang lang);

    // The building picker of the building tool (#67; drawn in the Tools panel): grouped picture lists of the player
    // buildings and material piles; in `expert` mode also town high-rises, raw factories and subsidiary entries.
    // `thumbs` may be null.
    void draw_buildings(const editor::Document& doc, Lang lang, editor::Strictness strictness, ThumbnailCache* thumbs,
                        bool expert = true);

    // The ground tool's picker (#71 item 2; drawn in the Tools panel): the ground types as pictures, the forest's
    // growth stage, the catalogue meter (simple mode: only from 90 % on).
    void draw_ground(const editor::Document& doc, Lang lang, ThumbnailCache* thumbs, bool expert);
    // The ground type a paint click puts down (the stack comes from the type and the cell's height).
    [[nodiscard]] editor::Surface ground_surface() const noexcept { return surface_; }
    [[nodiscard]] std::int32_t forest_stage() const noexcept { return stage_; }
    void set_ground_surface(editor::Surface s, std::int32_t stage = 3) noexcept;
    // What a click on entry `index` of the ground type list (`stage`: the forest stage list) does; also the hook of
    // the editor scripts (script.hpp). False when the index is outside the list.
    bool pick_ground(int index, bool stage, Lang lang);
    // The same for entry `index` of group `group` of building_groups().
    bool pick_building(const std::vector<ChoiceGroup>& groups, int group, int index);
    // Expert mode: paint the raw catalogue stack (set by choosing a stack or a raw pick) instead of the ground type.
    [[nodiscard]] bool raw_ground() const noexcept { return raw_ground_; }
    void set_raw_ground(bool on) noexcept { raw_ground_ = on; }

    // The brush of the ground tool (always a stack) and of the building tool (building, factory, pile, subsidiary).
    [[nodiscard]] const editor::Brush& ground_brush() const noexcept { return ground_; }
    [[nodiscard]] const editor::Brush& building_brush() const noexcept { return building_; }
    [[nodiscard]] editor::Brush& ground_brush() noexcept { return ground_; }
    [[nodiscard]] editor::Brush& building_brush() noexcept { return building_; }
    // Ground brush = the stack of cell (x, y) (the "pick" action), shown as the custom stack.
    void pick(const editor::Document& doc, std::int32_t x, std::int32_t y);
    // Loads the catalogue of another map folder as the palette (read-only). False with the reason in error().
    bool load_source(const std::filesystem::path& folder);
    [[nodiscard]] Source source() const noexcept { return source_; }
    [[nodiscard]] const std::vector<editor::CatalogueEntry>& other_entries() const noexcept { return other_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    // The "unlimited catalogue" check box was clicked (M9.16): the wanted state, once; the shell applies it with
    // Document::set_unlimited_catalogue.
    [[nodiscard]] std::optional<bool> take_unlimited_request() noexcept {
        return std::exchange(unlimited_request_, {});
    }

private:
    void ui_stacks(const editor::Document& doc, const std::vector<KnownMap>& maps, Lang lang,
                   std::optional<std::vector<render::Point>>& found);
    void select_stack(const editor::Stack& s, std::int32_t row);

    editor::Brush ground_{};
    editor::Brush building_{};
    Source source_ = Source::this_map;
    int other_map_ = -1;
    std::vector<editor::CatalogueEntry> other_{};
    std::string error_{};
    std::int32_t selected_row_ = -1;  // row of the chosen stack in its source (-1: custom)
    int building_group_ = -1;         // picker selection (building_groups order)
    int building_index_ = -1;
    std::optional<bool> unlimited_request_{};
    editor::Surface surface_ = editor::Surface::open_land;
    std::int32_t stage_ = 3;  // new forest: tall forest (owner's choice, #71)
    bool raw_ground_ = false;
};

}  // namespace oa4::editor_ui
