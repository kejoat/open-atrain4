#pragma once
// Message boxes (docs/spec/ui.md section 3): text wrap, speaker/portrait/voice resolution and the box itself
// (A4.FMT window 24 at (screen width - 416, 336)).
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/formats/texts.hpp"
#include "oa4/ui/desktop.hpp"

namespace oa4::ui {

inline constexpr std::size_t kMessageMaxLines = 4;
inline constexpr std::size_t kMessageColumns = 32;
// What really fits inside the box (window 24 is 112 px high, y 336..447): glyph tops at +47, +66, +85 (and +104, whose
// glyphs end below the frame). The rules of the original's texts reach 4 lines; text the remake adds must stay in 3
// (issue #85). Row width: 32 columns of the 8-px advance; the 33rd column of a punctuation-ended word is not allowed.
inline constexpr std::size_t kMessageFitLines = 3;
inline constexpr std::int32_t kMessageRowPixels = static_cast<std::int32_t>(kMessageColumns) * 8;

// Collapses runs of spaces, then wraps like the original (`wrap_text_line`): a line ends before the word that would
// pass column 32; a word ending in `, . : ; ! ? )` may end exactly in column 33; one leading space of a line is
// dropped. At most `max_lines` lines are returned (the rest is not shown). Hypothesis: the rule for words longer
// than a line (cut at 32) is not specified.
[[nodiscard]] std::vector<std::string> wrap_message(std::string_view text, std::size_t max_lines = kMessageMaxLines);

// True when a remake-added message text wraps into at most kMessageFitLines lines, none wider than kMessageRowPixels.
// Use it for every own text (speaker >= 1000) and in tests with the widest values the text can take.
[[nodiscard]] bool message_text_fits(std::string_view text);
// True when a mod's replacement of an original message (DIALH.TXT / DIALF.TXT record) wraps into at most
// kMessageMaxLines lines like the original's own texts.
[[nodiscard]] bool message_record_fits(std::string_view text);

// Game-state flags that remap portraits (DS:0x2557, 0x2559, 0x2558, 0x2556).
struct PortraitRemap {
    bool f2557 = false;  // 0x11 -> 0x1F
    bool f2559 = false;  // 0x13 -> 0x14
    bool f2558 = false;  // 0x1C -> 0x12
    bool f2556 = false;  // 0x1E -> 0x0C
};

struct MessageRequest {
    int speaker = 0;  // PNAME record; >= 1000: own text (then -1000; >= 100 more: variant 1)
    int dialog = 0;   // DIAL record, or the own text's number
    std::string own_text{};
};

struct ResolvedMessage {
    std::string title;      // PNAME text
    unsigned portrait = 0;  // after remapping
    unsigned variant = 0;
    std::string picture;     // "F<nn><v>.256"
    std::string voice_clip;  // "1<nn><dialog>.CD", empty when the portrait was remapped
    std::vector<std::string> lines;
};

// Returns nullopt when messages are off or dialog = 0xA0. Throws formats::FormatError for a record out of range.
[[nodiscard]] std::optional<ResolvedMessage> resolve_message(const MessageRequest& request,
                                                             const formats::MessageTable& dial,
                                                             const formats::MessageTable& pname, bool messages_on,
                                                             PortraitRemap remap);

struct VoiceHooks {
    std::function<void(const std::string& clip_name)> start;  // returns at once; the platform plays it
    std::function<bool()> playing;
    std::function<void()> stop;
};

class MessageBox {
public:
    static constexpr std::uint32_t kWindowId = 24;
    // Relative to Desktop::screen_area() (the whole canvas, or the area of a full-screen screen shown alone).
    static constexpr std::int32_t kY = 336;
    static constexpr std::int32_t kWidthOffset = 416;  // X = screen width - 416

    void open(Desktop& desktop, const ResolvedMessage& message, const VoiceHooks* voice = nullptr);
    void close(Desktop& desktop);
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    [[nodiscard]] render::Point origin() const noexcept { return origin_; }

    // Polls with the original's wait table (0,0..639,399); any event closes the box. While the voice clip plays
    // (verified headless 2026-12-06, ui.md 3 step 8): a right click stops it and closes the box at once (the original's
    // wait loop still sees the held button), the Esc key only stops it, left clicks and other keys are dropped.
    // With one_click (remake extra) any event stops the clip and closes the box, and a left click on the box itself
    // counts too. Returns true when the box was closed.
    bool update(Desktop& desktop);

    // Remake extra "dismiss with one click" (Optionen; off = the original). Read by the next open().
    void set_one_click(bool on) noexcept { one_click_ = on; }
    [[nodiscard]] bool one_click() const noexcept { return one_click_; }

private:
    bool open_ = false;
    bool one_click_ = false;
    render::Point origin_{};
    const VoiceHooks* voice_ = nullptr;
    HitTable wait_table_;
};

}  // namespace oa4::ui
