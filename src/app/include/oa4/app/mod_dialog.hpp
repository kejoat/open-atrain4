#pragma once
// The dialogs of the mods' ui scripts (oa4.ui.dialog, design docs/design/mod-api.md 6.4, roadmap M8.9 / M8.11) in the
// original's window style (app_window.hpp): the title in the caption bar, the text word-wrapped (scroll arrows when
// it is longer than the window), one row per number field (label, white value box, -/+ arrows) and the buttons in a
// row at the bottom. The game lays the dialog out; the script only gives texts, fields and buttons.
//
// Mouse: buttons, the arrows step a field (and select it), the wheel steps the field under the mouse or
// scrolls the text. Keyboard: B/N select a field or button, digits type a value, Backspace deletes a digit, +/- step,
// SPACE/E press the selected button; Enter clicks at the mouse (the original's rule). Esc or a right click cancels:
// the dialog closes with the button "cancel" if it has one, else with its last button (the script always gets an
// answer, so its dialog never stays open).
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "oa4/app/app_window.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/scripting/mods_ui.hpp"

namespace oa4::app {

// The open dialog: the script's description with the values the player entered so far.
struct ModDialogState {
    scripting::UiDialog dialog;
    int focus = 0;       // 0 .. fields-1: a field; fields .. fields+buttons-1: a button
    int text_first = 0;  // first visible text line
    std::string typing;  // digits typed into the focused field, not yet applied ("" = none)
    std::string chosen;  // button id once the player chose one
};

// The button Esc / right click stands for: "cancel" if the dialog has one, else the last button.
[[nodiscard]] std::string mod_dialog_cancel_button(const scripting::UiDialog& dialog);
// Size of the dialog's window (width fixed, height from text, fields and buttons).
[[nodiscard]] render::Size mod_dialog_size(const scripting::UiDialog& dialog);
// The window at `at` (canvas coordinates). Closing it (a button, Esc) leaves the answer in state->chosen (empty for
// Esc: the caller uses mod_dialog_cancel_button) and the field values in state->dialog.fields.
[[nodiscard]] ModalWindow build_mod_dialog_window(const std::shared_ptr<ModDialogState>& state, Language language,
                                                  render::Point at);

inline constexpr std::int32_t kModDialogWindowId = 2092;  // background id (the remake's windows use 2000..)
inline constexpr std::int32_t kModDialogWidth = 480;
inline constexpr std::size_t kModDialogTextLines = 12;  // visible text lines before the text scrolls

}  // namespace oa4::app
