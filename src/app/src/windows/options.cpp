// Optionen, window 93 (ui.md 17): the original's 408 x 200 window verbatim (ZEITANZEIGE, MUSIK, RASTER, SYMBOLLEISTE,
// NACHRICHT, TAG/NACHT; chosen button green with white text). In the Classic canvas that is all. Otherwise (Modern,
// issue #147) the window is centred on the screen and ordered by use: MUSIK with the volume sliders below it on the
// left; ZEITANZEIGE, RASTER, SYMBOLLEISTE, TAG/NACHT and SPRACHE in the right column; then, in rows of two, NACHRICHT
// and the remake's own options (build preview, wheel, one-click messages, right click closes the sub-menu, the
// scrollings, the videos and news animations), last the graphics rows (#180: GRAFIK, FORMAT and AUFLÖSUNG with their
// drop-down lists and the BEHALTEN? confirmation). The rule-changing extras are on the SPIELREGELN page (#101), the
// Börse refresh is a fix (#100). Should the content not fit the canvas, the window scrolls as a whole with one scroll
// column along its full height (issue #36): arrows, or the mouse wheel anywhere over the window. The content is drawn
// off screen and the visible slice is copied into the window. The records come from the player's A4.FMT; without window
// 93 there (tests) the built-in copy of the German file below is used. Hit ids are 1000 + record index, so the
// original's buttons keep the ids of the original wherever they are drawn (economy.md 13.1: 0x3E8 / 0x3E9 clock,
// 0x3EA..0x3EE music, 0x3EF.. grid, SYMBOLLEISTE, message, day and night).
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "factories.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/app/windows/options_layout.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/title_flow.hpp"
#include "system_widgets.hpp"

