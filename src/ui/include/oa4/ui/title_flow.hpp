#pragma once
// Title screen and System menu (docs/spec/ui.md section 5). A non-blocking state machine: the original runs modal
// loops inside its tick, here `update()` is called once per frame after the input events were fed to the router.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "oa4/ui/desktop.hpp"
#include "oa4/ui/message.hpp"
#include "oa4/ui/system_menu.hpp"

namespace oa4::ui {

// The list-row hook of the Neues Spiel / Spiel laden / Spiel sichern windows (ui.md 5.4, hooks 4917:0cf8 and
// 4917:0fe0). Each row box 1001..1010 of `window` (drawn at `at`) is refilled with the button grey and gets its text
// (ASC16L, black, glyph at x + 1, y + 3). A row with tab characters is a save-slot row of fields: the first field
// left-aligned like that, field k right-aligned so that its last glyph ends at at.x + kSaveFieldEnds[k - 1] (the
// original's number, date and time printers; "PL\t-\t-- --- -----\t--:--" is an empty slot). Rows beyond `rows`
// are left blank; a window without a row box skips that row (logged at DEBUG). `row_count` > 10: the rows of a grown
// list window (remake extra, ui.md 5.4).
inline constexpr std::array<std::int32_t, 3> kSaveFieldEnds{104, 208, 256};
// Modern slot rows (#263): "name\vdate\vvalue": the name is clipped, date and value are right-aligned in the box.
inline constexpr char kModernRowSep = '\v';
void draw_list_rows(Desktop& desktop, const DrawnWindow& window, render::Point at, std::span<const std::string> rows,
                    std::size_t row_count = system_menu::list_rows);
// The drive letter of the list window's drive box: ASC16S glyph `drive` with its colon after it in the window
// picture, as an opaque 10-row cell (black on the box grey) at window (14, 29) (4917:0fe0).
void draw_list_drive(Desktop& desktop, render::Point at, char drive);

// Remake extra (ui.md 5.4): the scroll column of a list window with more than ten entries, in the look of the
// original's list arrows (A4.FMT window 81: `C` boxes 13 x 21 with the arrow glyphs `vw` / `xy`, the dotted `P` track
// with the white thumb) in the free strip left of the rows, below the drive box. Window-relative boxes:
namespace list_scroll {
inline constexpr render::Rect up{48, 70, 13, 21};
inline constexpr render::Rect down{48, 194, 13, 21};  // bottom row 214 = the last list row's
inline constexpr render::Rect track{48, 91, 13, 103};
}  // namespace list_scroll
// A scroll column in that look anywhere in a window (window-relative boxes): the list windows above, the remake rows
// of Optionen (ui.md 17).
struct ScrollColumn {
    render::Rect up;
    render::Rect down;
    render::Rect track;
};
inline constexpr ScrollColumn kListScrollColumn{list_scroll::up, list_scroll::down, list_scroll::track};
// The column of a list window showing `rows` rows: the down arrow ends on the last row, the track fills the rest.
[[nodiscard]] constexpr ScrollColumn list_scroll_column(std::size_t rows) noexcept {
    const auto extra = static_cast<std::int32_t>(rows > system_menu::list_rows ? rows - system_menu::list_rows : 0) *
                       system_menu::list_row_pitch;
    return {list_scroll::up,
            {list_scroll::down.x, list_scroll::down.y + extra, list_scroll::down.w, list_scroll::down.h},
            {list_scroll::track.x, list_scroll::track.y, list_scroll::track.w, list_scroll::track.h + extra}};
}
// The list window `window` (A4.FMT 0 / 1 / 2) grown to `rows` row boxes (remake extra, ui.md 5.4): the height grows by
// 19 per extra row and the last `b` record is repeated 19 px further down for each; frame, fonts and look stay.
// `rows` == 10 returns the window unchanged; fewer rows (>= 1) drop the last row records and 19 px of height each.
// `extra_width` (>= 0) also makes the window and its title bar and row boxes that much wider (#372, Modern lists).
[[nodiscard]] formats::FmtWindow grown_list_window(const formats::FmtWindow& window, std::size_t rows,
                                                   std::int32_t extra_width = 0);
// Rows a list window at height `window_y` shows when it may grow down to `bottom` (exclusive) and has `entries`
// entries, at most `max_rows`: the original's ten unless the entries do not fit in ten. `shrink` (Modern load list):
// fewer than ten entries get a shorter window of max(entries, list_min_rows) rows (Classic: max_rows == 10, never).
[[nodiscard]] std::size_t list_window_rows(std::size_t entries, std::size_t max_rows, std::int32_t window_y,
                                           std::int32_t window_height, std::int32_t bottom,
                                           bool shrink = false) noexcept;
// The thumb of a scroll track `track` (any coordinate frame) for entries top..top + visible - 1 of `count`: visible /
// count of the track (at least 3 px), at the bottom when the last entry is shown.
struct ScrollThumb {
    std::int32_t y = 0;
    std::int32_t h = 0;
};
[[nodiscard]] ScrollThumb scroll_thumb(const render::Rect& track, std::size_t top, std::size_t visible,
                                       std::size_t count) noexcept;
// Remake extra (#345, ui.md 5.4): the mouse on a scroll column's track. A press on the thumb grabs it and the top entry
// follows the pointer's row while the left button stays down (also outside the track and the window); a press on the
// track beside the thumb pages one screen toward the pointer, again every few frames while held until the thumb
// reaches the pointer. The arrows are the windows' hit boxes, the wheel is theirs too. Call once per frame BEFORE the
// poll that consumes the button presses; the caller applies the returned top entry.
class ScrollTrackDrag {
public:
    static constexpr int kRepeatDelay = 20;  // frames the button is held before paging repeats
    static constexpr int kRepeatEvery = 4;   // frames between repeats
    // `origin`: where the column's window-relative boxes start on the canvas. Returns the new top entry when it
    // changes.
    [[nodiscard]] std::optional<std::size_t> follow(const InputRouter& in, render::Point origin,
                                                    const ScrollColumn& column, std::size_t top, std::size_t visible,
                                                    std::size_t count);
    [[nodiscard]] bool dragging() const noexcept { return mode_ == Mode::thumb; }
    // True while the thumb is pressed and held (#361): the thumb's frame is drawn yellow then; pass it to
    // draw_scroll_column.
    [[nodiscard]] bool thumb_held() const noexcept { return mode_ == Mode::thumb; }
    void cancel() noexcept { mode_ = Mode::none; }
    // For owners that redraw the whole window instead: true once when the pressed state changed since the last call.
    [[nodiscard]] bool take_held_change() noexcept { return std::exchange(shown_held_, thumb_held()) != thumb_held(); }
    // Call right after follow() (and after the caller applied a new top): redraws only the thumb when the pressed
    // state changed since the last refresh without the top entry changing (the window's own redraw covers that).
    void refresh(Desktop& desktop, render::Point origin, const ScrollColumn& column, std::size_t top,
                 std::size_t visible, std::size_t count);

private:
    enum class Mode : std::uint8_t { none, thumb, page };
    Mode mode_ = Mode::none;
    std::int32_t grab_ = 0;    // pointer row minus the thumb's top when grabbed
    int held_ = 0;             // frames since the page press
    bool shown_held_ = false;  // thumb state last drawn by refresh()
};

// Draws `column` for entries top..top + visible - 1 of `count` (window drawn at `at`). `held`: the thumb is pressed,
// its frame is the yellow of hovered controls (#361, Modern).
void draw_scroll_column(Desktop& desktop, render::Point at, const ScrollColumn& column, std::size_t top,
                        std::size_t visible, std::size_t count, bool held = false);
// Adds the hit boxes `up_id` / `down_id` of `column` (hover style 2, like `C` boxes) before the table's end entry.
void add_scroll_column_hits(HitTable& hits, const ScrollColumn& column, std::uint16_t up_id, std::uint16_t down_id);
// Draws the column for rows top..top + rows - 1 of `count` entries (window drawn at `at`).
void draw_list_scroll(Desktop& desktop, render::Point at, std::size_t top, std::size_t count,
                      std::size_t rows = system_menu::list_rows, bool held = false);
// Adds the hit boxes list_up / list_down (hover style 2, like `C` boxes) before the table's end entry.
void add_list_scroll_hits(HitTable& hits, std::size_t rows = system_menu::list_rows);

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
    // Texts of the list rows for the list window of a menu item (0xA0 new game, 0xA1 load, 0xA2 save); empty hook =
    // rows as in A4.FMT. More than ten rows make the list scroll (remake extra, ui.md 5.4): the window shows rows
    // list_top() .. list_top() + 9, row box 1001 + i is entry list_top() + i.
    std::function<std::vector<std::string>(std::uint16_t item)> list_rows;
    // Called after the rows of a list window were drawn (and again after every scroll), for pictures beside the text
    // (#263: the save slots' map thumbnails): the menu item, the entry shown in the first row and the screen boxes of
    // the visible rows, first row first. Empty hook = nothing extra.
    std::function<void(Desktop&, std::uint16_t item, std::size_t first, std::span<const render::Rect> rows)>
        list_decorate;
    // Called when the entry under the mouse in the open list window changes (#434: a larger preview of an own map):
    // the menu item and the entry's index, or kNoEntry when the pointer is over no entry or the list closed.
    static constexpr std::size_t kNoEntry = static_cast<std::size_t>(-1);
    std::function<void(std::size_t entry, std::uint16_t item)> list_hover;
    // The drive letter shown in the list window of a menu item ('\0' or empty hook = none drawn).
    std::function<char(std::uint16_t item)> list_drive;
    // Called when a list window opens, before its rows are drawn (the new-game list starts at its first drive).
    std::function<void(std::uint16_t item)> on_list_open;
    VoiceHooks voice;
    bool has_game = false;
    // Remake items, inserted after Optionen (system_menu.hpp); a change takes effect when the menu opens next.
    std::vector<MenuItem> extras;
    // Original items left out of the menu (menu_item_bit mask; the remake's title screen hides the rows without a
    // function there). Takes effect when the menu opens next.
    std::uint8_t hidden_items = 0;
    // The menu picture carries the German CD's labels (its letters write the remake items); false = other labels,
    // the remake items are written with ASC16S.
    bool german_picture = true;
    // Remake extras (ui.md 5.4): a list window with more than ten entries grows to show up to this many rows at once
    // (scrolling the rest) without reaching `list_bottom` (exclusive screen row); 10 = the original's window (Classic).
    std::size_t list_max_rows = system_menu::list_rows;
    std::int32_t list_bottom = 480;
    // Remake extra (#334): the open list may be shorter than ten rows when it has fewer entries (Modern Spiel laden).
    bool list_shrink = false;
    // Remake extra (#372): the open list window may be up to `list_widen` px wider than the original's 272 while it
    // stays left of `list_right` (exclusive screen column); 0 = the original's width (Classic).
    std::int32_t list_widen = 0;
    std::int32_t list_right = 0;
    // Remake extra (Optionen): the message box closes on the first click, also while its voice clip plays.
    bool message_one_click = false;
    // Left edge of the System menu: the original's x 248, or the centred System button of a wide map screen
    // (MapScreenLayout::system). Read when the menu opens.
    std::int32_t menu_x = system_menu::x;

