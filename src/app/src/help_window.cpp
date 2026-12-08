#include "oa4/app/help_window.hpp"

#include <algorithm>
#include <array>
#include <optional>

#include "oa4/app/app_window.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/app/rule_page.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::app {
namespace {

namespace col = ui::colour;

constexpr std::int32_t kLeft = 16;
constexpr std::int32_t kViewY = 30;   // first list row, below the title bar
constexpr std::int32_t kPitch = 16;   // one ASC16L row
constexpr std::int32_t kFooter = 44;  // rule, two hint lines, the OK button and the bottom margin
constexpr std::int32_t kTextX = kLeft + 8 * static_cast<std::int32_t>(kHelpKeyColumns + 1);
constexpr std::int32_t kScrollX = HelpWindow::kWidth - kLeft - 13;
constexpr std::int32_t kRight = kScrollX - 6;  // the list's right edge (the rules of the headings end here)
constexpr std::int32_t kButtonW = 64;
constexpr std::int32_t kButtonH = 22;
static_assert(kTextX + 8 * static_cast<std::int32_t>(kHelpTextColumns) <= kRight);
static_assert(kLeft + kHelpHintWidth <= HelpWindow::kWidth - kLeft - kButtonW - 8);

struct Tr {
    std::string_view de;
    std::string_view en;
};

std::string_view tr(Language l, const Tr& t) {
    return l == Language::de ? t.de : t.en;
}

ui::HitEntry box(std::uint16_t id, const render::Rect& r) {
    return ui::make_box(ui::kHitOffset, id, r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, ui::kFlagHoverGrey);
}

}  // namespace

std::vector<std::string> help_text_lines(std::string_view game_text) {
    return wrap_text(game_text, kHelpTextColumns);
}

std::vector<HelpLine> help_lines(Language language) {
    std::vector<HelpLine> out;
    const bool de = language == Language::de;
    std::optional<KeyGroup> group;
    for (const KeyBinding& b : key_bindings()) {
        if (b.group == KeyGroup::editor) {
            continue;  // the map editor shows its own keys in its F1 help (editor_ui)
        }
        if (b.group != group) {
            if (group) {
                out.push_back({.kind = HelpLine::Kind::blank, .keys = {}, .text = {}});
            }
            group = b.group;
            out.push_back({.kind = HelpLine::Kind::heading,
                           .keys = {},
                           .text = to_game_text(key_group_title(b.group, language))});
        }
        const std::vector<std::string> text = help_text_lines(to_game_text(de ? b.text_de : b.text_en));
        for (std::size_t i = 0; i < text.size(); ++i) {
            out.push_back({.kind = i == 0 ? HelpLine::Kind::binding : HelpLine::Kind::more,
                           .keys = i == 0 ? to_game_text(key_label(b.action, language)) : std::string{},
                           .text = text[i]});
        }
    }
    return out;
}

std::string help_caption(Language language) {
    return to_game_text(tr(language, {"TASTEN", "KEYS"}));
}

std::vector<std::string> help_hint(Language language) {
    const std::array<Tr, 2> lines{
        {{"BLÄTTERN: MAUSRAD, PFEILTASTEN, BILD AUF / AB, POS1 / ENDE",
          "SCROLL: MOUSE WHEEL, ARROW KEYS, PAGE UP / DOWN, HOME / END"},
         {"SCHLIESSEN: ESC, RECHTSKLICK, F1, H ODER OK", "CLOSE: ESC, RIGHT CLICK, F1, H OR OK"}}};
    std::vector<std::string> out;
    for (const Tr& t : lines) {
        out.push_back(to_small_text(to_game_text(tr(language, t))));
    }
    if (key_overridden(KeyAction::help)) {  // the player's own key (#212) instead of "F1, H"
        const bool de = language == Language::de;
        const std::string close = std::string{de ? "SCHLIESSEN: ESC, RECHTSKLICK, " : "CLOSE: ESC, RIGHT CLICK, "} +
                                  key_label(KeyAction::help, language) + (de ? " ODER OK" : " OR OK");
        out.back() = to_small_text(to_game_text(close));
    }
    return out;
}

