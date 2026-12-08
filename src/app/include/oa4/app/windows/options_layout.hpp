#pragma once
// The Optionen window's Modern layout (window 93, docs/spec/ui.md 17, issue #147): the original's records moved into
// the remake's order of use plus the remake's own sections, in content coordinates. Classic keeps the original's
// records untouched. Hit ids stay those of the original (1000 + index of the clickable `B` record), whatever the place.
#include <cstdint>
#include <string>
#include <vector>

#include "oa4/app/display_settings.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/content/image_export.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/map_layout.hpp"

namespace oa4::app {

inline constexpr std::int32_t kOptionsWidth = 408;          // the original's width
inline constexpr std::int32_t kOptionsScrollWidth = 428;    // with the scroll column at x 407
inline constexpr std::int32_t kOptionsContentHeight = 737;  // the Modern content (last row's buttons + 11)
// The settings pages outside Classic (Optionen, Patches, Spielregeln; #158): as tall as their content, at most the
// room the canvas leaves between the top menu bar (16 rows) and the bottom bar (32 rows; the original's windows never
// cover it), centred like every window and moved up where that would reach the bottom bar; a taller content scrolls
// (scroll column only then). The room grows with the canvas (480 rows: 432; 540: 492; 1080 rows: 1032).
inline constexpr std::int32_t kSettingsPageMargin = ui::kBottomBarHeight;  // rows kept free at the canvas bottom
[[nodiscard]] constexpr std::int32_t settings_page_room(std::int32_t canvas_h) noexcept {
    return canvas_h - ui::kTopBarHeight - kSettingsPageMargin;
}
// Top row of a settings page `h` rows tall whose centred top row is `centred_y`: never on the bottom bar, never above
// the top bar.
[[nodiscard]] constexpr std::int32_t settings_page_y(std::int32_t centred_y, std::int32_t canvas_h,
                                                     std::int32_t h) noexcept {
    const std::int32_t lowest = canvas_h - kSettingsPageMargin - h;
    const std::int32_t y = centred_y < lowest ? centred_y : lowest;
    return y > ui::kTopBarHeight ? y : ui::kTopBarHeight;
}
// The volume sliders (#97) under MUSIK: bars at y kOptionsVolumeY + k * kOptionsVolumePitch, x 8, 256 wide.
inline constexpr std::int32_t kOptionsVolumeY = 153;
inline constexpr std::int32_t kOptionsVolumePitch = 48;

// The graphics rows (issue #180), the last of the content after the four BILDER buttons (#181): GRAFIK (VOLLBILD |
// FENSTER) in a row of its own, then the FORMAT and AUFLÖSUNG drop-down buttons (each one button as wide as its column
// showing the value and a small arrow).
inline constexpr std::uint16_t kOptionsFullscreen = 1047;
inline constexpr std::uint16_t kOptionsWindowed = 1048;
inline constexpr std::uint16_t kOptionsFormat = 1049;
inline constexpr std::uint16_t kOptionsResolution = 1050;
// TASTENBELEGUNG / KEYBINDINGS (#212): the right cell of the GRAFIK row, the last button of the page.
inline constexpr std::uint16_t kOptionsKeys = 1051;
// AUTOSAVE (#260): the left cell of the row below FORMAT; a click steps AUS -> MONATLICH -> QUARTAL -> AUS.
inline constexpr std::uint16_t kOptionsAutosave = 1052;
// NACHRICHTEN-LOG / MESSAGE LOG (#262): the right cell of the row below AUFLÖSUNG.
inline constexpr std::uint16_t kOptionsLog = 1053;

// Accessibility and translations (#267, #269): AUTO-PAUSE and COLOUR-BLIND MODE side by side in the row below
// AUTOSAVE / LOG (each button shows EIN / AUS and a click flips it), LARGER TEXT (#286, EIN / AUS) and LANGUAGE PACK
// side by side in the row below them (the pack's button shows its name, AUS without one; a click steps through the
// packs found in the languages folder).
inline constexpr std::uint16_t kOptionsAutoPause = 1054;
inline constexpr std::uint16_t kOptionsColourBlind = 1055;
inline constexpr std::uint16_t kOptionsLargerText = 1056;
inline constexpr std::uint16_t kOptionsLanguagePack = 1057;
// AUFZEICHNEN / RECORD REPLAYS (#288, Modern): the left cell of the last row, below LARGER TEXT; one button showing
// EIN / AUS, a click toggles. MUSIKQUELLE / MUSIC SOURCE (#289): its right cell, the last button of the page; a click
// steps through AUTOMATISCH and the sources that are available (CD, ADLIB, MOD).
inline constexpr std::uint16_t kOptionsReplays = 1058;
inline constexpr std::uint16_t kOptionsMusicSource = 1059;

// What the rows after NACHRICHTEN-LOG show.
struct OptionsView {
    bool auto_pause = false;
    bool colour_blind = false;
    bool larger_text = false;
    std::string language_pack_name;  // game encoding; empty = none
    bool record_replays = true;
    audio::MusicSource music_source = audio::MusicSource::automatic;
};

// Window 93 of the German CD's A4.FMT (ui.md 17), the copy used when the player's file has none.
[[nodiscard]] std::vector<formats::FmtRecord> options_builtin_records();
// True when `records` have the shape of the original's window 93 (the Modern layout moves them by index).
[[nodiscard]] bool options_records_match(const std::vector<formats::FmtRecord>& records);
// The whole Modern content: the original's records (`original`, see options_records_match) at their new places with
// centred captions, the volumes' bars and arrows, and the remake's sections in `language` (the BILDER row of four
// buttons, #181, is the last section); the FORMAT and AUFLÖSUNG buttons (#180) show the values of `display`.
[[nodiscard]] std::vector<formats::FmtRecord> options_modern_records(std::vector<formats::FmtRecord> original,
                                                                     Language language,
                                                                     const DisplaySettings& display = {},
                                                                     AutosaveMode autosave = AutosaveMode::off,
                                                                     const OptionsView& view = {});
// The box of the clickable record with hit id `id` (1000 + its index among the `B` records); empty when none.
[[nodiscard]] render::Rect options_button_box(const std::vector<formats::FmtRecord>& records, std::uint16_t id);

}  // namespace oa4::app
