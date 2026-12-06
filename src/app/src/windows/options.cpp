// Optionen, window 93 (ui.md 17): the original's 408 x 200 window verbatim (ZEITANZEIGE, MUSIK, RASTER, SYMBOLLEISTE,
// NACHRICHT, TAG/NACHT; chosen button green with white text), then a rule and the remake's own options in the same
// look: a list of on/off sections (language, canvas, scrolling, build preview, auto-connect of slopes, super project
// on the main map, title edge fill, one-click messages, the full System button, right click closes the sub-menu, build
// over, super-project build over) that shows three rows of two and scrolls with the arrows of its scroll column or the
// mouse wheel, then the volume row. The window keeps the height it had with three rows (364), so it stays at the
// original's place below the menu row in the Classic canvas *(decided by Claude, pending owner review)*. The records
// come from the player's A4.FMT; without window 93 there (tests) the built-in copy of the German file below is used. Hit
// ids are 1000 + record index, so the original's buttons keep the ids of the original (economy.md 13.1: 0x3E8 / 0x3E9
// clock, 0x3EA..0x3EE music, 0x3EF.. grid, SYMBOLLEISTE, message, day and night).
#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "factories.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/title_flow.hpp"
#include "system_widgets.hpp"

namespace oa4::app::factory {
namespace {

constexpr std::uint32_t kOptionsWindow = 93;
constexpr std::int32_t kOptionsSaveId = 2003;
constexpr std::int32_t kWidth = 408;
constexpr std::int32_t kOriginalHeight = 200;
constexpr std::uint16_t kMenuItem = 0xA3;

// The remake's sections below a rule: rows of two columns, 37 apart (bar 13 + 2 + buttons 18 + 4); three rows are
// shown, the scroll column right of them moves the list by one row.
constexpr std::int32_t kRuleY = 200;
constexpr std::int32_t kExtrasY = 209;
constexpr std::int32_t kExtrasPitch = 37;
constexpr std::int32_t kExtraColumnW = 186;
constexpr std::int32_t kExtraColumnGap = 4;
constexpr int kExtraSections = 15;  // the last two (build over, super-project build over) change rules
constexpr int kExtraRows = (kExtraSections + 1) / 2;
constexpr int kVisibleRows = 3;
constexpr int kVisibleSections = 2 * kVisibleRows;
constexpr std::int32_t kListBottom = kExtrasY + kExtrasPitch * kVisibleRows - 4;  // below the last shown buttons
// The scroll column (the look of the list windows' column, ui.md 5.4), right of the two columns, rows 209..315.
constexpr ui::ScrollColumn kScroll{.up = {387, kExtrasY, 13, 21},
                                   .down = {387, kListBottom - 21, 13, 21},
                                   .track = {387, kExtrasY + 21, 13, kListBottom - kExtrasY - 42}};
constexpr std::uint16_t kScrollUp = 1100;
constexpr std::uint16_t kScrollDown = 1101;
// The row below the list holds the volumes (Settings::music_volume / effects_volume, 0..100, 0 = off;
// settings_changed() hands them to the sound board and saves): a caption, then a - button, the value and a + button,
// in two columns of 192. Keys: - / + (music) and , / . (effects); the mouse wheel over a volume's section turns it.
constexpr std::int32_t kColumnW = 192;
constexpr std::int32_t kVolumeY = kExtrasY + kExtrasPitch * kVisibleRows;
constexpr std::int32_t kExtrasBottom = 11;
constexpr int kVolumeSections = 2;
constexpr int kVolumeStep = 10;
constexpr std::int32_t kStepButtonW = 56;
constexpr std::int32_t kValueH = 18;
constexpr std::int32_t kHeight = kVolumeY + 15 + kValueH + kExtrasBottom;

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
// The remake's buttons: the volumes first (their ids do not move when the list scrolls), then the shown sections.
constexpr std::uint16_t kVolumeFirst = 1015;                               // music -, music +, effects -, effects +
constexpr std::uint16_t kExtraFirst = kVolumeFirst + 2 * kVolumeSections;  // shown slot k: + 2 k (left), + 2 k + 1

formats::FmtRecord rec(char type, std::vector<std::int32_t> numbers, std::string text = {}) {
    formats::FmtRecord r;
    r.type = type;
    r.kind = formats::fmt_kind_of(type);
    r.numbers = std::move(numbers);
    r.text = std::move(text);
    return r;
}

// Window 93 of the German CD's A4.FMT (ui.md 17); glyph letters: f = Ae, h = Ue.
std::vector<formats::FmtRecord> builtin_original() {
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

std::int32_t caption_width(const std::string& s) {
    std::int32_t w = 0;
    for (const char ch : s) {
        w += ch == ' ' ? 4 : 9;  // ASC08L advance (ui.md 2.3)
    }
    return w;
}

struct ExtraSection {
    Text caption;
    bool on;  // chosen = left (EIN / DEUTSCH)
    Text left;
    Text right;
};

class OptionsWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        sys_ = ctx.system();
        if (sys_ == nullptr) {
            OA4_LOG_ERROR("app", "options window: the app offers no System services");
            return Step::close;
        }
        build(ctx);
        at_ = sys_->menu_window_position(kMenuItem, {kWidth, kHeight});
        sys_->cover_system_menu();
        set_hit_offset(at_);
        ui::Desktop& desk = ctx.desktop();
        {
            const ui::CursorPause pause(desk);
            desk.hover().clear(desk.canvas());
            desk.stack().save(desk.canvas(), kOptionsSaveId, at_.x, at_.y, kWidth, kHeight);
        }
        draw(ctx);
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
                    set_extra(s, section, (code - kExtraFirst) % 2 == 0);
                } else if (const int delta = volume_delta(code); delta != 0) {
                    step_volume(s, delta > 0 ? kVolumeStep : -kVolumeStep, std::abs(delta) == 1);
                } else {
                    return Step::keep;
                }
                break;
        }
        OA4_LOG_INFO("app", "option button {} pressed", code);
        changed(ctx);
        return Step::keep;
    }

    // The wheel over a volume's section (caption, - / value / +) turns that volume; over the list of the remake's
    // sections (scroll column included) it scrolls the list by one row per notch; elsewhere it does nothing.
    Step on_wheel(WindowContext& ctx, int notches, render::Point at) override {
        const std::int32_t x = at.x - at_.x - 8;
        const std::int32_t list_y = at.y - at_.y - kExtrasY;
        if (notches != 0 && list_y >= 0 && list_y < kListBottom - kExtrasY && x >= 0 && x < kWidth - 16) {
            scroll(ctx, -notches);
            return Step::keep;
        }
        const std::int32_t y = at.y - at_.y - kVolumeY;
        if (notches == 0 || y < 0 || y >= 15 + kValueH || x < 0 || x >= 2 * kColumnW + 8) {
            return Step::keep;
        }
        const bool music = x < kColumnW + 4;
        Settings& s = sys_->settings();
        const int before = music ? s.music_volume : s.effects_volume;
        step_volume(s, notches * kVolumeStep, music);
        if ((music ? s.music_volume : s.effects_volume) != before) {
            changed(ctx);
        }
        return Step::keep;
    }

    void close(WindowContext& ctx) override {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        desk.stack().restore(desk.canvas(), kOptionsSaveId, at_.x, at_.y);
        close_fmt_windows(ctx);  // forgets the hit tables (nothing was drawn with draw_fmt)
    }

