#pragma once
// Hit boxes and the hit test of the original's event poll (docs/spec/ui.md 2.4 and 4.2).
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "oa4/render/geometry.hpp"

namespace oa4::ui {

// Entry kinds. Kinds >= 10 are grids; negative kinds are disabled entries.
inline constexpr std::int32_t kHitEnd = 0;
inline constexpr std::int32_t kHitAbsolute = 1;  // box in absolute coordinates
inline constexpr std::int32_t kHitOffset = 2;    // box plus the call's offset (window-relative boxes)
inline constexpr std::int32_t kHitOrigin = 9;    // sets an origin for all following entries of the call
inline constexpr std::int32_t kHitGridMin = 10;

// Hover flags (+0x12): bits 12-13 choose the style, bit 6 inverts the caller's report mode for the entry.
inline constexpr std::uint16_t kFlagHoverGrey = 0x2000;  // style 2: grey 0x0B -> yellow 0xB7
inline constexpr std::uint16_t kFlagReportInverted = 0x0040;

struct HitEntry {
    std::int32_t kind = kHitEnd;
    std::int32_t id = 0;  // events: boxes report this id
    // Boxes: inclusive corners. Kind 9: x1/y1 are the origin.
    std::int32_t x1 = 0;
    std::int32_t y1 = 0;
    std::int32_t x2 = 0;
    std::int32_t y2 = 0;
    std::uint16_t flags = 0;
    // Grids (kind >= 10): id = kind + 246 + row * columns + column. x0/y0 >= 1000 mean "minus 1000, call offset not
    // added".
    std::int32_t columns = 0;
    std::int32_t cell_w = 0;
    std::int32_t gap_x = 0;
    std::int32_t rows = 0;
    std::int32_t cell_h = 0;
    std::int32_t gap_y = 0;
    std::int32_t x0 = 0;
    std::int32_t y0 = 0;
};

using HitTable = std::vector<HitEntry>;

// Convenience constructors.
[[nodiscard]] HitEntry make_box(std::int32_t kind, std::int32_t id, std::int32_t x1, std::int32_t y1, std::int32_t x2,
                                std::int32_t y2, std::uint16_t flags = 0);
[[nodiscard]] HitEntry make_origin(std::int32_t x, std::int32_t y);

struct HitResult {
    std::int32_t id = 0;
    std::uint16_t flags = 0;
    render::Rect rect{};  // the box or grid cell that was hit, absolute coordinates
};

// Tables in the given order, entries in order, the first hit wins. `offset` is added to kind-2 boxes and grids;
// an origin entry (kind 9) shifts everything after it, also in later tables.
[[nodiscard]] std::optional<HitResult> hit_test(std::span<const HitTable* const> tables, render::Point cursor,
                                                render::Point offset);

}  // namespace oa4::ui
