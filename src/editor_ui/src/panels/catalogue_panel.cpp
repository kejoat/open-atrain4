#include "oa4/editor_ui/panels/catalogue_panel.hpp"

#include <imgui.h>

#include <algorithm>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/editor/tower.hpp"
#include "oa4/editor_ui/choices.hpp"
#include "oa4/editor_ui/picture_list.hpp"
#include "oa4/editor_ui/shell.hpp"
#include "oa4/sim/city/buildings.hpp"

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
        ImGui::EndTabBar();
    }
    return found;
}

void CataloguePanel::select_stack(const ed::Stack& s, std::int32_t row) {
    ground_.kind = ed::Brush::Kind::stack;
    ground_.stack = s;
    selected_row_ = row;
    raw_ground_ = true;
}

void CataloguePanel::pick(const ed::Document& doc, std::int32_t x, std::int32_t y) {
    if (!sim::transport::MapLayers::inside(x, y)) {
        return;
    }
    select_stack(ed::cell_stack(doc.map(), x, y), -1);
    source_ = Source::custom;
}

void CataloguePanel::set_ground_surface(ed::Surface s, std::int32_t stage) noexcept {
    surface_ = s;
    stage_ = std::clamp(stage, 0, 3);
    raw_ground_ = false;
}

bool CataloguePanel::pick_ground(int index, bool stage, Lang lang) {
    const std::vector<Choice> list = stage ? forest_stage_choices(lang) : ground_choices(lang, stage_);
    if (index < 0 || static_cast<std::size_t>(index) >= list.size()) {
        return false;
    }
    const std::int32_t value = list[static_cast<std::size_t>(index)].value;
    if (stage) {
        set_ground_surface(ed::Surface::forest, value);
    } else {
        set_ground_surface(static_cast<ed::Surface>(value), stage_);
    }
    OA4_LOG_DEBUG("editor.ui", "ground {}: {} (stage {})", stage ? "stage" : "type", ed::surface_name(surface_),
                  stage_);
    return true;
}

bool CataloguePanel::pick_building(const std::vector<ChoiceGroup>& groups, int group, int index) {
    using K = ed::Brush::Kind;
    if (group < 0 || static_cast<std::size_t>(group) >= groups.size() || index < 0 ||
        static_cast<std::size_t>(index) >= groups[static_cast<std::size_t>(group)].choices.size()) {
        return false;
    }
    const Choice& c = groups[static_cast<std::size_t>(group)].choices[static_cast<std::size_t>(index)];
    const std::int32_t storeys = building_.storeys;
    building_ = c.brush;
    building_.storeys = c.brush.kind == K::tower ? std::max(storeys, c.brush.storeys) : storeys;
    building_group_ = group;
    building_index_ = index;
    OA4_LOG_DEBUG("editor.ui", "building picker: {} ({})", c.name, c.hint);
    return true;
}

