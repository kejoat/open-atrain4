// Optionen, window 93 (ui.md 17): the original's 408 x 200 window verbatim (ZEITANZEIGE, MUSIK, RASTER, SYMBOLLEISTE,
// NACHRICHT, TAG/NACHT; chosen button green with white text). In the Classic canvas that is all. Otherwise (Modern,
// issue #147) the window is centred on the screen and ordered by use: MUSIK with the volume sliders below it on the
// left; ZEITANZEIGE, RASTER, SYMBOLLEISTE, TAG/NACHT and SPRACHE in the right column; then, in rows of two, NACHRICHT
// and the remake's own options (build preview, wheel, one-click messages, right click closes the sub-menu, the
// scrollings, the videos and news animations). The rule-changing extras are on the SPIELREGELN page (#101), the Börse
// refresh is a fix (#100). Should the content not fit the canvas, the window scrolls as a whole with one scroll column
// along its full height (issue #36): arrows, or the mouse wheel anywhere over the window. The content is drawn off
// screen and the visible slice is copied into the window. The records come from the player's A4.FMT; without window 93
// there (tests) the built-in copy of the German file below is used. Hit ids are 1000 + record index, so the original's
// buttons keep the ids of the original wherever they are drawn (economy.md 13.1: 0x3E8 / 0x3E9 clock, 0x3EA..0x3EE
// music, 0x3EF.. grid, SYMBOLLEISTE, message, day and night).
#include <algorithm>
#include <array>
#include <cstdlib>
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
// The pictures row is the fourth row; the cells after it follow in rows of two.
constexpr int kLastRestRow = (kRestCells - kCellsAbovePictures - 1) / 2 + kCellsAbovePictures / 2 + 1;
static_assert(kRestY + kRestPitch * kLastRestRow + kBarH + 2 + kButtonH + 11 == kOptionsContentHeight);
constexpr std::int32_t kRowW = 2 * kColumnW + kColumnGap;                            // both columns: x 8 .. 399
constexpr std::array<std::int32_t, kPictureModes> kPictureButtonW{158, 78, 78, 78};  // "BMP (CLASSIC)" needs 118

