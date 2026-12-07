#pragma once
// The program icon for the window (issue #153). Windows takes it from the executable's icon resource (SDL's window
// class loads the first icon group), Linux and macOS from this picture through Window's icon option.
#include "oa4/render/framebuffer.hpp"

namespace oa4::app {

// assets/icon/openA4-128.png, embedded at build time, as a 128x128 RGBA picture. Throws formats::FormatError if the
// embedded PNG cannot be decoded (a broken build, never player data).
[[nodiscard]] render::Rgba32Image app_icon();

}  // namespace oa4::app