namespace oa4::app {
namespace {

// The remake's on/off sections; their order gives the hit ids (1019 + 2 k), not the place.
enum class Section : std::uint8_t {
    language,
    smooth_scrolling,
    edge_scrolling,
    wheel,
    drag_scrolling,
    ghost_preview,
    one_click_messages,
    right_click_menu,
    mux_videos,
    news_animations,
    better_menus,
    mouse_confine,  // host setting (#178), near the end
    pictures,  // four buttons (BMP (CLASSIC) / BMP / PNG / JPG, #181), so it must stay the last: the ids count them
};
// The Börse refresh is the fix fix.ui.boerse_refresh on the Patches page (#100); the full edge areas (#99) and the
// title edge fill (#102) are always on outside Classic.
constexpr std::array kSections{
    Section::language,       Section::smooth_scrolling, Section::edge_scrolling,     Section::wheel,
    Section::drag_scrolling, Section::ghost_preview,    Section::one_click_messages, Section::right_click_menu,
    Section::mux_videos,     Section::news_animations,  Section::better_menus,       Section::mouse_confine,
    Section::pictures};
static_assert(kSections.back() == Section::pictures);
constexpr int kExtraSections = static_cast<int>(kSections.size());
// The rows of two below the top block, in order of use (#147, decided by Claude): cell 0 is the original's NACHRICHT,
// then these. SPRACHE is in the right column instead. BESSERE MENÜS (#114) pairs with RECHTSKLICK MENÜ ZU; the BILDER
// row of four buttons (#181) takes a whole row of its own after the first six cells; the host setting MAUS IM FENSTER
// (#178) comes last.
constexpr std::array kRestSections{Section::ghost_preview,    Section::wheel,          Section::one_click_messages,
                                   Section::right_click_menu, Section::better_menus,   Section::smooth_scrolling,
                                   Section::edge_scrolling,   Section::drag_scrolling, Section::mux_videos,
                                   Section::news_animations,  Section::mouse_confine};
constexpr int kCellsAbovePictures = 6;  // NACHRICHT and five remake options: three rows of two

struct SectionTexts {
    Text caption;
    Text left;
    Text right;
};

SectionTexts section_texts(Section k) {
    switch (k) {
        case Section::language:
            return {Text::language, Text::language_name, Text::language_name};
        case Section::smooth_scrolling:
            return {Text::smooth_scrolling, Text::on, Text::off};
        case Section::edge_scrolling:
            return {Text::edge_scrolling, Text::on, Text::off};
        case Section::wheel:
            return {Text::mouse_wheel, Text::wheel_zoom, Text::wheel_scroll};
        case Section::drag_scrolling:
            return {Text::drag_scrolling, Text::on, Text::off};
        case Section::ghost_preview:
            return {Text::ghost_preview, Text::on, Text::off};
        case Section::one_click_messages:
            return {Text::one_click_messages, Text::on, Text::off};
        case Section::right_click_menu:
            return {Text::right_click_menu, Text::on, Text::off};
        case Section::mux_videos:
            return {Text::mux_videos, Text::on, Text::off};
        case Section::better_menus:
            return {Text::better_menus, Text::on, Text::off};
        case Section::mouse_confine:
            return {Text::mouse_confine, Text::on, Text::off};
        case Section::pictures:
            return {Text::picture_format, Text::on, Text::off};  // four buttons instead (#181)
        case Section::news_animations:
            break;
    }
    return {Text::news_animations, Text::on, Text::off};
}

// Record indexes of the original's section bars (window 93; the blocks run to the next bar).
constexpr std::size_t kBarClock = 0;
constexpr std::size_t kBarMusic = 4;
constexpr std::size_t kBarGrid = 16;
constexpr std::size_t kBarQuick = 20;
constexpr std::size_t kBarMessages = 24;
constexpr std::size_t kBarDayNight = 28;

struct Place {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t w = 0;
    std::int32_t buttons = 0;  // rows from the bar's top to its buttons; 0 = the block keeps its own (MUSIK)
};
// The top block: the left column 256 wide (MUSIK, the volumes), the right column of the original's 128-wide sections
// 48 apart (bars at 9, 57, 105, 153, 201).
constexpr std::int32_t kLeftX = 8;
constexpr std::int32_t kRightX = 272;
constexpr std::int32_t kRightW = 128;
constexpr std::int32_t kTop = 9;
constexpr std::int32_t kPitch = 48;
constexpr std::int32_t kRightButtons = 18;  // the original's right column: bar 13 rows, 5 rows gap
// Below it rows of two columns of 194 (x 8 and 206, both ending at the original block's right edge x 399), 37 apart.
constexpr std::int32_t kRestY = kTop + 5 * kPitch;
constexpr std::int32_t kRestPitch = 37;
constexpr std::int32_t kColumnW = 194;
constexpr std::int32_t kColumnGap = 4;
constexpr std::int32_t kBarH = 13;
constexpr std::int32_t kButtonH = 18;
constexpr std::int32_t kArrowW = 24;
constexpr std::int32_t kCellH = 17;
constexpr std::int32_t kVolumeW = 256;
constexpr int kRestCells = 1 + static_cast<int>(kRestSections.size());
constexpr std::int32_t kRowW = 2 * kColumnW + kColumnGap;                            // both columns: x 8 .. 399
constexpr std::array<std::int32_t, kPictureModes> kPictureButtonW{158, 78, 78, 78};  // "BMP (CLASSIC)" needs 118
// The pictures row is the fourth row (slots 6 and 7); the cells after it follow in rows of two. The graphics rows
// (#180) start a row of their own after the last cell: GRAFIK (a pair) on the left, FORMAT and AUFLÖSUNG (one
// drop-down button each) side by side in the row below.
constexpr int kLastRestSlot = kRestCells - 1 < kCellsAbovePictures ? kRestCells - 1 : kRestCells + 1;
constexpr int kGraphicsRow = kLastRestSlot / 2 + 1;
static_assert(kRestY + kRestPitch * (kGraphicsRow + 5) + kBarH + 2 + kButtonH + 11 == kOptionsContentHeight);

Place rest_cell(int cell) {
    const int slot = cell < kCellsAbovePictures ? cell : cell + 2;  // the pictures row takes slots 6 and 7
    return {kLeftX + (slot % 2) * (kColumnW + kColumnGap), kRestY + kRestPitch * (slot / 2), kColumnW, kBarH + 2};
}

// GRAFIK (0) and the FORMAT (1) and AUFLÖSUNG (2) drop-down buttons (#180); TASTENBELEGUNG (3, #212) right of GRAFIK;
// AUTOSAVE (4, #260) and AUTO-PAUSE (5, #267) side by side in the row below FORMAT and AUFLÖSUNG; COLOUR-BLIND MODE (6)
// and LARGER TEXT (7, #286) in the next row, LANGUAGE PACK (8, #269) and AUFZEICHNEN (9, #288) below them, MUSIKQUELLE
// (10, #289) alone in the last row, as wide as the page (the message log moved to INFORMATION, #314).
Place graphics_place(int i) {
    const int slot = i == 0   ? 2 * kGraphicsRow
                     : i == 3 ? 2 * kGraphicsRow + 1
                     : i >= 4 ? 2 * (kGraphicsRow + 2) + i - 4  // from AUTOSAVE (#260) on: two per row, left first
                              : 2 * (kGraphicsRow + 1) + i - 1;
    return {kLeftX + (slot % 2) * (kColumnW + kColumnGap), kRestY + kRestPitch * (slot / 2), i == 10 ? kRowW : kColumnW,
            kBarH + 2};
}

Place section_place(Section k) {
    if (k == Section::language) {
        return {kRightX, kTop + 4 * kPitch, kRightW, kRightButtons};
    }
    if (k == Section::pictures) {
        return {kLeftX, kRestY + kRestPitch * (kCellsAbovePictures / 2), kRowW, kBarH + 2};
    }
    const auto it = std::ranges::find(kRestSections, k);
    return rest_cell(1 + static_cast<int>(it - kRestSections.begin()));
}

formats::FmtRecord rec(char type, std::vector<std::int32_t> numbers, std::string text = {}) {
    formats::FmtRecord r;
    r.type = type;
    r.kind = formats::fmt_kind_of(type);
    r.numbers = std::move(numbers);
    r.text = std::move(text);
    return r;
}

// The small arrow of a drop-down button (#180): 7 columns wide, 4 rows, pointing down, `right` columns from the
// button's right edge.
constexpr std::int32_t kDropArrowInset = 8;

std::int32_t caption_width(const std::string& s) {
    std::int32_t w = 0;
    for (const char ch : s) {
        w += ch == ' ' ? 4 : 9;  // ASC08L advance (ui.md 2.3)
    }
    return w;
}

// A bar with its caption centred, then a pair of buttons splitting the width (1 row apart), all at `p`.
void add_section(std::vector<formats::FmtRecord>& out, Place p, const std::string& caption, std::string left,
                 std::string right) {
    out.push_back(rec('D', {p.x, p.y, p.w, kBarH}));
    out.push_back(rec('6', {p.x + std::max(4, (p.w - caption_width(caption)) / 2), p.y + 3}, caption));
    out.push_back(rec('B', {p.x, p.y + p.buttons, p.w / 2 - 1, kButtonH}, std::move(left)));
    out.push_back(rec('B', {p.x + p.w / 2, p.y + p.buttons, p.w - p.w / 2, kButtonH}, std::move(right)));
}

// Moves the original's block that starts with bar record `bar` to `to`. A block of another width (a pair of buttons)
// gets its buttons split like the remake's sections; MUSIK keeps its width and only moves.
void move_block(std::vector<formats::FmtRecord>& records, std::size_t bar, Place to) {
    const std::int32_t bx = records[bar].numbers[0];
    const std::int32_t by = records[bar].numbers[1];
    const std::int32_t bw = records[bar].numbers[2];
    for (std::size_t i = bar; i < records.size() && (i == bar || records[i].type != 'D'); ++i) {
        std::vector<std::int32_t>& n = records[i].numbers;
        if (records[i].type == 'B' && to.w != bw) {
            const bool left = n[0] == bx;
            n[0] = left ? to.x : to.x + to.w / 2;
            n[2] = left ? to.w / 2 - 1 : to.w - to.w / 2;
        } else {
            n[0] += to.x - bx;
        }
        n[1] = records[i].type == 'B' && to.buttons > 0 ? to.y + to.buttons : n[1] + to.y - by;
        if (records[i].type == 'D') {
            n[2] = to.w;
        }
    }
}

}  // namespace

std::vector<formats::FmtRecord> options_builtin_records() {
    // Window 93 of the German CD's A4.FMT (ui.md 17); glyph letters: f = Ae, h = Ue.
    return {
        rec('D', {8, 9, 256, 13}),
        rec('6', {24, 12}, "ZEITANZEIGE"),
        rec('B', {136, 27, 128, 18}, "12 ST."),
        rec('B', {8, 27, 127, 18}, "24 ST."),
        rec('D', {8, 57, 256, 13}),
        rec('6', {24, 60}, "MUSIK"),
        rec('B', {8, 153, 255, 36}),
        rec('4', {113, 164}, "OHNE"),
        rec('B', {8, 75, 127, 38}),
        rec('4', {47, 86}, "FRhHLING"),
        rec('B', {8, 114, 127, 38}),
        rec('4', {47, 125}, "SOMMER"),
        rec('B', {136, 75, 127, 38}),
        rec('4', {175, 86}, "HERBST"),
        rec('B', {136, 114, 127, 38}),
        rec('4', {175, 125}, "WINTER"),
        rec('D', {272, 9, 128, 13}),
        rec('6', {288, 12}, "RASTER"),
        rec('B', {336, 27, 64, 18}, "AUS"),
        rec('B', {272, 27, 63, 18}, "EIN"),
        rec('D', {272, 57, 128, 13}),
        rec('6', {277, 60}, "SYMBOLLEISTE"),
        rec('B', {336, 75, 64, 18}, "AUS"),
        rec('B', {272, 75, 63, 18}, "EIN"),
        rec('D', {272, 105, 128, 13}),
        rec('6', {288, 108}, "NACHRICHT"),
        rec('B', {336, 123, 64, 18}, "AUS"),
        rec('B', {272, 123, 63, 18}, "EIN"),
        rec('D', {272, 153, 128, 13}),
        rec('6', {288, 156}, "TAG/NACHT"),
        rec('B', {336, 171, 64, 18}, "AUS"),
        rec('B', {272, 171, 63, 18}, "EIN"),
    };
}

bool options_records_match(const std::vector<formats::FmtRecord>& records) {
    const std::vector<formats::FmtRecord> builtin = options_builtin_records();
    if (records.size() != builtin.size()) {
        return false;
    }
    for (std::size_t i = 0; i < records.size(); ++i) {
        const std::size_t need = builtin[i].numbers.size();
        if (records[i].type != builtin[i].type || records[i].numbers.size() < need) {
            return false;
        }
    }
    return true;
}

std::vector<formats::FmtRecord> options_modern_records(std::vector<formats::FmtRecord> records, Language lang,
                                                       const DisplaySettings& display, AutosaveMode autosave,
                                                       const OptionsView& view) {
    if (!options_records_match(records)) {
        OA4_LOG_WARN("app", "options: window 93 of A4.FMT has another shape ({} records); the built-in copy is used",
                     records.size());
        records = options_builtin_records();
    }
    // The two clock buttons (records 2 = 12 ST., 3 = 24 ST.) in English when the page has no English text for them (the
    // German CD's labels, none, or one too long for the half-width button such as the floppy's "24 HOURS"), #249, #386.
    if (lang == Language::en) {
        const std::array<std::pair<std::size_t, Text>, 2> clock{{{2, Text::clock_12}, {3, Text::clock_24}}};
        for (const auto& [i, id] : clock) {
            if (i < records.size() && records[i].type == 'B' &&
                (records[i].text.empty() || records[i].text.ends_with(" ST.") ||
                 static_cast<std::int32_t>(records[i].text.size()) * 8 > kRightW / 2 - 2)) {
                records[i].text = text(id, lang);
            }
        }
    }
    // The original's sections in the order of use (#147): MUSIK first on the left, the right column ZEITANZEIGE,
    // RASTER, SYMBOLLEISTE, TAG/NACHT (and SPRACHE below), NACHRICHT the first of the rows of two.
    move_block(records, kBarClock, {kRightX, kTop, kRightW, kRightButtons});
    move_block(records, kBarMusic, {kLeftX, kTop, kVolumeW, 0});
    move_block(records, kBarGrid, {kRightX, kTop + kPitch, kRightW, kRightButtons});
    move_block(records, kBarQuick, {kRightX, kTop + 2 * kPitch, kRightW, kRightButtons});
    move_block(records, kBarMessages, rest_cell(0));
    move_block(records, kBarDayNight, {kRightX, kTop + 3 * kPitch, kRightW, kRightButtons});
    // The section captions centred in their bars (#96).
    for (std::size_t i = 0; i + 1 < records.size(); ++i) {
        formats::FmtRecord& bar = records[i];
        formats::FmtRecord& caption = records[i + 1];
        if (bar.type == 'D' && caption.type == '6' && bar.numbers.size() >= 4 && caption.numbers.size() >= 2) {
            caption.numbers[0] = bar.numbers[0] + std::max(4, (bar.numbers[2] - caption_width(caption.text)) / 2);
        }
    }
    // Volumes under MUSIK (#97): the bar with the caption and the - / + arrows; the cells are drawn by the window.
    for (int k = 0; k < 2; ++k) {
        const std::int32_t y = kOptionsVolumeY + k * kOptionsVolumePitch;
        const std::string caption = to_small_text(text(k == 0 ? Text::music_volume : Text::effects_volume, lang));
        records.push_back(rec('D', {kLeftX, y, kVolumeW, kBarH}));
        records.push_back(rec('6', {kLeftX + std::max(4, (kVolumeW - caption_width(caption)) / 2), y + 3}, caption));
        records.push_back(rec('B', {kLeftX, y + 15, kArrowW, kCellH}, "-"));
        records.push_back(rec('B', {kLeftX + kVolumeW - kArrowW, y + 15, kArrowW, kCellH}, "+"));
    }
    for (const Section k : kSections) {
        const SectionTexts t = section_texts(k);
        if (k == Section::pictures) {
            // One row of four buttons, 1 row apart: the original's BMP of the screen, then the whole-map pictures in
            // BMP, PNG and JPG (#181).
            const Place p = section_place(k);
            const std::string caption = to_small_text(text(t.caption, lang));
            records.push_back(rec('D', {p.x, p.y, p.w, kBarH}));
            records.push_back(rec('6', {p.x + std::max(4, (p.w - caption_width(caption)) / 2), p.y + 3}, caption));
            constexpr std::array<const char*, kPictureModes> labels{"BMP (CLASSIC)", "BMP", "PNG", "JPG"};
            std::int32_t x = p.x;
            for (std::size_t b = 0; b < labels.size(); ++b) {
                const std::int32_t w = kPictureButtonW[b] - (b + 1 < labels.size() ? 1 : 0);
                records.push_back(rec('B', {x, p.y + p.buttons, w, kButtonH}, labels[b]));
                x += kPictureButtonW[b];
            }
            continue;
        }
        // The language buttons carry the two language names; the others EIN / AUS (or ZOOM / SCROLLEN).
        const bool language = k == Section::language;
        add_section(records, section_place(k), to_small_text(text(t.caption, lang)),
                    language ? text(Text::language_name, Language::de) : text(t.left, lang),
                    language ? text(Text::language_name, Language::en) : text(t.right, lang));
    }
    // The graphics rows (#180): ids kOptionsFullscreen / kOptionsWindowed (the pair), kOptionsFormat,
    // kOptionsResolution, after the four BILDER buttons.
    add_section(records, graphics_place(0), to_small_text(text(Text::graphics, lang)), text(Text::fullscreen, lang),
                text(Text::windowed, lang));
    const std::array<std::pair<Text, std::string>, 2> drops{
        {{Text::display_format, std::string(format_label(display.format))},
         {Text::resolution, resolution_label(display.resolution)}}};
    for (std::size_t i = 0; i < drops.size(); ++i) {
        const Place p = graphics_place(1 + static_cast<int>(i));
        const std::string caption = to_small_text(text(drops[i].first, lang));
        records.push_back(rec('D', {p.x, p.y, p.w, kBarH}));
        records.push_back(rec('6', {p.x + std::max(4, (p.w - caption_width(caption)) / 2), p.y + 3}, caption));
        records.push_back(rec('B', {p.x, p.y + p.buttons, p.w, kButtonH}, drops[i].second));
    }
    // TASTENBELEGUNG (#212): the right cell of the GRAFIK row, after the graphics ids (kOptionsKeys).
    const Place keys = graphics_place(3);
    const std::string keys_caption = to_small_text(to_game_text(lang == Language::de ? "TASTEN" : "KEYS"));
    records.push_back(rec('D', {keys.x, keys.y, keys.w, kBarH}));
    records.push_back(
        rec('6', {keys.x + std::max(4, (keys.w - caption_width(keys_caption)) / 2), keys.y + 3}, keys_caption));
    records.push_back(rec('B', {keys.x, keys.y + keys.buttons, keys.w, kButtonH},
                          to_game_text(lang == Language::de ? "TASTENBELEGUNG" : "KEYBINDINGS")));
    // AUTOSAVE (#260): the button shows the mode and a click steps to the next (kOptionsAutosave).
    const Place as = graphics_place(4);
    const std::string as_caption = to_small_text(text(Text::autosave, lang));
    const Text as_value = autosave == AutosaveMode::monthly     ? Text::autosave_monthly
                          : autosave == AutosaveMode::quarterly ? Text::autosave_quarterly
                                                                : Text::autosave_off;
    records.push_back(rec('D', {as.x, as.y, as.w, kBarH}));
    records.push_back(rec('6', {as.x + std::max(4, (as.w - caption_width(as_caption)) / 2), as.y + 3}, as_caption));
    records.push_back(rec('B', {as.x, as.y + as.buttons, as.w, kButtonH}, text(as_value, lang)));
    // AUTO-PAUSE and COLOUR-BLIND MODE (#267): one button each that shows EIN / AUS (kOptionsAutoPause, ...Blind).
    const auto toggle = [&](int cell, Text caption, bool on) {
        const Place p = graphics_place(cell);
        const std::string cap = to_small_text(text(caption, lang));
        records.push_back(rec('D', {p.x, p.y, p.w, kBarH}));
        records.push_back(rec('6', {p.x + std::max(4, (p.w - caption_width(cap)) / 2), p.y + 3}, cap));
        records.push_back(rec('B', {p.x, p.y + p.buttons, p.w, kButtonH}, text(on ? Text::on : Text::off, lang)));
    };
    toggle(5, Text::auto_pause, view.auto_pause);
    toggle(6, Text::colour_blind, view.colour_blind);
    // LARGER TEXT (#286): the left cell of the row below them, EIN / AUS.
    toggle(7, Text::larger_text, view.larger_text);
    // LANGUAGE PACK (#269): its right cell; the button shows the pack's name.
    const Place lp = graphics_place(8);
    const std::string lp_caption = to_small_text(text(Text::language_pack, lang));
    records.push_back(rec('D', {lp.x, lp.y, lp.w, kBarH}));
    records.push_back(rec('6', {lp.x + std::max(4, (lp.w - caption_width(lp_caption)) / 2), lp.y + 3}, lp_caption));
    records.push_back(rec('B', {lp.x, lp.y + lp.buttons, lp.w, kButtonH},
                          view.language_pack_name.empty() ? text(Text::off, lang) : view.language_pack_name));
    // AUFZEICHNEN (#288) and MUSIKQUELLE (#289): the last row, one button each showing the value (kOptionsReplays,
    // kOptionsMusicSource).
    toggle(9, Text::record_replays, view.record_replays);
    const Text source_text = view.music_source == audio::MusicSource::cd      ? Text::music_cd
                             : view.music_source == audio::MusicSource::adlib ? Text::music_adlib
                             : view.music_source == audio::MusicSource::mod   ? Text::music_mod
                                                                              : Text::music_auto;
    const Place mp = graphics_place(10);
    const std::string mp_caption = to_small_text(text(Text::music_source, lang));
    records.push_back(rec('D', {mp.x, mp.y, mp.w, kBarH}));
    records.push_back(rec('6', {mp.x + std::max(4, (mp.w - caption_width(mp_caption)) / 2), mp.y + 3}, mp_caption));
    records.push_back(rec('B', {mp.x, mp.y + mp.buttons, mp.w, kButtonH}, text(source_text, lang)));
    return records;
}

render::Rect options_button_box(const std::vector<formats::FmtRecord>& records, std::uint16_t id) {
    std::size_t seen = 0;
    for (const formats::FmtRecord& r : records) {
        if (sysui::has_hit_box(r) && 1000 + seen++ == id) {
            return {r.numbers[0], r.numbers[1], r.numbers[2], r.numbers[3]};
        }
    }
    return {};
}

namespace factory {
namespace {

constexpr std::uint32_t kOptionsWindow = 93;
constexpr std::int32_t kOptionsSaveId = 2003;
constexpr std::int32_t kWidth = kOptionsWidth;
constexpr std::int32_t kOriginalHeight = 200;
constexpr std::uint16_t kMenuItem = 0xA3;

// The volumes (issue #97; Settings::music_volume / effects_volume, 0..100, 0 = off; settings_changed() hands them to
// the sound board and saves), outside Classic only: right below the MUSIK choices and as wide as the MUSIK block, each
// a heading bar like the others and a slider like Spieltakt's (window 10, ui.md 17): a - and a + arrow, between them 51
// cells of 3 x 17 rows, 4 apart, cell c = volume 2 c, the chosen one black (0xCC at 0 = off), ticks below. A click (in
// a gap: the nearer cell) or a drag sets a cell (sysui::DotSlider / SliderDrag like Spieltakt's, #216), the arrows step
// one cell; the keys - / + (music) and , / . (effects) step 10.
constexpr std::int32_t kVolumeX = kLeftX;
constexpr int kCells = 51;
constexpr std::int32_t kCellX = kVolumeX + kArrowW + 3;
constexpr std::int32_t kCellW = 3;
constexpr std::int32_t kCellPitch = 4;
constexpr std::uint8_t kCellFill = 0x0B;
constexpr std::uint8_t kKnob = 0xBB;
constexpr std::uint8_t kKnobOff = 0xCC;  // like Spieltakt's stopped cell
constexpr int kVolumeSections = 2;
constexpr int kKeyStep = 10;
constexpr int kCellStep = 100 / (kCells - 1);
// Grid kinds: ids = kind + 246 + cell (ui/hit.hpp), so music 0x100 + c, effects 0x133 + c.
constexpr std::int32_t kMusicGrid = 10;
constexpr std::int32_t kEffectsGrid = kMusicGrid + kCells;
constexpr std::uint16_t kMusicCells = kMusicGrid + 246;
constexpr std::uint16_t kEffectsCells = kEffectsGrid + 246;
// A volume slider whose cells start at content row `y` (window relative; the drag needs only the columns).
constexpr sysui::DotSlider volume_slider(std::int32_t y) noexcept {
    return {.x = kCellX, .y = y, .cells = kCells, .cell_w = kCellW, .pitch = kCellPitch, .cell_h = kCellH};
}
constexpr std::int32_t kContentHeight = kOptionsContentHeight;
// The window outside Classic *(#147, #158)*: centred on the screen, the whole content when settings_page_room() has
// room for it (canvases of 637 rows or more); else as tall as that room with the scroll column (the look of the list
// windows' column, ui.md 5.4) along the full height right of the content (x 407, 7 px after the original's buttons),
// 9 px from top and bottom, and the window 20 px wider than the original's.
constexpr std::int32_t kMinHeight = 200;
constexpr std::int32_t kScrollX = 407;
constexpr std::int32_t kScrollMargin = 9;
constexpr std::int32_t kScrollWidth = kOptionsScrollWidth;
constexpr std::uint16_t kScrollUp = 1100;
constexpr std::uint16_t kScrollDown = 1101;
// A stop closer than this to the end is dropped (the end itself is a stop): no tiny last step.
constexpr std::int32_t kMinLastStep = 12;

// The graphics drop-down lists (#180): a window in the look of the game's list windows (frame, heading bar with the
// caption, grey 18-row buttons 19 apart, the scroll column of the list windows when the entries do not fit), 194 wide
// over the button's column, below the button when there is room, else above it. Ids: rows kDropRow + visible row, the
// arrows kDropUp / kDropDown. The confirmation BEHALTEN? (n) with JA / NEIN (kKeep / kUndo) is a small window centred
// over Optionen.
constexpr std::uint16_t kDropRow = 1200;
constexpr std::uint16_t kDropUp = 1300;
constexpr std::uint16_t kDropDown = 1301;
constexpr std::uint16_t kKeep = 1400;
constexpr std::uint16_t kUndo = 1401;
constexpr std::int32_t kDropW = kColumnW;
constexpr std::int32_t kDropFirstRow = kTop + kBarH + 5;  // first row's y in the list window
constexpr std::int32_t kDropPitch = 19;
constexpr std::int32_t kDropBottom = 9;
constexpr std::int32_t kDropMargin = 4;  // the list keeps this far inside Optionen's frame
constexpr int kDropMaxRows = 12;
constexpr std::int32_t kDropScrollW = 13;
constexpr render::Size kConfirmSize{208, 64};

// Hit indexes of the original's buttons (record order of window 93).
constexpr std::uint16_t kClock12 = 1000;
constexpr std::uint16_t kClock24 = 1001;
constexpr std::uint16_t kMusicFirst = 1002;  // OHNE, FRUEHLING, SOMMER, HERBST, WINTER = 0..4
constexpr std::uint16_t kMusicLast = 1006;
constexpr std::uint16_t kGridOff = 1007;
constexpr std::uint16_t kGridOn = 1008;
constexpr std::uint16_t kQuickOff = 1009;
constexpr std::uint16_t kQuickOn = 1010;
constexpr std::uint16_t kMessagesOff = 1011;
constexpr std::uint16_t kMessagesOn = 1012;
constexpr std::uint16_t kDayNightOff = 1013;
constexpr std::uint16_t kDayNightOn = 1014;
// The remake's buttons: the volumes' arrows first (their records follow the original's), then the sections.
constexpr std::uint16_t kVolumeFirst = 1015;                               // music -, music +, effects -, effects +
constexpr std::uint16_t kExtraFirst = kVolumeFirst + 2 * kVolumeSections;  // section k: + 2 k (left), + 2 k + 1
// The last section, the picture row (#181), has four buttons: + 2 k + mode.
constexpr int kPictureSection = kExtraSections - 1;
constexpr std::uint16_t kPictureFirst = kExtraFirst + 2 * kPictureSection;

class OptionsWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        sys_ = ctx.system();
        if (sys_ == nullptr) {
            OA4_LOG_ERROR("app", "options window: the app offers no System services");
            return Step::close;
        }
        sys_->cover_system_menu();
        place(ctx);
        generation_ = sys_->display_generation();
        if (!classic_ && sys_->display_confirm_seconds()) {
            // Opened again after a graphics change laid the screen out anew (#158): the graphics rows (the last) and
            // BEHALTEN? in view.
            scroll(ctx, static_cast<int>(stops_.size()));
        }
        return Step::keep;
    }

