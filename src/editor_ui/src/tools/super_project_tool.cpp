#include "oa4/editor_ui/super_project_tool.hpp"

#include <imgui.h>

#include <array>
#include <format>
#include <string>

#include "oa4/editor/document.hpp"
#include "oa4/editor/super_project_commands.hpp"
#include "oa4/editor_ui/choices.hpp"
#include "oa4/editor_ui/picture_list.hpp"
#include "oa4/editor_ui/tool_texts.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::editor_ui {
namespace {

using namespace tt::super_project;

namespace tr = sim::transport;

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
    ImGui::TextWrapped("%s", pick_text(kHint, lang));
    ImGui::TextUnformatted(pick_text(kProject, lang));
    if (!expert && doc != nullptr) {
        // Simple mode (#93, #71 item 17): the two projects as pictures, the line direction as an arrow each.
        std::vector<Choice> projects = super_project_choices(doc->network().tables, lang);
        hide_numbers(projects);
        if (const int i = picture_list("projects", projects, find_choice(projects, s.project), thumbs); i >= 0) {
            s.project = projects[static_cast<std::size_t>(i)].value;
        }
        ImGui::TextUnformatted(pick_text(kDirection, lang));
        std::vector<Choice> directions = super_direction_choices(lang);
        hide_numbers(directions);
        if (const int i = picture_list("directions", directions, find_choice(directions, s.flag), nullptr); i >= 0) {
            s.flag = directions[static_cast<std::size_t>(i)].value;
        }
    } else {
        ImGui::RadioButton(pick_text(kHighSpeed, lang), &s.project, 0);
        ImGui::SameLine();
        ImGui::RadioButton(pick_text(kMaglev, lang), &s.project, 1);
        ImGui::TextUnformatted(pick_text(kDirection, lang));
        // The two diagonal line directions of the game's dialog (direction 3 and 5); the ghost line shows the course.
        ImGui::RadioButton("d = 3", &s.flag, 0);
        ImGui::SameLine();
        ImGui::RadioButton("d = 5", &s.flag, 1);
    }
    if (expert) {
        ImGui::SliderInt(pick_text(kStage, lang), &s.state, 0, 2);
    } else {
        ImGui::TextUnformatted(pick_text(kProgress, lang));
        for (int i = 0; i < 3; ++i) {
            ImGui::SameLine();
            ImGui::RadioButton(pick_text(kStates[static_cast<std::size_t>(i)], lang), &s.state, i);
        }
    }
    if (s.state == 1) {
        ImGui::SliderInt(pick_text(kCells, lang), &s.cells, 0, 2 * tr::kMapSize);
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
        ImGui::TextUnformatted(pick_text(r.state != 0 ? kIsSet : kNotSet, lang));
    }
    ImGui::TextUnformatted(std::format("{} {} DM", pick_text(kTotal, lang),
                                       static_cast<std::int64_t>(tr::project_total(s.project, r)) * 10)
                               .c_str());
    if (r.level > 0) {
        const tr::ReplayResult full = editor::project_line_cells(doc->network(), s.project, r.flag, start.x, start.y);
        ImGui::TextUnformatted(
            std::format("{} {}{}", full.built, pick_text(kToEdge, lang), full.blocked ? pick_text(kBlocked, lang) : "")
                .c_str());
    }
    if (ImGui::Button(pick_text(kClear, lang))) {
        return editor::Command{editor::ClearSuperProject{.project = s.project}};
    }
    return std::nullopt;
}

}  // namespace oa4::editor_ui
