#include "oa4/editor_ui/tower_tool.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <format>
#include <string>

#include "oa4/editor/tower.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::editor_ui {

namespace {

struct Text {
    const char* de;
    const char* en;
};
constexpr Text kSprite{"Hochhaus-Typ (Sprite)", "Tower type (sprite)"};
constexpr Text kBuilt{"Stockwerke gebaut", "Storeys built"};
constexpr Text kTarget{"Stockwerke Ziel", "Storeys target"};
constexpr Text kGrowing{"Wächst (Bit 7)", "Growing (bit 7)"};
constexpr Text kProtect{"Geschützt, im Besitz (Bit 3)", "Protected, owned (bit 3)"};
constexpr Text kPreview{"Vorschau (Kartenansicht)", "Preview (map view)"};
constexpr Text kHint{
    "Linke Taste setzt den Turm, rechte Taste entfernt ihn. Ein geschützter Turm bekommt seinen Eintrag in der "
    "Filialtabelle (Kategorie 12, 13, 18, 19), ein ungeschützter keinen. Die Sprites 0xA2 bis 0xA6 hat das "
    "Gebäude-Werkzeug.",
    "Left button places the tower, right button removes it. A protected tower gets its subsidiary table entry "
    "(category 12, 13, 18, 19), an unprotected one none. Sprites 0xA2 to 0xA6 belong to the building tool."};
constexpr Text kFixed{"Feste Höhe des Wahrzeichens: %d Stockwerke", "Fixed landmark height: %d storeys"};
constexpr Text kRoof{"Dach", "roof"};
constexpr Text kStorey{"Stockwerk", "storey"};
constexpr Text kGround{"Boden", "ground"};

const char* pick(const Text& t, Lang lang) noexcept {
    return lang == Lang::de ? t.de : t.en;
}

// The sprites the tool offers, in the order of the spinner.
constexpr std::array<std::int32_t, 13> kSprites{0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B, 0x9C,
                                                0x9D, 0x9E, 0x9F, 0xA0, 0xA1, 0xA7};

constexpr std::int32_t kPreviewY = 46;  // map row of the synthetic cell (visible in the viewport below)
constexpr std::int32_t kPreviewLevel = 3;

}  // namespace

std::vector<TowerPart> preview_tower(render::MapRenderer& renderer, std::uint8_t sprite, std::uint8_t ma,
                                     std::int32_t x, std::int32_t y) {
    // The roof variants look at (x + y) % 9 and % 11, so the cell keeps x + y modulo 99 and moves to a visible place.
    const std::int32_t sum = ((x + y - kPreviewY) % 99 + 99) % 99;
    const std::int32_t px = sum < 2 ? sum + 99 : sum;
    world::MapFiles f;
    f.mb.assign(world::kMapCells, 0);
    f.mr.assign(world::kMapCells * 2, 0);
    f.mh.assign(world::kMapCells, 12);
    f.ma.assign(world::kMapCells, 0);
    f.db.assign(512 * 16, 0xFF);
    f.dr.assign(1024 * 12, 0xFF);
    f.dc.assign(3072, 0);
    f.av.assign(7168, 0);
    const std::size_t cell = static_cast<std::size_t>(kPreviewY) * world::kMapSize + static_cast<std::size_t>(px);
    f.mb[cell] = 1;
    f.db[1 * 16 + kPreviewLevel] = sprite;
    f.ma[cell] = ma;

    std::vector<render::MapDrawCall> trace;
    render::Framebuffer8 scratch({640, 480}, 0);
    renderer.set_trace(&trace);
    try {
        renderer.draw(scratch, world::MapData::from_files(std::move(f), "tower preview"),
                      {.cell_x = px - 2, .cell_y = 0});
    } catch (...) {
        renderer.set_trace(nullptr);
        throw;
    }
    renderer.set_trace(nullptr);
    std::vector<TowerPart> out;
    for (const render::MapDrawCall& c : trace) {
        if (c.kind == render::MapDrawCall::Kind::sprite && c.cell_x == px && c.cell_y == kPreviewY) {
            out.push_back({.level = c.level, .id = c.id});
        }
    }
    return out;
}

void TowerTool::apply_rules(const sim::city::City& city, editor::Strictness s) {
    const editor::SetTower t = editor::clamp_tower(city, place_command({0, 0}), s);
    settings_.built = t.built;
    settings_.target = t.target;
    storeys_ = editor::tower_storeys(city, static_cast<std::uint8_t>(settings_.sprite), s);
}

std::uint8_t TowerTool::ma() const noexcept {
    return editor::tower_ma({.built = settings_.built,
                             .target = settings_.target,
                             .growing = settings_.growing,
                             .protect = settings_.protect});
}

editor::SetTower TowerTool::place_command(render::Point cell) const {
    return {.x = cell.x,
            .y = cell.y,
            .sprite = settings_.sprite,
            .built = settings_.built,
            .target = settings_.target,
            .growing = settings_.growing ? 1 : 0,
            .protect = settings_.protect ? 1 : 0};
}

editor::RemoveTower TowerTool::remove_command(render::Point cell) {
    return {.x = cell.x, .y = cell.y};
}

void TowerTool::ui_panel(Lang lang, const std::vector<TowerPart>& parts) {
    const auto it = std::ranges::find(kSprites, settings_.sprite);
    int index = it == kSprites.end() ? 2 : static_cast<int>(it - kSprites.begin());
    const std::string label = std::format("0x{:02X}", settings_.sprite);
    if (ImGui::SliderInt(pick(kSprite, lang), &index, 0, static_cast<int>(kSprites.size()) - 1, label.c_str())) {
        settings_.sprite = kSprites[static_cast<std::size_t>(index)];
        if (editor::tower_category(static_cast<std::uint8_t>(settings_.sprite)) < 0) {
            settings_.protect = false;  // no subsidiary category
        }
    }
    if (storeys_.fixed) {
        // A landmark: the game's fixed height (#69).
        ImGui::Text(pick(kFixed, lang), storeys_.max);
    } else {
        int built = settings_.built + 1;
        if (ImGui::SliderInt(pick(kBuilt, lang), &built, 1, storeys_.max)) {
            settings_.built = built - 1;
            settings_.target = std::max(settings_.target, settings_.built);  // built <= target (B-TOWER-GROWTH)
        }
        int target = settings_.target + 1;
        if (ImGui::SliderInt(pick(kTarget, lang), &target, storeys_.min, storeys_.max)) {
            settings_.target = target - 1;
            settings_.built = std::min(settings_.built, settings_.target);
        }
    }
    ImGui::Checkbox(pick(kGrowing, lang), &settings_.growing);
    ImGui::BeginDisabled(editor::tower_category(static_cast<std::uint8_t>(settings_.sprite)) < 0);
    ImGui::Checkbox(pick(kProtect, lang), &settings_.protect);
    ImGui::EndDisabled();
    ImGui::Text("MA 0x%02X", ma());
    ImGui::Separator();
    ImGui::TextUnformatted(pick(kPreview, lang));
    for (std::size_t i = parts.size(); i-- > 0;) {
        const TowerPart& p = parts[i];
        const char* what = i + 1 == parts.size() && p.level == kPreviewLevel + settings_.built + 1
                               ? pick(kRoof, lang)
                               : (p.id == 0x0B ? pick(kGround, lang) : pick(kStorey, lang));
        ImGui::Text("L%d  0x%03X  %s", p.level, p.id, what);
    }
    ImGui::Separator();
    ImGui::TextWrapped("%s", pick(kHint, lang));
}

}  // namespace oa4::editor_ui