    // Draws OVER05.256, the cursor to (420,20) and opens the System menu.
    void start(Desktop& desktop);
    // The pictures changed in place (cosmetic mods): the composed System menu is built again on its next opening.
    void pictures_changed() noexcept { composed_from_ = nullptr; }
    // Opens the System menu over whatever is on the screen (the map screen's SYSTEM button / Alt-S).
    void open_menu(Desktop& desktop);
    // As if menu item `item` (0xA0 new game, 0xA1 load, 0xA2 save) was clicked in the open menu: opens its list
    // window (an open one closes first). False when no menu takes input or the item has no box there (e.g. Spiel
    // sichern without a game). For screenshots (openA4 --press) and tests.
    bool open_list(Desktop& desktop, std::uint16_t item);
    void update(Desktop& desktop);
    // Shows a message box over everything; the flow returns to its previous state when it is closed.
    void show_message(Desktop& desktop, const ResolvedMessage& message);
    // Closes an open list window and the menu (backgrounds restored, on_menu_closed not called), e.g. after a game
    // was started or loaded from the list.
    void close(Desktop& desktop);
    // A menu item opened its own window over the menu: the menu stays drawn behind it (the original runs the
    // sub-window's loop inside the menu loop, ui.md 5.3) but polls nothing until uncover(), when the window has
    // closed and the menu takes the input again. No-op without an open menu.
    void cover() noexcept;
    void uncover() noexcept;
    // True while a sub-window covers the menu (false while a message box of the flow is open over it).
    [[nodiscard]] bool covered() const noexcept { return covered_ && state_ == State::menu; }
    // Redraws the rows and the drive letter of the open list window (after the entries changed, e.g. a game was
    // saved, or the drive box was clicked); `to_top` starts the list at its first entry again.
    void refresh_list(Desktop& desktop, bool to_top = false);
    // Scrolls the open list window by `rows` entries (> 0 = down; the mouse wheel and the arrows), kept inside the
    // list. Returns false when nothing moved (no list window, ten entries or fewer, already at the end).
    bool scroll_list(Desktop& desktop, int rows);