    // While BEHALTEN? or a drop-down list is up, Esc (and a right click) answers NEIN or closes the list.
    [[nodiscard]] bool captures_escape() const noexcept override { return confirm_ || drop_ != Drop::none; }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (confirm_) {
            return on_confirm_event(ctx, code);
        }
        if (drop_ != Drop::none) {
            return on_drop_event(ctx, code);
        }
        Settings& s = sys_->settings();
        SystemUiState& u = sys_->ui_state();
        switch (code) {
            case kOptionsFullscreen:
            case kOptionsWindowed: {
                DisplaySettings next = display_of(s);
                next.fullscreen = code == kOptionsFullscreen;
                next.resolution = listed_resolution(next.resolution, sys_->resolutions(next));
                apply(ctx, next);
                return Step::keep;
            }
            case kOptionsFormat:
                open_drop(ctx, Drop::format);
                return Step::keep;
            case kOptionsResolution:
                open_drop(ctx, Drop::resolution);
                return Step::keep;
            case kClock12:
            case kClock24:
                s.hour12 = code == kClock12;
                break;
            case kGridOff:
            case kGridOn:
                u.grid = code == kGridOn;
                break;
            case kQuickOff:
            case kQuickOn:
                s.quick_menu = code == kQuickOn;  // the app swaps the left panels at once (settings_changed)
                break;
            case kMessagesOff:
            case kMessagesOn:
                s.messages = code == kMessagesOn;
                break;
            case kDayNightOff:
            case kDayNightOn:
                s.day_night = code == kDayNightOn;
                break;
            case kScrollUp:
            case kScrollDown:
                scroll(ctx, code == kScrollUp ? -1 : 1);
                return Step::keep;
            case kOptionsKeys:
                OA4_LOG_INFO("app", "option TASTENBELEGUNG pressed");
                sys_->open_keybindings();
                return Step::keep;
            case kOptionsAutosave:
                s.autosave = s.autosave == AutosaveMode::off       ? AutosaveMode::monthly
                             : s.autosave == AutosaveMode::monthly ? AutosaveMode::quarterly
                                                                   : AutosaveMode::off;
                OA4_LOG_INFO("app", "option AUTOSAVE: {}", autosave_mode_name(s.autosave));
                break;
            case kOptionsAutoPause:
                s.extras.auto_pause_messages = !s.extras.auto_pause_messages;
                OA4_LOG_INFO("app", "option AUTO-PAUSE: {}", s.extras.auto_pause_messages);
                break;
            case kOptionsColourBlind:
                s.extras.colour_blind = !s.extras.colour_blind;
                OA4_LOG_INFO("app", "option COLOUR-BLIND MODE: {}", s.extras.colour_blind);
                break;
            case kOptionsLargerText:
                s.extras.larger_text = !s.extras.larger_text;
                OA4_LOG_INFO("app", "option LARGER TEXT: {}", s.extras.larger_text);
                break;
            case kOptionsLanguagePack: {
                // none -> the first pack -> ... -> the last -> none; a pack that vanished since is skipped.
                const std::vector<LanguagePackInfo> packs = sys_->language_packs();
                const auto at = std::ranges::find(packs, s.language_pack, &LanguagePackInfo::code);
                s.language_pack = s.language_pack.empty() ? (packs.empty() ? std::string{} : packs.front().code)
                                  : at == packs.end() || at + 1 == packs.end() ? std::string{}
                                                                               : (at + 1)->code;
                OA4_LOG_INFO("app", "option LANGUAGE PACK: '{}' ({} found)", s.language_pack, packs.size());
                break;
            }
            case kOptionsReplays:
                s.record_replays = !s.record_replays;
                OA4_LOG_INFO("app", "option AUFZEICHNEN: {}", s.record_replays ? "on" : "off");
                break;
            case kOptionsMusicSource: {
                // automatic, then every source that has music (CD, AdLib, a mod's tracks); one past the last =
                // automatic.
                std::vector<audio::MusicSource> ring{audio::MusicSource::automatic};
                if (audio::AudioService* audio = ctx.audio()) {
                    for (int i = 1; i < audio::kMusicSources; ++i) {
                        if (audio->source_available(static_cast<audio::MusicSource>(i))) {
                            ring.push_back(static_cast<audio::MusicSource>(i));
                        }
                    }
                }
                const auto at = std::ranges::find(ring, s.music_source);
                s.music_source = at == ring.end() || at + 1 == ring.end() ? ring.front() : *(at + 1);
                OA4_LOG_INFO("app", "option MUSIKQUELLE: {} ({} to choose from)",
                             audio::music_source_name(s.music_source), ring.size());
                break;
            }
            default:
                if (code >= kMusicFirst && code <= kMusicLast) {
                    u.music_mode = code - kMusicFirst;
                    if (audio::AudioService* audio = ctx.audio()) {
                        audio->play_music(u.music_mode);  // music_play(n): 0 = OHNE, 1..4 the seasons (ui.md 18.3)
                    }
                } else if (const int section = section_of(code); section >= 0) {
                    if (section == kPictureSection) {
                        set_picture_mode(s.extras, static_cast<PictureMode>(code - kPictureFirst));
                    } else {
                        set_extra(s, section, (code - kExtraFirst) % 2 == 0);
                    }
                } else if (const int delta = volume_delta(code); delta != 0) {
                    const bool music = std::abs(delta) == 1;
                    const int step = code >= kVolumeFirst ? kCellStep : kKeyStep;  // the arrows one cell, keys 10
                    if (!set_volume(s, music, volume(s, music) + (delta > 0 ? step : -step))) {
                        return Step::keep;
                    }
                } else if (code >= kMusicCells && code < kEffectsCells + kCells) {
                    // A slider cell: sets the volume and starts a drag (on_poll follows the held button).
                    const bool music = code < kEffectsCells;
                    drag_.start(music ? 0 : 1);
                    if (!set_volume(s, music, kCellStep * (code - (music ? kMusicCells : kEffectsCells)))) {
                        return Step::keep;
                    }
                } else {
                    return Step::keep;
                }
                break;
        }
        OA4_LOG_INFO("app", "option button {} pressed", code);
        changed(ctx);
        return Step::keep;
    }