std::int32_t small_text_width(std::string_view small_text) noexcept {
    std::int32_t w = 0;
    for (const char c : small_text) {
        w += c == ' ' ? 3 : 6;
    }
    return w;
}

bool HelpWindow::open(ui::Desktop& desk, Language language) {
    if (open_) {
        close(desk);
    }
    language_ = language;
    lines_ = help_lines(language);
    const render::Size canvas = desk.canvas().framebuffer().size();
    const auto need = kViewY + static_cast<std::int32_t>(lines_.size()) * kPitch + kFooter;
    const std::int32_t h = std::min(need, canvas.h - 32);
    visible_ = static_cast<std::size_t>(std::max(1, (h - kViewY - kFooter) / kPitch));
    const std::int32_t height = kViewY + static_cast<std::int32_t>(visible_) * kPitch + kFooter;
    rect_ = {(canvas.w - kWidth) / 2, std::max(16, (canvas.h - height) / 2), kWidth, height};
    top_ = 0;
    OA4_LOG_SCOPE("HelpWindow::open", "lang={} lines={} visible={} rect={},{} {}x{}", language_code(language),
                  lines_.size(), visible_, rect_.x, rect_.y, rect_.w, rect_.h);
    {
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        if (!desk.stack().save(desk.canvas(), kSaveId, rect_.x, rect_.y, rect_.w, rect_.h)) {
            OA4_LOG_WARN("app", "help not opened: no free background slot ({} used)", desk.stack().used());
            return false;
        }
    }
    open_ = true;
    draw(desk);
    OA4_LOG_INFO("app", "help opened ({} lines, {} visible)", lines_.size(), visible_);
    return true;
}

void HelpWindow::close(ui::Desktop& desk) {
    if (!open_) {
        return;
    }
    {
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        desk.stack().restore(desk.canvas(), kSaveId, rect_.x, rect_.y);
    }
    open_ = false;
    OA4_LOG_INFO("app", "help closed");
}

void HelpWindow::scroll(ui::Desktop& desk, std::ptrdiff_t lines) {
    const auto to = std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(top_) + lines, 0,
                                               static_cast<std::ptrdiff_t>(max_top()));
    if (static_cast<std::size_t>(to) == top_) {
        return;
    }
    top_ = static_cast<std::size_t>(to);
    OA4_LOG_TRACE("app", "help scrolled to line {} of {}", top_, lines_.size());
    draw(desk);
}

void HelpWindow::wheel(ui::Desktop& desk, int notches) {
    if (open_) {
        scroll(desk, -notches);
    }
}

void HelpWindow::update(ui::Desktop& desk) {
    if (!open_) {
        return;
    }
    ui::InputRouter& in = desk.input();
    const auto page = static_cast<std::ptrdiff_t>(std::max<std::size_t>(1, visible_ - 1));
    while (const std::optional<ui::KeyInput> k = in.take_key()) {
        const bool plain = !k->shift_left && !k->shift_right && !k->ctrl && !k->alt;
        if (key_matches(KeyAction::help, *k) || (plain && (k->key == ui::Key::escape || k->key == ui::Key::del))) {
            close(desk);
            in.clear_presses();
            return;
        }
        switch (k->key) {
            case ui::Key::up:
                scroll(desk, -1);
                break;
            case ui::Key::down:
                scroll(desk, 1);
                break;
            case ui::Key::page_up:
                scroll(desk, -page);
                break;
            case ui::Key::page_down:
                scroll(desk, page);
                break;
            case ui::Key::home:
                scroll(desk, -static_cast<std::ptrdiff_t>(lines_.size()));
                break;
            case ui::Key::end:
                scroll(desk, static_cast<std::ptrdiff_t>(lines_.size()));
                break;
            default:
                break;  // every other key does nothing while the help is open
        }
    }
    if (scrolls()) {  // the thumb and the track with the mouse (#345)
        if (const auto to = drag_.follow(desk.input(), {rect_.x, rect_.y}, column_, top_, visible_, lines_.size())) {
            scroll(desk, static_cast<std::ptrdiff_t>(*to) - static_cast<std::ptrdiff_t>(top_));
        }
        drag_.refresh(desk, {rect_.x, rect_.y}, column_, top_, visible_, lines_.size());
    }
    const std::array<const ui::HitTable*, 1> tables{&hits_};
    const ui::PollResult r = desk.poll({.dx = rect_.x, .dy = rect_.y, .tables = tables});
    switch (r.code) {
        case ui::event::escape:  // a right click
        case kOk:
            close(desk);
            break;
        case kScrollUp:
            scroll(desk, -1);
            break;
        case kScrollDown:
            scroll(desk, 1);
            break;
        default:
            break;
    }
}