    [[nodiscard]] bool quit_requested() const noexcept { return quit_; }
    void request_quit() noexcept { quit_ = true; }
    [[nodiscard]] bool message_open() const noexcept { return state_ == State::message; }
    // Top-left corner of the open message box (meaningful while message_open()).
    [[nodiscard]] render::Point message_origin() const noexcept { return message_.origin(); }
    [[nodiscard]] bool menu_open() const noexcept { return menu_open_; }
    // Id of the open menu's item under canvas pixel `at` (0 when the menu is not the active layer or none is hit).
    [[nodiscard]] std::uint16_t menu_item_at(render::Point at) const;
    [[nodiscard]] bool list_window_open() const noexcept { return state_ == State::list_window; }
    // True while anything of the flow is on the screen (menu, list window, message).
    [[nodiscard]] bool active() const noexcept { return state_ != State::closed; }
    // Menu item that opened the current list window (0xA0, 0xA1 or 0xA2), 0 when none is open.
    [[nodiscard]] std::uint16_t list_item() const noexcept { return list_window_open() ? list_item_ : 0; }
    // Entry shown in the first row of the open list window (0 unless it scrolls).
    [[nodiscard]] std::size_t list_top() const noexcept { return list_top_; }
    // True while the open list window has more entries than rows and shows the scroll column.
    [[nodiscard]] bool list_scrolls() const noexcept { return list_scrolls_; }
    // How many px wider than the original's 272 the open list window is (#372).
    [[nodiscard]] std::int32_t list_extra_width() const noexcept { return list_extra_width_; }
    // Rows of the open list window: 10, or more when it grew (row boxes 1001 .. 1000 + list_visible_rows()).
    [[nodiscard]] std::size_t list_visible_rows() const noexcept { return list_visible_; }
    // Where the sub-window of menu item `id` opens (its row in the current menu; ui.md 5.3).
    [[nodiscard]] render::Point subwindow_position(std::uint16_t id) const;

private:
    enum class State : std::uint8_t { menu, list_window, message, release_wait, closed };
    void close_menu(Desktop& desktop);
    void close_list(Desktop& desktop);
    void open_list_window(Desktop& desktop, std::uint16_t id);
    // Draws the list window with `rows` rows (grown beyond ten when needed) at list_pos_.
    void draw_list_window(Desktop& desktop, std::size_t rows);
    void decorate_list(Desktop& desktop) const;
    void track_hover(Desktop& desktop);
    const formats::IndexedImage* menu_picture(Desktop& desktop);

