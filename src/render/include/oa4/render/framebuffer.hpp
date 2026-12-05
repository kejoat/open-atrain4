#pragma once
// 8-bit indexed framebuffer (what the game draws into, like the original's VGA memory) and its conversion to RGBA
// for presentation. No SDL here; platform uploads the RGBA image (ADR 0001, plan section 1).
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/formats/palette.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::render {

// Largest accepted side length (8K monitor at zoom 1 is 7680).
inline constexpr std::int32_t kMaxFramebufferSide = 16384;

class Framebuffer8 {
public:
    Framebuffer8() = default;
    // Throws std::invalid_argument for a negative side or one above kMaxFramebufferSide.
    explicit Framebuffer8(Size size, std::uint8_t fill_index = 0);

    [[nodiscard]] Size size() const noexcept { return size_; }
    [[nodiscard]] std::int32_t width() const noexcept { return size_.w; }
    [[nodiscard]] std::int32_t height() const noexcept { return size_.h; }
    [[nodiscard]] std::span<std::uint8_t> pixels() noexcept { return pixels_; }
    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept { return pixels_; }
    // Row y (0 <= y < height); throws std::out_of_range otherwise.
    [[nodiscard]] std::span<std::uint8_t> row(std::int32_t y);
    [[nodiscard]] std::span<const std::uint8_t> row(std::int32_t y) const;

    // Same rules as the constructor; the content is reset to fill_index.
    void resize(Size size, std::uint8_t fill_index = 0);
    void fill(std::uint8_t index) noexcept;
    // Clipped drawing helpers: parts outside the framebuffer are ignored.
    void put(Point p, std::uint8_t index) noexcept;
    void fill_rect(Rect rect, std::uint8_t index) noexcept;
    // Index at p; throws std::out_of_range outside.
    [[nodiscard]] std::uint8_t at(Point p) const;

private:
    Size size_{};
    std::vector<std::uint8_t> pixels_;
};

// 32-bit RGBA image, bytes in R, G, B, A order (SDL_PIXELFORMAT_RGBA32 on every platform), rows without padding.
struct Rgba32Image {
    Size size{};
    std::vector<std::uint8_t> bytes;  // size.w * size.h * 4

    [[nodiscard]] std::size_t pitch() const noexcept { return static_cast<std::size_t>(size.w) * 4; }
};

// Converts every index through the palette; alpha is 255. dst is resized to src's size.
void to_rgba32(const Framebuffer8& src, const formats::Palette& palette, Rgba32Image& dst);

// A rectangle of the framebuffer converted with its own palette (a modal screen with its own colours, such as the
// Börse in widescreen, over the map screen in the game's palette).
struct PaletteRegion {
    Rect rect{};
    const formats::Palette* palette = nullptr;  // null: the region is skipped
};
// Like to_rgba32 with `base` everywhere except inside the regions (clipped to the framebuffer; a later region wins
// where they overlap).
void to_rgba32(const Framebuffer8& src, const formats::Palette& base, std::span<const PaletteRegion> regions,
               Rgba32Image& dst);
// `palette` with every channel scaled to `percent` (0..100, clamped; rounded down).
[[nodiscard]] formats::Palette dimmed_palette(const formats::Palette& palette, int percent) noexcept;

}  // namespace oa4::render