    // A drag that started on a slider cell follows the mouse while the left button stays down. The graphics rows: a
    // countdown step, an answer or a timeout draws the window again; a drop-down list and BEHALTEN? read their keys.
    void on_poll(WindowContext& ctx) override {
        if (!classic_) {
            if (const std::uint64_t g = sys_->display_generation(); g != generation_) {
                generation_ = g;
                drop_ = Drop::none;
                build(ctx);
                draw(ctx);
            }
            read_keys(ctx);
        }
        follow_scroll_bars(ctx);
        const int which = drag_.active();
        if (const std::optional<int> cell = drag_.follow(ctx.desktop().input(), volume_slider(0), at_.x)) {
            if (set_volume(sys_->settings(), which == 0, kCellStep * *cell)) {
                changed(ctx);
            }
        }
        update_hot(ctx);
    }

    // The mouse on the scroll bars (#345): the page's own, or an open drop-down list's (which then takes the mouse).
    void follow_scroll_bars(WindowContext& ctx) {
        if (classic_ || confirm_) {
            return;
        }
        const ui::InputRouter& in = ctx.desktop().input();
        if (drop_ != Drop::none) {
            if (drop_rows_ >= drop_count()) {
                return;
            }
            const render::Point origin{at_.x + drop_at_.x, at_.y + drop_at_.y};
            if (const auto to =
                    drop_drag_.follow(in, origin, drop_column_, static_cast<std::size_t>(drop_top_),
                                      static_cast<std::size_t>(drop_rows_), static_cast<std::size_t>(drop_count()))) {
                drop_top_ = static_cast<int>(*to);
                drop_cursor_ = std::clamp(drop_cursor_, drop_top_, drop_top_ + drop_rows_ - 1);
                draw(ctx);
            }
            drop_drag_.refresh(ctx.desktop(), origin, drop_column_, static_cast<std::size_t>(drop_top_),
                               static_cast<std::size_t>(drop_rows_), static_cast<std::size_t>(drop_count()));
            return;
        }
        if (!scrolls_) {
            return;
        }
        if (const auto to =
                drag_scroll_.follow(in, at_, scroll_column(), static_cast<std::size_t>(offset_),
                                    static_cast<std::size_t>(size_.h), static_cast<std::size_t>(kContentHeight))) {
            scroll_to(ctx, static_cast<std::int32_t>(*to));
        }
        drag_scroll_.refresh(ctx.desktop(), at_, scroll_column(), static_cast<std::size_t>(offset_),
                             static_cast<std::size_t>(size_.h), static_cast<std::size_t>(kContentHeight));
    }

