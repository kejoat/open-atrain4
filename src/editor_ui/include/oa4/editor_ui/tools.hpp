#pragma once
// Tools of the palette and the keyboard shortcuts of the editor (docs/design/map-editor.md 8). Pure tables and a key
// -> action mapping without ImGui, so the bindings are unit-tested.
#include <cstdint>
#include <optional>
#include <span>

#include "oa4/editor_ui/texts.hpp"

namespace oa4::editor_ui {

enum class Tool : std::uint8_t {
    select,
    height,
    ground,
    building,
    tower,
    rail,
    road,
    station,
    demolish,
    vehicle,
    super_project,
    scenario
};

struct ToolInfo {
    Tool tool = Tool::select;
    Str name = Str::tool_select;
    char key = 0;            // tool key (upper-case letter)
    bool available = false;  // false: listed, comes with a later package
};

// The palette in display order.
[[nodiscard]] std::span<const ToolInfo> tools() noexcept;
[[nodiscard]] const ToolInfo& tool_info(Tool tool) noexcept;

enum class Action : std::uint8_t {
    none,
    undo,
    redo,
    save,
    save_as,
    open,
    new_blank,
    new_generated,  // #415: the Generate map dialog
    select_tool,    // Shortcut::tool says which
    toggle_half_size,
    toggle_rotated,
    toggle_mesh,
    cut_down,  // deepest level D - 1
    cut_up,
    toggle_overlays,
    toggle_grid,
    level_up,  // working level (surface -> 0 .. 15)
    level_down,
    brush_smaller,
    brush_larger,
    cancel,
    rotate,         // #65: next station / bus-stop type (R in the station tool)
    rotate_back,    // Shift+R
    toggle_expert,  // #71: Ctrl+E, View > Expert mode
    toggle_help,    // #242: F1, the key help
};

// A key press: letters as upper-case ASCII, digits as ASCII, the named keys below.
struct Chord {
    enum Key : std::uint16_t {
        f1 = 0x101,
        f2 = 0x102,
        f5 = 0x105,
        f6 = 0x106,
        f7 = 0x107,
        f8 = 0x108,
        f9 = 0x109,
        page_up = 0x120,
        page_down = 0x121,
        escape = 0x130,
        left_bracket = '[',
        right_bracket = ']',
    };
    std::uint16_t key = 0;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
};

struct Shortcut {
    Action action = Action::none;
    Tool tool = Tool::select;  // Action::select_tool only
    bool legacy = false;       // an old key of the editor that stays for one version (#242): the caller logs it
};

// The editor's keys are the central key table's (app/keymap.hpp, context "map editor"), so the help and the
// keybindings window show and rebind them; the player's own keys are read from there. Defaults: Ctrl+Z undo, Ctrl+Y /
// Ctrl+Shift+Z redo, Ctrl+S save, Ctrl+Shift+S save as, Ctrl+O open, Ctrl+N new, Ctrl+E expert mode; the tool keys
// (only for available tools); F1 the help, F2 overlays, Ctrl+G cell grid, F5 half size, F6 180 degree view, F7 the
// game's mesh, F8/F9 deepest level, E / Q working level (as in the game), [ ] brush size, Esc cancels the current
// stroke. In the station tool (`active`) R / Shift+R turn the station type instead of choosing the rail tool (#65).
// Legacy (one more version, Shortcut::legacy): PgUp / PgDn for the working level.
[[nodiscard]] std::optional<Shortcut> shortcut(const Chord& chord, Tool active = Tool::select) noexcept;

// --- Pointer conventions of the game (#196, #210) --------------------------------------------------------------------
enum class Button : std::uint8_t { left, right };
struct Modifiers {
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
};

// What a mouse click means: Ctrl = the secondary action (remove / lower / take up), Shift on the left button = build
// over what stands there. The right button is the editor's old remove key and still does it for one more version
// (`legacy`; the caller logs it).
struct ClickIntent {
    bool secondary = false;
    bool over = false;
    bool legacy = false;
};
[[nodiscard]] ClickIntent click_intent(Button button, Modifiers mods) noexcept;

// What the mouse wheel does: Alt + wheel the working level, the plain wheel zooms (unless the tool turns its choice
// with it); Ctrl + wheel is the old level key (one more version).
enum class WheelUse : std::uint8_t { zoom, level, legacy_level };
[[nodiscard]] WheelUse wheel_use(Modifiers mods) noexcept;

}  // namespace oa4::editor_ui
