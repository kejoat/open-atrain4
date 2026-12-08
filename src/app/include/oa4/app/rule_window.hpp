#pragma once
// The Patches and Spielregeln pages (issue #103, docs/spec/ui.md 17.5) in the look of the in-game Optionen window
// (window 93, ui.md 17): the rules in two columns (issue #147), per rule a white heading bar with its name (the large
// label font, every name worded to fit, #176), below it EIN / AUS splitting the column (the chosen one
// green, white text) or the white value field of a number, which stands in the cell right of its switch. Rules that
// act only while a new game is set up carry a "NEUES SPIEL" badge inside their heading bar. In a running game the rules
// that change only for a new game (#148) are greyed (#168) and take no clicks; the legend says why. Rows that do not
// fit scroll with one scroll column (shown only then, #158); below them, outside the scroll area, a legend in the small
// font, as tall as the longest description needs, shows the description of the pinned rule (a click on its heading pins
// it and fills the heading light blue, a second click releases it; #177), else of the rule under the mouse, then ALLES
// AUS / ALLES EIN / OK. The model is a RulePage; this class only lays out, draws and routes the events. The window
// draws itself (frame included).
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/rule_page.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/fmt_window.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::app {

// True for a rule whose code runs only while a new game is set up, so it never changes a game that already runs or is
// loaded (issue #103, from the code: tweak.start_capital in economy::start_new_game; every other option acts whenever
// a game runs with it, the remake extras at once).
[[nodiscard]] bool rule_acts_at_new_game_only(std::string_view id) noexcept;

// Where a rule's name stands in its heading bar (bar relative), centred in the room left of the badge, always in the
// large label font ASC08L like every other title (#176); `width` <= `room` means it fits (a test checks every name).
struct RuleHeading {
    std::int32_t x = 0;
    std::int32_t width = 0;
    std::int32_t room = 0;
};
// `caption` and `badge` in the game's small-text encoding (to_small_text); an empty badge = none.
[[nodiscard]] RuleHeading rule_heading(std::string_view caption, std::string_view badge);

class RuleWindow {
public:
    // Hit ids (window-relative boxes).
    static constexpr std::int32_t kAllOff = 1032;
    static constexpr std::int32_t kOk = 1033;
    static constexpr std::int32_t kAllOn = 1034;
    static constexpr std::int32_t kScrollUp = 1100;
    static constexpr std::int32_t kScrollDown = 1101;
    // Row r of RulePage::rows(): its heading bar 2000 + 3 r, the left button or value field + 1, the right button + 2.
    static constexpr std::int32_t kRowFirst = 2000;

    enum class Action : std::uint8_t { keep, redraw, close };

    struct RowBoxes {
        render::Rect heading{};  // window relative, at the current scroll; empty when the part is not shown
        render::Rect left{};     // EIN, or the value field
        render::Rect right{};    // AUS
    };

    // `page` must outlive the window.
    explicit RuleWindow(RulePage& page);

    // Lines of the legend: the longest description of any rule in German or English (plus the clamp note of a value
    // field) or the hints shown with nothing under the mouse, whichever is more.
    [[nodiscard]] static std::size_t legend_capacity();
    // The same for one page (#373): only the rules of `mode`, the lock reasons only on a running game's page. The
    // window's legend is exactly this tall, so the rule list above keeps the rest.
    [[nodiscard]] static std::size_t legend_capacity(RuleMode mode, bool read_only);
    [[nodiscard]] std::size_t legend_lines() const noexcept { return legend_lines_; }
    // The window's size on a canvas: as tall as the content needs (the cells of hidden number rows are kept free), at
    // most settings_page_room() (the canvas less the top bar and the bottom bar, #158), at least 340 rows;
    // 408 wide like Optionen, 428 with the scroll column (x 407) when the content does not fit.
    [[nodiscard]] render::Size size(render::Size canvas) const;
    // size() for the canvas, kept for draw() and the layout queries.
    render::Size fit(render::Size canvas);
    // Draws the whole window at `at` (its size from the last fit()) and returns its hit table.
    ui::HitTable draw(ui::Desktop& desk, const ui::FmtDrawOptions& options, render::Point at);

    // The screen palette: with it locked rules are drawn at ui::kDisabledOpacity over the interior (Modern, #209);
    // null (Classic, no palette known): the dark grey look of #168. Must outlive the draw calls.
    void set_palette(const formats::Palette* palette) noexcept { palette_ = palette; }

    Action click(std::int32_t id);
    // The hit id under the mouse (0 = none): the legend follows the rule under it.
    Action hover(std::int32_t id);
    // > 0 = up, one stop (row) per notch.
    Action wheel(int notches);
    // The mouse on the scroll column's track (thumb drag, page clicks; #345); call every frame. `origin`: the window's
    // top-left corner on the canvas.
    Action track(const ui::InputRouter& in, render::Point origin);
    // '+' / '-' scroll three rows, N / B select the next / previous rule, I pins or releases the selected one, digits
    // and backspace go to the value field being typed.
    Action key(std::uint16_t code);

    [[nodiscard]] std::int32_t offset() const noexcept { return offset_; }
    [[nodiscard]] int hovered() const noexcept { return hovered_; }
    [[nodiscard]] int pinned() const noexcept { return pinned_; }
    [[nodiscard]] int selected() const noexcept { return selected_; }
    // Pins row `row` (index into RulePage::rows(); -1 releases) and scrolls it into view.
    void pin(int row);
    // The legend's lines (game encoding, small font), as drawn.
    [[nodiscard]] std::vector<std::string> legend() const;
    // Where the parts of row `row` are (window relative, current scroll); empty rectangles for parts out of view.
    [[nodiscard]] RowBoxes row_boxes(std::size_t row) const;
    // Where a tool button (kAllOff, kAllOn, kOk) is; empty when the page has none.
    [[nodiscard]] render::Rect button_box(std::int32_t id) const;
    [[nodiscard]] bool scrolls() const noexcept { return scrolls_; }
    // The page's rows as last laid out (RulePage::rows()).
    [[nodiscard]] const std::vector<RuleRow>& rows() const noexcept { return rows_; }

private:
    struct Item {
        std::int32_t x = 0;  // window column of the item's left edge
        std::int32_t y = 0;  // content row of the item's top
        std::int32_t w = 0;
        std::int32_t h = 0;
        bool heading = false;  // a group heading (no rule)
    };

    void layout();  // items_ and content_h_ from the page's rows
    [[nodiscard]] std::int32_t max_offset() const noexcept;
    void scroll_to(std::int32_t offset);
    void scroll_stops(int stops);
    void show_row(int row);  // scrolls so that row `row` is fully visible
    [[nodiscard]] int row_of(std::int32_t id) const noexcept;
    [[nodiscard]] std::vector<std::string> describe(int row) const;
    [[nodiscard]] std::int32_t chrome() const noexcept;  // rows of the window outside the scroll area
    void draw_content(ui::Desktop& desk, const ui::FmtDrawOptions& options);

    RulePage* page_;
    std::size_t legend_lines_ = 0;  // legend_capacity() of this page
    std::vector<RuleRow> rows_;
    std::vector<Item> items_;
    std::int32_t content_h_ = 0;
    render::Size size_{};
    std::int32_t view_h_ = 0;  // rows of the scroll area
    bool scrolls_ = false;
    ui::ScrollColumn column_{};  // as last drawn
    ui::ScrollTrackDrag drag_;
    std::int32_t offset_ = 0;  // content row at the top of the scroll area
    int hovered_ = -1;
    int pinned_ = -1;
    int selected_ = -1;
    render::Framebuffer8 content_;
    const formats::Palette* palette_ = nullptr;
};

}  // namespace oa4::app
