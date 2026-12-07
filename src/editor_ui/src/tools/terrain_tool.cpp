#include "oa4/editor_ui/terrain_tool.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/editor/document.hpp"

namespace oa4::editor_ui {

namespace {

using editor::TerrainOp;

// The panel's texts (only this tool uses them; the shell's table stays in texts.cpp).
struct Text {
    const char* de;
    const char* en;
};
constexpr std::array<Text, 6> kOpTexts{{
    {"Heben", "Raise"},
    {"Senken", "Lower"},
    {"Einebnen", "Level"},
    {"Glätten", "Smooth"},
    {"Höhe setzen", "Set height"},
    {"Wasser", "Water"},
}};
constexpr Text kStrength{"Stärke (Viertelebenen)", "Strength (quarter levels)"};
constexpr Text kHeight{"Höhe (Viertelebenen)", "Height (quarter levels)"};
constexpr Text kWaterHeight{"Wassertiefe: Eckhöhe", "Water: corner height"};
constexpr Text kSmoothSlopes{"Hügel glätten", "Smooth hill"};
constexpr Text kSmoothTip{
    "Hebt und senkt als sanfter Hügel mit gleichmäßigen Hängen statt einer Stufe. Je größer der Pinsel, desto "
    "flacher der Hang.",
    "Raises and lowers as a gentle hill with even slopes instead of one step. The larger the brush, the flatter "
    "the slope."};
constexpr Text kHint{
    "Linke Taste: Werkzeug, rechte Taste: Heben und Senken vertauscht. Ein Strich ist ein "
    "Rückgängig-Schritt. Zellen mit Gleisen oder Gebäuden bleiben unverändert (rot).",
    "Left button: the tool, right button: raise and lower swapped. A stroke is one undo step. Cells "
    "with tracks or buildings keep their heights (red)."};

// Simple mode (#71 item 13): strength as gentle / medium / strong (quarter levels), water as the depths of the shipped
// maps' water cells (ground level 2, 1, 0 under the water surface on level 3).
constexpr std::array<std::int32_t, 3> kStrengthSteps{1, 4, 8};
constexpr std::array<Text, 3> kStrengthNames{{{"sanft", "gentle"}, {"mittel", "medium"}, {"stark", "strong"}}};
constexpr std::array<std::int32_t, 3> kWaterSteps{8, 4, 0};
constexpr std::array<Text, 3> kWaterNames{{{"flach", "shallow"}, {"tief", "deep"}, {"sehr tief", "very deep"}}};

const char* pick(const Text& t, Lang lang) noexcept {
    return lang == Lang::de ? t.de : t.en;
}

std::string key_of(const editor::TerrainEdit& e) {
    return std::format("{} {} {} {} {} {} {}", e.tool, e.x, e.y, e.radius, e.strength, e.height, e.smooth);
}

}  // namespace

TerrainOp TerrainTool::effective_op() const noexcept {
    if (stroke_ && secondary_) {
        if (settings_.op == TerrainOp::raise) {
            return TerrainOp::lower;
        }
        if (settings_.op == TerrainOp::lower) {
            return TerrainOp::raise;
        }
    }
    return settings_.op;
}

void TerrainTool::start(const editor::Document& doc, render::Point cell, bool secondary) {
    stroke_ = true;
    secondary_ = secondary;
    applied_.clear();
    const auto& map = doc.map();
    level_height_ = sim::transport::MapLayers::inside(cell.x, cell.y) ? (map.height_raw(cell.x, cell.y) & 0x3F)
                                                                      : editor::kGroundHeight;
    OA4_LOG_DEBUG("editor.ui", "terrain stroke {} at ({}, {}), level height {}",
                  editor::terrain_op_name(effective_op()), cell.x, cell.y, level_height_);
}

std::optional<editor::TerrainEdit> TerrainTool::next(render::Point cell, std::int32_t radius) {
    if (!stroke_ || std::ranges::find(applied_, cell) != applied_.end()) {
        return std::nullopt;
    }
    applied_.push_back(cell);
    return edit_at(cell, radius);
}

void TerrainTool::finish() noexcept {
    stroke_ = false;
    secondary_ = false;
    applied_.clear();
}

std::string TerrainTool::stroke_label() const {
    return std::format("terrain {}", editor::terrain_op_name(effective_op()));
}

editor::TerrainEdit TerrainTool::edit_at(render::Point cell, std::int32_t radius) const {
    const TerrainOp op = effective_op();
    std::int32_t height = settings_.height;
    if (op == TerrainOp::level) {
        height = level_height_;
    } else if (op == TerrainOp::water) {
        height = settings_.water_height;
    }
    return {.tool = std::string{editor::terrain_op_name(op)},
            .x = cell.x,
            .y = cell.y,
            .radius = std::clamp(radius, 0, editor::kMaxTerrainRadius),
            .strength = std::clamp(settings_.strength, 1, editor::kMaxTerrainStrength),
            .height = height,
            .smooth = (op == TerrainOp::raise || op == TerrainOp::lower) && settings_.smooth_slopes ? 1 : 0};
}

const TerrainPreview& TerrainTool::preview(const editor::Document& doc, render::Point cell, std::int32_t radius) const {
    editor::TerrainEdit e = edit_at(cell, radius);
    if (!stroke_ && e.tool == "level") {
        // Before a stroke the level height is the one under the pointer.
        e.height = doc.map().height_raw(std::clamp(cell.x, 0, 127), std::clamp(cell.y, 0, 127)) & 0x3F;
    }
    const std::string key = key_of(e);
    if (doc.state_hash() == cache_hash_ && key == cache_edit_) {
        return cache_;
    }
    cache_hash_ = doc.state_hash();
    cache_edit_ = key;
    cache_ = {};
    for (const auto p : editor::terrain::brush(e.x, e.y, e.radius)) {
        cache_.brush.push_back({p.x, p.y});
    }
    const editor::terrain::Plan plan = editor::terrain::plan(doc.map(), e);
    cache_.ok = plan.ok();
    cache_.message = plan.message;
    for (const auto c : plan.blocked) {
        cache_.blocked.push_back({c.x, c.y});
    }
    // Cells whose corners move outside the brush: the propagation the stroke will cause.
    for (const editor::terrain::HeightChange& ch : plan.changes) {
        for (std::int32_t dy = -1; dy <= 1; ++dy) {
            for (std::int32_t dx = -1; dx <= 1; ++dx) {
                const render::Point c{ch.point.x + dx, ch.point.y + dy};
                if (!sim::transport::MapLayers::inside(c.x, c.y)) {
                    continue;
                }
                const auto corners = editor::terrain::cell_corners(c.x, c.y);
                const bool has = std::ranges::find(corners, ch.point) != corners.end();
                if (has && std::ranges::find(cache_.brush, c) == cache_.brush.end() &&
                    std::ranges::find(cache_.follow, c) == cache_.follow.end() &&
                    std::ranges::find(cache_.blocked, c) == cache_.blocked.end()) {
                    cache_.follow.push_back(c);
                }
            }
        }
    }
    return cache_;
}

std::string terrain_level_name(int level, Lang lang) {
    switch (level) {
        case 0:
            return pick({"Meeresgrund", "Sea floor"}, lang);
        case 1:
            return pick({"Tiefes Ufer", "Deep shore"}, lang);
        case 2:
            return pick({"Ufer", "Shore"}, lang);
        case 3:
            return pick({"Normales Land", "Normal land"}, lang);
        default:
            return std::format("{} {}", pick({"Hügel", "Hill"}, lang), level - 3);
    }
}

void TerrainTool::ui_panel(Lang lang, bool expert) {
    for (std::size_t i = 0; i < kOpTexts.size(); ++i) {
        const auto op = static_cast<TerrainOp>(i);
        if (ImGui::RadioButton(pick(kOpTexts[i], lang), settings_.op == op)) {
            settings_.op = op;
        }
        if (i % 2 == 0) {
            ImGui::SameLine();
        }
    }
    if (!expert) {
        ui_simple(lang);
        return;
    }
    switch (settings_.op) {
        case TerrainOp::raise:
        case TerrainOp::lower:
        case TerrainOp::smooth:
            ImGui::SliderInt(pick(kStrength, lang), &settings_.strength, 1, editor::kMaxTerrainStrength);
            ui_smooth_toggle(lang);
            break;
        case TerrainOp::set:
            ImGui::SliderInt(pick(kHeight, lang), &settings_.height, 0, editor::kMaxTerrainHeight);
            break;
        case TerrainOp::water:
            ImGui::SliderInt(pick(kWaterHeight, lang), &settings_.water_height, 0, editor::kGroundHeight - 1);
            break;
        case TerrainOp::level:
            break;
    }
    ImGui::TextWrapped("%s", pick(kHint, lang));
}

void TerrainTool::ui_smooth_toggle(Lang lang) {
    // Only raising and lowering build hills; smooth (averaging) and the other tools have no use for it.
    if (settings_.op != TerrainOp::raise && settings_.op != TerrainOp::lower) {
        return;
    }
    ImGui::Checkbox(pick(kSmoothSlopes, lang), &settings_.smooth_slopes);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", pick(kSmoothTip, lang));
    }
}

