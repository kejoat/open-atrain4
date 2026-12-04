#pragma once
// Title screen and System menu (docs/spec/ui.md section 5). A non-blocking state machine: the original runs modal
// loops inside its tick, here `update()` is called once per frame after the input events were fed to the router.
#include <cstdint>
#include <functional>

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
}  // namespace system_menu

// Hit table of the System menu (window relative, offset = menu position). Without a game only the items 0xA0, 0xA1,
// 0xA3, 0xA5 and 0xA7 exist; with a game the SYSTEM caption box (0x88) and 0xA2, 0xA4, 0xA6 too. Item height is not
// in the spec: 18 rows, taken from the grey area of MENUSYS2.256 (rows 13..30, 20 apart).
[[nodiscard]] HitTable system_menu_table(bool has_game);
// Position of the sub-window of item `id` (0xA0..0xA7): x = ((menu x - 1) div 16) * 16,
// y = ((id * 20 + menu y - 3156) div 16) * 16.
[[nodiscard]] render::Point system_menu_subwindow_position(std::uint16_t id, std::int32_t menu_x = system_menu::x,
                                                           std::int32_t menu_y = system_menu::y);

class TitleFlow {
public:
    // Called for menu items that have no window of their own here (everything except 0xA0 / 0xA1 / 0xA7) and for
    // clicks on the list rows (ids 1000..1010) of the Neues Spiel / Spiel laden windows.
    std::function<void(TitleFlow&, Desktop&, std::uint16_t code)> on_item;
    // Called when the user closes the System menu in a running game (Esc, right click, Alt-S or SYSTEM).
    std::function<void()> on_menu_closed;
    VoiceHooks voice;
    bool has_game = false;

    // Draws OVER05.256, the cursor to (420,20) and opens the System menu.
    void start(Desktop& desktop);
    void update(Desktop& desktop);
    // Shows a message box over everything; the flow returns to its previous state when it is closed.
    void show_message(Desktop& desktop, const ResolvedMessage& message);

    [[nodiscard]] bool quit_requested() const noexcept { return quit_; }
    [[nodiscard]] bool message_open() const noexcept { return state_ == State::message; }
    [[nodiscard]] bool menu_open() const noexcept { return menu_open_; }
    [[nodiscard]] bool list_window_open() const noexcept { return state_ == State::list_window; }

private:
    enum class State : std::uint8_t { menu, list_window, message, release_wait, closed };
    void open_menu(Desktop& desktop);
    void close_menu(Desktop& desktop);
    void open_list_window(Desktop& desktop, std::uint16_t id);

    State state_ = State::closed;
    State resume_ = State::menu;
    bool menu_open_ = false;
    bool quit_ = false;
    HitTable menu_table_;
    DrawnWindow list_;
    std::uint32_t list_window_id_ = 0;
    render::Point list_pos_{};
    MessageBox message_;
};

}  // namespace oa4::ui
