#include "oa4/app/rule_window.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <utility>

#include "oa4/app/keymap.hpp"
#include "oa4/app/windows/options_layout.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/disabled.hpp"
#include "oa4/ui/title_flow.hpp"
#include "windows/system_widgets.hpp"

namespace oa4::app {

namespace {

constexpr std::uint32_t kWindowId = 0;
constexpr std::int32_t kWidth = 408;        // the Optionen window's width
constexpr std::int32_t kScrollWidth = 428;  // with the scroll column (x 407), like Optionen (ui.md 17)
constexpr std::int32_t kScrollX = 407;
constexpr std::int32_t kMinHeight = 340;
// The window from the top: the title (ASC16L, centred), a rule, the scroll area, a rule, the legend, the buttons.
constexpr std::int32_t kTitleY = 7;
constexpr std::int32_t kTitleRuleY = 25;
constexpr std::int32_t kViewY = 29;
// Legend lines 10 apart: the 8-row cells plus the 2 rows the composed umlaut dots need above a line (#146).
constexpr std::int32_t kLegendPitch = 10;
constexpr std::int32_t kButtonH = 18;
constexpr std::int32_t kBottom = 9;
// The content, like Optionen's remake rows: a white heading bar of 13 rows, 2 rows gap, the 18-row buttons, 4 rows gap;
// two columns of 194 (x 8 and 206, #147), so EIN / AUS are 96 and 97 wide like Optionen's.
constexpr std::int32_t kLeft = 8;
constexpr std::int32_t kRight = 399;  // last column of the rows (the original block's right edge)
constexpr std::int32_t kRowW = kRight - kLeft + 1;
constexpr std::int32_t kColumnGap = 4;
constexpr std::int32_t kColumnW = (kRowW - kColumnGap) / 2;
constexpr std::int32_t kBarH = 13;
constexpr std::int32_t kRowH = kBarH + 2 + kButtonH + 4;
constexpr std::int32_t kGroupH = 26;
constexpr std::int32_t kContentTop = 4;  // content rows 0..1 are the off-screen window's frame
constexpr std::int32_t kSkip = 2;        // first content row copied into the scroll area
// The legend: ASC08S (advance 6, space 3) in the 392 columns of the rows.
constexpr std::size_t kLegendColumns = 64;
// The badge of a rule that acts only at a new game: dark box at the bar's right end, white text after a drawn arrow.
constexpr std::uint8_t kBadgeFill = ui::colour::black;
constexpr std::uint8_t kBadgeInk = ui::colour::white;
constexpr std::int32_t kBadgeIcon = 9;  // columns of the circular arrow plus its gap
// A running game's locked rule (#148), greyed like a disabled control without touching the glyphs' shapes (#168): ink
// in dark grey (6:1 on the white bar, 4:1 on the interior), the buttons flat in the interior colour with a grey
// outline, the chosen one pale green with a green outline. All UI indices that are the same in every palette bank.
constexpr std::uint8_t kPinnedFill = 0x9B;  // (198, 231, 255): the pinned heading bar, unlike the yellow hover (#177)
constexpr std::uint8_t kGreyInk = 0xC7;     // (97, 97, 97)
constexpr std::uint8_t kGreyButton = ui::colour::light_grey;     // (210, 210, 210), the window interior
constexpr std::uint8_t kGreyOutline = ui::colour::grey;          // (162, 162, 162), the normal button fill
constexpr std::uint8_t kGreyChosen = 0xB0;                       // (158, 215, 142)
constexpr std::uint8_t kGreyChosenOutline = sysui::kChosenFill;  // (65, 130, 81), the chosen button's green

// Same as Optionen (windows/options.cpp): the advance of ASC08L, space 4.
std::int32_t caption_width(std::string_view s) {
    std::int32_t w = 0;
    for (const char ch : s) {
        w += ch == ' ' ? 4 : 9;
    }
    return w;
}

// Every reason a running game's rule can be locked for (#148): the legend makes room for the longest.
constexpr std::array kLockReasons{Text::rule_lock_new_game, Text::rule_lock_random,    Text::rule_lock_saved,
                                  Text::rule_lock_project,  Text::rule_lock_prices,    Text::rule_lock_money,
                                  Text::rule_lock_classic,  Text::rule_lock_over_limit};

// Why a running game's rule is locked (#148), wrapped to the legend's width.
std::vector<std::string> lock_lines(Text reason, Language lang) {
    return wrap_text(to_small_text(text(Text::rule_locked, lang) + " " + text(reason, lang)), kLegendColumns);
}

// The description lines of option `id` (title `label`, game encoding): its name (with the new-game note), why it is
// locked when `lock` has a reason (#148), then the ORIGINAL / FIX or TWEAK paragraphs wrapped to the legend's width,
// without blank lines.
std::vector<std::string> describe_option(std::string_view id, std::string_view label, Language lang,
                                         std::optional<Text> lock) {
    std::vector<std::string> out;
    std::string title = to_small_text(label);
    if (rule_acts_at_new_game_only(id)) {
        title += " - " + to_small_text(text(Text::rule_new_game_only, lang));
    }
    out.push_back(std::move(title));
    if (lock) {
        for (std::string& line : lock_lines(*lock, lang)) {
            out.push_back(std::move(line));
        }
    }
    for (std::string& line : wrap_text(to_small_text(rule_option_detail(id, lang)), kLegendColumns)) {
        if (!line.empty()) {
            out.push_back(std::move(line));
        }
    }
    return out;
}

formats::FmtRecord rec(char type, std::vector<std::int32_t> numbers, std::string text = {}) {
    formats::FmtRecord r;
    r.type = type;
    r.kind = formats::fmt_kind_of(type);
    r.numbers = std::move(numbers);
    r.text = std::move(text);
    return r;
}

formats::A4Fmt one_window(std::int32_t w, std::int32_t h, std::vector<formats::FmtRecord> records) {
    return formats::A4Fmt(std::vector<formats::FmtWindow>{formats::FmtWindow{.id = kWindowId,
                                                                             .width = static_cast<std::uint32_t>(w),
                                                                             .height = static_cast<std::uint32_t>(h),
                                                                             .offset = 0,
                                                                             .records = std::move(records)}});
}

// A small circular arrow (⟳, 7 x 7) with its top-left at (x, y): the font has no such glyph.
void draw_cycle(ui::Canvas& c, std::int32_t x, std::int32_t y, std::uint8_t ink) {
    static constexpr std::array<std::string_view, 7> kArrow{"..###.#", ".#...##", "#...###", "#......",
                                                            "#.....#", ".#...#.", "..###.."};
    for (std::int32_t row = 0; row < 7; ++row) {
        for (std::int32_t col = 0; col < 7; ++col) {
            if (kArrow[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)] == '#') {
                c.pixel(x + col, y + row, ink);
            }
        }
    }
}

// The outline of `r` (x, y, w, h) in `ink`.
void outline(ui::Canvas& c, render::Rect r, std::uint8_t ink) {
    const std::int32_t x2 = r.x + r.w - 1;
    const std::int32_t y2 = r.y + r.h - 1;
    c.box(r.x, r.y, x2, r.y, ink);
    c.box(r.x, y2, x2, y2, ink);
    c.box(r.x, r.y, r.x, y2, ink);
    c.box(x2, r.y, x2, y2, ink);
}

// Greys out the drawn rule at `row` (x, y and width of its bar; see kGreyInk): black ink in its bar (title, badge box)
// and buttons becomes dark grey; a switch's grey button becomes flat with a grey outline, its green chosen button pale
// green with dark grey text and a green outline. A number field keeps its white box.
void grey_out(ui::Canvas& c, render::Rect row, bool number) {
    const std::int32_t buttons_y = row.y + kBarH + 2;
    for (std::int32_t y = row.y; y < buttons_y + kButtonH; ++y) {
        for (std::int32_t x = row.x; x < row.x + row.w; ++x) {
            const std::uint8_t p = c.framebuffer().at({x, y});
            const bool in_buttons = y >= buttons_y;
            std::uint8_t to = p;
            if (p == ui::colour::black) {
                to = kGreyInk;
            } else if (in_buttons && !number && p == ui::colour::grey) {
                to = kGreyButton;
            } else if (in_buttons && !number && p == sysui::kChosenFill) {
                to = kGreyChosen;
            } else if (in_buttons && !number && p == sysui::kWhite) {
                to = kGreyInk;  // the chosen button's label
            }
            if (to != p) {
                c.pixel(x, y, to);
            }
        }
    }
    if (number) {
        return;
    }
    const render::Rect left{row.x, buttons_y, row.w / 2 - 1, kButtonH};
    const render::Rect right{row.x + row.w / 2, buttons_y, row.w - row.w / 2, kButtonH};
    for (const render::Rect& r : {left, right}) {
        const bool chosen = c.framebuffer().at({r.x + 1, r.y + 1}) == kGreyChosen;
        outline(c, r, chosen ? kGreyChosenOutline : kGreyOutline);
    }
}

std::int32_t badge_width(std::string_view text) {
    return 4 + kBadgeIcon + static_cast<std::int32_t>(text.size()) * 6 + 3;  // ASC08S advance 6
}

render::Rect clip_rows(render::Rect r, std::int32_t top, std::int32_t bottom) {
    const std::int32_t y1 = std::max(r.y, top);
    const std::int32_t y2 = std::min(r.y + r.h, bottom);
    if (y2 <= y1) {
        return {};
    }
    return {r.x, y1, r.w, y2 - y1};
}

ui::HitEntry box_entry(std::int32_t id, render::Rect r) {
    return ui::make_box(ui::kHitOffset, id, r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, ui::kFlagHoverGrey);
}

bool is_rule(const RuleRow& r) noexcept {
    return r.kind != RowKind::heading && !r.id.empty();
}

}  // namespace

