#include "oa4/editor_ui/tools.hpp"

#include <array>

namespace oa4::editor_ui {

namespace {

constexpr std::array<ToolInfo, 12> kTools{{
    {.tool = Tool::select, .name = Str::tool_select, .key = 'S', .available = true},
    {.tool = Tool::height, .name = Str::tool_height, .key = 'H', .available = true},
    {.tool = Tool::ground, .name = Str::tool_ground, .key = 'G', .available = true},
    {.tool = Tool::building, .name = Str::tool_building, .key = 'B', .available = true},
    {.tool = Tool::tower, .name = Str::tool_tower, .key = 'T', .available = true},
    {.tool = Tool::rail, .name = Str::tool_rail, .key = 'R', .available = true},
    {.tool = Tool::road, .name = Str::tool_road, .key = 'W', .available = true},
    {.tool = Tool::station, .name = Str::tool_station, .key = 'A', .available = true},
    {.tool = Tool::demolish, .name = Str::tool_demolish, .key = 'D', .available = true},
    {.tool = Tool::vehicle, .name = Str::tool_vehicle, .key = 'V', .available = true},
    {.tool = Tool::super_project, .name = Str::tool_super_project, .key = 'P', .available = true},
    {.tool = Tool::scenario, .name = Str::tool_scenario, .key = 'C', .available = true},
}};

}  // namespace

std::span<const ToolInfo> tools() noexcept {
    return kTools;
}

const ToolInfo& tool_info(Tool tool) noexcept {
    for (const ToolInfo& t : kTools) {
        if (t.tool == tool) {
            return t;
        }
    }
    return kTools[0];
}

std::optional<Shortcut> shortcut(const Chord& c, Tool active) noexcept {
    const auto act = [](Action a) { return Shortcut{.action = a}; };
    if (c.alt) {
        return std::nullopt;
    }
    if (c.ctrl) {
        switch (c.key) {
            case 'Z':
                return act(c.shift ? Action::redo : Action::undo);
            case 'Y':
                return c.shift ? std::nullopt : std::optional{act(Action::redo)};
            case 'S':
                return act(c.shift ? Action::save_as : Action::save);
            case 'O':
                return c.shift ? std::nullopt : std::optional{act(Action::open)};
            case 'N':
                return c.shift ? std::nullopt : std::optional{act(Action::new_blank)};
            case 'G':
                return c.shift ? std::nullopt : std::optional{act(Action::toggle_grid)};
            case 'E':
                return c.shift ? std::nullopt : std::optional{act(Action::toggle_expert)};
            default:
                return std::nullopt;
        }
    }
    if (active == Tool::station && c.key == 'R') {
        return act(c.shift ? Action::rotate_back : Action::rotate);
    }
    if (c.shift) {
        return std::nullopt;
    }
    switch (c.key) {
        case Chord::f2:
            return act(Action::toggle_overlays);
        case Chord::f5:
            return act(Action::toggle_half_size);
        case Chord::f6:
            return act(Action::toggle_rotated);
        case Chord::f7:
            return act(Action::toggle_mesh);
        case Chord::f8:
            return act(Action::cut_down);
        case Chord::f9:
            return act(Action::cut_up);
        case Chord::page_up:
            return act(Action::level_up);
        case Chord::page_down:
            return act(Action::level_down);
        case Chord::left_bracket:
            return act(Action::brush_smaller);
        case Chord::right_bracket:
            return act(Action::brush_larger);
        case Chord::escape:
            return act(Action::cancel);
        default:
            break;
    }
    for (const ToolInfo& t : kTools) {
        if (t.available && c.key == static_cast<std::uint16_t>(t.key)) {
            return Shortcut{.action = Action::select_tool, .tool = t.tool};
        }
    }
    return std::nullopt;
}

}  // namespace oa4::editor_ui
