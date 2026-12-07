#pragma once
// The Optionen window's Modern layout (window 93, docs/spec/ui.md 17, issue #147): the original's records moved into
// the remake's order of use plus the remake's own sections, in content coordinates. Classic keeps the original's
// records untouched. Hit ids stay those of the original (1000 + index of the clickable `B` record), whatever the place.
#include <cstdint>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/content/image_export.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/map_layout.hpp"

namespace oa4::app {

inline constexpr std::int32_t kOptionsWidth = 408;          // the original's width
inline constexpr std::int32_t kOptionsScrollWidth = 428;    // with the scroll column at x 407
inline constexpr std::int32_t kOptionsContentHeight = 515;  // the Modern content (last row's buttons + 11)
// The settings pages outside Classic (Optionen, Patches, Spielregeln; #158): as tall as their content, at most the
// room the canvas leaves below the top menu bar (16 rows) and above a bottom margin of the same 16 rows, centred on the
// canvas; a taller content scrolls (scroll column only then). So a page that fits keeps at least 16 rows above and
// below, and the room grows with the canvas (480 rows: 448, the room since #147; 1080 rows: 1048).
inline constexpr std::int32_t kSettingsPageMargin = 16;
[[nodiscard]] constexpr std::int32_t settings_page_room(std::int32_t canvas_h) noexcept {
    return canvas_h - ui::kTopBarHeight - kSettingsPageMargin;
}
// The volume sliders (#97) under MUSIK: bars at y kOptionsVolumeY + k * kOptionsVolumePitch, x 8, 256 wide.
inline constexpr std::int32_t kOptionsVolumeY = 153;
inline constexpr std::int32_t kOptionsVolumePitch = 48;

// Window 93 of the German CD's A4.FMT (ui.md 17), the copy used when the player's file has none.
[[nodiscard]] std::vector<formats::FmtRecord> options_builtin_records();
// True when `records` have the shape of the original's window 93 (the Modern layout moves them by index).
[[nodiscard]] bool options_records_match(const std::vector<formats::FmtRecord>& records);
// The whole Modern content: the original's records (`original`, see options_records_match) at their new places with
// centred captions, the volumes' bars and arrows, and the remake's sections in `language`; the BILDFORMAT button
// (#125) shows `picture_format`.
[[nodiscard]] std::vector<formats::FmtRecord> options_modern_records(
    std::vector<formats::FmtRecord> original, Language language,
    content::ImageFormat picture_format = content::ImageFormat::bmp);
// The box of the clickable record with hit id `id` (1000 + its index among the `B` records); empty when none.
[[nodiscard]] render::Rect options_button_box(const std::vector<formats::FmtRecord>& records, std::uint16_t id);

}  // namespace oa4::app