bool rule_acts_at_new_game_only(std::string_view id) noexcept {
    // economy::start_new_game is the only reader of tweak.start_capital (issue #137); every other option is read
    // while the game runs (daily, hourly, on commands, at a load) and the remake extras at once.
    return sim::option_mid_game(id) == sim::MidGame::new_game_only;
}

RuleHeading rule_heading(std::string_view caption, std::string_view badge) {
    RuleHeading h;
    h.room = kColumnW - 8 - (badge.empty() ? 0 : badge_width(badge) + 2);
    h.width = caption_width(caption);
    h.x = 4 + std::max(0, (h.room - h.width) / 2);
    return h;
}

std::size_t RuleWindow::legend_capacity(RuleMode mode, bool read_only) {
    std::size_t most = 0;
    const sim::OptionKind kind = mode == RuleMode::fixes ? sim::OptionKind::fix : sim::OptionKind::tweak;
    for (const Language lang : {Language::de, Language::en}) {
        for (const sim::OptionInfo& info : sim::option_catalogue()) {
            if (info.kind != kind) {
                continue;
            }
            // A value field's description can follow the note that a typed value was clamped; a running game's
            // locked rule says why (#148), a new game's page has no locks.
            const std::size_t note = info.is_switch() ? 0 : 1;
            if (!read_only) {
                most = std::max(
                    most, describe_option(info.id, rule_option_label(info.id, lang), lang, std::nullopt).size() + note);
                continue;
            }
            for (const Text reason : kLockReasons) {
                most = std::max(most,
                                describe_option(info.id, rule_option_label(info.id, lang), lang, reason).size() + note);
            }
        }
        if (mode == RuleMode::tweaks) {
            for (const std::string_view id : {kExtraAutoConnect, kExtraStationRails, kExtraProjectMap, kExtraBuildOver,
                                              kExtraSpBuildOver, kExtraReserve, kPresetEndless}) {
                most = std::max(most, describe_option(id, rule_option_label(id, lang), lang, std::nullopt).size());
            }
        }
        // Nothing under the mouse: page hint, fixes profile, usage, badge note, keys.
        const std::size_t usage = wrap_text(to_small_text(text(Text::rules_legend_usage, lang)), kLegendColumns).size();
        most = std::max(most, usage + 4);
    }
    return most;
}