private:
    void changed(WindowContext& ctx) {
        sys_->settings_changed();
        build(ctx);
        draw(ctx);
    }

    // Moves the list by `rows` (> 0 = down), kept inside the sections; redraws when it moved.
    void scroll(WindowContext& ctx, int rows) {
        const int top = std::clamp(top_row_ + rows, 0, kExtraRows - kVisibleRows);
        if (top == top_row_) {
            return;
        }
        top_row_ = top;
        OA4_LOG_DEBUG("app", "options: remake sections scrolled to row {}", top_row_);
        build(ctx);
        draw(ctx);
    }

    // The section of a shown slot's button id, -1 when `code` is none (or the slot is empty).
    [[nodiscard]] int section_of(std::uint16_t code) const {
        if (code < kExtraFirst || code >= kExtraFirst + 2 * kVisibleSections) {
            return -1;
        }
        const int section = 2 * top_row_ + (code - kExtraFirst) / 2;
        return section < kExtraSections ? section : -1;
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

    static void step_volume(Settings& s, int delta, bool music) {
        int& v = music ? s.music_volume : s.effects_volume;
        v = std::clamp(v + delta, 0, 100);
    }

    [[nodiscard]] const formats::FmtWindow& window_() const { return layout_->windows().front(); }

    static void set_extra(Settings& s, int section, bool left) {
        Extras& x = s.extras;
        switch (section) {
            case 0:
                s.language = left ? Language::de : Language::en;
                break;
            case 1:
                // The Classic canvas is the vanilla reference: choosing it turns the ghost preview, the title edge
                // fill and the comfort options off, leaving it turns them on.
                x.classic_canvas = left;
                x.ghost_preview = !left;
                x.title_edge_fill = !left;
                x.one_click_messages = !left;
                x.full_system_button = !left;
                x.right_click_closes_menu = !left;
                break;
            case 2:
                x.smooth_scrolling = left;
                break;
            case 3:
                x.edge_scrolling = left;
                break;
            case 4:
                x.wheel = left ? WheelMode::zoom : WheelMode::scroll;
                break;
            case 5:
                x.drag_scrolling = left;
                break;
            case 6:
                x.ghost_preview = left;
                break;
            case 7:
                x.auto_connect = left;
                break;
            case 8:
                x.project_map = left;
                break;
            case 9:
                x.title_edge_fill = left;
                break;
            case 10:
                x.one_click_messages = left;
                break;
            case 11:
                x.full_system_button = left;
                break;
            case 12:
                x.right_click_closes_menu = left;
                break;
            case 13:
                x.build_over = left;
                break;
            default:
                x.sp_build_over = left;
                break;
        }
    }

    // The records: the original's window, a rule, the volumes and the shown rows of the remake's sections (language
    // of the player's choice).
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
            records = builtin_original();
        }
        const Language lang = ctx.language();
        const Settings& s = sys_->settings();
        const Extras& e = s.extras;
        const std::array<ExtraSection, kExtraSections> sections{{
            {Text::language, lang == Language::de, Text::language_name, Text::language_name},
            {Text::classic_canvas, e.classic_canvas, Text::on, Text::off},
            {Text::smooth_scrolling, e.smooth_scrolling, Text::on, Text::off},
            {Text::edge_scrolling, e.edge_scrolling, Text::on, Text::off},
            {Text::mouse_wheel, e.wheel == WheelMode::zoom, Text::wheel_zoom, Text::wheel_scroll},
            {Text::drag_scrolling, e.drag_scrolling, Text::on, Text::off},
            {Text::ghost_preview, e.ghost_preview, Text::on, Text::off},
            {Text::auto_connect, e.auto_connect, Text::on, Text::off},
            {Text::project_map, e.project_map, Text::on, Text::off},
            {Text::title_edge_fill, e.title_edge_fill, Text::on, Text::off},
            {Text::one_click_messages, e.one_click_messages, Text::on, Text::off},
            {Text::full_system_button, e.full_system_button, Text::on, Text::off},
            {Text::right_click_menu, e.right_click_closes_menu, Text::on, Text::off},
            {Text::build_over, e.build_over, Text::on, Text::off},
            {Text::sp_build_over, e.sp_build_over, Text::on, Text::off},
        }};
        records.push_back(rec('L', {8, kRuleY, kWidth - 9, kRuleY, 0, 0}));
        // Volumes: caption, then - / value / + in one row (the value is a bar, not a button).
        const std::array<std::pair<Text, int>, kVolumeSections> volumes{
            {{Text::music_volume, s.music_volume}, {Text::effects_volume, s.effects_volume}}};
        for (int k = 0; k < kVolumeSections; ++k) {
            const auto& [label, value] = volumes[static_cast<std::size_t>(k)];
            const std::int32_t x = 8 + k * (kColumnW + 8);
            const std::string caption = text(label, lang);
            const std::string shown = value == 0 ? text(Text::off, lang) : std::to_string(value);
            const std::int32_t mid_x = x + kStepButtonW + 1;
            const std::int32_t mid_w = kColumnW - 2 * kStepButtonW - 2;
            records.push_back(rec('D', {x, kVolumeY, kColumnW, 13}));
            records.push_back(
                rec('6', {x + std::max(4, (kColumnW - caption_width(caption)) / 2), kVolumeY + 3}, caption));
            records.push_back(rec('B', {x, kVolumeY + 15, kStepButtonW, kValueH}, "-"));
            records.push_back(rec('D', {mid_x, kVolumeY + 15, mid_w, kValueH}));
            records.push_back(
                rec('6', {mid_x + std::max(2, (mid_w - caption_width(shown)) / 2), kVolumeY + 18}, shown));
            records.push_back(rec('B', {x + kColumnW - kStepButtonW, kVolumeY + 15, kStepButtonW, kValueH}, "+"));
        }
        // Chosen buttons by hit index.
        chosen_ = {static_cast<std::size_t>(s.hour12 ? kClock12 : kClock24) - 1000,
                   static_cast<std::size_t>(kMusicFirst + sys_->ui_state().music_mode) - 1000,
                   static_cast<std::size_t>(sys_->ui_state().grid ? kGridOn : kGridOff) - 1000,
                   static_cast<std::size_t>(s.quick_menu ? kQuickOn : kQuickOff) - 1000,
                   static_cast<std::size_t>(s.messages ? kMessagesOn : kMessagesOff) - 1000,
                   static_cast<std::size_t>(s.day_night ? kDayNightOn : kDayNightOff) - 1000};
        for (int slot = 0; slot < kVisibleSections; ++slot) {
            const int k = 2 * top_row_ + slot;
            if (k >= kExtraSections) {
                break;  // the last row of an odd count has one section
            }
            const ExtraSection& sec = sections[static_cast<std::size_t>(k)];
            const std::int32_t x = 8 + (slot % 2) * (kExtraColumnW + kExtraColumnGap);
            const std::int32_t y = kExtrasY + kExtrasPitch * (slot / 2);
            const std::string caption = text(sec.caption, lang);
            records.push_back(rec('D', {x, y, kExtraColumnW, 13}));
            records.push_back(
                rec('6', {x + std::max(4, (kExtraColumnW - caption_width(caption)) / 2), y + 3}, caption));
            // The language buttons carry the two language names; the others EIN / AUS.
            const std::string left = k == 0 ? text(Text::language_name, Language::de) : text(sec.left, lang);
            const std::string right = k == 0 ? text(Text::language_name, Language::en) : text(sec.right, lang);
            records.push_back(rec('B', {x, y + 15, kExtraColumnW / 2 - 1, 18}, left));
            records.push_back(rec('B', {x + kExtraColumnW / 2, y + 15, kExtraColumnW / 2, 18}, right));
            chosen_.push_back(static_cast<std::size_t>(kExtraFirst - 1000 + 2 * slot + (sec.on ? 0 : 1)));
        }
        layout_ = std::make_unique<formats::A4Fmt>(
            std::vector<formats::FmtWindow>{formats::FmtWindow{.id = kOptionsWindow,
                                                               .width = static_cast<std::uint32_t>(kWidth),
                                                               .height = static_cast<std::uint32_t>(kHeight),
                                                               .offset = 0,
                                                               .records = std::move(records)}});
    }

    // Draws the whole window; its hit table is replaced (the shown sections change when the list scrolls).
    void draw(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        const ui::FmtRenderer renderer(*layout_, desk.resources().fonts);
        ui::DrawnWindow drawn = renderer.draw(desk.canvas(), 0, at_.x, at_.y, sysui::window_options(ctx));
        ui::add_scroll_column_hits(drawn.hits, kScroll, kScrollUp, kScrollDown);
        set_hit_table(std::move(drawn.hits));
        for (const std::size_t index : chosen_) {
            sysui::paint_chosen(desk.canvas(), desk.resources().fonts, window_(), at_, index);
        }
        ui::draw_scroll_column(desk, at_, kScroll, static_cast<std::size_t>(top_row_), kVisibleRows, kExtraRows);
    }

    SystemServices* sys_ = nullptr;
    render::Point at_{};
    int top_row_ = 0;  // first shown row of the remake's sections
    std::unique_ptr<formats::A4Fmt> layout_;
    std::vector<std::size_t> chosen_;
};

}  // namespace

std::unique_ptr<GameWindow> options(const WindowEntry& /*entry*/) {
    return std::make_unique<OptionsWindow>();
}

}  // namespace oa4::app::factory
