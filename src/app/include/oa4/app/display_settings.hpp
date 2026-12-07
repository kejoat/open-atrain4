#pragma once
// The graphics settings of Optionen (issue #180, ADR 0007 "Settings"): FORMAT = the shape of the game canvas
// (AUTO = the window's own, or a fixed aspect ratio with the window's rest left to the bars), AUFLÖSUNG = the window
// size, or the display mode in fullscreen (AUTO = the window as it is, or the desktop's own mode). Pure functions, so
// the math and the list filtering are unit-tested; the platform layer applies them (main.cpp).
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/render/geometry.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::app {

enum class DisplayFormat : std::uint8_t { automatic, r4_3, r16_9, r16_10, r21_9, r32_9 };
// In the order of the FORMAT list.
inline constexpr std::array kDisplayFormats{DisplayFormat::automatic, DisplayFormat::r4_3,  DisplayFormat::r16_9,
                                            DisplayFormat::r16_10,    DisplayFormat::r21_9, DisplayFormat::r32_9};

struct AspectRatio {
    std::int32_t w = 0;  // 0 = none (AUTO)
    std::int32_t h = 0;
    friend bool operator==(const AspectRatio&, const AspectRatio&) = default;
};
[[nodiscard]] AspectRatio format_ratio(DisplayFormat format) noexcept;
// The list and button text: "AUTO", "4:3", ... (the same in both languages).
[[nodiscard]] std::string_view format_label(DisplayFormat format) noexcept;
// openA4.json "display_format": "auto", "4:3", ...; parse_display_format reads it back (nullopt for anything else).
[[nodiscard]] std::string_view format_key(DisplayFormat format) noexcept;
[[nodiscard]] std::optional<DisplayFormat> parse_display_format(std::string_view key) noexcept;

// True when `size` has the format's shape. The marketing names are rounded (21:9 is 2560x1080 = 2.37, 3440x1440 =
// 2.39, 3840x1600 = 2.4), so a ratio within 3.5 % counts; AUTO takes every size. 16:9 and 16:10 are 11 % apart, 4:3
// and 5:4 6 %, so no size matches two formats.
[[nodiscard]] bool fits_format(render::Size size, DisplayFormat format) noexcept;

// The resolutions the AUFLÖSUNG list offers (without AUTO): the sizes of `available` that fit `format`, each once,
// largest first (width, then height). Invalid sizes are left out.
[[nodiscard]] std::vector<render::Size> resolution_choices(std::span<const render::Size> available,
                                                           DisplayFormat format);
// `size` when `choices` lists it, else {} (AUTO): after the mode or the format changed.
[[nodiscard]] render::Size listed_resolution(render::Size size, std::span<const render::Size> choices) noexcept;
// Usual window sizes (4:3, 16:10, 16:9, 21:9, 32:9 from 640x480 up) that fit into `usable` pixels (the display's
// usable area); all of them when `usable` is empty (no display information).
[[nodiscard]] std::vector<render::Size> window_sizes(render::Size usable);
// "1920 X 1080"; AUTO for an empty size (the font has no small x, ASC16L upper case).
[[nodiscard]] std::string resolution_label(render::Size size);
// openA4.json "resolution": "1920x1080" or "auto"; parse_resolution reads it back ({} = auto, also for junk).
[[nodiscard]] std::string resolution_key(render::Size size);
[[nodiscard]] render::Size parse_resolution(std::string_view key) noexcept;

// What Optionen's graphics rows choose (stored in Settings).
struct DisplaySettings {
    bool fullscreen = false;
    DisplayFormat format = DisplayFormat::automatic;
    render::Size resolution{};  // {} = AUTO
    friend bool operator==(const DisplaySettings&, const DisplaySettings&) = default;
};

// The canvas scaling of the map screen for `format` at whole-number `zoom` (0 = automatic): AUTO = native (the
// window's shape), else ratio mode, the canvas as large as the window allows in that shape, centred with bars, never
// below 640x480 (render/scaling.hpp; the zoom is lowered first, then the canvas is clamped).
[[nodiscard]] render::ScalingSettings format_scaling(DisplayFormat format, std::int32_t zoom) noexcept;

// The confirmation after a graphics change ("BEHALTEN? (10)"): without an answer the change is undone.
inline constexpr std::int64_t kDisplayConfirmUs = 10'000'000;
// Whole seconds left to show for `remaining_us` (rounded up, at least 0).
[[nodiscard]] constexpr int confirm_seconds(std::int64_t remaining_us) noexcept {
    return remaining_us <= 0 ? 0 : static_cast<int>((remaining_us + 999'999) / 1'000'000);
}

}  // namespace oa4::app