std::size_t RuleWindow::legend_capacity() {
    static const std::size_t capacity = [] {
        std::size_t most = 0;
        for (const RuleMode mode : {RuleMode::fixes, RuleMode::tweaks}) {
            for (const bool read_only : {false, true}) {
                most = std::max(most, legend_capacity(mode, read_only));
            }
        }
        return most;
    }();
    return capacity;
}

std::int32_t RuleWindow::chrome() const noexcept {
    // Above the scroll area the title and its rule; below it a rule (3 + 1), a gap, the legend, a gap, the buttons and
    // the frame margin.
    const auto lines = static_cast<std::int32_t>(legend_lines_);
    return kViewY + 4 + 4 + lines * kLegendPitch + 4 + kButtonH + kBottom;
}

RuleWindow::RuleWindow(RulePage& page) : page_(&page), legend_lines_(legend_capacity(page.mode(), page.read_only())) {
    layout();
}

// Two columns: a group heading takes the whole width; the rules fill the cells left to right. A switch with numbers
// starts a row and keeps the cells after it for them, also while they are hidden (the switch is off), so a click never
// moves the rules below.
void RuleWindow::layout() {
    rows_ = page_->rows();
    items_.clear();
    std::int32_t y = kContentTop;
    int column = 0;
    const auto next_row = [&] {
        if (column != 0) {
            y += kRowH;
            column = 0;
        }
    };
    const auto advance = [&] {
        if (++column == 2) {
            next_row();
        }
    };
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const RuleRow& r = rows_[i];
        if (r.kind == RowKind::heading) {
            next_row();
            items_.push_back({.x = kLeft, .y = y, .w = kRowW, .h = kGroupH, .heading = true});
            y += kGroupH;
            continue;
        }
        int numbers = 0;
        if (r.kind == RowKind::option && r.info != nullptr) {
            for (const sim::OptionInfo& p : sim::option_catalogue()) {
                numbers += !p.is_switch() && p.parent == r.info->id ? 1 : 0;
            }
        }
        if (numbers > 0) {
            next_row();
        }
        items_.push_back({.x = kLeft + column * (kColumnW + kColumnGap), .y = y, .w = kColumnW, .h = kRowH});
        advance();
        const bool shown = i + 1 < rows_.size() && rows_[i + 1].kind == RowKind::number;
        for (int k = 0; k < numbers && !shown; ++k) {
            advance();  // the hidden number's cell stays free
        }
    }
    next_row();
    content_h_ = y + kContentTop;
    for (int* row : {&hovered_, &pinned_, &selected_}) {
        if (*row >= static_cast<int>(rows_.size())) {
            *row = -1;
        }
    }
    if (view_h_ > 0) {
        offset_ = std::clamp(offset_, 0, max_offset());
    }
}

