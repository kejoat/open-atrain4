#include "oa4/editor_ui/tools.hpp"

#include <array>
#include <utility>

#include "oa4/app/keymap.hpp"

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

namespace {

struct Bound {
    app::KeyAction key;
    Action action;
};

// The editor's actions in the key table, in the order they are looked up.
constexpr std::array<Bound, 22> kBound{{
    {app::KeyAction::editor_undo, Action::undo},
    {app::KeyAction::editor_redo, Action::redo},
    {app::KeyAction::editor_save, Action::save},
    {app::KeyAction::editor_save_as, Action::save_as},
    {app::KeyAction::editor_open, Action::open},
    {app::KeyAction::editor_new, Action::new_blank},
    {app::KeyAction::editor_expert, Action::toggle_expert},
    {app::KeyAction::editor_overlays, Action::toggle_overlays},
    {app::KeyAction::editor_grid, Action::toggle_grid},
    {app::KeyAction::editor_half_size, Action::toggle_half_size},
    {app::KeyAction::editor_rotated, Action::toggle_rotated},
    {app::KeyAction::editor_mesh, Action::toggle_mesh},
    {app::KeyAction::editor_cut_down, Action::cut_down},
    {app::KeyAction::editor_cut_up, Action::cut_up},
    {app::KeyAction::editor_level_up, Action::level_up},
    {app::KeyAction::editor_level_down, Action::level_down},
    {app::KeyAction::editor_brush_smaller, Action::brush_smaller},
    {app::KeyAction::editor_brush_larger, Action::brush_larger},
    {app::KeyAction::editor_cancel, Action::cancel},
    {app::KeyAction::editor_help, Action::toggle_help},
}};

constexpr std::array<std::pair<Tool, app::KeyAction>, 12> kToolKeys{{
    {Tool::select, app::KeyAction::editor_tool_select},
    {Tool::height, app::KeyAction::editor_tool_height},
    {Tool::ground, app::KeyAction::editor_tool_ground},
    {Tool::building, app::KeyAction::editor_tool_building},
    {Tool::tower, app::KeyAction::editor_tool_tower},
    {Tool::rail, app::KeyAction::editor_tool_rail},
    {Tool::road, app::KeyAction::editor_tool_road},
    {Tool::station, app::KeyAction::editor_tool_station},
    {Tool::demolish, app::KeyAction::editor_tool_demolish},
    {Tool::vehicle, app::KeyAction::editor_tool_vehicle},
    {Tool::super_project, app::KeyAction::editor_tool_super_project},
    {Tool::scenario, app::KeyAction::editor_tool_scenario},
}};

// The key press as the key table reads it; nullopt for a key it has no chord for.
std::optional<ui::KeyInput> key_input(const Chord& c) noexcept {
    ui::KeyInput in{.shift_left = c.shift, .ctrl = c.ctrl, .alt = c.alt};
    if (c.key >= 'A' && c.key <= 'Z') {
        in.key = ui::Key::character;
        in.ch = static_cast<char>(c.key - 'A' + 'a');
    } else if ((c.key >= '0' && c.key <= '9') || c.key == Chord::left_bracket || c.key == Chord::right_bracket) {
        in.key = ui::Key::character;
        in.ch = static_cast<char>(c.key);
    } else if (c.key >= Chord::f1 && c.key <= Chord::f9) {
        const int n = c.key - 0x100;
        in.key = n == 1 ? ui::Key::f1 : ui::Key::function;
        in.ch = n == 1 ? '\0' : static_cast<char>(n);
    } else if (c.key == Chord::page_up) {
        in.key = ui::Key::page_up;
    } else if (c.key == Chord::page_down) {
        in.key = ui::Key::page_down;
    } else if (c.key == Chord::escape) {
        in.key = ui::Key::escape;
    } else {
        return std::nullopt;
    }
    return in;
}

}  // namespace

std::optional<Shortcut> shortcut(const Chord& c, Tool active) noexcept {
    const auto act = [](Action a, bool legacy = false) { return Shortcut{.action = a, .legacy = legacy}; };
    if (c.ctrl && c.shift && c.key == 'Z') {
        return act(Action::redo);  // the usual second redo key, not in the table
    }
    const std::optional<ui::KeyInput> in = key_input(c);
    if (!in) {
        return std::nullopt;
    }
    if (active == Tool::station) {
        const std::array<app::KeyChord, 4> turn = app::effective_chords(app::KeyAction::editor_station_turn);
        if (app::chord_matches(turn[0], *in)) {
            return act(Action::rotate);
        }
        if (app::chord_matches(turn[1], *in)) {
            return act(Action::rotate_back);
        }
    }
    for (const Bound& b : kBound) {
        if (app::key_matches(b.key, *in)) {
            return act(b.action);
        }
    }
    for (const auto& [tool, key] : kToolKeys) {
        // Only the first chord: the character actions' second one is the Shift variant of another handler.
        if (tool_info(tool).available && app::chord_matches(app::effective_chords(key)[0], *in)) {
            return Shortcut{.action = Action::select_tool, .tool = tool};
        }
    }
    // The editor's old level keys, kept one more version where they do not collide with the table.
    if (!c.ctrl && !c.shift && !c.alt) {
        if (c.key == Chord::page_up) {
            return act(Action::level_up, true);
        }
        if (c.key == Chord::page_down) {
            return act(Action::level_down, true);
        }
    }
    return std::nullopt;
}

ClickIntent click_intent(Button button, Modifiers mods) noexcept {
    const bool right = button == Button::right;
    return {.secondary = mods.ctrl || right, .over = !mods.ctrl && !right && mods.shift, .legacy = right && !mods.ctrl};
}

WheelUse wheel_use(Modifiers mods) noexcept {
    if (mods.alt) {
        return WheelUse::level;
    }
    return mods.ctrl ? WheelUse::legacy_level : WheelUse::zoom;
}

}  // namespace oa4::editor_ui
