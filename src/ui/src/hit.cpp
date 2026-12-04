#include "oa4/ui/hit.hpp"

namespace oa4::ui {

HitEntry make_box(std::int32_t kind, std::int32_t id, std::int32_t x1, std::int32_t y1, std::int32_t x2,
                  std::int32_t y2, std::uint16_t flags) {
    HitEntry e;
    e.kind = kind;
    e.id = id;
    e.x1 = x1;
    e.y1 = y1;
    e.x2 = x2;
    e.y2 = y2;
    e.flags = flags;
    return e;
}

HitEntry make_origin(std::int32_t x, std::int32_t y) {
    HitEntry e;
    e.kind = kHitOrigin;
    e.x1 = x;
    e.y1 = y;
    return e;
}

std::optional<HitResult> hit_test(std::span<const HitTable* const> tables, render::Point cursor, render::Point offset) {
    std::int32_t origin_x = 0;
    std::int32_t origin_y = 0;
    for (const HitTable* table : tables) {
        if (table == nullptr) {
            continue;
        }
        for (const HitEntry& e : *table) {
            if (e.kind == kHitEnd) {
                break;
            }
            if (e.kind < 0) {
                continue;
            }
            if (e.kind == kHitOrigin) {
                origin_x = e.x1;
                origin_y = e.y1;
                continue;
            }
            if (e.kind == kHitAbsolute || e.kind == kHitOffset) {
                const std::int32_t add_x = origin_x + (e.kind == kHitOffset ? offset.x : 0);
                const std::int32_t add_y = origin_y + (e.kind == kHitOffset ? offset.y : 0);
                const std::int32_t x1 = e.x1 + add_x;
                const std::int32_t y1 = e.y1 + add_y;
                const std::int32_t x2 = e.x2 + add_x;
                const std::int32_t y2 = e.y2 + add_y;
                if (cursor.x >= x1 && cursor.x <= x2 && cursor.y >= y1 && cursor.y <= y2) {
                    return HitResult{.id = e.id, .flags = e.flags, .rect = {x1, y1, x2 - x1 + 1, y2 - y1 + 1}};
                }
                continue;
            }
            if (e.kind < kHitGridMin || e.columns <= 0 || e.rows <= 0 || e.cell_w <= 0 || e.cell_h <= 0) {
                continue;
            }
            const std::int32_t gx0 = e.x0 >= 1000 ? e.x0 - 1000 : e.x0 + offset.x + origin_x;
            const std::int32_t gy0 = e.y0 >= 1000 ? e.y0 - 1000 : e.y0 + offset.y + origin_y;
            const std::int32_t rx = cursor.x - gx0;
            const std::int32_t ry = cursor.y - gy0;
            if (rx < 0 || ry < 0) {
                continue;
            }
            const std::int32_t pitch_x = e.cell_w + e.gap_x;
            const std::int32_t pitch_y = e.cell_h + e.gap_y;
            const std::int32_t col = rx / pitch_x;
            const std::int32_t row = ry / pitch_y;
            // A click in a gap (or beyond the last cell) misses.
            if (col >= e.columns || row >= e.rows || rx % pitch_x >= e.cell_w || ry % pitch_y >= e.cell_h) {
                continue;
            }
            return HitResult{.id = e.kind + 246 + row * e.columns + col,
                             .flags = e.flags,
                             .rect = {gx0 + col * pitch_x, gy0 + row * pitch_y, e.cell_w, e.cell_h}};
        }
    }
    return std::nullopt;
}

}  // namespace oa4::ui
