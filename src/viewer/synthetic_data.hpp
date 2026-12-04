#pragma once
// Tiny made-up data folder in the layout of a plain game folder, for smoke tests (never game data): a picture,
// palettes, a sprite directory with one sheet, fonts, a layout file, message tables and a sound. Written by
// `openA4-viewer --write-synthetic-data <folder>`.
#include <filesystem>

namespace oa4::viewer {

// Creates `folder` (and parents) and the files; throws std::runtime_error when a file cannot be written.
void write_synthetic_data(const std::filesystem::path& folder);

}  // namespace oa4::viewer
