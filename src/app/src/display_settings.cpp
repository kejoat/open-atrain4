#include "oa4/app/display_settings.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <string>
#include <vector>

namespace oa4::app {
namespace {

// A ratio within this many thousandths of the format's counts as that format (see fits_format).
constexpr std::int64_t kToleranceMille = 35;

constexpr std::array<render::Size, 26> kWindowSizes{{
    {640, 480},   {800, 600},   {1024, 768},  {1280, 960},  {1400, 1050}, {1600, 1200}, {1920, 1440},
    {2048, 1536}, {1280, 800},  {1440, 900},  {1680, 1050}, {1920, 1200}, {2560, 1600}, {1280, 720},
    {1366, 768},  {1600, 900},  {1920, 1080}, {2560, 1440}, {3200, 1800}, {3840, 2160}, {2560, 1080},
    {3440, 1440}, {3840, 1600}, {5120, 2160}, {3840, 1080}, {5120, 1440},
}};

}  // namespace

AspectRatio format_ratio(DisplayFormat format) noexcept {
    switch (format) {
        case DisplayFormat::r4_3:
            return {4, 3};
        case DisplayFormat::r16_9:
            return {16, 9};
        case DisplayFormat::r16_10:
            return {16, 10};
        case DisplayFormat::r21_9:
            return {21, 9};
        case DisplayFormat::r32_9:
            return {32, 9};
        case DisplayFormat::automatic:
            break;
    }
    return {};
}

std::string_view format_label(DisplayFormat format) noexcept {
    switch (format) {
        case DisplayFormat::r4_3:
            return "4:3";
        case DisplayFormat::r16_9:
            return "16:9";
        case DisplayFormat::r16_10:
            return "16:10";
        case DisplayFormat::r21_9:
            return "21:9";
        case DisplayFormat::r32_9:
            return "32:9";
        case DisplayFormat::automatic:
            break;
    }
    return "AUTO";
}

std::string_view format_key(DisplayFormat format) noexcept {
    return format == DisplayFormat::automatic ? std::string_view{"auto"} : format_label(format);
}

std::optional<DisplayFormat> parse_display_format(std::string_view key) noexcept {
    for (const DisplayFormat f : kDisplayFormats) {
        if (key == format_key(f)) {
            return f;
        }
    }
    return std::nullopt;
}

bool fits_format(render::Size size, DisplayFormat format) noexcept {
    if (size.w <= 0 || size.h <= 0) {
        return false;
    }
    const AspectRatio r = format_ratio(format);
    if (r.w <= 0) {
        return true;
    }
    // |w / h - rw / rh| <= tolerance * rw / rh, in integers: |w rh - h rw| * 1000 <= tolerance * h rw.
    const std::int64_t diff = std::int64_t{size.w} * r.h - std::int64_t{size.h} * r.w;
    return std::abs(diff) * 1000 <= kToleranceMille * std::int64_t{size.h} * r.w;
}

std::vector<render::Size> resolution_choices(std::span<const render::Size> available, DisplayFormat format) {
    std::vector<render::Size> out;
    for (const render::Size s : available) {
        if (fits_format(s, format) && std::ranges::find(out, s) == out.end()) {
            out.push_back(s);
        }
    }
    std::ranges::sort(out, [](render::Size a, render::Size b) { return a.w != b.w ? a.w > b.w : a.h > b.h; });
    return out;
}

render::Size listed_resolution(render::Size size, std::span<const render::Size> choices) noexcept {
    return std::ranges::find(choices, size) != choices.end() ? size : render::Size{};
}

std::vector<render::Size> window_sizes(render::Size usable) {
    std::vector<render::Size> out;
    for (const render::Size s : kWindowSizes) {
        if (usable.w <= 0 || usable.h <= 0 || (s.w <= usable.w && s.h <= usable.h)) {
            out.push_back(s);
        }
    }
    return out;
}

std::string resolution_label(render::Size size) {
    if (size.w <= 0 || size.h <= 0) {
        return "AUTO";
    }
    return std::format("{} X {}", size.w, size.h);
}

std::string resolution_key(render::Size size) {
    if (size.w <= 0 || size.h <= 0) {
        return "auto";
    }
    return std::format("{}x{}", size.w, size.h);
}

render::Size parse_resolution(std::string_view key) noexcept {
    const std::size_t x = key.find('x');
    if (x == std::string_view::npos) {
        return {};
    }
    std::int32_t w = 0;
    std::int32_t h = 0;
    const std::string_view ws = key.substr(0, x);
    const std::string_view hs = key.substr(x + 1);
    const auto rw = std::from_chars(ws.data(), ws.data() + ws.size(), w);
    const auto rh = std::from_chars(hs.data(), hs.data() + hs.size(), h);
    if (rw.ec != std::errc{} || rw.ptr != ws.data() + ws.size() || rh.ec != std::errc{} ||
        rh.ptr != hs.data() + hs.size() || w < render::kClassicSize.w || h < render::kClassicSize.h || w > 16384 ||
        h > 16384) {
        return {};
    }
    return {w, h};
}

render::ScalingSettings format_scaling(DisplayFormat format, std::int32_t zoom) noexcept {
    render::ScalingSettings s;
    s.zoom = zoom;
    const AspectRatio r = format_ratio(format);
    if (r.w > 0) {
        s.mode = render::AspectMode::ratio;
        s.ratio_w = r.w;
        s.ratio_h = r.h;
    }
    return s;
}

}  // namespace oa4::app