void CataloguePanel::draw_ground(const ed::Document& doc, Lang lang, ThumbnailCache* thumbs, bool expert) {
    std::vector<Choice> types = ground_choices(lang, stage_);
    std::vector<Choice> stages = forest_stage_choices(lang);
    if (!expert) {
        hide_numbers(types);
        hide_numbers(stages);
    }
    const int selected = raw_ground_ && expert ? -1 : find_choice(types, static_cast<std::int32_t>(surface_));
    if (const int i = picture_list("ground", types, selected, thumbs); i >= 0) {
        pick_ground(i, false, lang);
    }
    if (surface_ == ed::Surface::forest && !(raw_ground_ && expert)) {
        ImGui::TextUnformatted(txt(lang, "Growth stage", "Wachstumsstufe"));
        if (const int i = picture_list("stages", stages, stage_, thumbs); i >= 0) {
            pick_ground(i, true, lang);
        }
    }
    if (raw_ground_ && expert) {
        ImGui::TextColored(ImVec4(1.0F, 0.8F, 0.3F, 1.0F), "%s",
                           txt(lang, "Painting the raw stack chosen in the Catalogue panel.",
                               "Malt den im Katalog gewählten Rohstapel."));
    }
    ImGui::TextWrapped("%s", txt(lang,
                                 "Left button paints on flat land (the stack follows the cell's height); right button "
                                 "takes the ground type under the pointer.",
                                 "Linke Taste malt auf ebenem Land (der Stapel folgt der Höhe der Zelle); rechte Taste "
                                 "übernimmt die Bodenart unter dem Zeiger."));
    // The catalogue meter: always in expert mode, else only when it gets tight.
    const ed::CatalogueUsage u = ed::catalogue_usage(doc.map());
    if (!doc.unlimited_catalogue() && (expert || u.db_used * 10 >= ed::kDbUsable * 9)) {
        const float f = static_cast<float>(u.db_used) / static_cast<float>(ed::kDbUsable);
        const std::string label = lang == Lang::de
                                      ? std::format("Kartenspeicher {} von {} belegt", u.db_used, ed::kDbUsable)
                                      : std::format("Map memory {} of {} used", u.db_used, ed::kDbUsable);
        ImGui::ProgressBar(std::min(f, 1.0F), ImVec2(-1.0F, 0.0F), label.c_str());
    }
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
                                                ? map_label(maps[static_cast<std::size_t>(other_map_)], lang)
                                                : std::string{"?"}));
    if (ImGui::BeginCombo(txt(lang, "Source", "Quelle"), current.c_str())) {
        if (ImGui::Selectable(txt(lang, "This map", "Diese Karte"), source_ == Source::this_map)) {
            source_ = Source::this_map;
            selected_row_ = -1;
        }
        for (std::size_t i = 0; i < maps.size(); ++i) {
            const std::string label = std::format("{}###src{}", map_label(maps[i], lang), i);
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

    // Forest growth stage (MR bits 14-15, read by sprite 0xB8) applied after the stack; scatter and coordinate
    // variants need nothing else.
    const char* stages[] = {"-", "0", "1", "2", "3"};
    int stage = ground_.crop + 1;
    if (ImGui::Combo(txt(lang, "Forest growth stage", "Wachstumsstufe (Wald)"), &stage, stages, 5)) {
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

void CataloguePanel::draw_buildings(const ed::Document& doc, Lang lang, ed::Strictness strictness,
                                    ThumbnailCache* thumbs, bool expert) {
    using K = ed::Brush::Kind;
    std::vector<ChoiceGroup> groups = building_groups(doc.city(), strictness, lang);
    if (!expert) {
        for (ChoiceGroup& g : groups) {
            hide_numbers(g.choices);
        }
    }
    if (groups.empty() || groups.front().choices.empty()) {
        ImGui::TextDisabled("%s", txt(lang, "No building tables loaded", "Keine Gebäudetabellen geladen"));
    }
    // Settings of the chosen kind first, so they stay in view above the long lists.
    switch (building_.kind) {
        case K::building:
            if (building_.building.tool == 18) {
                const int limit = sim::city::tower_height_limit(doc.city(), building_.building.id);
                const int most = limit > 0 && limit <= 8 ? limit : 8;
                building_.storeys = std::clamp(building_.storeys, 1, most);
                ImGui::SliderInt(txt(lang, "Storeys", "Stockwerke"), &building_.storeys, 1, most);
            }
            break;
        case K::tower: {
            const ed::TowerStoreys r =
                ed::tower_storeys(doc.city(), static_cast<std::uint8_t>(building_.sprite), strictness);
            building_.storeys = std::clamp(building_.storeys, r.min, r.max);
            ImGui::SliderInt(txt(lang, "Storeys", "Stockwerke"), &building_.storeys, r.min, r.max);
            break;
        }
        case K::subsidiary_add:
        case K::subsidiary_remove:
            ImGui::Text("%s: %u / 512", txt(lang, "Entries", "Einträge"), doc.city().state.subs.total());
            break;
        default:
            break;
    }
    ImGui::TextWrapped("%s", txt(lang,
                                 "Left click places the choice at the pointer with its real footprint on the ground "
                                 "(brush size and working level do not apply); right click demolishes.",
                                 "Linksklick setzt die Auswahl mit ihrer echten Grundfläche auf den Boden unter dem "
                                 "Zeiger (Pinselgröße und Arbeitsebene gelten nicht); Rechtsklick reißt ab."));
    for (std::size_t g = 0; g < groups.size(); ++g) {
        // building_groups order: 0 player buildings, 1 town high-rises, 2 raw factories, 3 material piles, 4 subsidiary
        // entries. Simple mode (#71): what the game's building tools build; the town tool has the high-rises.
        if (!expert && (g == 1 || g == 2 || g == 4)) {
            continue;
        }
        const ChoiceGroup& group = groups[g];
        const ImGuiTreeNodeFlags open = g == 0 ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
        if (!ImGui::CollapsingHeader(std::format("{}###grp{}", group.title, g).c_str(), open)) {
            continue;
        }
        const int selected = building_group_ == static_cast<int>(g) ? building_index_ : -1;
        if (const int i = picture_list(std::format("g{}", g).c_str(), group.choices, selected, thumbs); i >= 0) {
            pick_building(groups, static_cast<int>(g), i);
        }
    }
}

}  // namespace oa4::editor_ui