render::Size RuleWindow::fit(render::Size canvas) {
    size_ = size(canvas);
    view_h_ = size_.h - chrome();
    scrolls_ = content_h_ - 2 * kSkip > view_h_;
    offset_ = std::clamp(offset_, 0, max_offset());
    OA4_LOG_DEBUG("app", "rule page: canvas {}x{}, window {}x{}, {} of {} content rows in view{}", canvas.w, canvas.h,
                  size_.w, size_.h, view_h_, content_h_ - 2 * kSkip, scrolls_ ? ", scrolls" : "");
    return size_;
}

render::Size RuleWindow::size(render::Size canvas) const {
    // The rows the scroll area copies (kSkip..), the cells of hidden numbers included (layout()); the room grows with
    // the canvas (#158), the scroll column (and its 20 columns) only when the content does not fit.
    const std::int32_t content = content_h_ - 2 * kSkip;
    const std::int32_t room = std::max(kMinHeight, settings_page_room(canvas.h));
    const std::int32_t h = std::min(std::clamp(chrome() + content, kMinHeight, room), std::max(canvas.h, kMinHeight));
    return {content > h - chrome() ? kScrollWidth : kWidth, h};
}

std::int32_t RuleWindow::max_offset() const noexcept {
    return std::max(0, content_h_ - 2 * kSkip - view_h_);
}

void RuleWindow::scroll_to(std::int32_t offset) {
    offset_ = std::clamp(offset, 0, max_offset());
}

// One stop per item: an item's top lands at the scroll area's top (2 rows of margin); the end is a stop too.
void RuleWindow::scroll_stops(int stops) {
    std::vector<std::int32_t> at;
    for (const Item& it : items_) {
        const std::int32_t s = std::min(it.y - kContentTop, max_offset());
        if (at.empty() || s > at.back()) {
            at.push_back(s);
        }
    }
    if (at.empty()) {
        return;
    }
    int i = 0;
    while (i + 1 < static_cast<int>(at.size()) && at[static_cast<std::size_t>(i + 1)] <= offset_) {
        ++i;
    }
    if (stops < 0 && at[static_cast<std::size_t>(i)] < offset_) {
        ++i;  // between two stops: up goes to the one at or above
    }
    i = std::clamp(i + stops, 0, static_cast<int>(at.size()) - 1);
    scroll_to(at[static_cast<std::size_t>(i)]);
}

void RuleWindow::show_row(int row) {
    if (row < 0 || static_cast<std::size_t>(row) >= items_.size()) {
        return;
    }
    const Item& it = items_[static_cast<std::size_t>(row)];
    if (it.y - kContentTop < offset_) {
        scroll_to(it.y - kContentTop);
    } else if (it.y + it.h - kSkip - offset_ > view_h_) {
        scroll_to(it.y + it.h - kSkip - view_h_);
    }
}

int RuleWindow::row_of(std::int32_t id) const noexcept {
    if (id < kRowFirst) {
        return -1;
    }
    const int row = (id - kRowFirst) / 3;
    return row < static_cast<int>(rows_.size()) ? row : -1;
}

