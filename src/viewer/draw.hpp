#pragma once
// Small drawing helpers for the viewer's 640x480 indexed canvas (clipped; the render module only has put/fill_rect).
#include <cstdint>
#include <optional>

#include "oa4/formats/indexed_image.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::viewer {

// Copies the image to `at`; pixels equal to `transparent` are skipped.
void blit(render::Framebuffer8& canvas, const formats::IndexedImage& image, render::Point at,
          std::optional<std::uint8_t> transparent = std::nullopt);
// 1-pixel frame inside `rect`.
void outline(render::Framebuffer8& canvas, render::Rect rect, std::uint8_t index);
// The whole canvas as a picture (for PNG export).
[[nodiscard]] formats::IndexedImage to_image(const render::Framebuffer8& canvas);

}  // namespace oa4::viewer
