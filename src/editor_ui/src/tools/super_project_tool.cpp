#include "oa4/editor_ui/super_project_tool.hpp"

#include <imgui.h>

#include <array>
#include <format>
#include <string>

#include "oa4/editor/document.hpp"
#include "oa4/editor/super_project_commands.hpp"
#include "oa4/editor_ui/choices.hpp"
#include "oa4/editor_ui/picture_list.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::editor_ui {
namespace {

namespace tr = sim::transport;

struct Text {
    const char* de;
    const char* en;
};
constexpr Text kProject{"Projekt", "Project"};
constexpr Text kDirection{"Richtung", "Direction"};
constexpr Text kStage{"Stand (0 geplant, 1 im Bau, 2 fertig)", "Stage (0 picked, 1 building, 2 finished)"};
constexpr Text kCells{"Gebaute Zellen", "Cells built"};
constexpr Text kClear{"Projekt entfernen", "Remove project"};
constexpr Text kToEdge{"Zellen bis zum Rand", "cells to the edge"};
constexpr Text kBlocked{" (blockiert)", " (blocked)"};
constexpr Text kProgress{"Fortschritt", "Progress"};
constexpr std::array<Text, 3> kStates{{{"geplant", "planned"}, {"im Bau", "building"}, {"fertig", "finished"}}};
constexpr Text kIsSet{"Auf dieser Karte gesetzt.", "Set on this map."};
constexpr Text kNotSet{"Auf dieser Karte noch nicht gesetzt.", "Not set on this map yet."};
constexpr Text kHint{
    "Linke Taste: das Projekt auf der Linie durch die Zelle setzen (Start am Rand des Dialog-Plans, wie im Spiel). "
    "Rechte Taste: das Projekt entfernen. Die Strecke entsteht mit dem Bauschritt des Spiels.",
    "Left button: set the project on the line through the cell (start on the edge of the dialog's plan, as in the "
    "game). Right button: remove the project. The line is built with the game's build step."};

const char* pick(const Text& t, Lang lang) noexcept {
    return lang == Lang::de ? t.de : t.en;
}

}  // namespace

std::vector<editor::Command> SuperProjectTool::click_commands(const editor::Document& doc, render::Point cell,
                                                              bool remove) const {
    std::vector<editor::Command> out;
    const SuperProjectSettings& s = settings_;
    if (remove) {
        out.emplace_back(editor::ClearSuperProject{.project = s.project});
        return out;
    }
    const auto p = tr::pick_through_cell(doc.network().tables, s.flag, cell.x, cell.y);
    if (!p) {
        return out;
    }
    if (doc.av().state.super_projects[static_cast<std::size_t>(s.project)].state != 0) {
        out.emplace_back(editor::ClearSuperProject{.project = s.project});
    }
    out.emplace_back(editor::SetSuperProject{.project = s.project,
                                             .flag = s.flag,
                                             .x = p->x,
                                             .y = p->y + tr::kReducedMapFirstRow,
                                             .state = s.state,
                                             .cells = s.cells});
    return out;
}

SuperProjectPreview SuperProjectTool::preview(const editor::Document& doc, render::Point cell) const {
    SuperProjectPreview out;
    const SuperProjectSettings& s = settings_;
    const auto p = tr::pick_through_cell(doc.network().tables, s.flag, cell.x, cell.y);
    if (!p) {
        return out;
    }
    const tr::PickPreview pv = tr::project_preview(doc.network(), s.project, s.flag, p->x, p->y);
    out.level = pv.level;
    out.track_level = pv.cell_level + 1;
    for (const tr::PreviewCell& c : pv.cells) {
        const render::Point at{c.x, c.y};
        if (c.blocked_l || c.blocked_l1) {
            out.blocked.push_back(at);
        } else if (c.stall) {
            out.stall.push_back(at);
        } else {
            out.free.push_back(at);
        }
    }
    return out;
}

std::optional<editor::Command> SuperProjectTool::ui_panel(Lang lang, const editor::Document* doc, bool expert,
                                                          ThumbnailCache* thumbs) {
    SuperProjectSettings& s = settings_;
    ImGui::TextWrapped("%s", pick(kHint, lang));
    ImGui::TextUnformatted(pick(kProject, lang));
    if (!expert && doc != nullptr) {
        // Simple mode (#93, #71 item 17): the two projects as pictures, the line direction as an arrow each.
        std::vector<Choice> projects = super_project_choices(doc->network().tables, lang);
        hide_numbers(projects);
        if (const int i = picture_list("projects", projects, find_choice(projects, s.project), thumbs); i >= 0) {
            s.project = projects[static_cast<std::size_t>(i)].value;
        }
        ImGui::TextUnformatted(pick(kDirection, lang));
        std::vector<Choice> directions = super_direction_choices(lang);
        hide_numbers(directions);
        if (const int i = picture_list("directions", directions, find_choice(directions, s.flag), nullptr); i >= 0) {
            s.flag = directions[static_cast<std::size_t>(i)].value;
        }
    } else {
        ImGui::RadioButton(lang == Lang::de ? "Hochgeschwindigkeitsbahn" : "High-speed rail", &s.project, 0);
        ImGui::SameLine();
        ImGui::RadioButton(lang == Lang::de ? "Schwebebahn" : "Maglev", &s.project, 1);
        ImGui::TextUnformatted(pick(kDirection, lang));
        // The two diagonal line directions of the game's dialog (direction 3 and 5); the ghost line shows the course.
        ImGui::RadioButton("d = 3", &s.flag, 0);
        ImGui::SameLine();
        ImGui::RadioButton("d = 5", &s.flag, 1);
    }
    if (expert) {
        ImGui::SliderInt(pick(kStage, lang), &s.state, 0, 2);
    } else {
        ImGui::TextUnformatted(pick(kProgress, lang));
        for (int i = 0; i < 3; ++i) {
            ImGui::SameLine();
            ImGui::RadioButton(pick(kStates[static_cast<std::size_t>(i)], lang), &s.state, i);
        }
    }
    if (s.state == 1) {
        ImGui::SliderInt(pick(kCells, lang), &s.cells, 0, 2 * tr::kMapSize);
    }
    if (doc == nullptr) {
        return std::nullopt;
    }
    const sim::SuperProject& r = doc->av().state.super_projects[static_cast<std::size_t>(s.project)];
    const tr::Cell start = tr::start_of(r.px, r.py);
    if (expert) {
        ImGui::TextUnformatted(
            std::format("state {}  L {}  S ({}, {})  H ({}, {})", r.state, r.level, start.x, start.y, r.hx, r.hy)
                .c_str());
    } else {
        ImGui::TextUnformatted(pick(r.state != 0 ? kIsSet : kNotSet, lang));
    }
    ImGui::TextUnformatted(std::format("{} {} DM", lang == Lang::de ? "GESAMT" : "TOTAL",
                                       static_cast<std::int64_t>(tr::project_total(s.project, r)) * 10)
                               .c_str());
    if (r.level > 0) {
        const tr::ReplayResult full = editor::project_line_cells(doc->network(), s.project, r.flag, start.x, start.y);
        ImGui::TextUnformatted(
            std::format("{} {}{}", full.built, pick(kToEdge, lang), full.blocked ? pick(kBlocked, lang) : "").c_str());
    }
    if (ImGui::Button(pick(kClear, lang))) {
        return editor::Command{editor::ClearSuperProject{.project = s.project}};
    }
    return std::nullopt;
}

}  // namespace oa4::editor_ui