Place rest_cell(int cell) {
    const int slot = cell < kCellsAbovePictures ? cell : cell + 2;  // the pictures row takes slots 6 and 7
    return {kLeftX + (slot % 2) * (kColumnW + kColumnGap), kRestY + kRestPitch * (slot / 2), kColumnW, kBarH + 2};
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

std::vector<formats::FmtRecord> options_modern_records(std::vector<formats::FmtRecord> records, Language lang) {
    if (!options_records_match(records)) {
        OA4_LOG_WARN("app", "options: window 93 of A4.FMT has another shape ({} records); the built-in copy is used",
                     records.size());
        records = options_builtin_records();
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
// cells of 3 x 17 rows, 4 apart, cell c = volume 2 c, the chosen one black (0xCC at 0 = off), ticks below. A click or a
// drag sets a cell, the arrows step one cell, the wheel over a slider one cell per notch; the keys - / + (music) and
// , / . (effects) step 10.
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
constexpr std::int32_t kContentHeight = kOptionsContentHeight;
// The window outside Classic *(#147, #158)*: centred on the screen, the whole content when settings_page_room() has
// room for it (canvases of 563 rows or more); else as tall as that room with the scroll column (the look of the list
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
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        Settings& s = sys_->settings();
        SystemUiState& u = sys_->ui_state();
        switch (code) {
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
                    dragging_ = music ? 0 : 1;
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

    // A drag that started on a slider cell follows the mouse while the left button stays down.
    void on_poll(WindowContext& ctx) override {
        if (dragging_ < 0) {
            return;
        }
        const ui::InputRouter& in = ctx.desktop().input();
        if (!in.left_down()) {
            dragging_ = -1;
            return;
        }
        const int cell = std::clamp((in.position().x - at_.x - kCellX) / kCellPitch, 0, kCells - 1);
        if (set_volume(sys_->settings(), dragging_ == 0, kCellStep * cell)) {
            changed(ctx);
        }
    }
    // The wheel over a volume slider steps it one cell per notch (> 0 = up = louder); anywhere else over the window it
    // scrolls the whole content one stop per notch (in Classic and when everything fits it does nothing).
    Step on_wheel(WindowContext& ctx, int notches, render::Point at) override {
        const bool over = at.x >= at_.x && at.x < at_.x + size_.w && at.y >= at_.y && at.y < at_.y + size_.h;
        if (notches == 0 || !over) {
            return Step::keep;
        }
        if (const int k = slider_at(at); k >= 0) {
            Settings& s = sys_->settings();
            if (set_volume(s, k == 0, volume(s, k == 0) + notches * kCellStep)) {
                changed(ctx);
            }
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
        const int stop = std::clamp(stop_ + steps, 0, static_cast<int>(stops_.size()) - 1);
        if (stop == stop_) {
            return;
        }
        stop_ = stop;
        offset_ = stops_[static_cast<std::size_t>(stop_)];
        OA4_LOG_DEBUG("app", "options: scrolled to content row {} (stop {})", offset_, stop_);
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

    // The slider (0 = music, 1 = effects) whose cells or ticks are at window point `p`, -1 for none (Classic: none).
    [[nodiscard]] int slider_at(render::Point p) const {
        if (classic_ || p.x < at_.x + kVolumeX || p.x >= at_.x + kVolumeX + kVolumeW) {
            return -1;
        }
        for (int k = 0; k < kVolumeSections; ++k) {
            const std::int32_t top = at_.y + kOptionsVolumeY + k * kOptionsVolumePitch + 15 - offset_;
            if (p.y >= top && p.y < top + kCellH + 5) {
                return k;
            }
        }
        return -1;
    }

    // The cells and ticks of slider `k` on `canvas` (content rows), like Spieltakt's (windows/speed.cpp).
    static void draw_slider(ui::Canvas& canvas, int k, int value) {
        const std::int32_t y = kOptionsVolumeY + k * kOptionsVolumePitch + 15;
        const int chosen = std::clamp(value, 0, 100) / kCellStep;
        const std::uint8_t knob = value <= 0 ? kKnobOff : kKnob;
        for (int i = 0; i < kCells; ++i) {
            const std::int32_t x = kCellX + kCellPitch * i;
            const bool on = i == chosen;
            canvas.box(x, y, x + kCellW - 1, y + kCellH - 1, on ? knob : kCellFill);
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
        set_layout(options_modern_records(std::move(records), lang), size_.w, kContentHeight);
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
        draw_slider(off, 0, s.music_volume);
        draw_slider(off, 1, s.effects_volume);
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
            ui::HitEntry g;
            g.kind = k == 0 ? kMusicGrid : kEffectsGrid;
            g.columns = kCells;
            g.cell_w = kCellW;
            g.gap_x = kCellPitch - kCellW;
            g.rows = 1;
            g.cell_h = kCellH;
            g.x0 = kCellX;
            g.y0 = gy;
            hits.push_back(g);
        }
        hits.push_back(ui::HitEntry{});
        if (scrolls_) {
            ui::add_scroll_column_hits(hits, scroll_column(), kScrollUp, kScrollDown);
        }
        set_hit_table(std::move(hits));
        if (scrolls_) {
            ui::draw_scroll_column(desk, at_, scroll_column(), static_cast<std::size_t>(offset_),
                                   static_cast<std::size_t>(size_.h), static_cast<std::size_t>(kContentHeight));
        }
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
    int dragging_ = -1;  // the slider being dragged (0 music, 1 effects), -1 none
};

}  // namespace

std::unique_ptr<GameWindow> options(const WindowEntry& /*entry*/) {
    return std::make_unique<OptionsWindow>();
}

}  // namespace factory
}  // namespace oa4::app
