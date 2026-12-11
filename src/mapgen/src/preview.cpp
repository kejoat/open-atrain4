#include "oa4/mapgen/preview.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/heightfield.hpp"

namespace oa4::mapgen {

namespace {

struct Rgb {
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
};

// Ground levels run 0..15 (3 = normal ground). Water darkens with depth, land goes from green to brown.
Rgb colour_of(const editor::CellInfo& c) {
    const int level = std::clamp(c.level, 0, 15);
    if (c.kind == editor::CellKind::water) {
        const int d = std::clamp(2 - level, 0, 2);  // 0 shallow .. 2 deep
        return {static_cast<std::uint8_t>(60 - 20 * d), static_cast<std::uint8_t>(120 - 25 * d),
                static_cast<std::uint8_t>(200 - 25 * d)};
    }
    const int h = std::clamp(level - 3, 0, 12);  // 0 lowland .. 12 mountain
    return {static_cast<std::uint8_t>(70 + 12 * h), static_cast<std::uint8_t>(140 - 4 * h),
            static_cast<std::uint8_t>(60 + 4 * h)};
}

}  // namespace

std::vector<std::uint8_t> render_preview(const editor::Document& doc) {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(kPreviewSize) * kPreviewSize * 4);
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const Rgb c = colour_of(editor::describe_cell(doc.map(), x, y));
            for (int dy = 0; dy < 2; ++dy) {
                for (int dx = 0; dx < 2; ++dx) {
                    const std::size_t at =
                        (static_cast<std::size_t>(y * 2 + dy) * kPreviewSize + static_cast<std::size_t>(x * 2 + dx)) *
                        4;
                    px[at] = c.r;
                    px[at + 1] = c.g;
                    px[at + 2] = c.b;
                    px[at + 3] = 255;
                }
            }
        }
    }
    return px;
}

void write_preview(const editor::Document& doc, const std::filesystem::path& folder) {
    const std::filesystem::path file = folder / std::string(kPreviewFile);
    try {
        formats::write_png_rgba(file, kPreviewSize, kPreviewSize, render_preview(doc));
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("mapgen", "preview: cannot write {}: {}", file.string(), e.what());
        throw MapgenError(std::format("cannot write the preview {}: {}", file.string(), e.what()));
    }
    OA4_LOG_DEBUG("mapgen", "preview written: {}", file.string());
}

}  // namespace oa4::mapgen
