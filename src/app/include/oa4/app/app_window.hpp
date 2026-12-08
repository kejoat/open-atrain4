#pragma once
// The remake's own modal windows (bank, report, options, speed, rule pages, pause, "not implemented yet" notes), drawn
// in the style of the original's A4.FMT windows (docs/spec/ui.md 2.2/2.3: frame 0xBB with a 0x0F interior and 0x90
// corner pixels, a white title bar with an ASC08L caption, grey buttons with centred ASC16L text, white value boxes),
// with hit boxes and hover like the original's. Used where the spec does not say which A4.FMT record the original
// draws or where it puts the values (see the report of the M4 app work package).
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/ui/desktop.hpp"

namespace oa4::app {

enum class ButtonArrow : std::uint8_t { none, up, down };

struct WindowButton {
    std::int32_t id = 0;
    render::Rect rect{};                    // window relative
    std::string label{};                    // game encoding; {} keeps -Wmissing-field-initializers quiet
    ButtonArrow arrow = ButtonArrow::none;  // drawn instead of the label (the fonts have no up/down arrow)
    // An up/down arrow that scrolls a list: the mouse wheel clicks it (WindowHost::wheel). False for arrows that do
    // something else (reordering).
    bool scrolls = true;
};

enum class WindowAction : std::uint8_t { keep, redraw, close };

// A horizontal slider the mouse can click (jump) and drag. `track` is window relative: the knob's travel is its full
// width, value 0 at the left edge and `max` at the right edge, rounded to multiples of `step`.
struct WindowSlider {
    render::Rect track{};
    int max = 0;
    int step = 1;
    std::function<WindowAction(int value)> on_change;
};

// Value for a mouse x (absolute) on a slider whose track starts at `track_left` (absolute) and is `width` px wide.
[[nodiscard]] int slider_value(std::int32_t mouse_x, std::int32_t track_left, std::int32_t width, int max,
                               int step) noexcept;

struct ModalWindow {
    std::string name;  // for the log
    std::int32_t save_id = 0;
    render::Rect rect{};  // on the canvas
    std::string caption;  // game encoding
    std::vector<WindowButton> buttons;
    // Optional: the window as A4.FMT records (one window, index 0), drawn by the original's renderer instead of
    // caption and buttons; button ids are then 1000 + index of the hit-box records (ui.md 2.4).
    std::shared_ptr<const formats::A4Fmt> layout;
    // Content (values) drawn after the frame and the buttons, with the window's top-left corner.
    std::function<void(ui::Canvas&, const ui::FmtFonts&, render::Point origin)> paint;
    // Optional: the window draws itself whole (frame included, at `origin`) and returns its hit table (window-relative
    // kind-2 boxes and grids, ending with an end entry); caption, buttons, layout and paint are then not used.
    std::function<ui::HitTable(render::Point origin)> draw_all;
    // The hit id under the mouse changed (0 = none); e.g. a legend that follows the mouse.
    std::function<WindowAction(std::int32_t id)> on_hover;
    // Button handler; empty = every button closes the window.
    std::function<WindowAction(std::int32_t id)> on_click;
    // Plain characters and backspace (event codes below 1000 other than Esc); empty = ignored.
    std::function<WindowAction(std::uint16_t code)> on_key;
    // Mouse wheel (`notches` > 0 = up, mouse position window relative); empty = the default of WindowHost::wheel: the
    // wheel clicks the scroll arrows of the list under the mouse.
    std::function<WindowAction(int notches, render::Point at)> on_wheel;
    // Enter (otherwise a click at the mouse position): true = handled here, the window is redrawn; false = the click
    // goes ahead. Empty = always the click.
    std::function<bool()> on_enter;
    // Esc or a right click: true = handled here (the window stays and is redrawn); false or empty = the window closes.
    std::function<bool()> on_escape;
    std::optional<WindowSlider> slider;
    // Called every frame before the mouse poll (a scroll bar's thumb drag, #345); empty = nothing.
    std::function<WindowAction(ui::Desktop&)> on_poll;
    // Any key or click closes the window (pause).
    bool any_event_closes = false;
    std::function<void()> on_closed;
};

// Frame, title bar and caption of a window at `rect` (absolute).
void draw_window_frame(ui::Canvas& canvas, const ui::FmtFonts& fonts, render::Rect rect, std::string_view caption);
// A `C` button: grey fill, grey outline, text centred like the original's box text (ui.md 2.3).
void draw_button(ui::Canvas& canvas, const ui::FmtFonts& fonts, render::Rect rect, std::string_view label);
// A grey button with a solid black triangle (own art, procedural; the original's arrows are part of its panel bitmaps).
void draw_arrow_button(ui::Canvas& canvas, render::Rect rect, ButtonArrow arrow);
// An `E` value box: white fill, grey outline.
void draw_value_box(ui::Canvas& canvas, render::Rect rect);
// ASC16L text, black, glyph top-left at `at`.
void draw_label(ui::Canvas& canvas, const ui::FmtFonts& fonts, render::Point at, std::string_view text);
// Same, right-aligned so the last glyph ends at `right` (exclusive).
void draw_label_right(ui::Canvas& canvas, const ui::FmtFonts& fonts, std::int32_t right, std::int32_t y,
                      std::string_view text);

// Holds at most one open window; the background is saved on the desktop's stack under the window's save id.
class WindowHost {
public:
    void open(ui::Desktop& desktop, ModalWindow window);
    // Polls the input; returns false once the window is closed.
    bool update(ui::Desktop& desktop);
    // The mouse wheel turned `notches` notches (> 0 = up) with the mouse at `at` (canvas pixels). Returns false when
    // the window has no scroll arrows or handler (nothing happened).
    bool wheel(ui::Desktop& desktop, int notches, render::Point at);
    // Draws frame, buttons and content again in place (after the values changed).
    void redraw(ui::Desktop& desktop);
    void close(ui::Desktop& desktop);
    [[nodiscard]] bool is_open() const noexcept { return window_.has_value(); }
    [[nodiscard]] const ModalWindow* window() const noexcept { return window_ ? &*window_ : nullptr; }
    // For button handlers that change the caption or button labels (then return WindowAction::redraw).
    [[nodiscard]] ModalWindow* mutable_window() noexcept { return window_ ? &*window_ : nullptr; }

private:
    void draw(ui::Desktop& desktop);
    void apply(ui::Desktop& desktop, WindowAction action);
    void update_slider(ui::Desktop& desktop);

    std::optional<ModalWindow> window_;
    bool dragging_ = false;       // the slider knob is held
    std::int32_t hover_id_ = -1;  // the hit id last reported to on_hover (-1: none yet)
    ui::HitTable hits_;
};

}  // namespace oa4::app
