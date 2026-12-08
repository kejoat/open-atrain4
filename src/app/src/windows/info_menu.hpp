#pragma once
// The Modern INFORMATION menu (issue #314): window 5 of A4.FMT (GESAMTPLAN, LINIEN, FAHRPLAENE) with further buttons
// below it in the same style, height and spacing. When a label does not fit, the window grows and all its buttons get
// the same new width. Pure helpers of game_info.cpp, shared with its tests. Classic keeps the original window.
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "oa4/formats/texts.hpp"

namespace oa4::app::info_menu {

inline constexpr std::int32_t kOriginalWidth = 144;
inline constexpr std::int32_t kOriginalHeight = 96;
inline constexpr std::size_t kOriginalButtons = 3;
inline constexpr std::int32_t kMargin = 8;  // button text: ASC16L, 8 pixels a character, this much slack in total
inline constexpr std::int32_t kSide = 8;    // distance of the buttons from the window's left and right edge

// The window with one more button per label of `labels`, or nullopt when `original` is not window 5's shape (144 x 96
// with three buttons). Buttons keep the original's pitch; the bottom margin below the last one stays as it was.
[[nodiscard]] inline std::optional<formats::FmtWindow> build(const formats::FmtWindow& original,
                                                             const std::vector<std::string>& labels) {
    if (original.width != static_cast<std::uint32_t>(kOriginalWidth) ||
        original.height != static_cast<std::uint32_t>(kOriginalHeight)) {
        return std::nullopt;
    }
    std::vector<const formats::FmtRecord*> buttons;
    for (const formats::FmtRecord& r : original.records) {
        if (r.type == 'B' && r.numbers.size() >= 4) {
            buttons.push_back(&r);
        }
    }
    if (buttons.size() != kOriginalButtons) {
        return std::nullopt;
    }
    const std::int32_t old_w = buttons.front()->numbers[2];
    const std::int32_t pitch = buttons[1]->numbers[1] - buttons[0]->numbers[1];
    const std::int32_t height = buttons[0]->numbers[3];
    std::int32_t button_w = old_w;
    for (const std::string& label : labels) {
        button_w = std::max(button_w, 8 * static_cast<std::int32_t>(label.size()) + kMargin);
    }
    const std::int32_t grow = button_w - old_w;
    formats::FmtWindow out = original;
    out.width += static_cast<std::uint32_t>(grow);
    out.height += static_cast<std::uint32_t>(pitch * static_cast<std::int32_t>(labels.size()));
    for (formats::FmtRecord& r : out.records) {
        if ((r.type == 'B' || r.type == 'D') && r.numbers.size() >= 4 && r.numbers[2] == old_w) {
            r.numbers[2] = button_w;
        } else if (grow != 0 && r.numbers.size() >= 2 && r.type != 'B' && r.type != 'D') {
            r.numbers[0] += grow / 2;  // free text keeps its place relative to the middle
        }
    }
    const formats::FmtRecord& last = *buttons.back();
    for (std::size_t i = 0; i < labels.size(); ++i) {
        formats::FmtRecord b;
        b.type = 'B';
        b.kind = formats::fmt_kind_of('B');
        b.numbers = {last.numbers[0], last.numbers[1] + pitch * static_cast<std::int32_t>(i + 1), button_w, height};
        b.text = labels[i];
        out.records.push_back(std::move(b));
    }
    return out;
}

}  // namespace oa4::app::info_menu