RuleWindow::RowBoxes RuleWindow::row_boxes(std::size_t row) const {
    if (row >= items_.size() || items_[row].heading) {
        return {};
    }
    const Item& it = items_[row];
    const std::int32_t top = kViewY + it.y - kSkip - offset_;
    const std::int32_t view_end = kViewY + view_h_;
    RowBoxes b;
    b.heading = clip_rows({it.x, top, it.w, kBarH}, kViewY, view_end);
    if (rows_[row].kind == RowKind::number) {
        b.left = clip_rows({it.x, top + kBarH + 2, it.w, kButtonH}, kViewY, view_end);
    } else {
        b.left = clip_rows({it.x, top + kBarH + 2, it.w / 2 - 1, kButtonH}, kViewY, view_end);
        b.right = clip_rows({it.x + it.w / 2, top + kBarH + 2, it.w - it.w / 2, kButtonH}, kViewY, view_end);
    }
    return b;
}

render::Rect RuleWindow::button_box(std::int32_t id) const {
    const std::int32_t y = size_.h - kBottom - kButtonH;
    const std::int32_t w = 128;
    if (page_->read_only()) {
        return id == kOk ? render::Rect{(kWidth - w) / 2, y, w, kButtonH} : render::Rect{};
    }
    switch (id) {
        case kAllOff:
            return {kLeft, y, w, kButtonH};
        case kAllOn:
            return {kLeft + w + 4, y, w, kButtonH};
        case kOk:
            return {kRight + 1 - w, y, w, kButtonH};
        default:
            return {};
    }
}

void RuleWindow::pin(int row) {
    pinned_ = row >= 0 && static_cast<std::size_t>(row) < rows_.size() && is_rule(rows_[static_cast<std::size_t>(row)])
                  ? row
                  : -1;
    if (pinned_ >= 0) {
        selected_ = pinned_;
        show_row(pinned_);
    }
}

std::vector<std::string> RuleWindow::describe(int row) const {
    const RuleRow& r = rows_[static_cast<std::size_t>(row)];
    const std::optional<Text> lock = r.locked && r.info != nullptr ? page_->lock_reason(*r.info) : std::nullopt;
    return describe_option(r.id, r.label, page_->language(), lock);
}

std::vector<std::string> RuleWindow::legend() const {
    std::vector<std::string> out;
    const Language lang = page_->language();
    if (!page_->hint().empty()) {
        out.push_back(to_small_text(page_->hint()));  // a typed value was kept within its range (#104)
    }
    // A pinned rule keeps the legend while the mouse passes other rules (#177: else the pin looked broken as soon as
    // the mouse moved on); without a pin the legend follows the mouse.
    const int row = pinned_ >= 0 ? pinned_ : (hovered_ >= 0 ? hovered_ : selected_);
    if (row >= 0 && static_cast<std::size_t>(row) < rows_.size() && is_rule(rows_[static_cast<std::size_t>(row)])) {
        for (std::string& l : describe(row)) {
            out.push_back(std::move(l));
        }
    } else {
        out.push_back(to_small_text(text(page_->read_only() ? Text::rules_hint_running : Text::rules_hint_new, lang)));
        if (page_->mode() == RuleMode::fixes && !page_->read_only()) {
            const FixesProfile p = page_->profile();
            out.push_back(to_small_text(text(p == FixesProfile::all    ? Text::fixes_profile_all
                                             : p == FixesProfile::none ? Text::fixes_profile_none
                                                                       : Text::fixes_profile_custom,
                                             lang)));
        }
        for (std::string& l : wrap_text(to_small_text(text(Text::rules_legend_usage, lang)), kLegendColumns)) {
            out.push_back(std::move(l));
        }
        if (std::ranges::any_of(rows_, [](const RuleRow& r) { return rule_acts_at_new_game_only(r.id); })) {
            out.push_back(to_small_text(text(Text::rule_new_game_only, lang)) + ": " +
                          to_small_text(text(Text::rules_badge_note, lang)));
        }
        out.push_back(to_small_text(text(Text::rules_hint_keys, lang)));
    }
    if (out.size() > legend_lines_) {  // only a description longer than any known one (a test guards this)
        OA4_LOG_WARN("app", "rule page: the legend has {} lines, room for {}", out.size(), legend_lines_);
        out.resize(legend_lines_);
        std::string& last = out.back();
        last = last.substr(0, std::min(last.size(), kLegendColumns - 3)) + "...";
    }
    return out;
}