void TerrainTool::ui_simple(Lang lang) {
    // #71 item 13: the values in the player's words; quarter levels only in expert mode.
    switch (settings_.op) {
        case TerrainOp::raise:
        case TerrainOp::lower:
        case TerrainOp::smooth: {
            ImGui::TextUnformatted(pick({"Stärke", "Strength"}, lang));
            for (std::size_t i = 0; i < kStrengthSteps.size(); ++i) {
                ImGui::SameLine();
                if (ImGui::RadioButton(pick(kStrengthNames[i], lang), settings_.strength == kStrengthSteps[i])) {
                    settings_.strength = kStrengthSteps[i];
                }
            }
            ui_smooth_toggle(lang);
            break;
        }
        case TerrainOp::set: {
            const int level = std::clamp(settings_.height / 4, 0, editor::kMaxTerrainHeight / 4);
            if (ImGui::BeginCombo(pick({"Höhe", "Height"}, lang), terrain_level_name(level, lang).c_str())) {
                for (int l = 0; l <= editor::kMaxTerrainHeight / 4; ++l) {
                    if (ImGui::Selectable(terrain_level_name(l, lang).c_str(), l == level)) {
                        settings_.height = 4 * l;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::TextDisabled("%s", pick({"Normales Land ist Ebene 3.", "Normal land is level 3."}, lang));
            break;
        }
        case TerrainOp::water:
            ImGui::TextUnformatted(pick({"See / Meer", "Lake / sea"}, lang));
            for (std::size_t i = 0; i < kWaterSteps.size(); ++i) {
                ImGui::SameLine();
                if (ImGui::RadioButton(pick(kWaterNames[i], lang), settings_.water_height == kWaterSteps[i])) {
                    settings_.water_height = kWaterSteps[i];
                }
            }
            break;
        case TerrainOp::level:
            break;
    }
    ImGui::TextWrapped("%s", pick(kHint, lang));
}

}  // namespace oa4::editor_ui
