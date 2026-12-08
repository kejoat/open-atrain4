#include "oa4/app/keybind_window.hpp"

#include <algorithm>
#include <array>

#include "oa4/app/app_window.hpp"
#include "oa4/app/help_window.hpp"
#include "oa4/app/rule_page.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::app {
namespace {

namespace col = ui::colour;

constexpr std::int32_t kLeft = 16;
constexpr std::int32_t kViewY = 30;
constexpr std::int32_t kPitch = 16;
constexpr std::int32_t kFooter = 44;
constexpr std::int32_t kTextX = kLeft + 8 * static_cast<std::int32_t>(kKeybindKeyColumns + 1);
constexpr std::int32_t kScrollX = KeybindWindow::kWidth - kLeft - 13;
constexpr std::int32_t kRight = kScrollX - 6;
constexpr std::int32_t kRowButtonX = kTextX + 8 * static_cast<std::int32_t>(kKeybindTextColumns) + 6;
constexpr std::int32_t kRowButtonW = kRight - kRowButtonX;
constexpr std::int32_t kButtonH = 22;
constexpr std::int32_t kOkW = 64;
constexpr std::int32_t kResetAllW = 128;
static_assert(kTextX + 8 * static_cast<std::int32_t>(kKeybindTextColumns) < kRowButtonX);
static_assert(kRowButtonW >= 8 * 6 + 12);
static_assert(kLeft + kKeybindHintWidth <= KeybindWindow::kWidth - kLeft - kOkW - kResetAllW - 16);

struct Tr {
    std::string_view de;
    std::string_view en;
};

std::string_view tr(Language l, const Tr& t) {
    return l == Language::de ? t.de : t.en;
}

ui::HitEntry box(std::uint16_t id, const render::Rect& r, std::uint16_t flags = 0) {
    return ui::make_box(ui::kHitOffset, id, r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, flags);
}

constexpr std::array<Tr, 19> kContextTitles{{{"ÜBERALL", "EVERYWHERE"},
                                             {"KARTENBILD", "MAP SCREEN"},
                                             {"WERKZEUGE", "TOOLS"},
                                             {"GROSSPROJEKT", "SUPER PROJECT"},
                                             {"MENÜS UND FENSTER", "MENUS AND WINDOWS"},
                                             {"LISTEN", "LISTS"},
                                             {"REGELSEITEN", "RULE PAGES"},
                                             {"MODS", "MODS"},
                                             {"OPTIONEN", "OPTIONS"},
                                             {"FRAGEN", "QUESTIONS"},
                                             {"NAMENSEINGABE", "NAME ENTRY"},
                                             {"SCHNELLGANG", "FAST FORWARD"},
                                             {"SPIELTAKT-ZEILE", "SPEED ROW"},
                                             {"SPIELTAKT-FENSTER", "SPEED WINDOW"},
                                             {"VIDEOS", "VIDEOS"},
                                             {"ANMELDEFORMULAR", "IDENTIFICATION FORM"},
                                             {"HILFE", "HELP"},
                                             {"KARTENEDITOR", "MAP EDITOR"},
                                             {"KARTENEDITOR (BAHNHOF)", "MAP EDITOR (STATION TOOL)"}}};
static_assert(kContextTitles.size() == static_cast<std::size_t>(KeyContext::editor_station) + 1);

}  // namespace

std::string_view key_context_title(KeyContext context, Language language) noexcept {
    return tr(language, kContextTitles.at(static_cast<std::size_t>(context)));
}

std::vector<KeybindLine> keybind_lines(Language language) {
    std::vector<KeybindLine> out;
    const bool de = language == Language::de;
    const std::span<const KeyBinding> all = key_bindings();
    bool first = true;
    for (std::size_t c = 0; c < kContextTitles.size(); ++c) {
        const auto context = static_cast<KeyContext>(c);
        bool heading = false;
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (all[i].context != context) {
                continue;
            }
            if (!heading) {
                heading = true;
                if (!first) {
                    out.push_back({.kind = KeybindLine::Kind::blank, .row = 0, .text = {}});
                }
                first = false;
                out.push_back(
                    {.kind = KeybindLine::Kind::heading, .text = to_game_text(key_context_title(context, language))});
            }
            const std::vector<std::string> text =
                wrap_text(to_game_text(de ? all[i].text_de : all[i].text_en), kKeybindTextColumns);
            for (std::size_t l = 0; l < text.size(); ++l) {
                out.push_back(
                    {.kind = l == 0 ? KeybindLine::Kind::binding : KeybindLine::Kind::more, .row = i, .text = text[l]});
            }
        }
    }
    return out;
}

