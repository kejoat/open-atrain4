#pragma once
// Small integer geometry types shared by render and platform (pixels, never floats: the picture is exact).
#include <cstdint>

namespace oa4::render {

struct Size {
    std::int32_t w = 0;
    std::int32_t h = 0;
    friend bool operator==(const Size&, const Size&) = default;
};

struct Point {
    std::int32_t x = 0;
    std::int32_t y = 0;
    friend bool operator==(const Point&, const Point&) = default;
};

struct Rect {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t w = 0;
    std::int32_t h = 0;
    friend bool operator==(const Rect&, const Rect&) = default;

    [[nodiscard]] constexpr bool empty() const noexcept { return w <= 0 || h <= 0; }
    [[nodiscard]] constexpr bool contains(Point p) const noexcept {
        return p.x >= x && p.y >= y && p.x - x < w && p.y - y < h;
    }
};

// The common part of two rectangles; {} when they do not overlap.
[[nodiscard]] constexpr Rect intersect(Rect a, Rect b) noexcept {
    const std::int32_t x0 = a.x > b.x ? a.x : b.x;
    const std::int32_t y0 = a.y > b.y ? a.y : b.y;
    const std::int32_t x1 = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    const std::int32_t y1 = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    return x0 < x1 && y0 < y1 ? Rect{x0, y0, x1 - x0, y1 - y0} : Rect{};
}

}  // namespace oa4::render
