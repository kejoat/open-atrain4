#pragma once
// The message log window (issue #262, Modern only): "NACHRICHTEN-LOG" / "MESSAGE LOG", opened from Optionen or by the
// key of KeyAction::message_log (L). It lists the messages and news items of the game (message_log.hpp), newest first:
// date, speaker or type, and the text; five filter buttons (news, advisors, bank, stock market, construction) switch
// the kinds on and off. A list longer than the window scrolls by line (wheel, arrow keys, Page Up / Down, Home / End,
// the scroll column). A click on an entry that has a place jumps the map there and closes the window. Esc, Delete, a
// right click, the key of the log or OK close it. The look and the input rules are those of the help (help_window.hpp);
// the game stands still while it is open.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/message_log.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::app {

// Columns in characters of ASC16L (8 pixels each): the date, the speaker, the text (up to kLogTextLines lines).
inline constexpr std::size_t kLogDateColumns = 9;
inline constexpr std::size_t kLogSpeakerColumns = 12;
inline constexpr std::size_t kLogTextColumns = 46;
inline constexpr std::size_t kLogTextLines = 3;

// One drawn line of the list: the first line of an entry carries its date and speaker.
struct LogLine {
    std::size_t entry = 0;  // index into MessageLog::entries()
    bool first = false;
    std::string text;  // game encoding
};

// "001-04-12" for the entry's date.
[[nodiscard]] std::string log_date_text(const LogEntry& entry);
// The lines of the entries in `order` (MessageLog::filtered), each text wrapped into kLogTextColumns.
[[nodiscard]] std::vector<LogLine> log_lines(const MessageLog& log, const std::vector<std::size_t>& order);
// The caption (game encoding), a filter button's label and the hint lines under the list (small-text encoding).
[[nodiscard]] std::string log_caption(Language language);
[[nodiscard]] std::string log_filter_label(LogKind kind, Language language);
[[nodiscard]] std::vector<std::string> log_hint(Language language);
// The entry's kind as the list shows it when the speaker is empty (game encoding).
[[nodiscard]] std::string log_kind_name(LogKind kind, Language language);

// The speaker column text (game encoding, at most kLogSpeakerColumns): the known PNAME titles (German or English game
// data) as a short label in the UI language, any other title cut with a trailing dot.
[[nodiscard]] std::string log_speaker_label(std::string_view speaker, Language language);

class LogWindow {
public:
    static constexpr std::int32_t kSaveId = 2262;  // background id (the remake's windows use 2000..)
    static constexpr std::int32_t kWidth = 616;
    // Hit ids (window-relative boxes).
    static constexpr std::uint16_t kFilterFirst = 1300;  // + LogKind
    static constexpr std::uint16_t kOk = 1305;
    static constexpr std::uint16_t kScrollUp = 1306;
    static constexpr std::uint16_t kScrollDown = 1307;
    static constexpr std::uint16_t kRowFirst = 1400;  // + visible row

    using Jump = std::function<void(const LogSite&)>;

    // Opens centred on the canvas, as tall as the canvas allows. `log` must outlive the window (the app's session).
    // False (logged) when the background stack is full.
    bool open(ui::Desktop& desk, Language language, const MessageLog& log, Jump jump);
    void close(ui::Desktop& desk);
    // Forgets the window without drawing (the canvas was rebuilt, its saved background is gone).
    void drop() noexcept { open_ = false; }
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    // One frame while open: the queued keys, then the mouse.
    void update(ui::Desktop& desk);
    // `notches` > 0 = up: one line per notch.
    void wheel(ui::Desktop& desk, int notches);

    // Filter: the kinds shown. Toggling redraws.
    void set_filter(ui::Desktop& desk, LogFilter filter);
    [[nodiscard]] LogFilter filter() const noexcept { return filter_; }
    // The entry of the list row `row` (0 = the first visible line); nullptr past the end.
    [[nodiscard]] const LogLine* line_at(std::size_t row) const noexcept;
    // Clicks list row `row` (tests and the mouse): jumps when its entry has a place. True when it jumped.
    bool pick(ui::Desktop& desk, std::size_t row);

    [[nodiscard]] render::Rect rect() const noexcept { return rect_; }
    [[nodiscard]] std::size_t top() const noexcept { return top_; }
    [[nodiscard]] std::size_t visible() const noexcept { return visible_; }
    [[nodiscard]] std::size_t line_count() const noexcept { return lines_.size(); }
    [[nodiscard]] bool scrolls() const noexcept { return lines_.size() > visible_; }

private:
    void rebuild();
    void draw(ui::Desktop& desk);
    void scroll(ui::Desktop& desk, std::ptrdiff_t lines);
    [[nodiscard]] std::size_t max_top() const noexcept {
        return lines_.size() > visible_ ? lines_.size() - visible_ : 0;
    }

    bool open_ = false;
    Language language_ = Language::de;
    const MessageLog* log_ = nullptr;
    Jump jump_;
    LogFilter filter_ = kLogAll;
    std::vector<LogLine> lines_;
    render::Rect rect_{};
    std::size_t top_ = 0;
    std::size_t visible_ = 0;
    ui::HitTable hits_;
    ui::ScrollColumn column_{};  // the scroll column as last drawn (#345)
    ui::ScrollTrackDrag drag_;   // the mouse on its track
};

}  // namespace oa4::app