std::vector<std::string> keybind_hint(Language language) {
    const std::array<Tr, 2> lines{{{"ZEILE ANKLICKEN, DANN DIE NEUE TASTE DRÜCKEN (ESC BRICHT AB)",
                                    "CLICK A ROW, THEN PRESS THE NEW KEY (ESC CANCELS)"},
                                   {"BLÄTTERN: RAD, PFEILE, BILD AUF / AB   SCHLIESSEN: ESC ODER OK",
                                    "SCROLL: WHEEL, ARROWS, PAGE UP / DOWN   CLOSE: ESC OR OK"}}};
    std::vector<std::string> out;
    for (const Tr& t : lines) {
        out.push_back(to_small_text(to_game_text(tr(language, t))));
    }
    return out;
}

bool KeybindWindow::open(ui::Desktop& desk, Language language, Settings& settings, std::function<void()> changed) {
    if (open_) {
        close(desk);
    }
    language_ = language;
    settings_ = &settings;
    changed_ = std::move(changed);
    lines_ = keybind_lines(language);
    capture_.reset();
    selected_.reset();
    shown_.reset();
    status_ = KeybindStatus::none;
    const render::Size canvas = desk.canvas().framebuffer().size();
    const auto need = kViewY + static_cast<std::int32_t>(lines_.size()) * kPitch + kFooter;
    const std::int32_t h = std::min(need, canvas.h - 32);
    visible_ = static_cast<std::size_t>(std::max(1, (h - kViewY - kFooter) / kPitch));
    const std::int32_t height = kViewY + static_cast<std::int32_t>(visible_) * kPitch + kFooter;
    rect_ = {(canvas.w - kWidth) / 2, std::max(16, (canvas.h - height) / 2), kWidth, height};
    top_ = 0;
    OA4_LOG_SCOPE("KeybindWindow::open", "lang={} lines={} visible={} rect={},{} {}x{}", language_code(language),
                  lines_.size(), visible_, rect_.x, rect_.y, rect_.w, rect_.h);
    {
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        if (!desk.stack().save(desk.canvas(), kSaveId, rect_.x, rect_.y, rect_.w, rect_.h)) {
            OA4_LOG_WARN("app", "keybindings not opened: no free background slot ({} used)", desk.stack().used());
            return false;
        }
    }
    open_ = true;
    draw(desk);
    OA4_LOG_INFO("app", "keybindings opened ({} lines, {} visible)", lines_.size(), visible_);
    return true;
}

void KeybindWindow::close(ui::Desktop& desk) {
    if (!open_) {
        return;
    }
    {
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        desk.stack().restore(desk.canvas(), kSaveId, rect_.x, rect_.y);
    }
    open_ = false;
    capture_.reset();
    OA4_LOG_INFO("app", "keybindings closed");
}

void KeybindWindow::scroll(ui::Desktop& desk, std::ptrdiff_t lines) {
    const auto to = std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(top_) + lines, 0,
                                               static_cast<std::ptrdiff_t>(max_top()));
    if (static_cast<std::size_t>(to) == top_) {
        return;
    }
    top_ = static_cast<std::size_t>(to);
    draw(desk);
}

void KeybindWindow::wheel(ui::Desktop& desk, int notches) {
    if (open_) {
        scroll(desk, -notches);
    }
}

render::Rect KeybindWindow::row_box(KeyAction action) const noexcept {
    const std::span<const KeyBinding> all = key_bindings();
    for (std::size_t i = 0; i < visible_ && top_ + i < lines_.size(); ++i) {
        const KeybindLine& line = lines_[top_ + i];
        if (line.kind == KeybindLine::Kind::binding && all[line.row].action == action) {
            return {kLeft, kViewY + static_cast<std::int32_t>(i) * kPitch, kRight - kLeft, kPitch};
        }
    }
    return {};
}

bool KeybindWindow::begin_capture(ui::Desktop& desk, KeyAction action) {
    selected_ = action;
    if (!key_rebindable(action)) {
        apply(desk, KeybindStatus::fixed_row);
        return false;
    }
    capture_ = action;
    apply(desk, KeybindStatus::waiting);
    return true;
}

void KeybindWindow::apply(ui::Desktop& desk, KeybindStatus status, std::optional<KeyAction> shown) {
    status_ = status;
    shown_ = shown;
    draw(desk);
}

