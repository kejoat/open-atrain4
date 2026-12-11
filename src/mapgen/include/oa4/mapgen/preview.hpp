#pragma once
// The preview thumbnail of a generated map (design 3, 6): the heightfield and water only, one cell = 2 x 2 pixels,
// 256 x 256 RGBA, no game art. The "Own maps" list and the editor's Generate dialog show it. It is written next to the
// map as THUMB.PNG (the name the save slots use too); the 13 map files and OPENA4.JSON stay as they are. All colours
// come from integer arithmetic, so the picture is identical on every platform.

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

#include "oa4/editor/document.hpp"

namespace oa4::mapgen {

inline constexpr std::string_view kPreviewFile = "THUMB.PNG";
inline constexpr unsigned kPreviewSize = 256;  // pixels per side

// RGBA, kPreviewSize x kPreviewSize x 4 bytes. Water is blue (deeper = darker), land green to brown by ground level;
// shore and slope cells use the level of their lowest corner.
[[nodiscard]] std::vector<std::uint8_t> render_preview(const editor::Document& doc);

// Writes render_preview() as `folder`/THUMB.PNG (the folder exists). Throws MapgenError with the path on failure.
void write_preview(const editor::Document& doc, const std::filesystem::path& folder);

}  // namespace oa4::mapgen
