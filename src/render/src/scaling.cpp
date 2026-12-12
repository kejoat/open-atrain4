#include "oa4/render/scaling.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "oa4/render/display_effects.hpp"

namespace oa4::render {
namespace {

// Floor division for possibly negative numerators (C++ '/' truncates towards zero); d > 0.
constexpr std::int64_t floor_div(std::int64_t n, std::int64_t d) noexcept {
    const std::int64_t q = n / d;
    return (n % d != 0 && n < 0) ? q - 1 : q;
}

constexpr std::int32_t to_i32(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(v, INT32_MIN, INT32_MAX));
}

// Centres a picture of size `inner` in `outer` (negative offsets when it is larger: centred crop).
constexpr Rect centre(Size outer, Size inner) noexcept {
    return {to_i32(floor_div(std::int64_t{outer.w} - inner.w, 2)),
            to_i32(floor_div(std::int64_t{outer.h} - inner.h, 2)), inner.w, inner.h};
}

Size valid_fixed(Size fixed) noexcept {
    return (fixed.w > 0 && fixed.h > 0) ? fixed : kClassicSize;
}

Size valid_min(Size min) noexcept {
    return {std::max(min.w, 1), std::max(min.h, 1)};
}

constexpr Size scaled(Size s, std::int32_t k) noexcept {
    return {to_i32(std::int64_t{s.w} * k), to_i32(std::int64_t{s.h} * k)};
}

// Canvas for native (ratio_w == 0) or ratio mode at factor k, before the minimum-size clamp.
Size canvas_at(Size output, std::int32_t k, std::int32_t ratio_w, std::int32_t ratio_h) noexcept {
    const std::int32_t max_w = output.w / k;
    const std::int32_t max_h = output.h / k;
    if (ratio_w <= 0 || ratio_h <= 0) {
        return {max_w, max_h};
    }
    // Full height first; if that is too wide, full width instead.
    std::int64_t w = std::int64_t{max_h} * ratio_w / ratio_h;
    std::int64_t h = max_h;
    if (w > max_w) {
        w = max_w;
        h = std::int64_t{max_w} * ratio_h / ratio_w;
    }
    return {to_i32(w), to_i32(h)};
}

Presentation native_or_ratio(Size output, const ScalingSettings& s, bool ratio) noexcept {
    const Size min = valid_min(s.min_logical);
    const std::int32_t rw = ratio ? s.ratio_w : 0;
    const std::int32_t rh = ratio ? s.ratio_h : 0;
    std::int32_t k = s.zoom > 0 ? s.zoom : auto_zoom(output.h);
    // A zoom that leaves less than the minimum canvas is reduced (the UI needs at least 640x480).
    Size canvas = canvas_at(output, k, rw, rh);
    while (k > 1 && (canvas.w < min.w || canvas.h < min.h)) {
        --k;
        canvas = canvas_at(output, k, rw, rh);
    }
    canvas = {std::max(canvas.w, min.w), std::max(canvas.h, min.h)};
    return {.logical = canvas, .dest = centre(output, scaled(canvas, k)), .scale = k, .smooth = false};
}

Presentation fixed(Size output, const ScalingSettings& s) noexcept {
    const Size canvas = valid_fixed(s.fixed_size);
    const std::int32_t fit = std::max(1, std::min(output.w / canvas.w, output.h / canvas.h));
    const std::int32_t k = s.zoom > 0 ? std::min(s.zoom, fit) : fit;
    return {.logical = canvas, .dest = centre(output, scaled(canvas, k)), .scale = k, .smooth = false};
}

Presentation fit(Size output, const ScalingSettings& s) noexcept {
    const Size canvas = valid_fixed(s.fixed_size);
    Size dest{};
    // Compare output.w / canvas.w with output.h / canvas.h without division.
    if (std::int64_t{output.w} * canvas.h <= std::int64_t{output.h} * canvas.w) {
        dest = {output.w, to_i32(std::int64_t{output.w} * canvas.h / canvas.w)};
    } else {
        dest = {to_i32(std::int64_t{output.h} * canvas.w / canvas.h), output.h};
    }
    return {.logical = canvas, .dest = centre(output, dest), .scale = 0, .smooth = true};
}

}  // namespace

std::string_view to_string(AspectMode mode) noexcept {
    switch (mode) {
        case AspectMode::native:
            return "native";
        case AspectMode::ratio:
            return "ratio";
        case AspectMode::fixed:
            return "fixed";
        case AspectMode::fit:
            return "fit";
    }
    return "?";
}

