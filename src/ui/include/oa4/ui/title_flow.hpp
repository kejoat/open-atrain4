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
#include "oa4/ui/system_menu.hpp"

namespace oa4::ui {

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
    // Beenden (0xA7): empty hook = quit at once; otherwise the hook decides (the remake's window registry, which can
    // show the original's confirmation window 13) and calls request_quit().
    std::function<void(TitleFlow&, Desktop&)> on_quit;
    // Called when the user closes the System menu in a running game (Esc, right click, Alt-S or SYSTEM).
    std::function<void()> on_menu_closed;
    // Texts of the ten list rows for the list window of a menu item (0xA0 new game, 0xA1 load, 0xA2 save); empty
    // hook = rows as in A4.FMT.
    std::function<std::vector<std::string>(std::uint16_t item)> list_rows;
    VoiceHooks voice;
    bool has_game = false;
    // Remake items, inserted after Optionen (system_menu.hpp); a change takes effect when the menu opens next.
    std::vector<MenuItem> extras;
    // The menu picture carries the German CD's labels (its letters write the remake items); false = other labels,
    // the remake items are written with ASC16S.
    bool german_picture = true;
    // Left edge of the System menu: the original's x 248, or the centred System button of a wide map screen
    // (MapScreenLayout::system). Read when the menu opens.
    std::int32_t menu_x = system_menu::x;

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
    void request_quit() noexcept { quit_ = true; }
    [[nodiscard]] bool message_open() const noexcept { return state_ == State::message; }
    // Top-left corner of the open message box (meaningful while message_open()).
    [[nodiscard]] render::Point message_origin() const noexcept { return message_.origin(); }
    [[nodiscard]] bool menu_open() const noexcept { return menu_open_; }
    [[nodiscard]] bool list_window_open() const noexcept { return state_ == State::list_window; }
    // True while anything of the flow is on the screen (menu, list window, message).
    [[nodiscard]] bool active() const noexcept { return state_ != State::closed; }
    // Menu item that opened the current list window (0xA0, 0xA1 or 0xA2), 0 when none is open.
    [[nodiscard]] std::uint16_t list_item() const noexcept { return list_window_open() ? list_item_ : 0; }
    // Where the sub-window of menu item `id` opens (its row in the current menu; ui.md 5.3).
    [[nodiscard]] render::Point subwindow_position(std::uint16_t id) const;

private:
    enum class State : std::uint8_t { menu, list_window, message, release_wait, closed };
    void close_menu(Desktop& desktop);
    void close_list(Desktop& desktop);
    void open_list_window(Desktop& desktop, std::uint16_t id);
    const formats::IndexedImage* menu_picture(Desktop& desktop);

    State state_ = State::closed;
    State resume_ = State::menu;
    bool menu_open_ = false;
    bool quit_ = false;
    HitTable menu_table_;
    DrawnWindow list_;
    std::uint32_t list_window_id_ = 0;
    std::uint16_t list_item_ = 0;
    render::Point list_pos_{};
    // The composed menu picture and what it was made of.
    formats::IndexedImage composed_;
    std::vector<MenuItem> composed_for_;
    const formats::IndexedImage* composed_from_ = nullptr;
    std::vector<MenuItem> menu_extras_;          // the items of the open menu
    std::int32_t open_menu_x_ = system_menu::x;  // menu_x of the open menu
    MessageBox message_;
};

}  // namespace oa4::ui