    // #408 (like Spieltakt's #405): the cell under the pointer (the nearest one, as the click catches it; while a drag
    // runs the dragged slider's) is yellow, the chosen cell stays black. Classic has no volume sliders (the original's
    // Optionen window has none), so nothing is hot there.
    void update_hot(WindowContext& ctx) {
        int hot = -1;
        int cell = -1;
        if (!classic_) {
            const render::Point p = ctx.desktop().input().position();
            const std::int32_t px = p.x - at_.x;
            const std::int32_t py = p.y - at_.y;
            for (int k = 0; k < kVolumeSections; ++k) {
                const sysui::DotSlider slider =
                    volume_slider(kOptionsVolumeY + k * kOptionsVolumePitch + 15 - offset_);
                if (drag_.active() == k || slider.contains(px, py)) {
                    hot = k;
                    cell = slider.cell_at(px);
                }
            }
        }
        if (hot != hot_ || cell != hot_cell_) {
            hot_ = hot;
            hot_cell_ = cell;
            draw(ctx);
        }
    }

    // The wheel over the window, volume sliders included, scrolls the whole content one stop per notch (in Classic and
    // when everything fits it does nothing); the volumes change by click, drag and keys only (#182).
    Step on_wheel(WindowContext& ctx, int notches, render::Point at) override {
        const bool over = at.x >= at_.x && at.x < at_.x + size_.w && at.y >= at_.y && at.y < at_.y + size_.h;
        if (notches == 0 || !over || confirm_) {
            return Step::keep;
        }
        if (drop_ != Drop::none) {
            // A list that does not show every entry scrolls one entry per notch; a short one moves the marked entry.
            if (drop_rows_ < drop_count()) {
                drop_top_ = std::clamp(drop_top_ - notches, 0, drop_count() - drop_rows_);
                drop_cursor_ = std::clamp(drop_cursor_, drop_top_, drop_top_ + drop_rows_ - 1);
            } else {
                drop_cursor_ = std::clamp(drop_cursor_ - notches, 0, drop_count() - 1);
            }
            draw(ctx);
            return Step::keep;
        }
        scroll(ctx, -notches);
        return Step::keep;
    }

    void close(WindowContext& ctx) override {
        restore_background(ctx);
        close_fmt_windows(ctx);  // forgets the hit tables (nothing was drawn with draw_fmt)
    }

private:
    enum class Drop : std::uint8_t { none, format, resolution };

    // Graphics (#180): applies at once and starts BEHALTEN?; the screen follows in the next frame (on the map screen a
    // new canvas lays Optionen out again, opened with BEHALTEN?).
    void apply(WindowContext& ctx, const DisplaySettings& next) {
        sys_->apply_display(next);
        drop_ = Drop::none;
        build(ctx);
        draw(ctx);
        generation_ = sys_->display_generation();
    }

    Step on_confirm_event(WindowContext& ctx, std::uint16_t code) {
        bool keep = false;
        switch (code) {
            case kKeep:
            case 'j':
            case 'y':
                keep = true;
                break;
            case kUndo:
            case 'n':
            case ui::event::escape:
                break;
            default:
                return Step::keep;
        }
        OA4_LOG_INFO("app", "options: graphics {} (event {:#x})", keep ? "kept" : "undone", code);
        sys_->confirm_display(keep);
        build(ctx);
        draw(ctx);
        generation_ = sys_->display_generation();
        return Step::keep;
    }

    [[nodiscard]] int drop_count() const {
        return static_cast<int>(drop_ == Drop::format ? kDisplayFormats.size() : drop_sizes_.size());
    }

    // Opens the FORMAT or AUFLÖSUNG list, the current value marked.
    void open_drop(WindowContext& ctx, Drop which) {
        const DisplaySettings d = display_of(sys_->settings());
        drop_ = which;
        drop_sizes_.clear();
        if (which == Drop::format) {
            drop_cursor_ = static_cast<int>(std::ranges::find(kDisplayFormats, d.format) - kDisplayFormats.begin());
        } else {
            drop_sizes_.push_back({});  // AUTO
            for (const render::Size r : sys_->resolutions(d)) {
                drop_sizes_.push_back(r);
            }
            const auto it = std::ranges::find(drop_sizes_, listed_resolution(d.resolution, drop_sizes_));
            drop_cursor_ = static_cast<int>(it - drop_sizes_.begin());
        }
        // Rows: every entry when Optionen's visible height holds them, at most kDropMaxRows.
        const int count = drop_count();
        const int fit = (size_.h - 2 * kDropMargin - kDropFirstRow - kDropBottom + 1) / kDropPitch;
        drop_rows_ = std::max(1, std::min({count, kDropMaxRows, fit}));
        drop_top_ = std::clamp(drop_cursor_ - drop_rows_ / 2, 0, std::max(0, count - drop_rows_));
        // Over the button's column: below it when there is room, else above it, else as low as it fits.
        const render::Rect b =
            options_button_box(window_().records, which == Drop::format ? kOptionsFormat : kOptionsResolution);
        const std::int32_t h = kDropFirstRow + drop_rows_ * kDropPitch - 1 + kDropBottom;
        std::int32_t y = b.y - offset_ + b.h + 1;
        if (y + h > size_.h - kDropMargin) {
            y = b.y - offset_ - 1 - h;
        }
        if (y < kDropMargin) {
            y = std::max(kDropMargin, size_.h - kDropMargin - h);
        }
        drop_at_ = {b.x, y};
        drop_size_ = {kDropW, h};
        OA4_LOG_DEBUG("app", "options: {} list, {} entries in {} rows at ({}, {})",
                      which == Drop::format ? "format" : "resolution", count, drop_rows_, drop_at_.x, drop_at_.y);
        draw(ctx);
    }