std::int32_t auto_zoom(std::int32_t output_height) noexcept {
    return std::max(1, output_height / kAutoZoomStep);
}

Presentation compute_presentation(Size output, const ScalingSettings& settings) noexcept {
    if (output.w <= 0 || output.h <= 0) {
        // Minimised window: keep a sensible canvas, draw nothing.
        const Size canvas = settings.mode == AspectMode::native || settings.mode == AspectMode::ratio
                                ? valid_min(settings.min_logical)
                                : valid_fixed(settings.fixed_size);
        return {.logical = canvas, .dest = {}, .scale = 1, .smooth = false};
    }
    switch (settings.mode) {
        case AspectMode::native:
            return native_or_ratio(output, settings, false);
        case AspectMode::ratio:
            return native_or_ratio(output, settings, settings.ratio_w > 0 && settings.ratio_h > 0);
        case AspectMode::fixed:
            return fixed(output, settings);
        case AspectMode::fit:
            return fit(output, settings);
    }
    return native_or_ratio(output, settings, false);
}

Point window_to_logical(const Presentation& p, Point window_pixel) noexcept {
    if (p.dest.empty()) {
        return {};
    }
    if (p.curvature > 0.0F) {
        // Barrel distortion: the shader shows picture point warp_forward(c) at the window position c (pixel centre).
        const Vec2 c{
            (static_cast<float>(window_pixel.x - p.dest.x) + 0.5F) / static_cast<float>(p.dest.w) * 2.0F - 1.0F,
            (static_cast<float>(window_pixel.y - p.dest.y) + 0.5F) / static_cast<float>(p.dest.h) * 2.0F - 1.0F};
        const Vec2 s = warp_forward(c, p.curvature);
        return {to_i32(static_cast<std::int64_t>(std::floor((s.x * 0.5F + 0.5F) * static_cast<float>(p.logical.w)))),
                to_i32(static_cast<std::int64_t>(std::floor((s.y * 0.5F + 0.5F) * static_cast<float>(p.logical.h))))};
    }
    // General form (also exact for fit): floor((x - dest.x) * logical.w / dest.w).
    const std::int64_t x = floor_div((std::int64_t{window_pixel.x} - p.dest.x) * p.logical.w, p.dest.w);
    const std::int64_t y = floor_div((std::int64_t{window_pixel.y} - p.dest.y) * p.logical.h, p.dest.h);
    return {to_i32(x), to_i32(y)};
}

Point drag_delta_logical(const Presentation& p, Point from_window, Point to_window) noexcept {
    const Point a = window_to_logical(p, from_window);
    const Point b = window_to_logical(p, to_window);
    return {b.x - a.x, b.y - a.y};
}

Point clamp_to_logical(const Presentation& p, Point logical) noexcept {
    return {std::clamp(logical.x, 0, std::max(p.logical.w - 1, 0)),
            std::clamp(logical.y, 0, std::max(p.logical.h - 1, 0))};
}

Point logical_to_window(const Presentation& p, Point logical) noexcept {
    if (p.logical.w <= 0 || p.logical.h <= 0) {
        return {p.dest.x, p.dest.y};
    }
    if (p.curvature > 0.0F) {
        const Vec2 s{static_cast<float>(logical.x) / static_cast<float>(p.logical.w) * 2.0F - 1.0F,
                     static_cast<float>(logical.y) / static_cast<float>(p.logical.h) * 2.0F - 1.0F};
        const Vec2 c = warp_inverse(s, p.curvature);
        return {p.dest.x + static_cast<std::int32_t>(std::lround((c.x * 0.5F + 0.5F) * static_cast<float>(p.dest.w))),
                p.dest.y + static_cast<std::int32_t>(std::lround((c.y * 0.5F + 0.5F) * static_cast<float>(p.dest.h)))};
    }
    // Smallest window pixel that maps to `logical`: ceil(logical * dest / canvas).
    const auto ceil_div = [](std::int64_t n, std::int64_t d) { return -floor_div(-n, d); };
    return {to_i32(p.dest.x + ceil_div(std::int64_t{logical.x} * p.dest.w, p.logical.w)),
            to_i32(p.dest.y + ceil_div(std::int64_t{logical.y} * p.dest.h, p.logical.h))};
}

}  // namespace oa4::render