void KeybindWindow::key_pressed(ui::Desktop& desk, const ui::KeyInput& key) {
    const bool plain = !key.shift_left && !key.shift_right && !key.ctrl && !key.alt;
    if (capture_) {
        if (key.key == ui::Key::escape && plain) {
            capture_.reset();
            apply(desk, KeybindStatus::none);
            return;
        }
        const KeyAction action = *capture_;
        const RebindOutcome r = rebind_key(settings_->key_overrides, action, key);
        switch (r.result) {
            case RebindResult::ok:
                capture_.reset();
                if (changed_) {
                    changed_();
                }
                apply(desk, KeybindStatus::saved);
                break;
            case RebindResult::conflict:  // the row keeps waiting: another key, or Esc
                apply(desk, KeybindStatus::conflict, r.other);
                break;
            case RebindResult::bad_key:
                apply(desk, key_char_only(action) ? KeybindStatus::bad_char_key : KeybindStatus::bad_key);
                break;
            case RebindResult::not_rebindable:
                capture_.reset();
                apply(desk, KeybindStatus::fixed_row);
                break;
        }
        return;
    }
    if (plain && (key.key == ui::Key::escape || key.key == ui::Key::del)) {
        close(desk);
        return;
    }
    const auto page = static_cast<std::ptrdiff_t>(std::max<std::size_t>(1, visible_ - 1));
    switch (key.key) {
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
            break;
    }
}

