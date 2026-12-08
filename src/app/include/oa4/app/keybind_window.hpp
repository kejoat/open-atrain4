#pragma once
// The keybindings window (issue #212, Modern only): Optionen > TASTENBELEGUNG. Like the help (help_window.hpp) it lists
// every binding of the key table (keymap.hpp), one section per context (the map screen, the tools, the rule pages, the
// timetable ...), each row "keys, what it does". A click on a row of a rebindable action waits for the next key
// (Esc cancels); a key another action of the same context has is refused and the action named. A changed row has its
// own RESET button, ALLE ZURÜCK / RESET ALL restores every key. Rows of actions that read the original's keys or the
// mouse are listed for information. The window scrolls like the help (wheel, arrow keys, Page Up / Down, Home / End,
// the scroll column). It changes Settings::key_overrides and calls `changed` (the app stores the settings); the game
// stands still while it is open, and closing it restores the pixels under it.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/keymap.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::app {

// The columns (characters of ASC16L, 8 pixels): keys, then the description in up to three lines; the window is 624
// wide so that it fits the 640-pixel title screen with its RESET buttons.
inline constexpr std::size_t kKeybindKeyColumns = 20;
inline constexpr std::size_t kKeybindTextColumns = 40;
inline constexpr std::size_t kKeybindTextLines = 3;
// The two hint lines under the list (ASC08S) are at most this wide in pixels, left of the buttons.
inline constexpr std::int32_t kKeybindHintWidth = 384;

// The heading of a context's section (UTF-8).
[[nodiscard]] std::string_view key_context_title(KeyContext context, Language language) noexcept;

struct KeybindLine {
    // more: a description's second line; blank: the empty line before every heading but the first
    enum class Kind : std::uint8_t { heading, binding, more, blank };
    Kind kind = Kind::binding;
    std::size_t row = 0;  // index into key_bindings(); binding and more lines
    std::string text;     // game encoding: the heading, or the description (line)
};
// Every line of the window in `language` (the keys of a row are read when it is drawn: they change).
[[nodiscard]] std::vector<KeybindLine> keybind_lines(Language language);
// The two hint lines (small-text encoding): normal, or the message of the last action.
[[nodiscard]] std::vector<std::string> keybind_hint(Language language);
// What the window says under the list after an action (game text, small-text encoding via to_small_text).
enum class KeybindStatus : std::uint8_t { none, waiting, fixed_row, bad_key, bad_char_key, conflict, saved };

class KeybindWindow {
public:
    static constexpr std::int32_t kSaveId = 2212;
    static constexpr std::int32_t kWidth = 624;
    // Hit ids (window-relative boxes): rows kRowBase + index into key_bindings(), reset buttons kResetBase + index.
    static constexpr std::uint16_t kScrollUp = 1200;
    static constexpr std::uint16_t kScrollDown = 1201;
    static constexpr std::uint16_t kOk = 1202;
    static constexpr std::uint16_t kResetAll = 1203;
    static constexpr std::uint16_t kRowBase = 3000;
    static constexpr std::uint16_t kResetBase = 3100;

    // Opens centred, as tall as the lines need, at most the canvas less 32 rows. `settings` is edited in place and
    // must outlive the window; `changed` runs after every change (the app applies and stores the settings). False
    // (logged) when the background stack is full.
    bool open(ui::Desktop& desk, Language language, Settings& settings, std::function<void()> changed);
    void close(ui::Desktop& desk);
    void drop() noexcept { open_ = false; }
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    // True while the next key press is taken as the new key (the executable's own keys must not act then).
    [[nodiscard]] bool capturing() const noexcept { return open_ && capture_.has_value(); }
    void update(ui::Desktop& desk);
    void wheel(ui::Desktop& desk, int notches);

    // Starts waiting for the key of `action` (what a click on its row does). False for a row that cannot be rebound.
    bool begin_capture(ui::Desktop& desk, KeyAction action);
    [[nodiscard]] KeybindStatus status() const noexcept { return status_; }
    [[nodiscard]] render::Rect rect() const noexcept { return rect_; }
    [[nodiscard]] std::size_t top() const noexcept { return top_; }
    [[nodiscard]] std::size_t visible() const noexcept { return visible_; }
    [[nodiscard]] std::size_t line_count() const noexcept { return lines_.size(); }
    [[nodiscard]] bool scrolls() const noexcept { return lines_.size() > visible_; }
    // The window-relative box of the first line of the row of `action`, empty when it is scrolled out of sight.
    [[nodiscard]] render::Rect row_box(KeyAction action) const noexcept;

private:
    void draw(ui::Desktop& desk);
    void scroll(ui::Desktop& desk, std::ptrdiff_t lines);
    void key_pressed(ui::Desktop& desk, const ui::KeyInput& key);
    void apply(ui::Desktop& desk, KeybindStatus status, std::optional<KeyAction> shown = std::nullopt);
    [[nodiscard]] std::size_t max_top() const noexcept {
        return lines_.size() > visible_ ? lines_.size() - visible_ : 0;
    }

    bool open_ = false;
    Language language_ = Language::de;
    std::vector<KeybindLine> lines_;
    render::Rect rect_{};
    std::size_t top_ = 0;
    std::size_t visible_ = 0;
    ui::HitTable hits_;
    ui::ScrollColumn column_{};  // the scroll column as last drawn (#345)
    ui::ScrollTrackDrag drag_;   // the mouse on its track
    Settings* settings_ = nullptr;
    std::function<void()> changed_;
    std::optional<KeyAction> capture_;  // the action waiting for its key
    std::optional<KeyAction> shown_;    // the action the last message is about (conflict: the other one)
    std::optional<KeyAction> selected_;
    KeybindStatus status_ = KeybindStatus::none;
};

}  // namespace oa4::app