    // Picks entry `i` of the open list and applies it (nothing when it is the current value).
    void pick(WindowContext& ctx, int i) {
        DisplaySettings next = display_of(sys_->settings());
        if (drop_ == Drop::format) {
            next.format = kDisplayFormats.at(static_cast<std::size_t>(i));
            // A size of the old shape is no choice of the new one: AUTO.
            next.resolution = listed_resolution(next.resolution, sys_->resolutions(next));
        } else {
            next.resolution = drop_sizes_.at(static_cast<std::size_t>(i));
        }
        apply(ctx, next);
    }

    Step on_drop_event(WindowContext& ctx, std::uint16_t code) {
        if (code == ui::event::escape) {
            drop_ = Drop::none;
            draw(ctx);
        } else if (code == kDropUp || code == kDropDown) {
            const int top = std::clamp(drop_top_ + (code == kDropUp ? -1 : 1), 0, drop_count() - drop_rows_);
            if (top != drop_top_) {
                drop_top_ = top;
                drop_cursor_ = std::clamp(drop_cursor_, drop_top_, drop_top_ + drop_rows_ - 1);
                draw(ctx);
            }
        } else if (code >= kDropRow && code < kDropRow + drop_rows_) {
            pick(ctx, drop_top_ + (code - kDropRow));
        }
        return Step::keep;
    }

    // The keys of a drop-down list (arrows, Home / End, Page Up / Down move the mark, Enter picks it) and of
    // BEHALTEN? (Enter = JA). Other keys stay for the poll (Esc, J / N / Y).
    void read_keys(WindowContext& ctx) {
        ui::InputRouter& in = ctx.desktop().input();
        while (const ui::KeyInput* k = in.peek_key()) {
            const bool plain = !k->shift_left && !k->shift_right && !k->ctrl && !k->alt;
            if (!plain || (drop_ == Drop::none && !(confirm_ && k->key == ui::Key::enter))) {
                return;
            }
            const int count = drop_count();
            int cursor = drop_cursor_;
            switch (k->key) {
                case ui::Key::up:
                    --cursor;
                    break;
                case ui::Key::down:
                    ++cursor;
                    break;
                case ui::Key::home:
                    cursor = 0;
                    break;
                case ui::Key::end:
                    cursor = count - 1;
                    break;
                case ui::Key::page_up:
                    cursor -= drop_rows_;
                    break;
                case ui::Key::page_down:
                    cursor += drop_rows_;
                    break;
                case ui::Key::enter:
                    break;
                default:
                    return;
            }
            const ui::KeyInput key = *k;
            static_cast<void>(in.take_key());
            if (key.key == ui::Key::enter) {
                if (confirm_) {
                    static_cast<void>(on_confirm_event(ctx, kKeep));
                } else {
                    pick(ctx, drop_cursor_);
                }
                return;
            }
            drop_cursor_ = std::clamp(cursor, 0, count - 1);
            drop_top_ = std::clamp(drop_top_, std::max(0, drop_cursor_ - drop_rows_ + 1), drop_cursor_);
            draw(ctx);
        }
    }

    void changed(WindowContext& ctx) {
        sys_->settings_changed();
        build(ctx);
        draw(ctx);
    }

    void restore_background(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        desk.stack().restore(desk.canvas(), kOptionsSaveId, at_.x, at_.y);
    }

    // Size and place of the window for the current canvas mode, its background saved, then drawn from the top.
    void place(WindowContext& ctx) {
        classic_ = sys_->settings().extras.classic_canvas;
        offset_ = 0;
        stop_ = 0;
        stops_.assign(1, 0);
        scrolls_ = false;
        if (classic_) {
            size_ = {kWidth, kOriginalHeight};
            at_ = sys_->menu_window_position(kMenuItem, size_);
        } else {
            const std::int32_t canvas_h = ctx.desktop().canvas().framebuffer().height();
            const std::int32_t h = std::clamp(settings_page_room(canvas_h), kMinHeight, kContentHeight);
            scrolls_ = h < kContentHeight;
            size_ = {scrolls_ ? kScrollWidth : kWidth, h};
            at_ = sys_->menu_window_position(0, size_);   // 0 = centred (#147)
            at_.y = settings_page_y(at_.y, canvas_h, h);  // above the bottom bar (#158)
        }
        build(ctx);
        if (!classic_) {
            make_stops();
        }
        OA4_LOG_DEBUG("app", "options: {} window {}x{} at ({}, {}), {} scroll stops", classic_ ? "Classic" : "remake",
                      size_.w, size_.h, at_.x, at_.y, stops_.size());
        set_hit_offset(at_);
        ui::Desktop& desk = ctx.desktop();
        {
            const ui::CursorPause pause(desk);
            desk.hover().clear(desk.canvas());
            desk.stack().save(desk.canvas(), kOptionsSaveId, at_.x, at_.y, size_.w, size_.h);
        }
        draw(ctx);
    }

    // The content rows a scroll step stops at: every bar row of the content lands 9 rows below the window's top, and
    // the end (the last row at the bottom).
    void make_stops() {
        const std::int32_t last = std::max(0, kContentHeight - size_.h);
        std::vector<std::int32_t> candidates{0};
        for (const formats::FmtRecord& r : window_().records) {
            if (r.type == 'D' && r.numbers.size() >= 2) {
                candidates.push_back(r.numbers[1] - kTop);
            }
        }
        std::ranges::sort(candidates);
        stops_.clear();
        for (const std::int32_t s : candidates) {
            if ((stops_.empty() || s > stops_.back()) && (s == 0 || s < last - kMinLastStep)) {
                stops_.push_back(s);
            }
        }
        if (last > 0) {
            stops_.push_back(last);
        }
    }

    // Moves the content by `steps` stops (> 0 = down), kept inside; redraws when it moved.
    void scroll(WindowContext& ctx, int steps) {
        if (!scrolls_) {
            return;
        }
        if (steps < 0 && offset_ > stops_[static_cast<std::size_t>(stop_)]) {
            ++steps;  // between two stops (after a drag): up goes to the one above
        }
        const int stop = std::clamp(stop_ + steps, 0, static_cast<int>(stops_.size()) - 1);
        if (stop == stop_ && offset_ == stops_[static_cast<std::size_t>(stop)]) {
            return;
        }
        stop_ = stop;
        offset_ = stops_[static_cast<std::size_t>(stop_)];
        OA4_LOG_DEBUG("app", "options: scrolled to content row {} (stop {})", offset_, stop_);
        draw(ctx);
    }

    // Shows the content from row `to` (a drag of the scroll thumb or a click on the track, #345), kept inside; the stop
    // is the last one at or above it, so the arrows go on from there.
    void scroll_to(WindowContext& ctx, std::int32_t to) {
        const std::int32_t row = std::clamp(to, 0, std::max(0, kContentHeight - size_.h));
        if (row == offset_) {
            return;
        }
        offset_ = row;
        stop_ = 0;
        while (stop_ + 1 < static_cast<int>(stops_.size()) && stops_[static_cast<std::size_t>(stop_ + 1)] <= offset_) {
            ++stop_;
        }
        draw(ctx);
    }

    // The section of a button id, -1 when `code` is none.
    [[nodiscard]] static int section_of(std::uint16_t code) {
        if (code < kExtraFirst || code >= kPictureFirst + kPictureModes) {
            return -1;
        }
        return std::min((code - kExtraFirst) / 2, kPictureSection);
    }

    // +-1 = music, +-2 = effects (sign = direction) for the - / + buttons and the keys; 0 = not a volume event.
    static int volume_delta(std::uint16_t code) {
        if (code >= kVolumeFirst && code < kVolumeFirst + 2 * kVolumeSections) {
            const int index = code - kVolumeFirst;
            return (index / 2 + 1) * (index % 2 == 0 ? -1 : 1);
        }
        switch (code) {
            case '-':
                return -1;
            case '+':
            case '=':
                return 1;
            case ',':
            case '<':
                return -2;
            case '.':
            case '>':
                return 2;
            default:
                return 0;
        }
    }

    static int volume(const Settings& s, bool music) { return music ? s.music_volume : s.effects_volume; }

    // Sets a volume (kept within 0..100); false when it did not change.
    static bool set_volume(Settings& s, bool music, int value) {
        int& v = music ? s.music_volume : s.effects_volume;
        const int before = v;
        v = std::clamp(value, 0, 100);
        return v != before;
    }

    // The cells and ticks of slider `k` on `canvas` (content rows), like Spieltakt's (windows/speed.cpp).
    static void draw_slider(ui::Canvas& canvas, int k, int value, int hot_cell) {
        const std::int32_t y = kOptionsVolumeY + k * kOptionsVolumePitch + 15;
        const int chosen = std::clamp(value, 0, 100) / kCellStep;
        const std::uint8_t knob = value <= 0 ? kKnobOff : kKnob;
        for (int i = 0; i < kCells; ++i) {
            const std::int32_t x = kCellX + kCellPitch * i;
            const bool on = i == chosen;
            canvas.box(x, y, x + kCellW - 1, y + kCellH - 1, on ? knob : i == hot_cell ? sysui::kSliderHot : kCellFill);
            const std::int32_t tick_rows = on || i % 5 == 0 ? 3 : 2;
            canvas.box(x + 1, y + kCellH + 2, x + 1, y + kCellH + 1 + tick_rows, on ? knob : kCellFill);
        }
    }

    [[nodiscard]] const formats::FmtWindow& window_() const { return layout_->windows().front(); }

