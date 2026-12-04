#include "test_pattern.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "oa4/render/scaling.hpp"

namespace oa4::viewer {
namespace {

constexpr std::uint8_t kWhite = 0xFF;
constexpr std::uint8_t kBlack = 0x00;
constexpr std::uint8_t kRed = 0xE0;
constexpr std::uint8_t kYellow = 0xFC;
constexpr std::uint8_t kDarkA = 0x25;  // dark blue-green
constexpr std::uint8_t kDarkB = 0x49;

void checkerboard(render::Framebuffer8& fb, render::Rect area) {
    for (std::int32_t y = 0; y < area.h; ++y) {
        for (std::int32_t x = 0; x < area.w; ++x) {
            fb.put({area.x + x, area.y + y}, ((x + y) % 2 == 0) ? kWhite : kBlack);
        }
    }
}

void frame(render::Framebuffer8& fb, render::Rect r, std::uint8_t index) {
    fb.fill_rect({r.x, r.y, r.w, 1}, index);
    fb.fill_rect({r.x, r.y + r.h - 1, r.w, 1}, index);
    fb.fill_rect({r.x, r.y, 1, r.h}, index);
    fb.fill_rect({r.x + r.w - 1, r.y, 1, r.h}, index);
}

}  // namespace

formats::Palette palette_332() {
    formats::Palette p;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const auto r = static_cast<unsigned>((i >> 5U) & 7U);
        const auto g = static_cast<unsigned>((i >> 2U) & 7U);
        const auto b = static_cast<unsigned>(i & 3U);
        p.colors[i] = {static_cast<std::uint8_t>(r * 255 / 7), static_cast<std::uint8_t>(g * 255 / 7),
                       static_cast<std::uint8_t>(b * 255 / 3)};
    }
    return p;
}

void draw_test_pattern(render::Framebuffer8& fb, render::Point cursor) {
    const render::Size size = fb.size();
    // Background: 32-pixel checker.
    for (std::int32_t y = 0; y < size.h; y += 32) {
        for (std::int32_t x = 0; x < size.w; x += 32) {
            fb.fill_rect({x, y, 32, 32}, (((x / 32) + (y / 32)) % 2 == 0) ? kDarkA : kDarkB);
        }
    }
    // Centred classic 640x480 area with the palette ramp: 16 x 16 blocks of 40 x 30 pixels.
    constexpr render::Size classic = render::kClassicSize;
    const render::Point origin{(size.w - classic.w) / 2, (size.h - classic.h) / 2};
    constexpr std::int32_t bw = classic.w / 16;
    constexpr std::int32_t bh = classic.h / 16;
    for (std::int32_t i = 0; i < 256; ++i) {
        fb.fill_rect({origin.x + (i % 16) * bw, origin.y + (i / 16) * bh, bw, bh}, static_cast<std::uint8_t>(i));
    }
    for (std::int32_t k = 1; k < 16; ++k) {
        fb.fill_rect({origin.x + k * bw, origin.y, 1, classic.h}, kBlack);
        fb.fill_rect({origin.x, origin.y + k * bh, classic.w, 1}, kBlack);
    }
    frame(fb, {origin.x - 1, origin.y - 1, classic.w + 2, classic.h + 2}, kWhite);
    // 1-pixel checkerboards in the canvas corners, framed in yellow.
    constexpr std::int32_t c = 48;
    for (const render::Point p : {render::Point{2, 2}, render::Point{size.w - c - 2, 2},
                                  render::Point{2, size.h - c - 2}, render::Point{size.w - c - 2, size.h - c - 2}}) {
        checkerboard(fb, {p.x, p.y, c, c});
        frame(fb, {p.x - 1, p.y - 1, c + 2, c + 2}, kYellow);
    }
    // Cross-hair cursor; the centre pixel stays white so the exact position is visible.
    fb.fill_rect({cursor.x - 8, cursor.y, 17, 1}, kRed);
    fb.fill_rect({cursor.x, cursor.y - 8, 1, 17}, kRed);
    fb.put(cursor, kWhite);
}

std::vector<std::int16_t> make_tone(std::int32_t sample_rate, double frequency_hz, double seconds, double amplitude) {
    const auto count = static_cast<std::size_t>(std::max(0.0, seconds * sample_rate));
    const auto fade = std::max<std::size_t>(1, static_cast<std::size_t>(sample_rate / 100));  // 10 ms
    std::vector<std::int16_t> out(count);
    const double a = std::clamp(amplitude, 0.0, 1.0) * 32767.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double env = std::min({1.0, static_cast<double>(i) / static_cast<double>(fade),
                                     static_cast<double>(count - i) / static_cast<double>(fade)});
        const double v = std::sin(2.0 * std::numbers::pi * frequency_hz * static_cast<double>(i) / sample_rate);
        out[i] = static_cast<std::int16_t>(std::lround(a * env * v));
    }
    return out;
}

}  // namespace oa4::viewer