void HelpWindow::draw(ui::Desktop& desk) {
    const ui::CursorPause pause(desk);
    desk.hover().clear(desk.canvas());
    ui::Canvas& c = desk.canvas();
    const ui::FmtFonts& fonts = desk.resources().fonts;
    const render::Point at{rect_.x, rect_.y};
    draw_window_frame(c, fonts, rect_, help_caption(language_));
    for (std::size_t i = 0; i < visible_ && top_ + i < lines_.size(); ++i) {
        const HelpLine& line = lines_[top_ + i];
        const std::int32_t y = at.y + kViewY + static_cast<std::int32_t>(i) * kPitch;
        if (line.kind == HelpLine::Kind::heading) {
            // Like the rule pages' group headings: the name centred between two grey rules.
            const auto w = static_cast<std::int32_t>(line.text.size()) * 8;
            const std::int32_t x = at.x + kLeft + (kRight - kLeft - w) / 2;
            draw_label(c, fonts, {x, y + 1}, line.text);
            c.box(at.x + kLeft, y + 8, x - 8, y + 8, col::grey);
            c.box(x + w + 6, y + 8, at.x + kRight, y + 8, col::grey);
            continue;
        }
        if (line.kind == HelpLine::Kind::blank) {
            continue;
        }
        if (line.kind == HelpLine::Kind::binding) {
            draw_label(c, fonts, {at.x + kLeft, y + 1}, line.keys);
        }
        draw_label(c, fonts, {at.x + kTextX, y + 1}, line.text);
    }
    // Footer: a rule, the hint in the small font, OK.
    const std::int32_t foot = kViewY + static_cast<std::int32_t>(visible_) * kPitch + 3;
    c.box(at.x + kLeft, at.y + foot, at.x + rect_.w - kLeft - 1, at.y + foot, col::grey);
    if (fonts.asc08s != nullptr) {
        std::int32_t y = foot + 8;
        for (const std::string& hint : help_hint(language_)) {
            ui::draw_text8(c, *fonts.asc08s, hint, at.x + kLeft, at.y + y, col::black);
            y += 11;
        }
    }
    const render::Rect ok{rect_.w - kLeft - kButtonW, foot + 9, kButtonW, kButtonH};
    draw_button(c, fonts, {at.x + ok.x, at.y + ok.y, ok.w, ok.h}, text(Text::ok, language_));
    hits_ = {box(kOk, ok), ui::HitEntry{}};
    if (scrolls()) {
        const std::int32_t view_h = static_cast<std::int32_t>(visible_) * kPitch;
        const std::int32_t down_y = kViewY + view_h - 21;
        const ui::ScrollColumn column{.up = {kScrollX, kViewY, 13, 21},
                                      .down = {kScrollX, down_y, 13, 21},
                                      .track = {kScrollX, kViewY + 21, 13, down_y - kViewY - 21}};
        ui::add_scroll_column_hits(hits_, column, kScrollUp, kScrollDown);
        column_ = column;
        ui::draw_scroll_column(desk, at, column, top_, visible_, lines_.size(), drag_.thumb_held());
    }
}

}  // namespace oa4::app