void RuleWindow::draw_content(ui::Desktop& desk, const ui::FmtDrawOptions& options) {
    const Language lang = page_->language();
    std::vector<formats::FmtRecord> records;
    std::vector<std::size_t> chosen;  // hit-box record indexes of the chosen buttons
    std::size_t boxes = 0;
    const auto button = [&](render::Rect r, std::string label, bool is_chosen) {
        if (is_chosen) {
            chosen.push_back(boxes);
        }
        records.push_back(rec('B', {r.x, r.y, r.w, r.h}, std::move(label)));
        ++boxes;
    };
    const std::string badge = to_small_text(text(Text::rule_new_game_only, lang));
    const auto badge_of = [&](const RuleRow& r) {
        return rule_acts_at_new_game_only(r.id) && r.kind != RowKind::number ? std::string_view{badge}
                                                                             : std::string_view{};
    };
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const RuleRow& r = rows_[i];
        const Item& it = items_[i];
        if (it.heading) {
            continue;  // drawn after the records
        }
        const std::string caption = to_small_text(r.label);
        records.push_back(rec('D', {it.x, it.y, it.w, kBarH}));
        records.push_back(rec('6', {it.x + rule_heading(caption, badge_of(r)).x, it.y + 3}, caption));
        if (r.kind == RowKind::number) {
            records.push_back(rec('E', {it.x, it.y + kBarH + 2, it.w, kButtonH}));
            continue;
        }
        const bool on = page_->on(r);
        button({it.x, it.y + kBarH + 2, it.w / 2 - 1, kButtonH}, text(Text::on, lang), on);
        button({it.x + it.w / 2, it.y + kBarH + 2, it.w - it.w / 2, kButtonH}, text(Text::off, lang), !on);
    }
    const formats::A4Fmt fmt = one_window(size_.w, content_h_, std::move(records));
    const ui::FmtFonts& fonts = desk.resources().fonts;
    content_.resize({size_.w, content_h_});
    ui::Canvas off(content_);
    ui::FmtRenderer(fmt, fonts).draw(off, kWindowId, 0, 0, options);
    for (const std::size_t index : chosen) {
        sysui::paint_chosen(off, fonts, fmt.windows().front(), {0, 0}, index);
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const RuleRow& r = rows_[i];
        const Item& it = items_[i];
        if (it.heading) {
            // The group: its name centred in ASC16L between two rules.
            if (fonts.asc16l == nullptr) {
                continue;
            }
            const auto w = static_cast<std::int32_t>(r.label.size()) * 8;
            const std::int32_t x = kLeft + (kRowW - w) / 2;
            ui::draw_text16(off, *fonts.asc16l, r.label, x, it.y + 6, ui::colour::black);
            off.box(kLeft, it.y + 13, x - 8, it.y + 13, ui::colour::grey);
            off.box(x + w + 6, it.y + 13, kRight, it.y + 13, ui::colour::grey);
            continue;
        }
        if (r.kind == RowKind::number && fonts.asc16l != nullptr) {
            const std::int32_t off_x = ui::FmtRenderer::centred_text_offset(it.w, r.value.size());
            ui::draw_text16(off, *fonts.asc16l, r.value, it.x + off_x + 1, it.y + kBarH + 2 + 3, ui::colour::black);
        }
        if (!badge_of(r).empty() && fonts.asc08s != nullptr) {
            const std::int32_t right = it.x + it.w - 1;
            const std::int32_t x = right - 1 - badge_width(badge);
            off.box(x, it.y + 1, right - 2, it.y + kBarH - 2, kBadgeFill);
            draw_cycle(off, x + 3, it.y + 3, kBadgeInk);
            ui::draw_text8(off, *fonts.asc08s, badge, x + 3 + kBadgeIcon, it.y + 3, kBadgeInk);
        }
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (rows_[i].locked && !items_[i].heading) {
            const Item& it = items_[i];
            if (palette_ != nullptr) {
                // Modern (#209): the normal look at kDisabledOpacity over the window interior.
                ui::dim_disabled(off, {it.x, it.y, it.w, kBarH + 2 + kButtonH}, ui::colour::light_grey, *palette_);
            } else {
                grey_out(off, {it.x, it.y, it.w, 0}, rows_[i].kind == RowKind::number);
            }
        }
    }
    // The pinned rule (#177): its heading bar filled light blue (not the yellow hover) for as long as it stays pinned.
    if (pinned_ >= 0 && static_cast<std::size_t>(pinned_) < items_.size() &&
        !items_[static_cast<std::size_t>(pinned_)].heading) {
        const Item& it = items_[static_cast<std::size_t>(pinned_)];
        for (std::int32_t y = it.y; y < it.y + kBarH; ++y) {
            for (std::int32_t x = it.x; x < it.x + it.w; ++x) {
                if (off.framebuffer().at({x, y}) == ui::colour::white) {
                    off.pixel(x, y, kPinnedFill);
                }
            }
        }
    }
}

