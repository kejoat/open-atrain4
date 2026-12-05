#include "oa4/formats/hd_image.hpp"

#include <format>
#include <limits>
#include <unordered_map>

#include "oa4/formats/error.hpp"

namespace oa4::formats {

std::uint8_t nearest_palette_index(const Palette& palette, Rgb c, bool skip_zero) noexcept {
    // Weights 2, 4, 3 approximate the eye's sensitivity well enough for picking an anchor; the anchor only steers the
    // palette effects, the daylight colour is kept exactly.
    std::uint32_t best = std::numeric_limits<std::uint32_t>::max();
    std::size_t best_index = skip_zero ? 1 : 0;
    for (std::size_t i = skip_zero ? 1 : 0; i < Palette::kColors; ++i) {
        const Rgb& p = palette.colors[i];
        const int dr = int{p.r} - int{c.r};
        const int dg = int{p.g} - int{c.g};
        const int db = int{p.b} - int{c.b};
        const auto d = static_cast<std::uint32_t>(2 * dr * dr + 4 * dg * dg + 3 * db * db);
        if (d < best) {
            best = d;
            best_index = i;
        }
    }
    return static_cast<std::uint8_t>(best_index);
}

HdImage make_hd_image(const IndexedImage& image, std::int32_t scale) {
    if (image.pixels.size() != std::size_t{image.width} * image.height) {
        throw FormatError(
            std::format("HD image: {} pixels for {} x {}", image.pixels.size(), image.width, image.height));
    }
    return {.scale = scale, .width = image.width, .height = image.height, .indices = image.pixels, .colours = {}};
}

HdImage make_hd_image(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> rgba,
                      const Palette& reference, std::int32_t scale, bool sprite) {
    const std::size_t count = std::size_t{width} * height;
    if (rgba.size() != count * 4) {
        throw FormatError(std::format("HD image: {} RGBA bytes for {} x {}", rgba.size(), width, height));
    }
    HdImage out{.scale = scale, .width = width, .height = height, .indices = {}, .colours = {}};
    out.indices.resize(count);
    out.colours.resize(count);
    std::unordered_map<std::uint32_t, std::uint8_t> anchors;  // pixel art repeats few colours
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t* p = rgba.data() + i * 4;
        if (p[3] == 0) {
            continue;  // transparent: index 0, no colour
        }
        const Rgb c{.r = p[0], .g = p[1], .b = p[2]};
        const std::uint32_t packed = pack_true_colour(c);
        auto it = anchors.find(packed);
        if (it == anchors.end()) {
            it = anchors.emplace(packed, nearest_palette_index(reference, c, sprite)).first;
        }
        out.indices[i] = it->second;
        out.colours[i] = packed;
    }
    return out;
}

}  // namespace oa4::formats
