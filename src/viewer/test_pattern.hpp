#pragma once
// Diagnostic picture for the platform/render core (M2.7): shows whether scaling is exact and the palette path works.
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"

namespace oa4::viewer {

// 3-3-2 RGB palette (index bits rrrgggbb): 0 = black, 255 = white, 0xE0 = red. Own colours, no game data.
[[nodiscard]] formats::Palette palette_332();

// Fills the canvas: dark checker background (shows the widescreen area), a centred 640x480 frame with all 256
// palette entries as 16x16 blocks and grid lines, 1-pixel checkerboards in the corners (any non-integer scaling shows
// as moire) and a cross-hair cursor at `cursor` (canvas pixels).
void draw_test_pattern(render::Framebuffer8& canvas, render::Point cursor);

// Sine tone with short fade-in/out, mono signed 16-bit.
[[nodiscard]] std::vector<std::int16_t> make_tone(std::int32_t sample_rate, double frequency_hz, double seconds,
                                                  double amplitude);

}  // namespace oa4::viewer
