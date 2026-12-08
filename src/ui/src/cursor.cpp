#include "oa4/ui/cursor.hpp"

#include <algorithm>
#include <format>

#include "oa4/formats/error.hpp"
#include "oa4/formats/exe_layout.hpp"

namespace oa4::ui {

CursorImage read_cursor_from_exe(std::span<const std::uint8_t> exe) {
    constexpr std::size_t kBytes = 512;
    // A known build has its own offset (issue #174); anything else is read at the reference offset and checked below.
    const formats::ExeLayout* layout = formats::find_exe_layout(exe);
    const std::size_t offset = layout != nullptr ? layout->cursor_file : kCursorExeOffset;
    if (exe.size() < offset + kBytes) {
        throw formats::FormatError(std::format("cursor image: executable has {} bytes, need at least {} (offset {:#x})",
                                               exe.size(), offset + kBytes, offset));
    }
    CursorImage image;
    const auto data = exe.subspan(offset, kBytes);
    for (std::size_t i = 0; i < 256; ++i) {
        if (data[i] != 0x00 && data[i] != 0xFF) {
            throw formats::FormatError(std::format(
                "cursor image: mask byte {} at file offset {:#x} is {:#04x}, expected 0x00 or 0xFF (other build?)", i,
                offset + i, data[i]));
        }
        image.mask[i] = data[i];
        image.colour[i] = data[256 + i];
    }
    return image;
}

void SoftwareCursor::draw(render::Framebuffer8& fb) {
    const std::int32_t ox = mouse_.x - CursorImage::kHotspotOffset;
    const std::int32_t oy = mouse_.y - CursorImage::kHotspotOffset;
    for (std::int32_t row = 0; row < CursorImage::kSize; ++row) {
        for (std::int32_t col = 0; col < CursorImage::kSize; ++col) {
            const auto i = static_cast<std::size_t>(row * CursorImage::kSize + col);
            const render::Point p{ox + col, oy + row};
            const bool inside = p.x >= 0 && p.y >= 0 && p.x < fb.width() && p.y < fb.height();
            saved_[i] = inside ? fb.at(p) : std::uint8_t{0};
            if (image_.mask[i] == 0) {
                fb.put(p, image_.colour[i]);
            }
        }
    }
}

void SoftwareCursor::erase(render::Framebuffer8& fb) {
    const std::int32_t ox = mouse_.x - CursorImage::kHotspotOffset;
    const std::int32_t oy = mouse_.y - CursorImage::kHotspotOffset;
    for (std::int32_t row = 0; row < CursorImage::kSize; ++row) {
        for (std::int32_t col = 0; col < CursorImage::kSize; ++col) {
            const auto i = static_cast<std::size_t>(row * CursorImage::kSize + col);
            if (image_.mask[i] == 0) {
                fb.put({ox + col, oy + row}, saved_[i]);
            }
        }
    }
}

void SoftwareCursor::show(render::Framebuffer8& fb) {
    if (!visible_) {
        draw(fb);
        visible_ = true;
    }
}

void SoftwareCursor::hide(render::Framebuffer8& fb) {
    if (visible_) {
        erase(fb);
        visible_ = false;
    }
}

void SoftwareCursor::move(render::Framebuffer8& fb, render::Point mouse) {
    if (mouse == mouse_) {
        return;
    }
    if (visible_) {
        erase(fb);
        mouse_ = mouse;
        draw(fb);
    } else {
        mouse_ = mouse;
    }
}

}  // namespace oa4::ui