    static void set_extra(Settings& s, int section, bool left) {
        Extras& x = s.extras;
        switch (kSections.at(static_cast<std::size_t>(section))) {
            case Section::language:
                s.language = left ? Language::de : Language::en;
                break;
            case Section::smooth_scrolling:
                x.smooth_scrolling = left;
                break;
            case Section::edge_scrolling:
                x.edge_scrolling = left;
                break;
            case Section::wheel:
                x.wheel = left ? WheelMode::zoom : WheelMode::scroll;
                break;
            case Section::drag_scrolling:
                x.drag_scrolling = left;
                break;
            case Section::ghost_preview:
                x.ghost_preview = left;
                break;
            case Section::one_click_messages:
                x.one_click_messages = left;
                break;
            case Section::right_click_menu:
                x.right_click_closes_menu = left;
                break;
            case Section::mux_videos:
                s.mux_videos = left;
                break;
            case Section::news_animations:
                // The original's /NV as a setting; Classic leaves it alone (the vanilla original plays them).
                s.news_videos = left;
                break;
            case Section::mouse_confine:
                s.mouse_confine = left;
                break;
            case Section::better_menus:
                x.better_menus = left;
                break;
            case Section::pictures:
                break;  // four buttons of their own, see on_event
        }
    }

    // True when section `k`'s left button (EIN / DEUTSCH / ZOOM) is the chosen one.
    [[nodiscard]] static bool extra_on(const Settings& s, Language lang, Section k) {
        const Extras& e = s.extras;
        switch (k) {
            case Section::language:
                return lang == Language::de;
            case Section::smooth_scrolling:
                return e.smooth_scrolling;
            case Section::edge_scrolling:
                return e.edge_scrolling;
            case Section::wheel:
                return e.wheel == WheelMode::zoom;
            case Section::drag_scrolling:
                return e.drag_scrolling;
            case Section::ghost_preview:
                return e.ghost_preview;
            case Section::one_click_messages:
                return e.one_click_messages;
            case Section::right_click_menu:
                return e.right_click_closes_menu;
            case Section::mux_videos:
                return s.mux_videos;
            case Section::mouse_confine:
                return s.mouse_confine;
            case Section::better_menus:
                return e.better_menus;
            case Section::pictures:
                return true;  // chosen by mode, see build()
            case Section::news_animations:
                break;
        }
        return s.news_videos;
    }

    // The records: the original's window; outside Classic the Modern layout of the whole content (options_layout.hpp)
    // in one window of the whole content's height.
    void build(WindowContext& ctx) {
        const formats::A4Fmt* fmt = ctx.desktop().resources().fmt;
        std::vector<formats::FmtRecord> records;
        if (fmt != nullptr && fmt->windows().size() > kOptionsWindow) {
            const formats::FmtWindow& w = fmt->window(kOptionsWindow);
            if (w.width == kWidth && w.height == kOriginalHeight) {
                records = w.records;
            }
        }
        if (records.empty()) {
            records = options_builtin_records();
        }
        const Language lang = ctx.language();
        const Settings& s = sys_->settings();
        // Chosen buttons by hit index.
        chosen_ = {static_cast<std::size_t>(s.hour12 ? kClock12 : kClock24) - 1000,
                   static_cast<std::size_t>(kMusicFirst + sys_->ui_state().music_mode) - 1000,
                   static_cast<std::size_t>(sys_->ui_state().grid ? kGridOn : kGridOff) - 1000,
                   static_cast<std::size_t>(s.quick_menu ? kQuickOn : kQuickOff) - 1000,
                   static_cast<std::size_t>(s.messages ? kMessagesOn : kMessagesOff) - 1000,
                   static_cast<std::size_t>(s.day_night ? kDayNightOn : kDayNightOff) - 1000};
        if (classic_) {
            set_layout(std::move(records), kWidth, kOriginalHeight);
            return;
        }
        for (int k = 0; k < kExtraSections; ++k) {
            const bool on = extra_on(s, lang, kSections[static_cast<std::size_t>(k)]);
            const int offset = k == kPictureSection ? static_cast<int>(picture_mode(s.extras)) : (on ? 0 : 1);
            chosen_.push_back(static_cast<std::size_t>(kExtraFirst - 1000 + 2 * k + offset));
        }
        chosen_.push_back(static_cast<std::size_t>(s.fullscreen ? kOptionsFullscreen : kOptionsWindowed) - 1000);
        OptionsView view{.auto_pause = s.extras.auto_pause_messages,
                         .colour_blind = s.extras.colour_blind,
                         .larger_text = s.extras.larger_text,
                         .language_pack_name = {},
                         .record_replays = s.record_replays,
                         .music_source = s.music_source};
        if (!s.language_pack.empty()) {
            const std::vector<LanguagePackInfo> packs = sys_->language_packs();
            const auto at = std::ranges::find(packs, s.language_pack, &LanguagePackInfo::code);
            view.language_pack_name = at != packs.end() ? at->name : to_pack_text(s.language_pack);
        }
        set_layout(options_modern_records(std::move(records), lang, display_of(s), s.autosave, view), size_.w,
                   kContentHeight);
    }

    void set_layout(std::vector<formats::FmtRecord> records, std::int32_t width, std::int32_t height) {
        layout_ = std::make_unique<formats::A4Fmt>(
            std::vector<formats::FmtWindow>{formats::FmtWindow{.id = kOptionsWindow,
                                                               .width = static_cast<std::uint32_t>(width),
                                                               .height = static_cast<std::uint32_t>(height),
                                                               .offset = 0,
                                                               .records = std::move(records)}});
    }

    [[nodiscard]] ui::ScrollColumn scroll_column() const {
        const std::int32_t down_y = size_.h - kScrollMargin - 21;
        return {.up = {kScrollX, kScrollMargin, 13, 21},
                .down = {kScrollX, down_y, 13, 21},
                .track = {kScrollX, kScrollMargin + 21, 13, down_y - kScrollMargin - 21}};
    }

    // Draws the window and replaces its hit table. Classic: the original's window straight onto the screen. Otherwise
    // the whole content is drawn off screen and its rows offset_.. are copied inside the window's frame; the hit boxes
    // move with them and are cut to the visible rows (a box out of sight is dropped).
    void draw(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        const ui::FmtRenderer renderer(*layout_, desk.resources().fonts);
        const ui::FmtDrawOptions options = sysui::window_options(ctx);
        if (classic_) {
            ui::DrawnWindow drawn = renderer.draw(desk.canvas(), 0, at_.x, at_.y, options);
            set_hit_table(std::move(drawn.hits));
            for (const std::size_t index : chosen_) {
                sysui::paint_chosen(desk.canvas(), desk.resources().fonts, window_(), at_, index);
            }
            return;
        }
        content_.resize({size_.w, kContentHeight});
        ui::Canvas off(content_);
        ui::DrawnWindow drawn = renderer.draw(off, 0, 0, 0, options);
        for (const std::size_t index : chosen_) {
            sysui::paint_chosen(off, desk.resources().fonts, window_(), {0, 0}, index);
        }
        const Settings& s = sys_->settings();
        draw_slider(off, 0, s.music_volume, hot_ == 0 ? hot_cell_ : -1);
        draw_slider(off, 1, s.effects_volume, hot_ == 1 ? hot_cell_ : -1);
        for (const std::uint16_t id : {kOptionsFormat, kOptionsResolution}) {
            draw_drop_arrow(off, options_button_box(window_().records, id));
        }
        // The frame of the visible window (outline and corner pixels), then the content inside it.
        const formats::A4Fmt frame(
            std::vector<formats::FmtWindow>{formats::FmtWindow{.id = kOptionsWindow,
                                                               .width = static_cast<std::uint32_t>(size_.w),
                                                               .height = static_cast<std::uint32_t>(size_.h),
                                                               .offset = 0,
                                                               .records = {}}});
        ui::FmtRenderer(frame, desk.resources().fonts).draw(desk.canvas(), 0, at_.x, at_.y, options);
        ui::Canvas& canvas = desk.canvas();
        const std::int32_t first = 1;
        const std::int32_t last = size_.h - 2;  // inside the outline
        for (std::int32_t y = first; y <= last; ++y) {
            const std::span<const std::uint8_t> row = std::as_const(content_).row(y + offset_);
            for (std::int32_t x = 2; x <= size_.w - 3; ++x) {
                canvas.pixel(at_.x + x, at_.y + y, row[static_cast<std::size_t>(x)]);
            }
        }
        ui::HitTable hits;
        for (ui::HitEntry e : drawn.hits) {
            if (e.kind != ui::kHitOffset) {
                continue;  // the end entry is added again below
            }
            e.y1 -= offset_;
            e.y2 -= offset_;
            if (e.y2 < first || e.y1 > last) {
                continue;
            }
            e.y1 = std::max(e.y1, first);
            e.y2 = std::min(e.y2, last);
            hits.push_back(e);
        }
        // The slider cells (a press starts a drag, see on_poll); only a slider wholly in view takes clicks.
        for (int k = 0; k < kVolumeSections; ++k) {
            const std::int32_t gy = kOptionsVolumeY + k * kOptionsVolumePitch + 15 - offset_;
            if (gy < first || gy + kCellH - 1 > last) {
                continue;
            }
            hits.push_back(volume_slider(gy).grid(k == 0 ? kMusicGrid : kEffectsGrid, true));
        }
        hits.push_back(ui::HitEntry{});
        if (scrolls_) {
            ui::add_scroll_column_hits(hits, scroll_column(), kScrollUp, kScrollDown);
        }
        set_hit_table(std::move(hits));
        if (scrolls_) {
            ui::draw_scroll_column(desk, at_, scroll_column(), static_cast<std::size_t>(offset_),
                                   static_cast<std::size_t>(size_.h), static_cast<std::size_t>(kContentHeight),
                                   drag_scroll_.thumb_held());
        }
        // Over the content and alone in the hit table: BEHALTEN? (modal), else an open drop-down list.
        const std::optional<int> seconds = sys_->display_confirm_seconds();
        confirm_ = seconds.has_value();
        if (confirm_) {
            drop_ = Drop::none;
            draw_confirm(ctx, *seconds);
        } else if (drop_ != Drop::none) {
            draw_drop(ctx);
        }
    }

