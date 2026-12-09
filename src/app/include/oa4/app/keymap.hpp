#pragma once
// Every key and mouse binding of the game in one table (issue #211): the in-game help (F1 / H, Modern only,
// help_window.hpp) lists it, the input code takes its keys from it where a handler asks for one action
// (key_matches, key_char), and tests/app/keymap_test.cpp checks that the handlers and the table agree, so the help
// cannot drift from the real keys. A new binding gets its row here first.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "oa4/app/texts.hpp"
#include "oa4/ui/input.hpp"

namespace oa4::app {

// The help's sections, in this order.
enum class KeyGroup : std::uint8_t { map, tools, windows, speed, extras, editor };
inline constexpr std::size_t kKeyGroupCount = 6;

// Where a binding acts. Two bindings may share a key only in different contexts (e.g. N in the rule pages and in a
// question), never with `anywhere`.
enum class KeyContext : std::uint8_t {
    anywhere,        // every screen (the window's own keys, the help)
    map_screen,      // the map screen with nothing modal open
    tools,           // a map tool is open
    super_project,   // the super-project dialog
    windows,         // menus, windows and message boxes
    lists,           // a window with a scrolling list
    rule_pages,      // Patches and Spielregeln
    mods,            // the Mods window and the mods' dialogs
    options,         // Optionen
    question,        // a yes / no question
    text_entry,      // a name being typed
    fast_forward,    // SCHNELLGANG runs
    speed_row,       // the System menu's Spieltakt row
    speed_window,    // the Spieltakt window
    video,           // the CD's videos
    form,            // the identification form before the title
    help,            // this help (help_window.hpp)
    editor,          // the map editor (editor_ui), every tool
    editor_station,  // the map editor with the station tool open (R turns the station, as the rail key is taken)
};

enum class ChordKind : std::uint8_t {
    none,        // unused slot
    key,         // one key of ui::Key (not a character)
    characters,  // the characters ch .. ch_last (lower case)
    arrows,      // the eight cursor keys: arrows, Home, End, Page Up, Page Down
    any_key,     // any key (or click)
    held,        // only the modifiers in `mods`, held
    pointer,     // a mouse action (`pointer`), with the modifiers in `mods`
};

// Modifier bits of a KeyChord.
namespace chord_mods {
inline constexpr std::uint8_t shift = 1U << 0U;        // either Shift key
inline constexpr std::uint8_t right_shift = 1U << 1U;  // the right Shift key only (the original's map scroll)
inline constexpr std::uint8_t ctrl = 1U << 2U;
inline constexpr std::uint8_t alt = 1U << 3U;
}  // namespace chord_mods

enum class Pointer : std::uint8_t { none, left_click, right_click, left_drag, middle_drag, wheel, edge };

// One input a binding reacts to, machine-readable for the handlers and the tests.
struct KeyChord {
    ChordKind kind = ChordKind::none;
    ui::Key key = ui::Key::other;  // ChordKind::key
    char ch = 0;                   // ChordKind::characters: first character (lower case)
    char ch_last = 0;              // ... and last (0 = only `ch`)
    std::uint8_t mods = 0;         // chord_mods bits that must be held (exactly these)
    Pointer pointer = Pointer::none;
};

enum class KeyAction : std::uint8_t {
    // Map and view
    map_scroll_keys,
    map_scroll_digits,
    map_arrow_up,  // #256: the plain arrow keys scroll the map (Modern)
    map_arrow_down,
    map_arrow_left,
    map_arrow_right,
    satellite,
    wheel_map,
    wheel_sideways,
    drag_map,
    edge_scroll,
    split_drag,
    level_wheel,
    // Tools and building
    tool_drag,
    tool_end,
    tool_variant,
    super_project_turn,
    remove_held,
    remove_click,
    build_over,
    reserve_click,  // #230: the building tools' reserve extra
    level_up,       // #244: E / Q were one row
    level_down,
    build_level_wheel,  // #400: Shift + wheel, the build level of the rail / road tool
    // Menus and windows
    menu_left,
    menu_bottom,
    menu_system,
    cancel,
    left_click_key,
    right_click_key,
    pointer_keys,
    message_close,
    text_type,
    question_answer,
    entry_next,
    entry_prev,
    rule_pin,
    rule_scroll_down,
    rule_scroll_up,
    volume_effects,
    mod_toggle,
    mod_move,
    mod_buttons,
    mod_back,
    mods_nav,      // fixed: the Mods window's own N / B / + / -
    volume_music,  // fixed: + / - in Optionen
    video_skip,
    // Game speed
    fast_forward,
    turbo,
    fast_forward_end,
    speed_wheel_menu,
    speed_wheel_window,
    // Modern extras
    help,
    help_scroll,
    fullscreen,
    diagnostics,
    free_mouse,
    list_wheel,
    form_skip,
    // The map editor (editor_ui, #242)
    editor_tool_select,
    editor_tool_height,
    editor_tool_ground,
    editor_tool_building,
    editor_tool_tower,
    editor_tool_rail,
    editor_tool_road,
    editor_tool_station,
    editor_tool_demolish,
    editor_tool_vehicle,
    editor_tool_super_project,
    editor_tool_scenario,
    editor_undo,
    editor_redo,
    editor_save,
    editor_save_as,
    editor_open,
    editor_new,
    editor_expert,
    editor_overlays,
    editor_grid,
    editor_half_size,
    editor_rotated,
    editor_mesh,
    editor_cut_down,
    editor_cut_up,
    editor_level_up,
    editor_level_down,
    editor_brush_smaller,
    editor_brush_larger,
    editor_cancel,
    editor_help,
    editor_station_turn,
    editor_remove,
    editor_build_over,
    editor_level_wheel,
    editor_zoom_wheel,
    editor_pan,
    quick_save,   // #260: F5, writes the QUICK slot
    quick_load,   // #260: F9, loads it (asks first when the running game is unsaved)
    message_log,  // #262: the message log window
    map_overlay,  // #261: the map overlays (land value ... material), Modern only
    // Lists and history (#264, Modern only)
    vehicle_list,
    station_list,
    history_graph,
    info_menu,  // #315: the INFORMATION menu
};
inline constexpr std::size_t kKeyActionCount = static_cast<std::size_t>(KeyAction::info_menu) + 1;

struct KeyBinding {
    KeyAction action = KeyAction::help;
    KeyGroup group = KeyGroup::extras;
    KeyContext context = KeyContext::anywhere;
    bool modern_only = false;  // a remake extra that the Classic mode does not have
    // As the help shows them (UTF-8, upper case; the help turns them into the game's encoding).
    std::string_view keys_de;
    std::string_view keys_en;
    std::string_view text_de;
    std::string_view text_en;
    std::array<KeyChord, 4> chords{};
};

// The table, grouped as the help shows it.
[[nodiscard]] std::span<const KeyBinding> key_bindings() noexcept;
// The binding of `action` (every action has exactly one).
[[nodiscard]] const KeyBinding& key_binding(KeyAction action) noexcept;
// The help's heading of `group` (UTF-8).
[[nodiscard]] std::string_view key_group_title(KeyGroup group, Language language) noexcept;

// ---- Own bindings (issue #212, Modern only) ----------------------------------------------------------------------
// The player may give some actions another key (the keybindings window under Optionen). Only the overrides are stored
// (openA4.json "keys": action id -> chord text, e.g. "help": "f2", "fullscreen": "ctrl+f11"); the table above stays the
// default. key_matches, key_char and the help read the effective chords, so a handler that asks the table follows the
// player's choice. The Classic run never has overrides (the app clears them), it keeps the original's keys.
using KeyOverrideMap = std::map<std::string, std::string>;

// The stable text id of an action ("help", "tool_variant", ...), as stored in the settings; and back.
[[nodiscard]] std::string_view key_action_id(KeyAction action) noexcept;
[[nodiscard]] std::optional<KeyAction> key_action_from_id(std::string_view id) noexcept;
// True when `action` can be rebound: its handler asks the table (the others read the original's keys or the mouse and
// are only listed).
[[nodiscard]] bool key_rebindable(KeyAction action) noexcept;
// A rebindable action that handles a character only (the poll's character codes): one plain, unshifted key.
[[nodiscard]] bool key_char_only(KeyAction action) noexcept;

// A chord as text ("ctrl+shift+f5", "r", "pageup"), and back (nullopt = not a chord text).
[[nodiscard]] std::string chord_to_text(const KeyChord& chord);
[[nodiscard]] std::optional<KeyChord> chord_from_text(std::string_view text);
// The chord of a key press; nullopt for a key with no chord (Key::other).
[[nodiscard]] std::optional<KeyChord> chord_from_input(const ui::KeyInput& input) noexcept;
// As the help shows a key: UTF-8, upper case ("STRG + F5" / "CTRL + F5").
[[nodiscard]] std::string chord_label(const KeyChord& chord, Language language);

// Makes `overrides` the active set (the previous one is dropped); unknown, non-rebindable or malformed entries are
// ignored with a warning. An empty map = the table's defaults.
void set_key_overrides(const KeyOverrideMap& overrides);
// The chords `action` reacts to now: its override, else the table's.
[[nodiscard]] std::array<KeyChord, 4> effective_chords(KeyAction action) noexcept;
[[nodiscard]] bool key_overridden(KeyAction action) noexcept;
// The keys of `action` as the help shows them: the override's label, else the table's text.
[[nodiscard]] std::string key_label(KeyAction action, Language language);

enum class RebindResult : std::uint8_t {
    ok,
    not_rebindable,  // the action reads the original's keys or the mouse
    bad_key,         // no chord, Esc (cancels), or a key this action cannot take (character-only actions)
    conflict,        // another action of the same context has the key (`other`)
};
struct RebindOutcome {
    RebindResult result = RebindResult::ok;
    KeyAction other = KeyAction::help;  // conflict: the action that has the key
};
// The action of another binding that has `chord` in a context `action` shares (the "anywhere" context shares all).
[[nodiscard]] std::optional<KeyAction> key_conflict(KeyAction action, const KeyChord& chord) noexcept;
// Gives `action` the key pressed in `input`: checks, then stores it in `overrides` (dropping the entry when it is the
// table's own key again) and makes `overrides` the active set. Nothing changes on a refusal.
RebindOutcome rebind_key(KeyOverrideMap& overrides, KeyAction action, const ui::KeyInput& input);
// Back to the table's key for one action / for all (active set updated).
void reset_key(KeyOverrideMap& overrides, KeyAction action);
void reset_all_keys(KeyOverrideMap& overrides);

// True when `input` is the key of `chord` with exactly its modifiers (key, characters, arrows; a held or pointer
// chord never matches a key).
[[nodiscard]] bool chord_matches(const KeyChord& chord, const ui::KeyInput& input) noexcept;
// True when `input` is one of the keys of `action`.
[[nodiscard]] bool key_matches(KeyAction action, const ui::KeyInput& input) noexcept;
// The (first) character of `action`'s first character chord; 0 when it has none. For handlers that see the poll's
// character codes (e.g. 'r' of a tool's variant key).
[[nodiscard]] char key_char(KeyAction action) noexcept;
// True when the poll's character code `code` (Shift gives the upper case) is a key of the character action `action`:
// the rule pages, the tools' level keys and the like ask this instead of comparing with a letter (#244).
[[nodiscard]] bool key_code_matches(KeyAction action, std::uint16_t code) noexcept;

}  // namespace oa4::app