ui::HitTable RuleWindow::draw(ui::Desktop& desk, const ui::FmtDrawOptions& options, render::Point at) {
    layout();
    view_h_ = size_.h - chrome();
    // Only a window laid out with the scroll column shows it (fit()); the content's height does not change meanwhile.
    scrolls_ = content_h_ - 2 * kSkip > view_h_ && size_.w == kScrollWidth;
    offset_ = std::clamp(offset_, 0, max_offset());
    ui::Canvas& c = desk.canvas();
    const ui::FmtFonts& fonts = desk.resources().fonts;
    const Language lang = page_->language();
    // The frame and the buttons below the legend.
    std::vector<formats::FmtRecord> chrome;
    std::vector<std::pair<std::int32_t, render::Rect>> tools;
    const std::array<std::pair<std::int32_t, Text>, 3> kTools{
        {{kAllOff, Text::all_off}, {kAllOn, Text::all_on}, {kOk, Text::ok}}};
    for (const auto& [id, label] : kTools) {
        if (const render::Rect r = button_box(id); r.w > 0) {
            chrome.push_back(rec('B', {r.x, r.y, r.w, r.h}, text(label, lang)));
            tools.emplace_back(id, r);
        }
    }
    const formats::A4Fmt frame = one_window(size_.w, size_.h, std::move(chrome));
    ui::FmtRenderer(frame, fonts).draw(c, kWindowId, at.x, at.y, options);
    // Title and rules.
    const std::string title = text(page_->mode() == RuleMode::fixes ? Text::bug_fixes : Text::gameplay_tweaks, lang);
    if (fonts.asc16l != nullptr) {
        const auto w = static_cast<std::int32_t>(title.size()) * 8;
        ui::draw_text16(c, *fonts.asc16l, title, at.x + (kWidth - w) / 2, at.y + kTitleY, ui::colour::black);
    }
    c.box(at.x + kLeft, at.y + kTitleRuleY, at.x + kRight, at.y + kTitleRuleY, ui::colour::grey);
    const std::int32_t legend_rule = kViewY + view_h_ + 3;
    c.box(at.x + kLeft, at.y + legend_rule, at.x + kRight, at.y + legend_rule, ui::colour::grey);
    // The scroll area: rows offset.. of the content, drawn off screen.
    draw_content(desk, options);
    const std::int32_t shown = std::min(view_h_, content_h_ - 2 * kSkip - offset_);
    for (std::int32_t y = 0; y < shown; ++y) {
        const std::span<const std::uint8_t> row = std::as_const(content_).row(kSkip + offset_ + y);
        for (std::int32_t x = 2; x <= kScrollX - 2; ++x) {
            c.pixel(at.x + x, at.y + kViewY + y, row[static_cast<std::size_t>(x)]);
        }
    }
    // The legend.
    if (fonts.asc08s != nullptr) {
        std::int32_t y = legend_rule + 5;
        for (const std::string& line : legend()) {
            ui::draw_text8(c, *fonts.asc08s, line, at.x + kLeft, at.y + y, ui::colour::black);
            y += kLegendPitch;
        }
    }
    // Hit boxes: the rows in view, the tools, the scroll column.
    ui::HitTable hits;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const RuleRow& r = rows_[i];
        if (!is_rule(r)) {
            continue;
        }
        const RowBoxes b = row_boxes(i);
        const auto id = kRowFirst + 3 * static_cast<std::int32_t>(i);
        if (b.heading.h > 0) {
            hits.push_back(box_entry(id, b.heading));
        }
        if (!r.editable) {
            continue;
        }
        if (b.left.h > 0) {
            hits.push_back(box_entry(id + 1, b.left));
        }
        if (b.right.h > 0) {
            hits.push_back(box_entry(id + 2, b.right));
        }
    }
    for (const auto& [id, r] : tools) {
        hits.push_back(box_entry(id, r));
    }
    hits.push_back(ui::HitEntry{});
    const std::int32_t down_y = kViewY + view_h_ - 21;
    const ui::ScrollColumn column{.up = {kScrollX, kViewY, 13, 21},
                                  .down = {kScrollX, down_y, 13, 21},
                                  .track = {kScrollX, kViewY + 21, 13, down_y - kViewY - 21}};
    column_ = scrolls_ ? column : ui::ScrollColumn{};
    if (scrolls_) {
        ui::add_scroll_column_hits(hits, column, static_cast<std::uint16_t>(kScrollUp),
                                   static_cast<std::uint16_t>(kScrollDown));
        ui::draw_scroll_column(desk, at, column, static_cast<std::size_t>(offset_), static_cast<std::size_t>(view_h_),
                               static_cast<std::size_t>(content_h_ - 2 * kSkip), drag_.thumb_held());
    }
    return hits;
}