void KeybindWindow::update(ui::Desktop& desk) {
    if (!open_) {
        return;
    }
    ui::InputRouter& in = desk.input();
    bool keys = false;
    while (const std::optional<ui::KeyInput> k = in.take_key()) {
        keys = true;
        key_pressed(desk, *k);
        if (!open_) {
            break;
        }
    }
    if (keys) {
        in.clear_presses();  // Enter / Insert / Esc also make the router press a button: not here
        if (!open_) {
            return;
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
    const std::span<const KeyBinding> all = key_bindings();
    if (r.code == ui::event::escape) {  // a right click: cancels a waiting row, else closes
        if (capture_) {
            capture_.reset();
            apply(desk, KeybindStatus::none);
        } else {
            close(desk);
        }
        return;
    }
    switch (r.code) {
        case kOk:
            close(desk);
            return;
        case kScrollUp:
            scroll(desk, -1);
            return;
        case kScrollDown:
            scroll(desk, 1);
            return;
        case kResetAll:
            reset_all_keys(settings_->key_overrides);
            capture_.reset();
            if (changed_) {
                changed_();
            }
            apply(desk, KeybindStatus::saved);
            return;
        default:
            break;
    }
    if (r.code >= kResetBase && r.code < kResetBase + all.size()) {
        const KeyAction action = all[r.code - kResetBase].action;
        reset_key(settings_->key_overrides, action);
        capture_.reset();
        if (changed_) {
            changed_();
        }
        apply(desk, KeybindStatus::saved);
    } else if (r.code >= kRowBase && r.code < kRowBase + all.size()) {
        begin_capture(desk, all[r.code - kRowBase].action);
    }
}

void KeybindWindow::draw(ui::Desktop& desk) {
    const ui::CursorPause pause(desk);
    desk.hover().clear(desk.canvas());
    ui::Canvas& c = desk.canvas();
    const ui::FmtFonts& fonts = desk.resources().fonts;
    const render::Point at{rect_.x, rect_.y};
    const std::span<const KeyBinding> all = key_bindings();
    const bool de = language_ == Language::de;
    draw_window_frame(c, fonts, rect_, to_game_text(tr(language_, {"TASTENBELEGUNG", "KEYBINDINGS"})));
    hits_.clear();
    std::vector<ui::HitEntry> buttons;
    for (std::size_t i = 0; i < visible_ && top_ + i < lines_.size(); ++i) {
        const KeybindLine& line = lines_[top_ + i];
        const std::int32_t y = at.y + kViewY + static_cast<std::int32_t>(i) * kPitch;
        if (line.kind == KeybindLine::Kind::heading) {
            const auto w = static_cast<std::int32_t>(line.text.size()) * 8;
            const std::int32_t x = at.x + kLeft + (kRight - kLeft - w) / 2;
            draw_label(c, fonts, {x, y + 1}, line.text);
            c.box(at.x + kLeft, y + 8, x - 8, y + 8, col::grey);
            c.box(x + w + 6, y + 8, at.x + kRight, y + 8, col::grey);
            continue;
        }
        if (line.kind == KeybindLine::Kind::blank) {
            continue;
        }
        const KeyBinding& b = all[line.row];
        const bool selected = selected_ && *selected_ == b.action;
        const bool waiting = capture_ && *capture_ == b.action;
        if (selected) {
            c.box(at.x + kLeft - 2, y, at.x + kRight, y + kPitch - 1, waiting ? col::hover_yellow : col::white);
        }
        if (line.kind == KeybindLine::Kind::binding) {
            std::string keys = waiting ? to_game_text(tr(language_, {"TASTE DRÜCKEN", "PRESS A KEY"}))
                                       : to_game_text(key_label(b.action, language_));
            if (keys.size() > kKeybindKeyColumns) {
                keys.resize(kKeybindKeyColumns);
            }
            draw_label(c, fonts, {at.x + kLeft, y + 1}, keys);
            if (key_overridden(b.action) && !waiting) {
                const render::Rect r{kRowButtonX, kViewY + static_cast<std::int32_t>(i) * kPitch, kRowButtonW, kPitch};
                draw_button(c, fonts, {at.x + r.x, at.y + r.y, r.w, r.h},
                            to_game_text(tr(language_, {"ZURÜCK", "RESET"})));
                buttons.push_back(box(static_cast<std::uint16_t>(kResetBase + line.row), r, ui::kFlagHoverGrey));
            }
        }
        draw_label(c, fonts, {at.x + kTextX, y + 1}, line.text);
        const std::int32_t right = key_overridden(b.action) ? kRowButtonX - 2 : kRight;
        hits_.push_back(box(static_cast<std::uint16_t>(kRowBase + line.row),
                            {kLeft, kViewY + static_cast<std::int32_t>(i) * kPitch, right - kLeft, kPitch}));
    }
    hits_.insert(hits_.begin(), buttons.begin(), buttons.end());
    // Footer: a rule, two hint lines in the small font, ALLE ZURÜCK and OK.
    const std::int32_t foot = kViewY + static_cast<std::int32_t>(visible_) * kPitch + 3;
    c.box(at.x + kLeft, at.y + foot, at.x + rect_.w - kLeft - 1, at.y + foot, col::grey);
    if (fonts.asc08s != nullptr) {
        std::vector<std::string> hint = keybind_hint(language_);
        const std::span<const KeyBinding> table = key_bindings();
        const auto of = [&](KeyAction a) -> const KeyBinding& {
            return *std::ranges::find(table, a, &KeyBinding::action);
        };
        std::string message;
        switch (status_) {
            case KeybindStatus::waiting:
                message = tr(language_, {"NEUE TASTE DRÜCKEN, ESC BRICHT AB", "PRESS THE NEW KEY, ESC CANCELS"});
                break;
            case KeybindStatus::fixed_row:
                message = tr(language_, {"FEST: ORIGINALTASTE ODER MAUS, NUR ZUR INFO",
                                         "FIXED: ORIGINAL KEY OR MOUSE, FOR INFORMATION"});
                break;
            case KeybindStatus::bad_key:
                message =
                    tr(language_, {"DIESE TASTE GEHT NICHT, ANDERE TASTE DRÜCKEN", "NOT THIS KEY, PRESS ANOTHER"});
                break;
            case KeybindStatus::bad_char_key:
                message = tr(language_,
                             {"NUR EINE EINZELNE TASTE, OHNE STRG/ALT/UMSCH", "ONLY A SINGLE KEY, NO CTRL/ALT/SHIFT"});
                break;
            case KeybindStatus::conflict: {
                const std::string_view other_text = shown_ ? (de ? of(*shown_).text_de : of(*shown_).text_en) : "";
                const std::vector<std::string> first = wrap_text(to_game_text(other_text), kKeybindTextColumns);
                message = tr(language_, {"BELEGT: ", "TAKEN: "});
                message += first.empty() ? std::string{} : first.front();
                break;
            }
            case KeybindStatus::saved:
                message = tr(language_, {"GESPEICHERT", "SAVED"});
                break;
            case KeybindStatus::none:
                break;
        }
        if (!message.empty()) {
            hint[0] = to_small_text(to_game_text(message));
        }
        std::int32_t y = foot + 8;
        for (const std::string& h : hint) {
            ui::draw_text8(c, *fonts.asc08s, h, at.x + kLeft, at.y + y, col::black);
            y += 11;
        }
    }
    const render::Rect ok{rect_.w - kLeft - kOkW, foot + 9, kOkW, kButtonH};
    const render::Rect all_reset{ok.x - 8 - kResetAllW, foot + 9, kResetAllW, kButtonH};
    draw_button(c, fonts, {at.x + ok.x, at.y + ok.y, ok.w, ok.h}, text(Text::ok, language_));
    draw_button(c, fonts, {at.x + all_reset.x, at.y + all_reset.y, all_reset.w, all_reset.h},
                to_game_text(tr(language_, {"ALLE ZURÜCK", "RESET ALL"})));
    hits_.push_back(box(kOk, ok, ui::kFlagHoverGrey));
    hits_.push_back(box(kResetAll, all_reset, ui::kFlagHoverGrey));
    hits_.push_back(ui::HitEntry{});
    // The scroll column's hits go before the end entry (add_scroll_column_hits appends its own).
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
