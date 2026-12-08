#pragma once
// The System menu (docs/spec/ui.md section 5) and the remake's entries in it (owner decision 2026-12-05).
//
// The original menu is one picture, MENUSYS2.256 (144 x 192): eight item buttons 20 pixels apart from y 13 with the
// labels painted into the picture, and the SYSTEM caption below them. The remake inserts its own items after
// Optionen (0xA3) by cutting the picture apart: the rows above item 4 stay, every remake item is a copy of the
// Optionen button with its label erased and the new label written in the picture's own letters, then the rest of the
// picture follows. The letters are taken from the picture itself (MenuLetters); a label that needs a letter the
// picture does not contain is written with the ASC16S glyph (the bold 16-pixel font of the date bar); a label too
// wide for the button that way is written with ASC16S as a whole.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/formats/font.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/hit.hpp"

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
// Remake items (not in the original): inserted after Optionen in the order the caller lists them.
inline constexpr std::uint16_t bug_fixes = 0xA8;
inline constexpr std::uint16_t gameplay_tweaks = 0xA9;
inline constexpr std::uint16_t mods = 0xAA;
inline constexpr std::uint16_t map_editor = 0xAB;
// KLASSISCH: only on the title screen and only in the remake (restarts the program in Classic mode). The
// Classic title menu has none of the remake items (owner decision 2026-12-06).
inline constexpr std::uint16_t classic_restart = 0xAC;
// Lists and history of a running Modern game (#264): vehicle list, station list, history graphs.
inline constexpr std::uint16_t vehicle_list = 0xAD;
inline constexpr std::uint16_t station_list = 0xAE;
inline constexpr std::uint16_t history_graph = 0xAF;
// The list of recorded games to watch (#266, Modern, title screen; only while replays exist).
inline constexpr std::uint16_t replay_view = 0xB0;
inline constexpr std::int32_t width = 144;   // MENUSYS2.256
inline constexpr std::int32_t height = 192;  // MENUSYS2.256
inline constexpr std::int32_t first_item_y = 13;
inline constexpr std::int32_t item_pitch = 20;
inline constexpr std::int32_t original_items = 8;
// Ids of the Neues Spiel / Spiel laden windows (ui.md 5.4): 1000 the drive box, 1001..1010 the list rows.
inline constexpr std::uint16_t list_drive = 1000;
inline constexpr std::uint16_t list_first_row = 1001;
inline constexpr std::size_t list_rows = 10;
// Remake extras (ui.md 5.4): a list window with more than ten entries may grow to this many rows (19 px apart, the
// row boxes 1001.. continue), and the ids of its scroll arrows (after any row id).
inline constexpr std::size_t list_max_rows = 30;
// Fewest rows of a shortened list window (the frame's left strip with the drive box ends below the fourth row).
inline constexpr std::size_t list_min_rows = 4;
inline constexpr std::int32_t list_row_pitch = 19;
inline constexpr std::uint16_t list_up = 1100;
inline constexpr std::uint16_t list_down = 1101;
}  // namespace system_menu

// A remake item of the System menu: event id and label (game encoding, upper case).
struct MenuItem {
    std::uint16_t id = 0;
    std::string label;
    // The original item (0xA4..0xA7) this one is placed directly above; the default puts it after Optionen.
    std::uint16_t before = system_menu::info;
    friend bool operator==(const MenuItem&, const MenuItem&) = default;
};

// Bit of the original item `id` (0xA0..0xA7) in a hidden-items mask: the remake's title menu leaves out the rows that
// do nothing without a game (Spiel sichern, Spielinfo, Pause Prog.; ui.md 5.3).
[[nodiscard]] constexpr std::uint8_t menu_item_bit(std::uint16_t id) noexcept {
    return static_cast<std::uint8_t>(1U << (id - system_menu::new_game));
}

// Item ids from top to bottom: the original items 0xA0..0xA7 without the `hidden` ones, the remake items each
// directly above the original item it names (MenuItem::before).
[[nodiscard]] std::vector<std::uint16_t> system_menu_order(std::span<const MenuItem> extras, std::uint8_t hidden = 0);
// Row of item `id` (0 = top), -1 when the menu does not have it.
[[nodiscard]] std::int32_t system_menu_slot(std::uint16_t id, std::span<const MenuItem> extras,
                                            std::uint8_t hidden = 0);
