#pragma once
// Tiny made-up data folder in the layout of a plain game folder, for smoke tests (never game data): a picture,
// palettes, a sprite directory with one sheet, fonts, a layout file, message tables and a sound. Written by
// `openA4-viewer --write-synthetic-data <folder>`.
#include <filesystem>

namespace oa4::viewer {

// Creates `folder` (and parents) and the files; throws std::runtime_error when a file cannot be written.
void write_synthetic_data(const std::filesystem::path& folder);

// A mod folder for that data (M8.5, own synthetic art, never game data), written by
// `openA4-viewer --write-synthetic-mod <folder>`: replacements for TEST.256, PLT1.COL bank 0, sprite 0, ASC08L.M08,
// BEEP.VOC and two texts (texts/en.json), HD art (D6 (b)) for sprite 0 and TEST.256 at 2x, plus sprite 1 at a wrong
// size and sprite 0 at 3x with a wrong height, which the viewer must reject. With all of it loaded the self test
// reports 9 replacements and 2 rejections.
void write_synthetic_mod(const std::filesystem::path& folder);

}  // namespace oa4::viewer
