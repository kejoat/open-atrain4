// The dialogs of the mods' ui scripts in the original's window style (mod_dialog.hpp).
#include "oa4/app/mod_dialog.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/app/rule_page.hpp"
#include "oa4/core/log.hpp"

namespace oa4::app {

namespace {

constexpr std::int32_t kW = kModDialogWidth;
constexpr std::int32_t kMargin = 16;
constexpr std::int32_t kTop = 34;  // first content row under the caption bar
constexpr std::int32_t kLineH = 16;
constexpr std::int32_t kCharW = 8;
constexpr std::int32_t kArrowW = 18;
constexpr std::size_t kTextCols = (kW - 2 * kMargin) / kCharW;
constexpr std::size_t kTextColsScrolling = (kW - 2 * kMargin - kArrowW - 4) / kCharW;
constexpr std::int32_t kFieldH = 22;
constexpr std::int32_t kStepW = 20;
constexpr std::int32_t kPlusX = kW - kMargin - kStepW;
constexpr std::int32_t kMinusX = kPlusX - kStepW - 2;
constexpr std::int32_t kValueW = 120;
constexpr std::int32_t kValueX = kMinusX - 4 - kValueW;
constexpr std::size_t kLabelCols = static_cast<std::size_t>(kValueX - kMargin - 12 - 4) / kCharW;
constexpr std::int32_t kButtonH = 22;
constexpr std::int32_t kButtonGap = 6;
constexpr std::size_t kMaxDigits = 9;

constexpr std::int32_t kIdMinus = 1120;
constexpr std::int32_t kIdPlus = 1140;
constexpr std::int32_t kIdButton = 1200;  // + button
constexpr std::int32_t kIdTextUp = 1300;
constexpr std::int32_t kIdTextDown = 1301;

struct Tr {
    std::string_view de;
    std::string_view en;
};

std::string tr(Language lang, const Tr& t) {
    return std::string{lang == Language::de ? t.de : t.en};
}

// The game's font draws '_' as an arrow: show a hyphen instead (as the Mods window does).
std::string game_text(std::string_view utf8) {
    std::string out = to_game_text(utf8);
    std::ranges::replace(out, '_', '-');
    return out;
}

std::string cut(std::string s, std::size_t cols) {
    if (s.size() > cols) {
        s = s.substr(0, cols - 2) + "..";
    }
    return s;
}

// Text lines and whether they scroll (more than kModDialogTextLines lines).
std::pair<std::vector<std::string>, bool> text_lines(const scripting::UiDialog& d) {
    if (d.text.empty()) {
        return {{}, false};
    }
    const std::string text = game_text(d.text);
    const auto wrap = [&text](std::size_t cols) {
        std::vector<std::string> lines = wrap_text(text, cols);
        for (std::string& l : lines) {
            l = l.substr(0, cols);  // a word longer than a line is cut, not drawn over the frame
        }
        return lines;
    };
    std::vector<std::string> lines = wrap(kTextCols);
    if (lines.size() <= kModDialogTextLines) {
        return {std::move(lines), false};
    }
    return {wrap(kTextColsScrolling), true};
}

struct Layout {
    std::int32_t text_h = 0;
    std::int32_t fields_y = 0;
    std::int32_t hint_y = 0;
    std::int32_t buttons_y = 0;
    std::int32_t height = 0;
};

Layout layout(const scripting::UiDialog& d) {
    Layout l;
    const auto lines = text_lines(d).first.size();
    l.text_h = static_cast<std::int32_t>(std::min(lines, kModDialogTextLines)) * kLineH;
    l.fields_y = kTop + l.text_h + (l.text_h > 0 ? 8 : 0);
    l.hint_y = l.fields_y + static_cast<std::int32_t>(d.fields.size()) * kFieldH + (d.fields.empty() ? 0 : 4);
    l.buttons_y = l.hint_y + kLineH + 6;
    l.height = l.buttons_y + kButtonH + 12;
    return l;
}

std::int32_t button_width(const scripting::UiDialogButton& b) {
    const auto chars = static_cast<std::int32_t>(std::min<std::size_t>(game_text(b.label).size(), 24));
    return std::max<std::int32_t>(64, chars * kCharW + 24);
}

// Buttons centred in a row; at most 4 (mods_ui.cpp), each at most 24 characters wide.
std::vector<render::Rect> button_rects(const scripting::UiDialog& d, std::int32_t y) {
    std::int32_t total = 0;
    for (const auto& b : d.buttons) {
        total += button_width(b) + (total > 0 ? kButtonGap : 0);
    }
    std::int32_t x = std::max(kMargin, (kW - total) / 2);
    std::vector<render::Rect> out;
    for (const auto& b : d.buttons) {
        const std::int32_t w = button_width(b);
        out.push_back({x, y, w, kButtonH});
        x += w + kButtonGap;
    }
    return out;
}

int field_count(const ModDialogState& s) {
    return static_cast<int>(s.dialog.fields.size());
}

int focus_count(const ModDialogState& s) {
    return field_count(s) + static_cast<int>(s.dialog.buttons.size());
}

// Applies typed digits to the focused field (clamped to its range) and ends typing.
void commit_typing(ModDialogState& s) {
    if (s.typing.empty() || s.focus >= field_count(s)) {
        s.typing.clear();
        return;
    }
    scripting::UiDialogField& f = s.dialog.fields[static_cast<std::size_t>(s.focus)];
    std::int64_t v = 0;
    for (const char c : s.typing) {
        v = v * 10 + (c - '0');
    }
    f.value = std::clamp(v, f.min, f.max);
    s.typing.clear();
}

void step_field(ModDialogState& s, int field, std::int64_t delta) {
    if (field < 0 || field >= field_count(s)) {
        return;
    }
    if (field != s.focus) {
        commit_typing(s);
        s.focus = field;
    }
    commit_typing(s);
    scripting::UiDialogField& f = s.dialog.fields[static_cast<std::size_t>(field)];
    f.value = std::clamp(f.value + delta, f.min, f.max);
}

void scroll_text(ModDialogState& s, int lines) {
    const auto total = static_cast<int>(text_lines(s.dialog).first.size());
    s.text_first = std::clamp(s.text_first + lines, 0, std::max(0, total - static_cast<int>(kModDialogTextLines)));
}

std::vector<WindowButton> make_buttons(const ModDialogState& s) {
    const Layout l = layout(s.dialog);
    std::vector<WindowButton> b;
    if (text_lines(s.dialog).second) {
        b.push_back({.id = kIdTextUp, .rect = {kW - kMargin - kArrowW, kTop, kArrowW, 18}, .arrow = ButtonArrow::up});
        b.push_back({.id = kIdTextDown,
                     .rect = {kW - kMargin - kArrowW, kTop + l.text_h - 18, kArrowW, 18},
                     .arrow = ButtonArrow::down});
    }
    for (int i = 0; i < field_count(s); ++i) {
        const std::int32_t y = l.fields_y + kFieldH * i;
        b.push_back({.id = kIdMinus + i,
                     .rect = {kMinusX, y, kStepW, kFieldH - 2},
                     .arrow = ButtonArrow::down,
                     .scrolls = false});
        b.push_back(
            {.id = kIdPlus + i, .rect = {kPlusX, y, kStepW, kFieldH - 2}, .arrow = ButtonArrow::up, .scrolls = false});
    }
    const std::vector<render::Rect> rects = button_rects(s.dialog, l.buttons_y);
    for (std::size_t i = 0; i < rects.size(); ++i) {
        b.push_back({.id = kIdButton + static_cast<std::int32_t>(i),
                     .rect = rects[i],
                     .label = cut(game_text(s.dialog.buttons[i].label), 24)});
    }
    return b;
}

WindowAction choose(ModDialogState& s, std::size_t button) {
    commit_typing(s);
    s.chosen = s.dialog.buttons[button].id;
    OA4_LOG_INFO("mods", "dialog {} of mod '{}': button '{}'", s.dialog.id, s.dialog.mod, log::untrusted(s.chosen));
    return WindowAction::close;
}

WindowAction click(ModDialogState& s, std::int32_t id) {
    const int fields = field_count(s);
    if (id >= kIdButton && id < kIdButton + static_cast<std::int32_t>(s.dialog.buttons.size())) {
        return choose(s, static_cast<std::size_t>(id - kIdButton));
    }
    if (id >= kIdMinus && id < kIdMinus + fields) {
        step_field(s, id - kIdMinus, -1);
    } else if (id >= kIdPlus && id < kIdPlus + fields) {
        step_field(s, id - kIdPlus, 1);
    } else if (id == kIdTextUp || id == kIdTextDown) {
        scroll_text(s, id == kIdTextUp ? -3 : 3);
    } else {
        return WindowAction::keep;
    }
    return WindowAction::redraw;
}

WindowAction key(ModDialogState& s, std::uint16_t code) {
    const int fields = field_count(s);
    const bool on_field = s.focus < fields;
    if (code == ui::event::backspace) {
        if (!on_field) {
            return WindowAction::keep;
        }
        if (s.typing.empty()) {  // start editing the shown value
            const std::int64_t v = s.dialog.fields[static_cast<std::size_t>(s.focus)].value;
            s.typing = v > 0 ? std::to_string(v) : std::string{};
        }
        if (!s.typing.empty()) {
            s.typing.pop_back();
        }
        if (s.typing.empty()) {
            s.typing = "0";
        }
        return WindowAction::redraw;
    }
    const char c = static_cast<char>(code < 0x80 ? std::tolower(static_cast<int>(code)) : 0);
    if (c >= '0' && c <= '9') {
        if (!on_field) {
            return WindowAction::keep;
        }
        if (s.typing == "0") {
            s.typing.clear();
        }
        if (s.typing.size() < kMaxDigits) {
            s.typing.push_back(c);
        }
        return WindowAction::redraw;
    }
    switch (c) {
        case 'b':
        case 'n': {
            commit_typing(s);
            const int n = focus_count(s);
            s.focus = std::clamp(s.focus + (c == 'b' ? -1 : 1), 0, std::max(0, n - 1));
            return WindowAction::redraw;
        }
        case '+':
        case '=':
        case '-':
            if (!on_field) {
                return WindowAction::keep;
            }
            step_field(s, s.focus, c == '-' ? -1 : 1);
            return WindowAction::redraw;
        case ' ':
        case 'e':
            if (on_field) {
                return WindowAction::keep;
            }
            return choose(s, static_cast<std::size_t>(s.focus - fields));
        default:
            return WindowAction::keep;
    }
}

WindowAction wheel(ModDialogState& s, int notches, render::Point at) {
    const Layout l = layout(s.dialog);
    const int fields = field_count(s);
    if (at.y >= l.fields_y && at.y < l.fields_y + fields * kFieldH && at.x >= kMargin && at.x < kW - kMargin) {
        step_field(s, (at.y - l.fields_y) / kFieldH, notches);
        return WindowAction::redraw;
    }
    if (text_lines(s.dialog).second) {
        scroll_text(s, -notches);
        return WindowAction::redraw;
    }
    return WindowAction::keep;
}

void marker(ui::Canvas& c, std::int32_t x, std::int32_t y) {  // the row marker of the rules and Mods pages
    for (std::int32_t i = 0; i < 4; ++i) {
        c.box(x + i, y + 4 + i, x + i, y + 11 - i, ui::colour::black);
    }
}

void paint(const ModDialogState& s, Language lang, ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
    const Layout l = layout(s.dialog);
    const std::vector<std::string> lines = text_lines(s.dialog).first;
    for (std::size_t i = 0; i < kModDialogTextLines; ++i) {
        const std::size_t at = static_cast<std::size_t>(s.text_first) + i;
        if (at >= lines.size()) {
            break;
        }
        draw_label(c, f, {o.x + kMargin, o.y + kTop + kLineH * static_cast<std::int32_t>(i)}, lines[at]);
    }
    const int fields = field_count(s);
    for (int i = 0; i < fields; ++i) {
        const scripting::UiDialogField& field = s.dialog.fields[static_cast<std::size_t>(i)];
        const std::int32_t y = o.y + l.fields_y + kFieldH * i;
        draw_label(c, f, {o.x + kMargin + 12, y + 3}, cut(game_text(field.label), kLabelCols));
        draw_value_box(c, {o.x + kValueX, y, kValueW, kFieldH - 2});
        const bool typing = i == s.focus && !s.typing.empty();
        const std::string value = typing ? s.typing : std::to_string(field.value);
        draw_label_right(c, f, o.x + kValueX + kValueW - 4, y + 3, value);
        if (typing) {  // a cursor bar after the digits
            c.box(o.x + kValueX + kValueW - 3, y + 3, o.x + kValueX + kValueW - 3, y + 16, ui::colour::black);
        }
        if (i == s.focus) {
            marker(c, o.x + kMargin + 2, y + 2);
        }
    }
    const std::string hint =
        fields > 0 ? tr(lang, {"B/N Feld/Knopf, 0-9 Wert, +/- aendern, LEER waehlen",
                               "B/N field/button, 0-9 value, +/- change, SPACE choose"})
                   : tr(lang, {"B/N Knopf, LEER waehlen, ESC abbrechen", "B/N button, SPACE choose, ESC cancel"});
    draw_label(c, f, {o.x + kMargin, o.y + l.hint_y}, game_text(hint));
    if (s.focus >= fields) {  // the keyboard's button: a black outline
        const std::vector<render::Rect> rects = button_rects(s.dialog, l.buttons_y);
        const render::Rect r = rects[static_cast<std::size_t>(s.focus - fields)];
        const std::int32_t x0 = o.x + r.x - 2;
        const std::int32_t y0 = o.y + r.y - 2;
        const std::int32_t x1 = o.x + r.x + r.w + 1;
        const std::int32_t y1 = o.y + r.y + r.h + 1;
        c.box(x0, y0, x1, y0, ui::colour::black);
        c.box(x0, y1, x1, y1, ui::colour::black);
        c.box(x0, y0, x0, y1, ui::colour::black);
        c.box(x1, y0, x1, y1, ui::colour::black);
    }
}

}  // namespace

std::string mod_dialog_cancel_button(const scripting::UiDialog& dialog) {
    for (const auto& b : dialog.buttons) {
        if (b.id == "cancel") {
            return b.id;
        }
    }
    return dialog.buttons.empty() ? std::string{"ok"} : dialog.buttons.back().id;
}

render::Size mod_dialog_size(const scripting::UiDialog& dialog) {
    return {kW, layout(dialog).height};
}

ModalWindow build_mod_dialog_window(const std::shared_ptr<ModDialogState>& state, Language language, render::Point at) {
    ModDialogState& s = *state;
    s.focus = std::clamp(s.focus, 0, std::max(0, focus_count(s) - 1));
    ModalWindow w;
    w.name = "mod_dialog";
    w.save_id = kModDialogWindowId;
    const render::Size size = mod_dialog_size(s.dialog);
    w.rect = {at.x, at.y, size.w, size.h};
    w.caption = cut(game_text(s.dialog.title), kTextCols - 2);
    w.buttons = make_buttons(s);
    w.paint = [state, language](ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
        paint(*state, language, c, f, o);
    };
    w.on_click = [state](std::int32_t id) { return click(*state, id); };
    w.on_key = [state](std::uint16_t code) { return key(*state, code); };
    w.on_wheel = [state](int notches, render::Point p) { return wheel(*state, notches, p); };
    return w;
}

}  // namespace oa4::app
