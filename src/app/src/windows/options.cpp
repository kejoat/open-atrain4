// Optionen, window 93 (ui.md 17): the original's 408 x 200 window verbatim (ZEITANZEIGE, MUSIK, RASTER, SYMBOLLEISTE,
// NACHRICHT, TAG/NACHT; chosen button green with white text). In the Classic canvas that is all. Otherwise the content
// continues below a rule with the remake's own options in the same look (on/off sections in rows of two: language,
// scrolling, build preview, one-click messages, right click closes the sub-menu, the videos and news animations; then
// the volume row; the rule-changing extras are on the SPIELREGELN page, #101, the Börse refresh is a fix, #100), and
// the window scrolls as a whole with one scroll column along its full height (issue #36,
// owner decision): arrows, or the mouse wheel anywhere over the window. The content is drawn off screen and the visible
// slice is copied into the window, so any new section simply appears in the list. The records come from the player's
// A4.FMT; without window 93 there (tests) the built-in copy of the German file below is used. Hit ids are 1000 + record
// index, so the original's buttons keep the ids of the original (economy.md 13.1: 0x3E8 / 0x3E9 clock, 0x3EA..0x3EE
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

// The volumes (issue #97; Settings::music_volume / effects_volume, 0..100, 0 = off; settings_changed() hands them to
// the sound board and saves), outside Classic only: right below the MUSIK choices and as wide as the MUSIK block, each
// a heading bar like the others and a slider like Spieltakt's (window 10, ui.md 17): a - and a + arrow, between them 51
// cells of 3 x 17 rows, 4 apart, cell c = volume 2 c, the chosen one black (0xCC at 0 = off), ticks below. A click or a
// drag sets a cell, the arrows step one cell, the wheel over a slider one cell per notch; the keys - / + (music) and
// , / . (effects) step 10.
constexpr std::int32_t kVolumeX = 8;
constexpr std::int32_t kVolumeW = 256;     // the MUSIK block (its bar 8..263)
constexpr std::int32_t kVolumeY = 193;     // below OHNE (153 + 36 rows)
constexpr std::int32_t kVolumePitch = 41;  // bar 13 + 2 + cells 17 + 2 + ticks 3 + 4
constexpr std::int32_t kArrowW = 24;
constexpr int kCells = 51;
constexpr std::int32_t kCellX = kVolumeX + kArrowW + 3;
constexpr std::int32_t kCellW = 3;
constexpr std::int32_t kCellPitch = 4;
constexpr std::int32_t kCellH = 17;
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
// The remake's sections below a rule: rows of two columns, 37 apart (bar 13 + 2 + buttons 18 + 4).
constexpr std::int32_t kRuleY = kVolumeY + kVolumePitch * kVolumeSections + 4;
constexpr std::int32_t kExtrasY = kRuleY + 9;
constexpr std::int32_t kExtrasPitch = 37;
// Two columns from x 8 to the original block's right edge (x 399; #96): 194 + 4 + 194.
constexpr std::int32_t kExtraColumnW = 194;
constexpr std::int32_t kExtraColumnGap = 4;
// The remake's on/off sections in display order. The rule-changing extras are on the SPIELREGELN page (#101).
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
};
// The Börse refresh is the fix fix.ui.boerse_refresh on the Patches page (#100); the full edge areas (#99) and the
// title edge fill (#102) are always on outside Classic.
constexpr std::array kSections{
    Section::language,       Section::smooth_scrolling, Section::edge_scrolling,     Section::wheel,
    Section::drag_scrolling, Section::ghost_preview,    Section::one_click_messages, Section::right_click_menu,
    Section::mux_videos,     Section::news_animations,  Section::better_menus};