RuleWindow::Action RuleWindow::click(std::int32_t id) {
    const int row = row_of(id);
    if (row >= 0) {
        const RuleRow r = rows_[static_cast<std::size_t>(row)];
        const int part = (id - kRowFirst) % 3;
        selected_ = row;
        if (part == 0) {  // the heading pins the description, a second click releases it
            page_->finish_edit();
            pinned_ = pinned_ == row ? -1 : row;
            OA4_LOG_DEBUG("app", "rule page: row {} {}", row, pinned_ >= 0 ? "pinned" : "released");
        } else if (r.kind == RowKind::number) {
            page_->activate(r);  // commits another field first, then starts typing
        } else {
            page_->finish_edit();
            const bool on = page_->on(r);
            if (on != (part == 1)) {
                page_->activate(r);
            }
        }
        layout();
        return Action::redraw;
    }
    page_->finish_edit();  // a click elsewhere keeps the typed value (#104)
    switch (id) {
        case kAllOff:
            page_->clear_all();
            break;
        case kAllOn:
            page_->all_on();
            break;
        case kOk:
            return Action::close;
        case kScrollUp:
        case kScrollDown:
            scroll_stops(id == kScrollUp ? -1 : 1);
            break;
        default:
            return Action::keep;
    }
    layout();
    return Action::redraw;
}

RuleWindow::Action RuleWindow::hover(std::int32_t id) {
    int row = row_of(id);
    if (row >= 0 && !is_rule(rows_[static_cast<std::size_t>(row)])) {
        row = -1;
    }
    if (row == hovered_) {
        return Action::keep;
    }
    hovered_ = row;
    return Action::redraw;
}

RuleWindow::Action RuleWindow::wheel(int notches) {
    const std::int32_t before = offset_;
    scroll_stops(-notches);
    return offset_ == before ? Action::keep : Action::redraw;
}

RuleWindow::Action RuleWindow::track(const ui::InputRouter& in, render::Point origin) {
    if (!scrolls_) {
        return Action::keep;
    }
    const auto to = drag_.follow(in, origin, column_, static_cast<std::size_t>(offset_),
                                 static_cast<std::size_t>(view_h_), static_cast<std::size_t>(content_h_ - 2 * kSkip));
    const bool held_changed = drag_.take_held_change();  // the thumb's frame turns yellow while pressed (#361)
    if (!to) {
        return held_changed ? Action::redraw : Action::keep;
    }
    const std::int32_t before = offset_;
    scroll_to(static_cast<std::int32_t>(*to));
    return offset_ == before && !held_changed ? Action::keep : Action::redraw;
}

RuleWindow::Action RuleWindow::key(std::uint16_t code) {
    // The next rule row in direction `dir` (nothing chosen yet: from the first or the last row); stays at the ends.
    const auto step = [&](int dir) {
        const int n = static_cast<int>(rows_.size());
        const int from = selected_ >= 0 ? selected_ + dir : (dir > 0 ? 0 : n - 1);
        for (int i = from; i >= 0 && i < n; i += dir) {
            if (is_rule(rows_[static_cast<std::size_t>(i)])) {
                selected_ = i;
                show_row(i);
                return;
            }
        }
    };
    if (page_->editing() && page_->key(static_cast<char>(code))) {
        layout();
        return Action::redraw;
    }
    // The player's own keys (#244): the table decides, Shift gives the upper case and counts the same.
    if (key_code_matches(KeyAction::rule_scroll_down, code)) {
        scroll_stops(3);
    } else if (key_code_matches(KeyAction::rule_scroll_up, code)) {
        scroll_stops(-3);
    } else if (key_code_matches(KeyAction::entry_next, code)) {
        step(1);
    } else if (key_code_matches(KeyAction::entry_prev, code)) {
        step(-1);
    } else if (key_code_matches(KeyAction::rule_pin, code)) {
        if (selected_ < 0) {
            step(1);
        }
        pin(pinned_ == selected_ ? -1 : selected_);
    } else {
        return Action::keep;
    }
    return Action::redraw;
}

}  // namespace oa4::app
