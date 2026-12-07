// The key table (app/keymap.hpp, issue #211): complete, fitted to the help window in German and English, without two
// bindings on one key, and in step with the handlers that read keys (the input router, the rule pages, the tools).
#include "oa4/app/keymap.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/help_window.hpp"
#include "oa4/app/rule_page.hpp"
#include "oa4/app/rule_window.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/ui/input.hpp"

namespace {

using namespace oa4;
using app::ChordKind;
using app::KeyAction;
using app::KeyBinding;
using app::KeyChord;
using app::KeyContext;
namespace cm = app::chord_mods;

constexpr std::array kLanguages{app::Language::de, app::Language::en};
constexpr auto kLastAction = static_cast<int>(KeyAction::form_skip);

// Only characters the game's 16-pixel font has: upper-case letters, umlauts, digits and a few signs.
bool drawable(std::string_view utf8) {
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        const auto c = static_cast<unsigned char>(utf8[i]);
        if (c == 0xC3 && i + 1 < utf8.size()) {
            const auto d = static_cast<unsigned char>(utf8[++i]);
            if (d != 0x84 && d != 0x96 && d != 0x9C) {  // only Ä, Ö, Ü (upper case)
                return false;
            }
            continue;
        }
        if (!(std::isupper(c) || std::isdigit(c) ||
              std::string_view{" +-/,.():"}.find(static_cast<char>(c)) != std::string_view::npos)) {
            return false;
        }
    }
    return true;
}

// The characters of the binding's character chords with exactly `mods`.
std::set<char> chars_of(const KeyBinding& b, std::uint8_t mods) {
    std::set<char> out;
    for (const KeyChord& c : b.chords) {
        if (c.kind == ChordKind::characters && c.mods == mods) {
            for (char ch = c.ch; ch <= (c.ch_last != 0 ? c.ch_last : c.ch); ++ch) {
                out.insert(ch);
            }
        }
    }
    return out;
}

std::set<char> table_chars(KeyContext context, std::uint8_t mods) {
    std::set<char> out;
    for (const KeyBinding& b : app::key_bindings()) {
        if (b.context == context) {
            out.merge(chars_of(b, mods));
        }
    }
    return out;
}

ui::PollResult poll_key(const ui::KeyInput& k) {
    ui::InputRouter r;
    r.key(k);
    return r.poll({});
}

}  // namespace

TEST_CASE("key table: every action once, texts in German and English that fit the help window", "[app][keys]") {
    const auto bindings = app::key_bindings();
    for (int a = 0; a <= kLastAction; ++a) {
        INFO("action " << a);
        CHECK(std::ranges::count(bindings, static_cast<KeyAction>(a), &KeyBinding::action) == 1);
    }
    CHECK(bindings.size() == static_cast<std::size_t>(kLastAction + 1));
    for (const KeyBinding& b : bindings) {
        for (const std::string_view s : {b.keys_de, b.keys_en, b.text_de, b.text_en}) {
            INFO(s);
            CHECK_FALSE(s.empty());
            CHECK(drawable(s));
        }
        CHECK(b.chords.front().kind != ChordKind::none);
        for (const app::Language lang : kLanguages) {
            const bool de = lang == app::Language::de;
            const std::string keys = app::to_game_text(de ? b.keys_de : b.keys_en);
            INFO(keys);
            CHECK(keys.size() <= app::kHelpKeyColumns);
            const std::vector<std::string> lines = app::help_text_lines(app::to_game_text(de ? b.text_de : b.text_en));
            CHECK(lines.size() <= app::kHelpTextLines);
            for (const std::string& line : lines) {
                INFO(line);
                CHECK(line.size() <= app::kHelpTextColumns);
            }
        }
    }
    for (const app::Language lang : kLanguages) {
        for (std::size_t g = 0; g < app::kKeyGroupCount; ++g) {
            const std::string_view title = app::key_group_title(static_cast<app::KeyGroup>(g), lang);
            CHECK(drawable(title));
            CHECK(app::to_game_text(title).size() <= app::kHelpKeyColumns + app::kHelpTextColumns - 4);
        }
        // The caption in the title bar (ASC08L, 9 per character), the hint left of OK (ASC08S).
        CHECK(9 * static_cast<std::int32_t>(app::help_caption(lang).size()) < app::HelpWindow::kWidth - 48);
        for (const std::string& line : app::help_hint(lang)) {
            INFO(line);
            CHECK(app::small_text_width(line) <= app::kHelpHintWidth);
        }
    }
    // The help's lines: a heading per group (an empty line between groups), every binding, in both languages.
    for (const app::Language lang : kLanguages) {
        const std::vector<app::HelpLine> lines = app::help_lines(lang);
        CHECK(std::ranges::count(lines, app::HelpLine::Kind::heading, &app::HelpLine::kind) ==
              static_cast<std::ptrdiff_t>(app::kKeyGroupCount));
        CHECK(std::ranges::count(lines, app::HelpLine::Kind::binding, &app::HelpLine::kind) ==
              static_cast<std::ptrdiff_t>(bindings.size()));
        CHECK(std::ranges::count(lines, app::HelpLine::Kind::blank, &app::HelpLine::kind) ==
              static_cast<std::ptrdiff_t>(app::kKeyGroupCount - 1));
    }
}

