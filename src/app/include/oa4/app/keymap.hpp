#pragma once
// Every key and mouse binding of the game in one table (issue #211): the in-game help (F1 / H, Modern only,
// help_window.hpp) lists it, the input code takes its keys from it where a handler asks for one action
// (key_matches, key_char), and tests/app/keymap_test.cpp checks that the handlers and the table agree, so the help
// cannot drift from the real keys. A new binding gets its row here first.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "oa4/app/texts.hpp"
#include "oa4/ui/input.hpp"

namespace oa4::app {

// The help's sections, in this order.
enum class KeyGroup : std::uint8_t { map, tools, windows, speed, extras };
inline constexpr std::size_t kKeyGroupCount = 5;

// Where a binding acts. Two bindings may share a key only in different contexts (e.g. N in the rule pages and in a
// question), never with `anywhere`.
enum class KeyContext : std::uint8_t {
    anywhere,       // every screen (the window's own keys, the help)
    map_screen,     // the map screen with nothing modal open
    tools,          // a map tool is open
    super_project,  // the super-project dialog
    windows,        // menus, windows and message boxes
    lists,          // a window with a scrolling list
    rule_pages,     // Patches and Spielregeln
    mods,           // the Mods window and the mods' dialogs
    options,        // Optionen
    question,       // a yes / no question
    text_entry,     // a name being typed
    fast_forward,   // SCHNELLGANG runs
    speed_row,      // the System menu's Spieltakt row
    speed_window,   // the Spieltakt window
    video,          // the CD's videos
    form,           // the identification form before the title
    help,           // this help (help_window.hpp)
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
    level_keys,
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
    entry_step,
    rule_pin,
    page_scroll,
    volume_effects,
    mod_toggle,
    mod_move,
    mod_buttons,
    mod_back,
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
};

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

// True when `input` is the key of `chord` with exactly its modifiers (key, characters, arrows; a held or pointer
// chord never matches a key).
[[nodiscard]] bool chord_matches(const KeyChord& chord, const ui::KeyInput& input) noexcept;
// True when `input` is one of the keys of `action`.
[[nodiscard]] bool key_matches(KeyAction action, const ui::KeyInput& input) noexcept;
// The (first) character of `action`'s first character chord; 0 when it has none. For handlers that see the poll's
// character codes (e.g. 'r' of a tool's variant key).
[[nodiscard]] char key_char(KeyAction action) noexcept;

}  // namespace oa4::app
