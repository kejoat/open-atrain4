#pragma once
// The on-screen text input, window 19 EDIT (docs/spec/ui.md 8.3, package G10): station, city, company, vehicle and BMP
// file names. A caller states what to edit and opens the registered window:
//
//     request_text_input({.at = {x, y}, .text = old, .max_length = 17, .on_accept = [&](const std::string& s) {...}});
//     ctx.open_window("text_input");
//
// The window is modal; OK calls `on_accept` with the new text and closes, Esc or a right click leaves the old text.
// Everything is in the game's text encoding (upper case, umlauts as the glyph letters f g h).
#include <cstddef>
#include <functional>
#include <string>

#include "oa4/render/geometry.hpp"

namespace oa4::app {

struct TextInputRequest {
    render::Point at{};           // top-left of window 19 (the original's x, y)
    std::string text{};           // the old text
    std::size_t max_length = 17;  // clamped to 20 like the original
    std::function<void(const std::string&)> on_accept{};
};

// The request the next opening of "text_input" consumes (the registry opens windows by name only).
void request_text_input(TextInputRequest request);

inline constexpr int kTextInputCells = 65;  // grid ids 0x100 .. 0x140

// Character of grid cell `cell` (0 .. 64), 0 for a cell without one; the cell of a typed character, -1 for none.
// Order: A-Z, space (0x11A), 0-9, the punctuation of 0x21..0x40, then the umlaut letters f g h (hypothesis: the
// spec only fixes the ids 0x100..0x140 and space = 0x11A).
[[nodiscard]] char text_input_char(int cell) noexcept;
[[nodiscard]] int text_input_cell(char c) noexcept;

}  // namespace oa4::app
