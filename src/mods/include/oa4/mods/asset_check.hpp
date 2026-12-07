#pragma once
// Fonts, sounds and music of a mod (design docs/design/mod-api.md section 7; player docs docs/modding/assets.md):
// the metrics file of a replacement font (fonts/<FILE>.json, read here because the JSON reader lives in this module)
// and the checks of `openA4-cli mod check` that need no game data.
//
//   fonts/<FILE>.json   { "cell_height": 16, "glyphs": "0123456789" }   both optional; no other members
//
// Checks: every file below fonts/ is a sheet or metrics of one of the four game fonts (content::game_fonts) and passes
// content::read_font_sheet; characters the sheet leaves out (the game font's glyphs are drawn for them) and missing
// umlauts are warnings. Every file below sounds/ and music/ is a .wav, .ogg or .flac that decodes and passes
// content::check_sound; music files are music/TRACK02..TRACK13.
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "oa4/content/replacements.hpp"
#include "oa4/mods/package.hpp"

namespace oa4::mods {

// Throws ContentError with the reason and the values (not JSON, unknown member, wrong type, a character the game's
// font does not have, an empty or too long list).
[[nodiscard]] content::FontMetrics parse_font_metrics(std::span<const std::uint8_t> bytes, const std::string& label);

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct AssetFinding {
    bool warning = false;  // false = error (the game does not use the file)
    std::string file{};
    std::string message{};
};
// NOLINTEND(readability-redundant-member-init)

// The font, sound and music files of `package` (readable, read_package without I/O errors).
[[nodiscard]] std::vector<AssetFinding> check_mod_assets(const Package& package, const PackageLimits& limits = {});

}  // namespace oa4::mods