constexpr int kExtraSections = static_cast<int>(kSections.size());
constexpr int kExtraRows = (kExtraSections + 1) / 2;
constexpr std::int32_t kExtrasBottom = 11;
// The last section row's buttons end 33 rows below its bar.
constexpr std::int32_t kContentHeight = kExtrasY + kExtrasPitch * (kExtraRows - 1) + 33 + kExtrasBottom;
// The window outside Classic *(decided by Claude, issue #36)*: at least 364 rows (it fits below the menu row of the
// 640 x 480 screen, y 96 + 364 = 460), taller on a taller canvas down to the bottom bar's 32 rows, at most the whole
// content. When the content does not fit, the scroll column (the look of the list windows' column, ui.md 5.4) runs
// along the full height right of the content (x 407, 7 px after the original's buttons), 9 px from top and bottom,
// and the window is 20 px wider than the original's.
constexpr std::int32_t kMinHeight = 364;
constexpr std::int32_t kBottomBar = 32;
constexpr std::int32_t kScrollX = 407;
constexpr std::int32_t kScrollMargin = 9;
constexpr std::int32_t kScrollWidth = kWidth + 20;
constexpr std::uint16_t kScrollUp = 1100;
constexpr std::uint16_t kScrollDown = 1101;
// Rows of the original's part that a scroll step stops at (its section bars at 9, 57, 105, 153 land at y 9), then the
// volumes' first bar.
constexpr std::array<std::int32_t, 5> kOriginalStops{0, 48, 96, 144, kVolumeY - 9};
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
                    set_extra(s, section, (code - kExtraFirst) % 2 == 0);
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
            at_ = sys_->menu_window_position(kMenuItem, {kScrollWidth, kMinHeight});
            const std::int32_t canvas_h = ctx.desktop().canvas().framebuffer().height();
            const std::int32_t h = std::clamp(canvas_h - kBottomBar - at_.y, kMinHeight, kContentHeight);
            scrolls_ = h < kContentHeight;
            size_ = {scrolls_ ? kScrollWidth : kWidth, h};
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
        build(ctx);
        draw(ctx);
    }

    // The content rows a scroll step stops at: the original's section rows, the volumes, the rule (the first remake row
    // at y 9), each further remake row, and the end (the last remake row at the bottom).
    void make_stops() {
        const std::int32_t last = std::max(0, kContentHeight - size_.h);
        std::vector<std::int32_t> candidates(kOriginalStops.begin(), kOriginalStops.end());
        for (int row = 0; row <= kExtraRows; ++row) {
            candidates.push_back(kRuleY + kExtrasPitch * row);
        }
        stops_.clear();
        for (const std::int32_t s : candidates) {
            if (s == 0 || s < last - kMinLastStep) {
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
        if (code < kExtraFirst || code >= kExtraFirst + 2 * kExtraSections) {
            return -1;
        }
        return (code - kExtraFirst) / 2;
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
            const std::int32_t top = at_.y + kVolumeY + k * kVolumePitch + 15 - offset_;
            if (p.y >= top && p.y < top + kCellH + 5) {
                return k;
            }
        }
        return -1;
    }

    // The cells and ticks of slider `k` on `canvas` (content rows), like Spieltakt's (windows/speed.cpp).
    static void draw_slider(ui::Canvas& canvas, int k, int value) {
        const std::int32_t y = kVolumeY + k * kVolumePitch + 15;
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
            case Section::better_menus:
                x.better_menus = left;
                break;
        }
    }

    // The records: the original's window; outside Classic also the volumes, a rule and all the remake's sections
    // (language of the player's choice) in one window of the whole content's height.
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
        // Modern (#96): the original's section captions centred in their bars like the remake's (Classic keeps the
        // original's places).
        for (std::size_t i = 0; i + 1 < records.size(); ++i) {
            formats::FmtRecord& bar = records[i];
            formats::FmtRecord& caption = records[i + 1];
            if (bar.type == 'D' && caption.type == '6' && bar.numbers.size() >= 4 && caption.numbers.size() >= 2) {
                caption.numbers[0] = bar.numbers[0] + std::max(4, (bar.numbers[2] - caption_width(caption.text)) / 2);
            }
        }
        const auto section = [&](Section k) -> ExtraSection {
            switch (k) {
                case Section::language:
                    return {Text::language, lang == Language::de, Text::language_name, Text::language_name};
                case Section::smooth_scrolling:
                    return {Text::smooth_scrolling, e.smooth_scrolling, Text::on, Text::off};
                case Section::edge_scrolling:
                    return {Text::edge_scrolling, e.edge_scrolling, Text::on, Text::off};
                case Section::wheel:
                    return {Text::mouse_wheel, e.wheel == WheelMode::zoom, Text::wheel_zoom, Text::wheel_scroll};
                case Section::drag_scrolling:
                    return {Text::drag_scrolling, e.drag_scrolling, Text::on, Text::off};
                case Section::ghost_preview:
                    return {Text::ghost_preview, e.ghost_preview, Text::on, Text::off};
                case Section::one_click_messages:
                    return {Text::one_click_messages, e.one_click_messages, Text::on, Text::off};
                case Section::right_click_menu:
                    return {Text::right_click_menu, e.right_click_closes_menu, Text::on, Text::off};
                case Section::mux_videos:
                    return {Text::mux_videos, s.mux_videos, Text::on, Text::off};
                case Section::news_animations:
                    break;
                case Section::better_menus:
                    return {Text::better_menus, e.better_menus, Text::on, Text::off};
            }
            return {Text::news_animations, s.news_videos, Text::on, Text::off};
        };
        // Volumes under MUSIK (#97): the bar with the caption and the - / + arrows; the cells are drawn in draw().
        for (int k = 0; k < kVolumeSections; ++k) {
            const std::int32_t y = kVolumeY + k * kVolumePitch;
            const std::string caption = to_small_text(text(k == 0 ? Text::music_volume : Text::effects_volume, lang));
            records.push_back(rec('D', {kVolumeX, y, kVolumeW, 13}));
            records.push_back(
                rec('6', {kVolumeX + std::max(4, (kVolumeW - caption_width(caption)) / 2), y + 3}, caption));
            records.push_back(rec('B', {kVolumeX, y + 15, kArrowW, kCellH}, "-"));
            records.push_back(rec('B', {kVolumeX + kVolumeW - kArrowW, y + 15, kArrowW, kCellH}, "+"));
        }
        records.push_back(rec('L', {8, kRuleY, kWidth - 9, kRuleY, 0, 0}));
        // The sections in rows of two (the last row of an odd count has one).
        for (int k = 0; k < kExtraSections; ++k) {
            const ExtraSection sec = section(kSections[static_cast<std::size_t>(k)]);
            const std::int32_t x = 8 + (k % 2) * (kExtraColumnW + kExtraColumnGap);
            const std::int32_t y = kExtrasY + kExtrasPitch * (k / 2);
            const std::string caption = to_small_text(text(sec.caption, lang));
            records.push_back(rec('D', {x, y, kExtraColumnW, 13}));
            records.push_back(
                rec('6', {x + std::max(4, (kExtraColumnW - caption_width(caption)) / 2), y + 3}, caption));
            // The language buttons carry the two language names; the others EIN / AUS.
            const std::string left = k == 0 ? text(Text::language_name, Language::de) : text(sec.left, lang);
            const std::string right = k == 0 ? text(Text::language_name, Language::en) : text(sec.right, lang);
            records.push_back(rec('B', {x, y + 15, kExtraColumnW / 2 - 1, 18}, left));
            records.push_back(rec('B', {x + kExtraColumnW / 2, y + 15, kExtraColumnW - kExtraColumnW / 2, 18}, right));
            chosen_.push_back(static_cast<std::size_t>(kExtraFirst - 1000 + 2 * k + (sec.on ? 0 : 1)));
        }
        set_layout(std::move(records), size_.w, kContentHeight);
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
            const std::int32_t gy = kVolumeY + k * kVolumePitch + 15 - offset_;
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

}  // namespace oa4::app::factory
