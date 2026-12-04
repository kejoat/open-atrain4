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

}  // namespace oa4::render