    State state_ = State::closed;
    State resume_ = State::menu;
    bool menu_open_ = false;
    bool covered_ = false;
    bool quit_ = false;
    HitTable menu_table_;
    DrawnWindow list_;
    std::uint32_t list_window_id_ = 0;
    std::uint16_t list_item_ = 0;
    render::Point list_pos_{};
    std::vector<std::string> list_entries_;  // the hook's rows of the open list window
    std::size_t list_top_ = 0;
    std::size_t hover_entry_ = kNoEntry;  // entry last reported to list_hover
    std::size_t list_visible_ = system_menu::list_rows;
    bool list_scrolls_ = false;
    std::int32_t list_extra_width_ = 0;  // the widening of the open list window
    ScrollTrackDrag track_drag_;         // the mouse on the list's scroll track (#345)
    // The composed menu picture and what it was made of.
    formats::IndexedImage composed_;
    std::vector<MenuItem> composed_for_;
    std::uint8_t composed_hidden_ = 0;
    const formats::IndexedImage* composed_from_ = nullptr;
    std::vector<MenuItem> menu_extras_;          // the items of the open menu
    std::uint8_t menu_hidden_ = 0;               // its hidden original items
    std::int32_t open_menu_x_ = system_menu::x;  // menu_x of the open menu
    MessageBox message_;
};

}  // namespace oa4::ui
