#pragma once
// UI scale of the editor's ImGui panels (not the map view, which has its own zoom). The setting is a percentage;
// 0 means Auto = the display's content scale (Windows "150 %" = 1.5). Pure logic, unit-tested without a window.
#include <array>
#include <optional>
#include <string_view>

namespace oa4::editor_ui {

inline constexpr int kUiScaleAuto = 0;
inline constexpr int kUiScaleMin = 75;
inline constexpr int kUiScaleMax = 250;
inline constexpr std::array<int, 7> kUiScalePresets{75, 100, 125, 150, 175, 200, 250};

// Setting made valid: Auto stays Auto, anything else is clamped to 75..250 (a damaged settings file cannot make the
// panels unreadable or huge).
[[nodiscard]] int clamp_ui_scale(int setting) noexcept;
// Percent used for a content scale: rounded to 5 %, clamped to 75..250; a bogus value (<= 0, NaN) gives 100.
[[nodiscard]] int auto_ui_scale_percent(float content_scale) noexcept;
// Automatic percent from the display height in pixels alone: height / 864 (2160 px -> 250 %, 1440 -> 167 %,
// 1080 -> 125 %), snapped to the nearest preset; 0 (unknown) gives 0 = no opinion.
[[nodiscard]] int height_ui_scale_percent(int display_height_px) noexcept;
// Automatic percent for Auto: the larger of the OS content scale and the height-based value, so a big screen at
// OS 100 % still gets readable panels and a high OS scale is never undercut. Unknown height = content scale only.
[[nodiscard]] int auto_ui_scale_percent(float content_scale, int display_height_px) noexcept;
// The percent that is applied: the setting, or the automatic one for Auto.
[[nodiscard]] int resolve_ui_scale(int setting, float content_scale, int display_height_px = 0) noexcept;
// Ctrl+Plus / Ctrl+Minus: the next preset above / below `current_percent` (unchanged at the ends).
[[nodiscard]] int step_ui_scale(int current_percent, int direction) noexcept;
// "auto", "200" or "200%" (command line); nullopt when it is not a number or Auto.
[[nodiscard]] std::optional<int> parse_ui_scale(std::string_view text) noexcept;

}  // namespace oa4::editor_ui
