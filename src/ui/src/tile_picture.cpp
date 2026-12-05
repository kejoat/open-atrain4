#include "oa4/ui/tile_picture.hpp"

#include <algorithm>
#include <vector>

#include "oa4/core/log.hpp"

namespace oa4::ui {
namespace {

constexpr std::uint16_t kGround = 0x33;     // ground tile of the cover
constexpr std::uint16_t kGroundAlt = 0x34;  // the triangular part of modes 9, 10 and 13
constexpr std::uint16_t kUnderTile = 0x0B;  // drawn below codes >= 800
constexpr std::uint16_t kBaseTile = 4;      // drawn below a building cell (2282:4072)
constexpr std::uint16_t kPier = 0x3F;       // mode 11 column
constexpr std::uint8_t kWorkFill = 0x0B;    // the work image's background
constexpr int kNoBaseMode = 12;             // draw mode without base tiles (k = 20)
constexpr int kBuildingK = 20;              // k >= 20: cells are drawn as buildings
constexpr int kBuiltinK = 60;               // k >= 60: built-in cells (2282:36e2)

struct Sprite {
    std::uint16_t id = 0;
    std::int32_t dy = 0;
};

// 2282:4072's exclusion list: first sprites that get no base tile.
bool keeps_bare(std::uint16_t id) noexcept {
    switch (id) {
        case 0x37:
        case 0x3D:
        case 0x53:
        case 0x57:
        case 0x63:
        case 0x121:
        case 0x122:
        case 0x123:
        case 0x124:
        case 0x126:
        case 0x127:
            return true;
        default:
            return false;
    }
}

// The sprite stack of one building cell (2282:3aaa): ids with their y offset from the cell position.
std::vector<Sprite> building_stack(std::uint16_t code, int mode) {
    if (mode >= 3 && mode <= 6) {
        return {{code, 0}};
    }
    if (mode == 9 || mode == 10) {  // the code is ignored: 61 + 67 (mode 9) or 55 + 141 (mode 10)
        return {{static_cast<std::uint16_t>(0x73 - 6 * mode), 0}, {static_cast<std::uint16_t>(74 * mode - 599), -16}};
    }
    if (mode == 11) {
        return {{kPier, 0}, {kPier, -16}, {code, -32}};
    }
    if (code == 0x46 || code == 0x7A) {  // the second half at the same position
        return {{code, 0}, {static_cast<std::uint16_t>(code + 1), 0}};
    }
    if (code == 0x120 || code == 0x125) {
        const int count = code == 0x120 ? 5 : 3;
        std::vector<Sprite> out;
        for (int i = 0; i < count; ++i) {
            out.push_back({static_cast<std::uint16_t>(code + i), -16 * i});
        }
        return out;
    }
    if (code >= 0x100 && code < 0x110) {  // a storey sprite three times
        return {{code, 0}, {code, -16}, {code, -32}};
    }
    if (code >= 0x110 && code <= 0x114) {
        return {{code, 0},
                {static_cast<std::uint16_t>(code + 1), -16},
                {static_cast<std::uint16_t>(code + 2), -32},
                {static_cast<std::uint16_t>(code + 3), -48}};
    }
    return {{code, 0}};
}

// Frame (height byte bits 6-7) the building drawer borrows per cell (2.10 step 3): mode 3 writes (-1 - r) << 6,
// mode 6 (c - 1) << 6, mode 5 r << 6, mode 4 -c << 6 into one map cell's height byte. Other modes leave the real
// byte; frame 0 is assumed there (no code of the German file is shifted by it, hypothesis).
int building_frame(int mode, int r, int c) noexcept {
    switch (mode) {
        case 3:
            return (-1 - r) & 3;
        case 6:
            return (c - 1) & 3;
        case 5:
            return r & 3;
        case 4:
            return (-c) & 3;
        default:
            return 0;
    }
}

}  // namespace

int tile_picture_mode(int k) noexcept {
    switch (k) {
        case 6:
            return 2;
        case 7:
            return 1;
        case 8:
            return 13;
        case 20:
            return 12;
        case 21:
        case 26:
            return 3;
        case 22:
        case 27:
            return 6;
        case 23:
        case 28:
            return 5;
        case 24:
        case 29:
            return 4;
        case 30:
            return 9;
        case 31:
            return 10;
        case 32:
            return 11;
        default:
            return 0;
    }
}

std::array<std::uint16_t, kPictureCells> builtin_picture_cells(int k,
                                                               const std::function<std::uint8_t(std::size_t)>& table) {
    std::array<std::uint16_t, kPictureCells> cells{};
    cells.fill(kEmptyCell);
    const int e = k - kBuiltinK;
    if (e < 0 || e > 14) {
        OA4_LOG_WARN("ui", "built-in tile picture {} does not exist (entries 60..74); left empty", k);
        return cells;
    }
    const auto code = [&](std::size_t i) { return static_cast<std::uint16_t>(0x100U | table(i)); };
    const auto at = static_cast<std::size_t>(9 * e);
    const std::uint16_t v = code(at);
    switch (e) {
        case 10:
        case 12:
            cells[34] = v;
            cells[33] = v;
            break;
        case 11:
            cells[34] = v;
            cells[27] = v;
            break;
        case 13:
            cells[34] = v;
            cells[27] = v;
            cells[20] = v;
            break;
        case 14: {
            const std::uint16_t second = code(at + 1);
            cells[26] = v;
            cells[33] = second;
            cells[27] = second;
            break;
        }
        default:
            cells[34] = v;
            break;
    }
    return cells;
}

render::Framebuffer8 compose_tile_picture(const TileSpriteDrawer& draw, std::int32_t p0,
                                          std::span<const std::uint16_t> cells, render::Size box) {
    const bool single = p0 < kGridPictureBase;
    const int k = single ? 0 : p0 - kGridPictureBase;
    const int mode = single ? 0 : tile_picture_mode(k);
    const bool buildings = !single && k >= kBuildingK;
    const std::int32_t cols = single ? 1 : kPictureColumns;
    const std::int32_t rows = single ? 1 : kPictureRows;
    const std::int32_t sy = mode == 1 ? 24 : 8;  // per row
    const std::int32_t sx = mode == 2 ? 24 : 8;  // per column
    const std::int32_t w = (cols + rows) * 16;
    const std::int32_t h = (rows - 1) * sy + (cols - 1) * sx + 32;
    render::Framebuffer8 work({w, h}, kWorkFill);
    const render::Rect clip{0, 0, w, h};
    const std::int32_t x_base = (cols - 1) * 16;

    if (!single) {
        // Ground cover over a range derived from the box (2282:3826), starting one row and four columns early.
        int r0 = 0;
        while (15 - 16 * r0 >= 0) {
            ++r0;
        }
        int r1 = 0;
        while (r1 * 16 < box.h - 1) {
            ++r1;
        }
        int c0 = 0;
        while (x_base - 32 * c0 + 31 >= 0) {
            ++c0;
        }
        int c1 = 0;
        while (c1 * 32 + x_base < box.w - 1) {
            ++c1;
        }
        const int ground_rows = (r1 + r0 + 2) * 2;
        const int ground_cols = (c1 + c0) * 2;
        const std::int32_t y_start = -16 * r0;
        const std::int32_t x_start = x_base - 32 * c0;
        for (int r = 0; r < ground_rows; ++r) {
            for (int c = 0; c < ground_cols; ++c) {
                std::uint16_t id = kGround;
                if ((mode == 9 || mode == 10) && c < r / 2 + 1) {
                    id = kGroundAlt;
                }
                if (mode == 13 && c < (20 - r) / 2) {  // C division, towards zero
                    id = kGroundAlt;
                }
                draw(work, id, {(r & 1) * 16 + c * 32 + x_start, r * 8 + y_start}, 0, clip);
            }
        }
    }

    for (std::int32_t r = 0; r < rows; ++r) {
        for (std::int32_t c = 0; c < cols; ++c) {
            const std::size_t index = single ? 0 : static_cast<std::size_t>(r * cols + c);
            std::uint16_t code = kEmptyCell;
            if (single) {
                code = static_cast<std::uint16_t>(p0);
            } else if (index < cells.size()) {
                code = cells[index];
            }
            if (code == kEmptyCell) {
                continue;
            }
            const render::Point at{(r - c) * 16 + x_base, sy * r + sx * c};
            if (!buildings) {
                if (code >= 800) {
                    draw(work, kUnderTile, at, 0, clip);
                    code = static_cast<std::uint16_t>(code - 550);
                } else if (code >= 700) {
                    code = static_cast<std::uint16_t>(code - 450);
                }
                draw(work, code, at, 0, clip);
                continue;
            }
            const int frame = building_frame(mode, r, c);
            const std::vector<Sprite> stack = building_stack(code, mode);
            if (stack.front().id != kEmptyCell && mode != kNoBaseMode && !keeps_bare(stack.front().id)) {
                draw(work, kBaseTile, at, frame, clip);
            }
            for (const Sprite& s : stack) {
                draw(work, s.id, {at.x, at.y + s.dy}, frame, clip);
            }
        }
    }
    return work;
}

void place_tile_picture(Canvas& canvas, const render::Framebuffer8& work, render::Rect box, std::int32_t p1,
                        std::int32_t p2) {
    if (box.empty()) {
        return;
    }
    const std::int32_t x0 = box.x + (box.w - work.width()) / 2 + tile_picture_shift(p1);
    const std::int32_t y0 = box.y + (box.h - work.height()) / 2 + tile_picture_shift(p2);
    render::Framebuffer8& fb = canvas.framebuffer();
    const std::int32_t left = std::max({box.x, x0, 0});
    const std::int32_t right = std::min({box.x + box.w, x0 + work.width(), fb.width()});
    const std::int32_t top = std::max({box.y, y0, 0});
    const std::int32_t bottom = std::min({box.y + box.h, y0 + work.height(), fb.height()});
    for (std::int32_t y = top; y < bottom; ++y) {
        const auto src = work.row(y - y0).subspan(static_cast<std::size_t>(left - x0));
        const auto dst = fb.row(y).subspan(static_cast<std::size_t>(left));
        std::copy_n(src.begin(), std::max(0, right - left), dst.begin());
    }
}

void TilePictures::draw(Canvas& canvas, const void* key, std::int32_t p0, std::int32_t p1, std::int32_t p2,
                        std::span<const std::uint16_t> cells, render::Rect box) {
    const std::int64_t size_key = (static_cast<std::int64_t>(box.w) << 32) | static_cast<std::uint32_t>(box.h);
    auto it = cache_.find({key, size_key});
    if (it == cache_.end()) {
        it = cache_.emplace(std::pair{key, size_key}, compose_tile_picture(draw_, p0, cells, {box.w, box.h})).first;
        OA4_LOG_TRACE("ui", "tile picture composed: p0={} box {}x{} work {}x{}", p0, box.w, box.h, it->second.width(),
                      it->second.height());
    }
    place_tile_picture(canvas, it->second, box, p1, p2);
}

}  // namespace oa4::ui
