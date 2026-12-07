#pragma once
// The game pointer over the bars of a widescreen title (#150): the canvas cursor cannot leave its 640x480 canvas, so
// while the pointer (or its 16x16 image) reaches beyond it, the window draws the pointer itself on top of the
// presented canvas, at the raw window position and in the canvas's pixel size. Hit areas do not change: the input
// router keeps its clamped position. Pure functions, no SDL; Window::set_pointer_overlay shows the result.
#include <cstdint>
#include <span>

#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::render {

inline constexpr std::int32_t kPointerSize = 16;    // image side (ui::CursorImage::kSize)
inline constexpr std::int32_t kPointerHotspot = 1;  // the image is drawn at pointer - 1

// True when the pointer image at the canvas point `raw` (unclamped) is not wholly inside the canvas.
[[nodiscard]] bool pointer_leaves_canvas(const Presentation& where, Point raw) noexcept;

// Window pixel of the image's top-left corner; (0, 0) for a presentation that is not a whole-number scale.
[[nodiscard]] Point pointer_window_pos(const Presentation& where, Point raw) noexcept;

// The pointer image through `palette`, every canvas pixel `scale` x `scale` window pixels; mask 0 = pointer pixel
// (opaque), anything else transparent. Empty (size 0) for a scale < 1 or a mask/colour plane that is not 256 bytes.
[[nodiscard]] Rgba32Image pointer_sprite(std::span<const std::uint8_t> mask, std::span<const std::uint8_t> colour,
                                         const formats::Palette& palette, std::int32_t scale);

}  // namespace oa4::render
