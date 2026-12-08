#pragma once
// Software mouse cursor (docs/spec/ui.md 4.1): an 11 x 16 arrow in a 16 x 16 image, drawn by the game itself with a
// saved background, top-left corner at (mouse x - 1, mouse y - 1).
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::ui {

struct CursorImage {
    static constexpr std::int32_t kSize = 16;
    static constexpr std::int32_t kHotspotOffset = 1;  // the image is drawn at mouse - 1
    std::array<std::uint8_t, 256> mask{};              // 0 = cursor pixel, anything else = transparent
    std::array<std::uint8_t, 256> colour{};            // palette index of each cursor pixel
};

// The cursor lives in the game executable (a 256-byte mask plane, 0 = cursor pixel, then a 256-byte colour plane;
// the first white pixel is at image (1, 1)). It is game data and is read from the user's own `_.EXE` at run time:
// `exe` is the file as stored; a known build (formats::find_exe_layout) is read at its own offset, any other file at
// kCursorExeOffset. Throws formats::FormatError if the file is too short or the mask plane holds values other than
// 0x00 / 0xFF (a different build).
[[nodiscard]] CursorImage read_cursor_from_exe(std::span<const std::uint8_t> exe);
// File offset of the cursor image in the German CD build (code address 2f8a:1657, spec 4.1).
inline constexpr std::size_t kCursorExeOffset = 0x26CF7;

class SoftwareCursor {
public:
    explicit SoftwareCursor(CursorImage image) : image_(image) {}

    // Draws the cursor at `mouse` and remembers the pixels below it. No-op when already visible.
    void show(render::Framebuffer8& fb);
    // Puts the saved pixels back. No-op when hidden.
    void hide(render::Framebuffer8& fb);
    // Moves the cursor (redraws when visible); also valid while hidden.
    void move(render::Framebuffer8& fb, render::Point mouse);

    [[nodiscard]] bool visible() const noexcept { return visible_; }
    [[nodiscard]] render::Point position() const noexcept { return mouse_; }
    [[nodiscard]] const CursorImage& image() const noexcept { return image_; }

private:
    void draw(render::Framebuffer8& fb);
    void erase(render::Framebuffer8& fb);

    CursorImage image_;
    render::Point mouse_{};
    bool visible_ = false;
    std::array<std::uint8_t, 256> saved_{};
};

}  // namespace oa4::ui
