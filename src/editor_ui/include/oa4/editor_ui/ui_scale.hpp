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

// Dock layout (#238): the share of the work area the side and bottom panels get. The panel sizes are defined at
// 100 % in points and grow with the panel scale, because their text does; the centre (the map) keeps at least
// 40 % of the width and 50 % of the height so it never disappears on a small window.
struct DockFractions {
    float left = 0.0F;    // Tools, of the width
    float right = 0.0F;   // Inspector and Catalogue, of the width (after the left split)
    float bottom = 0.0F;  // Validation and History, of the height (after the side splits)
};
inline constexpr float kDockLeftPoints = 330.0F;
inline constexpr float kDockRightPoints = 500.0F;
inline constexpr float kDockBottomPoints = 230.0F;
[[nodiscard]] DockFractions dock_fractions(float work_width, float work_height, int scale_percent) noexcept;

// The same split from minimum sizes in pixels (the caller measures its texts with the current font, so the panels
// are as wide as their content needs at any scale). The caps of dock_fractions() apply: when the minimums do not fit
// the map keeps 40 % of the width and 50 % of the height and the panels get what is left.
struct DockMinimum {
    float left = 0.0F;
    float right = 0.0F;
    float bottom = 0.0F;
};
[[nodiscard]] DockFractions dock_fractions_px(float work_width, float work_height, const DockMinimum& min) noexcept;
// True when the work area differs enough from the one the layout was built for to rebuild it (window resize).
[[nodiscard]] bool dock_size_changed(float old_w, float old_h, float new_w, float new_h) noexcept;

}  // namespace oa4::editor_ui