// Height of the menu picture with `extras` remake items and `hidden` original items (192 + 20 per item added).
[[nodiscard]] std::int32_t system_menu_height(std::size_t extras, std::uint8_t hidden = 0) noexcept;

// Hit table of the System menu (window relative, offset = menu position). Without a game only the items 0xA0, 0xA1,
// 0xA3, 0xA5, 0xA7 and the remake items exist; with a game the SYSTEM caption box (0x88) and 0xA2, 0xA4, 0xA6 too.
// Item height is not in the spec: 18 rows, taken from the grey area of MENUSYS2.256 (rows 13..30, 20 apart).
[[nodiscard]] HitTable system_menu_table(bool has_game, std::span<const MenuItem> extras = {}, std::uint8_t hidden = 0);
// Position of the sub-window of the item in row `slot` (ui.md 5.3, with slot = id - 0xA0 in the original menu):
// x = ((menu x - 1) div 16) * 16, y = ((slot * 20 + 0xA0 * 20 + menu y - 3156) div 16) * 16.
[[nodiscard]] render::Point system_menu_slot_position(std::int32_t slot, std::int32_t menu_x = system_menu::x,
                                                      std::int32_t menu_y = system_menu::y);
// The same for an item of the original menu (0xA0..0xA7 in their original rows).
[[nodiscard]] render::Point system_menu_subwindow_position(std::uint16_t id, std::int32_t menu_x = system_menu::x,
                                                           std::int32_t menu_y = system_menu::y);

// The letters painted into the item buttons of the menu picture, cut out by column: each label of `labels` (the
// picture's own texts, top to bottom) is split into runs of columns with text pixels; a label whose run count differs
// from its letter count is skipped (logged at DEBUG), so a picture with other texts yields fewer or no letters.
class MenuLetters {
public:
    MenuLetters() = default;
    MenuLetters(const formats::IndexedImage& picture, std::span<const std::string_view> labels);

    // Letters the picture does not have are written with this font (ASC16S), 8 pixels wide; null = not at all.
    void set_fallback(const formats::BitmapFont* font) noexcept;
    // True when every letter of `label` can be written (picture letter or fallback), at least one picture letter is
    // known and the label fits a button (at most 124 pixels wide).
    [[nodiscard]] bool can_write(std::string_view label) const;
    // Width in pixels of `label` written with these letters (unknown letters count 0).
    [[nodiscard]] std::int32_t width(std::string_view label) const;
    // Writes `label` with its first column at `x` and the letter tops at `top` (letters only, transparent).
    void write(Canvas& canvas, std::string_view label, std::int32_t x, std::int32_t top) const;
    [[nodiscard]] std::size_t letter_count() const noexcept;
    [[nodiscard]] std::uint8_t text_index() const noexcept { return text_index_; }

private:
    [[nodiscard]] std::int32_t letter_width(char c) const noexcept;
    // Columns between letters and for a space: the picture's, or one less when the label is too wide that way.
    [[nodiscard]] std::pair<std::int32_t, std::int32_t> spacing(std::string_view label) const;
    [[nodiscard]] std::int32_t width_with(std::string_view label, std::int32_t gap, std::int32_t space_cols) const;
    struct Letter {
        std::int32_t width = 0;
        std::vector<std::int16_t> ink;  // rows x width: palette index, -1 = no letter pixel
    };
    std::vector<Letter> letters_ = std::vector<Letter>(256);
    std::int32_t rows_ = 0;
    std::int32_t gap_ = 1;    // empty columns between two letters
    std::int32_t space_ = 6;  // empty columns that stand for a space
    std::uint8_t text_index_ = 0xBB;
    const formats::BitmapFont* fallback_ = nullptr;
};

// The German CD's labels of MENUSYS2.256, top to bottom.
[[nodiscard]] std::span<const std::string_view> german_menu_labels() noexcept;

// The menu picture with the remake items inserted (see the file comment) and the `hidden` original rows cut out.
// `picture` must be at least 144 x 192; otherwise or without extras it is returned unchanged. `fallback` (ASC16S)
// writes labels the letters cannot; null = such labels stay empty.
[[nodiscard]] formats::IndexedImage compose_system_menu(const formats::IndexedImage& picture,
                                                        std::span<const MenuItem> extras, const MenuLetters& letters,
                                                        const formats::BitmapFont* fallback, std::uint8_t hidden = 0);

}  // namespace oa4::ui
