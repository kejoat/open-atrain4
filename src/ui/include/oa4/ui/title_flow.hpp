#pragma once
// Title screen and System menu (docs/spec/ui.md section 5). A non-blocking state machine: the original runs modal
// loops inside its tick, here `update()` is called once per frame after the input events were fed to the router.
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "oa4/ui/desktop.hpp"
#include "oa4/ui/message.hpp"

namespace oa4::ui {

namespace system_menu {
inline constexpr std::int32_t x = 248;
inline constexpr std::int32_t y = 0;
inline constexpr std::int32_t background_id = 1014;
inline constexpr std::uint16_t new_game = 0xA0;
inline constexpr std::uint16_t load_game = 0xA1;
inline constexpr std::uint16_t save_game = 0xA2;
inline constexpr std::uint16_t options = 0xA3;
inline constexpr std::uint16_t info = 0xA4;
inline constexpr std::uint16_t speed = 0xA5;
inline constexpr std::uint16_t pause_program = 0xA6;
inline constexpr std::uint16_t quit = 0xA7;
// Remake: the extra options entry of ADR 0008, drawn as one more item below MENUSYS2.256 (not in the original).
inline constexpr std::uint16_t extras = 0xA8;
inline constexpr std::int32_t extras_background_id = 1015;
inline constexpr std::int32_t height = 192;  // MENUSYS2.256
// Ids of the Neues Spiel / Spiel laden windows (ui.md 5.4): 1000 the drive box, 1001..1010 the list rows.
inline constexpr std::uint16_t list_drive = 1000;
inline constexpr std::uint16_t list_first_row = 1001;
inline constexpr std::size_t list_rows = 10;
}  // namespace system_menu

// Hit table of the System menu (window relative, offset = menu position). Without a game only the items 0xA0, 0xA1,
// 0xA3, 0xA5 and 0xA7 exist; with a game the SYSTEM caption box (0x88) and 0xA2, 0xA4, 0xA6 too. Item height is not
// in the spec: 18 rows, taken from the grey area of MENUSYS2.256 (rows 13..30, 20 apart). `extras` adds the remake's
// Extras item (0xA8) below the picture, in the same 20-pixel rhythm (y 193..210).
[[nodiscard]] HitTable system_menu_table(bool has_game, bool extras = false);
// Position of the sub-window of item `id` (0xA0..0xA7): x = ((menu x - 1) div 16) * 16,
// y = ((id * 20 + menu y - 3156) div 16) * 16.
[[nodiscard]] render::Point system_menu_subwindow_position(std::uint16_t id, std::int32_t menu_x = system_menu::x,
                                                           std::int32_t menu_y = system_menu::y);

// The list-row hook of the Neues Spiel / Spiel laden windows (ui.md 5.4: "the entry names are drawn by the window
// hook"; how the original draws them is not in the spec). Each row box 1001..1010 of `window` (drawn at `at`) is
// refilled with the button grey and gets its text left-aligned like a `b` box (ASC16L, black, glyph at x + 1,
// y + 3). Rows beyond `rows` are left blank; a window without a row box skips that row (logged at DEBUG).
void draw_list_rows(Desktop& desktop, const DrawnWindow& window, render::Point at, std::span<const std::string> rows);

class TitleFlow {
public:
    // Called for menu items that have no window of their own here (everything except 0xA0 / 0xA1 / 0xA2 / 0xA7) and
    // for clicks in the list windows (ids 1000..1010; list_item() tells which menu item opened the list).
    std::function<void(TitleFlow&, Desktop&, std::uint16_t code)> on_item;
    // Called when the user closes the System menu in a running game (Esc, right click, Alt-S or SYSTEM).
    std::function<void()> on_menu_closed;
    // Texts of the ten list rows for the list window of a menu item (0xA0 new game, 0xA1 load, 0xA2 save); empty
    // hook = rows as in A4.FMT.
    std::function<std::vector<std::string>(std::uint16_t item)> list_rows;
    VoiceHooks voice;
    bool has_game = false;
    // Non-empty: the remake's Extras item (system_menu::extras) is shown with this label (game encoding).
    std::string extras_label;

    // Draws OVER05.256, the cursor to (420,20) and opens the System menu.
    void start(Desktop& desktop);
    // Opens the System menu over whatever is on the screen (the map screen's SYSTEM button / Alt-S).
    void open_menu(Desktop& desktop);
    void update(Desktop& desktop);
    // Shows a message box over everything; the flow returns to its previous state when it is closed.
    void show_message(Desktop& desktop, const ResolvedMessage& message);
    // Closes an open list window and the menu (backgrounds restored, on_menu_closed not called), e.g. after a game
    // was started or loaded from the list.
    void close(Desktop& desktop);
    // Redraws the rows of the open list window (after the entries changed, e.g. a game was saved).
    void refresh_list(Desktop& desktop);

    [[nodiscard]] bool quit_requested() const noexcept { return quit_; }
    [[nodiscard]] bool message_open() const noexcept { return state_ == State::message; }
    [[nodiscard]] bool menu_open() const noexcept { return menu_open_; }
    [[nodiscard]] bool list_window_open() const noexcept { return state_ == State::list_window; }
    // True while anything of the flow is on the screen (menu, list window, message).
    [[nodiscard]] bool active() const noexcept { return state_ != State::closed; }
    // Menu item that opened the current list window (0xA0, 0xA1 or 0xA2), 0 when none is open.
    [[nodiscard]] std::uint16_t list_item() const noexcept { return list_window_open() ? list_item_ : 0; }

private:
    enum class State : std::uint8_t { menu, list_window, message, release_wait, closed };
    void close_menu(Desktop& desktop);
    void close_list(Desktop& desktop);
    void open_list_window(Desktop& desktop, std::uint16_t id);
    void draw_extras_item(Desktop& desktop);

    State state_ = State::closed;
    State resume_ = State::menu;
    bool menu_open_ = false;
    bool extras_open_ = false;
    bool quit_ = false;
    HitTable menu_table_;
    DrawnWindow list_;
    std::uint32_t list_window_id_ = 0;
    std::uint16_t list_item_ = 0;
    render::Point list_pos_{};
    MessageBox message_;
};

}  // namespace oa4::ui
