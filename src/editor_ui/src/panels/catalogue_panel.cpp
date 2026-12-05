#include "oa4/editor_ui/panels/catalogue_panel.hpp"

#include <imgui.h>

#include <algorithm>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/editor_ui/shell.hpp"

namespace oa4::editor_ui {

namespace {

namespace ed = oa4::editor;

// The panel's own texts (de + en) so the shared text table stays small.
const char* txt(Lang lang, const char* en, const char* de) noexcept {
    return lang == Lang::de ? de : en;
}

void meter(const char* label, unsigned used, unsigned capacity, unsigned usable) {
    ImGui::TextUnformatted(label);
    const float f = static_cast<float>(used) / static_cast<float>(capacity);
    if (used >= usable) {
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.85F, 0.25F, 0.2F, 1.0F));
    }
    ImGui::ProgressBar(f, ImVec2(-1.0F, 0.0F), std::format("{} / {}", used, capacity).c_str());
    if (used >= usable) {
        ImGui::PopStyleColor();
    }
}

std::string entry_label(const ed::CatalogueEntry& e) {
    std::string tags;
    for (const std::uint8_t s : e.sprites) {
        const std::string_view v = ed::variant_name(ed::sprite_variant(s));
        if (!v.empty() && tags.find(v) == std::string::npos) {
            tags += std::format(" [{}]", v);
        }
    }
    return std::format("{:03X}  DC {:<5}  {}{}###row{}", e.row, e.count, ed::describe_stack(e.sprites), tags, e.row);
}

}  // namespace