    // The small arrow of a drop-down button: 7, 5, 3, 1 black pixels in rows 7..10 of the 18-row button.
    static void draw_drop_arrow(ui::Canvas& canvas, render::Rect b) {
        if (b.w <= 0) {
            return;
        }
        const std::int32_t x = b.x + b.w - kDropArrowInset - 7;
        for (std::int32_t r = 0; r < 4; ++r) {
            canvas.box(x + r, b.y + 7 + r, x + 6 - r, b.y + 7 + r, ui::colour::black);
        }
    }

    // A window drawn in memory at `pos` (Optionen relative): its pixels copied to the screen, its boxes (ids 1000 + i)
    // as `first_id` + i, moved to `pos`, in a table of their own.
    ui::HitTable draw_overlay(WindowContext& ctx, std::vector<formats::FmtRecord> records, render::Size size,
                              render::Point pos, std::uint16_t first_id, std::size_t chosen = SIZE_MAX) {
        ui::Desktop& desk = ctx.desktop();
        const formats::A4Fmt fmt(
            std::vector<formats::FmtWindow>{formats::FmtWindow{.id = kOptionsWindow,
                                                               .width = static_cast<std::uint32_t>(size.w),
                                                               .height = static_cast<std::uint32_t>(size.h),
                                                               .offset = 0,
                                                               .records = std::move(records)}});
        const ui::FmtRenderer renderer(fmt, desk.resources().fonts);
        const render::Point at{at_.x + pos.x, at_.y + pos.y};
        ui::DrawnWindow drawn = renderer.draw(desk.canvas(), 0, at.x, at.y, sysui::window_options(ctx));
        if (chosen != SIZE_MAX) {
            sysui::paint_chosen(desk.canvas(), desk.resources().fonts, fmt.windows().front(), at, chosen);
        }
        ui::HitTable hits;
        for (ui::HitEntry e : drawn.hits) {
            if (e.kind != ui::kHitOffset) {
                continue;
            }
            e.id = first_id + (e.id - 1000);
            e.x1 += pos.x;
            e.x2 += pos.x;
            e.y1 += pos.y;
            e.y2 += pos.y;
            hits.push_back(e);
        }
        hits.push_back(ui::HitEntry{});
        return hits;
    }

    void draw_confirm(WindowContext& ctx, int seconds) {
        const Language lang = ctx.language();
        const render::Size c = kConfirmSize;
        const render::Point pos{(size_.w - c.w) / 2, (size_.h - c.h) / 2};
        const std::int32_t button_w = (c.w - 40) / 2;
        std::vector<formats::FmtRecord> records{
            rec('B', {16, 34, button_w, kButtonH}, text(Text::answer_yes, lang)),
            rec('B', {c.w - 16 - button_w, 34, button_w, kButtonH}, text(Text::answer_no, lang))};
        set_hit_table(draw_overlay(ctx, std::move(records), c, pos, kKeep));
        // The question in the large font (ASC16L), centred.
        const std::string question = fill_text(text(Text::keep_display, lang), {std::to_string(seconds)});
        ui::Desktop& desk = ctx.desktop();
        if (desk.resources().fonts.asc16l != nullptr) {
            const auto w = static_cast<std::int32_t>(question.size()) * 8;
            ui::draw_text16(desk.canvas(), *desk.resources().fonts.asc16l, question, at_.x + pos.x + (c.w - w) / 2,
                            at_.y + pos.y + 11, ui::colour::black);
        }
    }

    void draw_drop(WindowContext& ctx) {
        const Language lang = ctx.language();
        const int count = drop_count();
        const bool scrolls = drop_rows_ < count;
        const std::int32_t row_w = drop_size_.w - 16 - (scrolls ? kDropScrollW + 7 : 0);
        const std::string caption =
            to_small_text(text(drop_ == Drop::format ? Text::display_format : Text::resolution, lang));
        std::vector<formats::FmtRecord> records{
            rec('D', {8, kTop, drop_size_.w - 16, kBarH}),
            rec('6', {8 + std::max(4, (drop_size_.w - 16 - caption_width(caption)) / 2), kTop + 3}, caption)};
        for (int r = 0; r < drop_rows_; ++r) {
            const auto i = static_cast<std::size_t>(drop_top_ + r);
            const std::string label = drop_ == Drop::format ? std::string(format_label(kDisplayFormats.at(i)))
                                                            : resolution_label(drop_sizes_.at(i));
            records.push_back(rec('B', {8, kDropFirstRow + kDropPitch * r, row_w, kButtonH}, label));
        }
        // The marked entry (the current value, or where the keys moved the mark) green like a chosen button.
        const int marked = drop_cursor_ - drop_top_;
        ui::HitTable hits =
            draw_overlay(ctx, std::move(records), drop_size_, drop_at_, kDropRow,
                         marked >= 0 && marked < drop_rows_ ? static_cast<std::size_t>(marked) : SIZE_MAX);
        if (scrolls) {
            const std::int32_t x = drop_size_.w - 8 - kDropScrollW;
            const std::int32_t down_y = drop_size_.h - kDropBottom - 21;
            const ui::ScrollColumn column{.up = {x, kDropFirstRow, kDropScrollW, 21},
                                          .down = {x, down_y, kDropScrollW, 21},
                                          .track = {x, kDropFirstRow + 21, kDropScrollW, down_y - kDropFirstRow - 21}};
            const ui::ScrollColumn moved{
                .up = {column.up.x + drop_at_.x, column.up.y + drop_at_.y, column.up.w, column.up.h},
                .down = {column.down.x + drop_at_.x, column.down.y + drop_at_.y, column.down.w, column.down.h},
                .track = {column.track.x + drop_at_.x, column.track.y + drop_at_.y, column.track.w, column.track.h}};
            drop_column_ = column;
            ui::add_scroll_column_hits(hits, moved, kDropUp, kDropDown);
            ui::draw_scroll_column(ctx.desktop(), {at_.x + drop_at_.x, at_.y + drop_at_.y}, column,
                                   static_cast<std::size_t>(drop_top_), static_cast<std::size_t>(drop_rows_),
                                   static_cast<std::size_t>(count), drop_drag_.thumb_held());
        }
        set_hit_table(std::move(hits));
    }

    SystemServices* sys_ = nullptr;
    render::Point at_{};
    render::Size size_{};
    bool classic_ = false;             // the window is the original's alone (Classic canvas)
    bool scrolls_ = false;             // the content is taller than the window: scroll column shown
    std::int32_t offset_ = 0;          // first content row shown
    int stop_ = 0;                     // index of offset_ in stops_
    std::vector<std::int32_t> stops_;  // content rows a scroll step stops at
    render::Framebuffer8 content_;     // the whole content, drawn off screen
    std::unique_ptr<formats::A4Fmt> layout_;
    std::vector<std::size_t> chosen_;
    int hot_ = -1;                     // the slider under the pointer (or dragged), -1 none (#408)
    int hot_cell_ = -1;                // and its cell
    sysui::SliderDrag drag_;           // the slider being dragged: 0 music, 1 effects
    ui::ScrollTrackDrag drag_scroll_;  // the mouse on the page's scroll track (#345)
    ui::ScrollTrackDrag drop_drag_;    // ... and on an open drop-down list's
    ui::ScrollColumn drop_column_{};   // that list's column, relative to drop_at_
    // Graphics (#180).
    bool confirm_ = false;                  // BEHALTEN? is shown (it alone takes clicks)
    std::uint64_t generation_ = 0;          // SystemServices::display_generation() when last drawn
    Drop drop_ = Drop::none;                // the open drop-down list
    std::vector<render::Size> drop_sizes_;  // AUFLÖSUNG's entries, AUTO ({}) first
    int drop_cursor_ = 0;                   // the marked entry
    int drop_top_ = 0;                      // the entry in the first row
    int drop_rows_ = 0;                     // rows shown
    render::Point drop_at_{};               // the list's top-left, Optionen relative
    render::Size drop_size_{};
};

}  // namespace

std::unique_ptr<GameWindow> options(const WindowEntry& /*entry*/) {
    return std::make_unique<OptionsWindow>();
}

}  // namespace factory
}  // namespace oa4::app
