#pragma once
// The window registry (docs/roadmap/game-ui.md, G0b): one entry per window, panel and tool of docs/spec/ui.md 8.1,
// keyed by a symbolic name, the event that opens it and its first A4.FMT window id. Each entry points to a factory
// in the window's own source file (src/app/src/windows/<name>.cpp, src/app/src/tools/<name>.cpp); until a package
// implements it, the factory returns a stub that shows "not implemented yet" in a message box, or hands over to the
// remake's own window where one exists (LegacyWindow).
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "oa4/app/windows/game_window.hpp"
#include "oa4/sim/commands/command.hpp"

namespace oa4::app {

// Where the opening event comes from.
enum class Trigger : std::uint8_t {
    bottom_bar,   // map screen 0x89..0x8E (ui.md 11-15)
    left_panel,   // 0x80, 0x82, 0x83 (ui.md 9)
    tool,         // 0x100 + k from the sub-menu grids (ui.md 16)
    system_menu,  // System menu items 0xA3..0xA7 (ui.md 5, 17)
    map_click,    // a left click on the map view without a tool (0xA0; ui.md 16.6)
    child,        // opened by another window or by the game (no event of its own)
};

struct WindowEntry;
using WindowFactory = std::unique_ptr<GameWindow> (*)(const WindowEntry& entry);

struct WindowEntry {
    std::string_view name{};  // symbolic name, unique ("sales_bar", "tool_track")
    Trigger trigger = Trigger::child;
    std::uint16_t event = 0;     // opening event of the trigger (0: none)
    std::int32_t fmt_id = -1;    // first A4.FMT window (-1: none, e.g. the sub-menus are pictures)
    std::string_view title{};    // UTF-8 caption of the original (German CD) for logs and the stub message
    std::string_view package{};  // roadmap package that implements it
    // Command the original's opening runs (ui.md 8.4), issued before the window opens so journals stay identical.
    std::optional<sim::cmd::Command> open_command{};
    WindowFactory make = nullptr;
};

// All entries, in the order of ui.md 8.1.
[[nodiscard]] std::span<const WindowEntry> window_registry();
[[nodiscard]] const WindowEntry* find_window(std::string_view name) noexcept;
[[nodiscard]] const WindowEntry* find_window(Trigger trigger, std::uint16_t event) noexcept;
// The entry whose window is A4.FMT window `fmt_id` (first window of the entry).
[[nodiscard]] const WindowEntry* find_window_by_fmt(std::int32_t fmt_id) noexcept;

// Stubs for the factories (windows/stubs.cpp).
// A message box "<title>: not implemented yet", then closed.
[[nodiscard]] std::unique_ptr<GameWindow> make_stub_window(const WindowEntry& entry);
// Hands over to the remake's own window and closes.
[[nodiscard]] std::unique_ptr<GameWindow> make_legacy_window(const WindowEntry& entry, LegacyWindow legacy);
// Does nothing and closes (map clicks without a station window yet: no message on every click).
[[nodiscard]] std::unique_ptr<GameWindow> make_silent_window(const WindowEntry& entry);

}  // namespace oa4::app