std::optional<std::vector<render::Point>> CataloguePanel::draw(const ed::Document& doc,
                                                               const std::vector<KnownMap>& maps, Lang lang) {
    std::optional<std::vector<render::Point>> found;
    const ed::CatalogueUsage u = ed::catalogue_usage(doc.map());
    // Unlimited catalogue (M9.16, off by default): beyond 511 stacks the map is saved remake-only.
    bool unlimited = doc.unlimited_catalogue();
    if (ImGui::Checkbox(txt(lang, "Unlimited catalogue (remake-only)", "Unbegrenzter Katalog (nur Remake)"),
                        &unlimited)) {
        unlimited_request_ = unlimited;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", txt(lang,
                                    "More than 511 cell stacks. A map that uses more is saved in a remake-only "
                                    "format: the original lists it as an empty slot, DOSBox and package exports "
                                    "refuse it.",
                                    "Mehr als 511 Zellstapel. Eine Karte, die mehr nutzt, wird in einem Format nur "
                                    "für das Remake gespeichert: das Original zeigt den Platz leer, DOSBox- und "
                                    "Paket-Export lehnen sie ab."));
    }
    if (doc.unlimited_catalogue()) {
        ImGui::Text("%s: %u%s", txt(lang, "Cell stacks (DB)", "Zellstapel (DB)"), u.db_used,
                    u.db_used > ed::kDbUsable ? txt(lang, "  (remake-only)", "  (nur Remake)") : "");
    } else {
        meter(txt(lang, "Cell stacks (DB)", "Zellstapel (DB)"), u.db_used, ed::kDbRows, ed::kDbUsable);
    }
    meter(txt(lang, "Track stacks (DR)", "Gleisstapel (DR)"), u.dr_used, ed::kDrRows, ed::kDrUsable);
    if (ImGui::BeginTabBar("catalogue_tabs")) {
        if (ImGui::BeginTabItem(txt(lang, "Ground", "Boden"))) {
            ui_stacks(doc, maps, lang, found);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(txt(lang, "Buildings", "Gebäude"))) {
            ui_buildings(doc, lang);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    return found;
}

void CataloguePanel::select_stack(const ed::Stack& s, std::int32_t row) {
    ground_.kind = ed::Brush::Kind::stack;
    ground_.stack = s;
    selected_row_ = row;
}

void CataloguePanel::pick(const ed::Document& doc, std::int32_t x, std::int32_t y) {
    if (!sim::transport::MapLayers::inside(x, y)) {
        return;
    }
    select_stack(ed::cell_stack(doc.map(), x, y), -1);
    source_ = Source::custom;
}

bool CataloguePanel::load_source(const std::filesystem::path& folder) {
    error_.clear();
    try {
        save::IoReport report;
        other_ = ed::read_catalogue(folder, report);
        if (!report.ok()) {
            error_ = report.summary();
        }
    } catch (const std::exception& e) {
        other_.clear();
        error_ = e.what();
        OA4_LOG_WARN("editor.ui", "catalogue source {}: {}", folder.string(), e.what());
        return false;
    }
    source_ = Source::other_map;
    selected_row_ = -1;
    return true;
}

void CataloguePanel::ui_stacks(const ed::Document& doc, const std::vector<KnownMap>& maps, Lang lang,
                               std::optional<std::vector<render::Point>>& found) {
    // Source: this map, another map of the player (read-only) or the custom stack.
    const std::string current =
        source_ == Source::this_map
            ? std::string{txt(lang, "This map", "Diese Karte")}
            : (source_ == Source::custom ? std::string{txt(lang, "Custom stack", "Eigener Stapel")}
                                         : (other_map_ >= 0 && other_map_ < static_cast<int>(maps.size())
                                                ? maps[static_cast<std::size_t>(other_map_)].name
                                                : std::string{"?"}));
    if (ImGui::BeginCombo(txt(lang, "Source", "Quelle"), current.c_str())) {
        if (ImGui::Selectable(txt(lang, "This map", "Diese Karte"), source_ == Source::this_map)) {
            source_ = Source::this_map;
            selected_row_ = -1;
        }
        for (std::size_t i = 0; i < maps.size(); ++i) {
            const std::string label = std::format("{}###src{}", maps[i].name, i);
            if (ImGui::Selectable(label.c_str(), source_ == Source::other_map && other_map_ == static_cast<int>(i))) {
                other_map_ = static_cast<int>(i);
                load_source(maps[i].folder);
            }
        }
        if (ImGui::Selectable(txt(lang, "Custom stack", "Eigener Stapel"), source_ == Source::custom)) {
            source_ = Source::custom;
            selected_row_ = -1;
        }
        ImGui::EndCombo();
    }
    if (!error_.empty()) {
        ImGui::TextColored(ImVec4(0.9F, 0.4F, 0.3F, 1.0F), "%s", error_.c_str());
    }

    // Crop stage (MR bits 14-15) applied after the stack; scatter and coordinate variants need nothing else.
    const char* stages[] = {"-", "0", "1", "2", "3"};
    int stage = ground_.crop + 1;
    if (ImGui::Combo(txt(lang, "Crop stage", "Wachstumsstufe"), &stage, stages, 5)) {
        ground_.crop = stage - 1;
    }

    if (source_ == Source::custom) {
        // The custom stack, built sprite by sprite (level 15 at the top like the game's stack).
        ImGui::TextDisabled("%s", txt(lang, "Sprite per level (hex, FF = none)", "Sprite je Ebene (hex, FF = keins)"));
        for (int l = sim::transport::kDbLevels - 1; l >= 0; --l) {
            int v = ground_.stack[static_cast<std::size_t>(l)];
            ImGui::SetNextItemWidth(90.0F);
            if (ImGui::InputInt(std::format("L{}", l).c_str(), &v, 1, 16, ImGuiInputTextFlags_CharsHexadecimal)) {
                ground_.stack[static_cast<std::size_t>(l)] = static_cast<std::uint8_t>(std::clamp(v, 0, 0xFF));
            }
        }
        return;
    }

    const std::vector<ed::CatalogueEntry> own =
        source_ == Source::this_map ? ed::catalogue_entries(doc.map()) : std::vector<ed::CatalogueEntry>{};
    const std::vector<ed::CatalogueEntry>& list = source_ == Source::this_map ? own : other_;
    if (source_ == Source::this_map && selected_row_ > 0) {
        if (ImGui::Button(txt(lang, "Find cells using entry", "Zellen mit diesem Eintrag finden"))) {
            const auto cells = ed::cells_using(doc.map(), static_cast<std::uint16_t>(selected_row_));
            found.emplace();
            for (const ed::CellPos c : cells) {
                found->push_back({c.x, c.y});
            }
            OA4_LOG_DEBUG("editor.ui", "row {:#05x}: {} cells", selected_row_, cells.size());
        }
        ImGui::SameLine();
    }
    if (ImGui::Button(txt(lang, "Edit as custom", "Als eigenen Stapel bearbeiten"))) {
        source_ = Source::custom;
        selected_row_ = -1;
        return;
    }
    if (ImGui::BeginChild("stacks", ImVec2(0.0F, 0.0F))) {
        for (const ed::CatalogueEntry& e : list) {
            if (ImGui::Selectable(entry_label(e).c_str(), selected_row_ == e.row && ground_.stack == e.sprites)) {
                select_stack(e.sprites, e.row);
            }
        }
    }
    ImGui::EndChild();
}

void CataloguePanel::ui_buildings(const ed::Document& doc, Lang lang) {
    using K = ed::Brush::Kind;
    const std::pair<K, const char*> kinds[] = {
        {K::building, txt(lang, "Building (game tool)", "Gebäude (Spielwerkzeug)")},
        {K::factory, txt(lang, "Factory", "Fabrik")},
        {K::pile, txt(lang, "Material pile", "Materialhaufen")},
        {K::subsidiary_add, txt(lang, "Add subsidiary entry", "Filialeintrag hinzufügen")},
        {K::subsidiary_remove, txt(lang, "Remove subsidiary entry", "Filialeintrag entfernen")},
    };
    for (const auto& [kind, label] : kinds) {
        if (ImGui::RadioButton(label, building_.kind == kind)) {
            building_.kind = kind;
        }
    }
    ImGui::Separator();
    switch (building_.kind) {
        case K::building: {
            const std::vector<ed::BuildingChoice> choices = ed::building_choices(doc.city());
            if (choices.empty()) {
                ImGui::TextDisabled("%s", txt(lang, "No building tables loaded", "Keine Gebäudetabellen geladen"));
            }
            if (building_.building.tool == 18) {
                ImGui::InputInt(txt(lang, "Storeys (0 = table)", "Stockwerke (0 = Tabelle)"), &building_.storeys);
                building_.storeys = std::clamp(building_.storeys, 0, 7);
            }
            if (ImGui::BeginChild("buildings", ImVec2(0.0F, 0.0F))) {
                for (std::size_t i = 0; i < choices.size(); ++i) {
                    const ed::BuildingChoice& c = choices[i];
                    const std::string label =
                        std::format("tool {} / {}{}  id {:#04x}  {}###b{}", c.tool, c.variant,
                                    c.tool == 18 ? std::format(" g{}", c.group) : std::string{}, c.id,
                                    ed::variant_name(ed::sprite_variant(static_cast<std::uint8_t>(c.id & 0xFF))), i);
                    if (ImGui::Selectable(label.c_str(), building_index_ == static_cast<int>(i))) {
                        building_index_ = static_cast<int>(i);
                        building_.building = c;
                    }
                }
            }
            ImGui::EndChild();
            break;
        }
        case K::factory:
            ImGui::Checkbox(txt(lang, "Large factory (0x3B)", "Große Fabrik (0x3B)"), &building_.large);
            break;
        case K::pile:
            ImGui::SliderInt(txt(lang, "Units", "Einheiten"), &building_.units, 0, 4);
            break;
        case K::subsidiary_add:
        case K::subsidiary_remove:
            ImGui::SliderInt(txt(lang, "Category", "Kategorie"), &building_.category, 0, 20);
            ImGui::Text("%s: %u / 512", txt(lang, "Entries", "Einträge"), doc.city().state.subs.total());
            break;
        case K::stack:
            break;
    }
}

}  // namespace oa4::editor_ui
