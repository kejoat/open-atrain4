#pragma once
// The in-game help (issue #211, Modern only): F1, or H when no name is being typed, opens a centred window in the
// look of the remake's own windows (frame, white title bar "TASTEN" / "KEYS") with every binding of the key table
// (keymap.hpp), grouped by topic: a centred heading per group, then per binding its keys and what they do. A list
// longer than the window scrolls by line like the other list windows: wheel, arrow keys, Page Up / Down, Home / End
// and the scroll column. Esc, Delete, a right click, F1, H or OK close it. While it is open the game stands still
// (GameApp runs nothing else), and closing it restores the pixels under it.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::app {

// The columns, in characters of ASC16L (8 pixels each): keys, then two lines of description at most.
inline constexpr std::size_t kHelpKeyColumns = 20;
inline constexpr std::size_t kHelpTextColumns = 49;
inline constexpr std::size_t kHelpTextLines = 2;
// The hint under the list (ASC08S) is at most this wide in pixels, left of the OK button.
inline constexpr std::int32_t kHelpHintWidth = 504;

struct HelpLine {
    // more: a description's second line; blank: the empty line before every heading but the first
    enum class Kind : std::uint8_t { heading, binding, more, blank };
    Kind kind = Kind::binding;
    std::string keys;  // game encoding; binding lines only
    std::string text;  // game encoding: the heading, or the description (line)
};

// A binding's description (game encoding) wrapped into the description column; more than kHelpTextLines lines =
// it does not fit.
[[nodiscard]] std::vector<std::string> help_text_lines(std::string_view game_text);
// Every line of the help in `language`.
[[nodiscard]] std::vector<HelpLine> help_lines(Language language);
// The caption (game encoding) and the hint lines under the list (small-text encoding, to_small_text).
[[nodiscard]] std::string help_caption(Language language);
[[nodiscard]] std::vector<std::string> help_hint(Language language);
// Width in pixels of a small-text string in ASC08S (advance 6, space 3).
[[nodiscard]] std::int32_t small_text_width(std::string_view small_text) noexcept;

class HelpWindow {
public:
    static constexpr std::int32_t kSaveId = 2211;  // background id (the remake's windows use 2000..)
    static constexpr std::int32_t kWidth = 616;
    // Hit ids (window-relative boxes).
    static constexpr std::uint16_t kScrollUp = 1100;
    static constexpr std::uint16_t kScrollDown = 1101;
    static constexpr std::uint16_t kOk = 1102;

    // Opens centred on the canvas, as tall as the lines need, at most the canvas less 32 rows. False (logged) when
    // the background stack is full.
    bool open(ui::Desktop& desk, Language language);
    void close(ui::Desktop& desk);
    // Forgets the window without drawing (the canvas was rebuilt, its saved background is gone).
    void drop() noexcept { open_ = false; }
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    // One frame while open: the queued keys (scrolling, closing), then the mouse (scroll arrows, OK, right click).
    void update(ui::Desktop& desk);
    // `notches` > 0 = up: one line per notch.
    void wheel(ui::Desktop& desk, int notches);

    [[nodiscard]] render::Rect rect() const noexcept { return rect_; }
    [[nodiscard]] std::size_t top() const noexcept { return top_; }
    [[nodiscard]] std::size_t visible() const noexcept { return visible_; }
    [[nodiscard]] std::size_t line_count() const noexcept { return lines_.size(); }
    [[nodiscard]] bool scrolls() const noexcept { return lines_.size() > visible_; }

private:
    void draw(ui::Desktop& desk);
    void scroll(ui::Desktop& desk, std::ptrdiff_t lines);
    [[nodiscard]] std::size_t max_top() const noexcept {
        return lines_.size() > visible_ ? lines_.size() - visible_ : 0;
    }

    bool open_ = false;
    Language language_ = Language::de;
    std::vector<HelpLine> lines_;
    render::Rect rect_{};
    std::size_t top_ = 0;
    std::size_t visible_ = 0;
    ui::HitTable hits_;
    ui::ScrollColumn column_{};  // the scroll column as last drawn (#345)
    ui::ScrollTrackDrag drag_;   // the mouse on its track
};

}  // namespace oa4::app