TEST_CASE("key table: no two bindings share a key where both act", "[app][keys]") {
    // Text entry takes every character (so H opens the help there only with F1); "any key" closes a message box.
    const auto overlaps = [](const KeyBinding& a, const KeyBinding& b) {
        return a.context == b.context || a.context == KeyContext::anywhere || b.context == KeyContext::anywhere;
    };
    const auto same = [](const KeyChord& x, const KeyChord& y) {
        if (x.kind != y.kind || x.mods != y.mods || x.kind == ChordKind::none || x.kind == ChordKind::any_key) {
            return false;
        }
        switch (x.kind) {
            case ChordKind::key:
                return x.key == y.key;
            case ChordKind::characters: {
                const char xl = x.ch_last != 0 ? x.ch_last : x.ch;
                const char yl = y.ch_last != 0 ? y.ch_last : y.ch;
                return x.ch <= yl && y.ch <= xl;
            }
            case ChordKind::pointer:
                return x.pointer == y.pointer;
            default:
                return true;  // arrows, held modifiers
        }
    };
    const auto bindings = app::key_bindings();
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        for (std::size_t j = i + 1; j < bindings.size(); ++j) {
            const KeyBinding& a = bindings[i];
            const KeyBinding& b = bindings[j];
            if (!overlaps(a, b) || a.context == KeyContext::text_entry || b.context == KeyContext::text_entry) {
                continue;
            }
            for (const KeyChord& x : a.chords) {
                for (const KeyChord& y : b.chords) {
                    INFO("actions " << static_cast<int>(a.action) << " and " << static_cast<int>(b.action));
                    CHECK_FALSE(same(x, y));
                }
            }
        }
    }
    // H was free before the help took it: no key of the original or the remake uses it (#211).
    for (const KeyBinding& b : bindings) {
        if (b.action != KeyAction::help && b.context != KeyContext::text_entry) {
            CHECK_FALSE(chars_of(b, 0).contains('h'));
        }
    }
}

TEST_CASE("key table: the input router's keys are the table's", "[app][keys]") {
    // Alt and Ctrl shortcuts (ui.md 4.2 step 6): a code for exactly the table's chords.
    for (const std::uint8_t mods : {cm::alt, cm::ctrl}) {
        std::set<char> handled;
        for (int c = 0x20; c < 0x7F; ++c) {
            if (std::isupper(c) != 0) {
                continue;  // the router gets the key's base character
            }
            const ui::KeyInput k{.key = ui::Key::character,
                                 .ch = static_cast<char>(c),
                                 .ctrl = mods == cm::ctrl,
                                 .alt = mods == cm::alt};
            if (poll_key(k).code != 0) {
                handled.insert(static_cast<char>(c));
            }
        }
        CHECK(handled == table_chars(KeyContext::map_screen, mods));
    }
    // Shift + a character: only R (the tools' variant key backwards) reaches the game.
    std::set<char> shifted;
    for (int c = 'a'; c <= 'z'; ++c) {
        if (poll_key({.key = ui::Key::character, .ch = static_cast<char>(c), .shift_left = true}).code != 0) {
            shifted.insert(static_cast<char>(c));
        }
    }
    CHECK(shifted == table_chars(KeyContext::tools, cm::shift));
    // Right Shift + the eight cursor keys scroll the map; plain they move the pointer.
    for (const ui::Key k : {ui::Key::up, ui::Key::down, ui::Key::left, ui::Key::right, ui::Key::home, ui::Key::end,
                            ui::Key::page_up, ui::Key::page_down}) {
        CHECK(poll_key({.key = k, .shift_right = true}).map_scroll.has_value());
        CHECK(app::key_matches(KeyAction::map_scroll_keys, {.key = k, .shift_right = true}));
        CHECK_FALSE(app::key_matches(KeyAction::map_scroll_keys, {.key = k, .shift_left = true}));
        CHECK(app::key_matches(KeyAction::pointer_keys, {.key = k}));
    }
    // Esc and Delete cancel, Enter and Insert click, Backspace goes to a name.
    CHECK(poll_key({.key = ui::Key::escape}).code == ui::event::escape);
    CHECK(app::key_matches(KeyAction::cancel, {.key = ui::Key::escape}));
    CHECK(poll_key({.key = ui::Key::del}).code == ui::event::escape);
    CHECK(app::key_matches(KeyAction::right_click_key, {.key = ui::Key::del}));
    CHECK(poll_key({.key = ui::Key::enter}).enter);
    CHECK(app::key_matches(KeyAction::left_click_key, {.key = ui::Key::enter}));
    CHECK(app::key_matches(KeyAction::left_click_key, {.key = ui::Key::insert}));
    CHECK(poll_key({.key = ui::Key::backspace}).code == ui::event::backspace);
    CHECK(app::key_matches(KeyAction::text_type, {.key = ui::Key::backspace}));
    // The function keys reach no handler of the game: only the executable and the help read them.
    CHECK(poll_key({.key = ui::Key::f1}).code == 0);
    CHECK(poll_key({.key = ui::Key::f11}).code == 0);
    CHECK(app::key_matches(KeyAction::help, {.key = ui::Key::f1}));
    CHECK(app::key_matches(KeyAction::help, {.key = ui::Key::character, .ch = 'h'}));
    CHECK_FALSE(app::key_matches(KeyAction::help, {.key = ui::Key::character, .ch = 'h', .ctrl = true}));
    CHECK_FALSE(app::key_matches(KeyAction::help, {.key = ui::Key::f1, .ctrl = true}));
    CHECK(app::key_matches(KeyAction::diagnostics, {.key = ui::Key::f1, .ctrl = true}));
    CHECK(app::key_matches(KeyAction::fullscreen, {.key = ui::Key::f11}));
    // The tools read their keys from the table.
    CHECK(app::key_char(KeyAction::tool_variant) == 'r');
    CHECK(app::key_char(KeyAction::super_project_turn) == 'r');
}

TEST_CASE("key table: the rule pages handle exactly the table's keys", "[app][keys][rules]") {
    sim::RuleOptions opts;
    app::RulePage page(opts, app::Language::en, false, app::RuleMode::tweaks);
    app::RuleWindow w(page);
    w.fit({640, 480});
    std::set<char> handled;
    for (int c = 0x20; c < 0x7F; ++c) {
        if (w.key(static_cast<std::uint16_t>(c)) != app::RuleWindow::Action::keep) {
            handled.insert(static_cast<char>(std::tolower(c)));
        }
    }
    CHECK(handled == table_chars(KeyContext::rule_pages, 0));
}
