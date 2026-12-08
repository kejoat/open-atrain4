// The key table (app/keymap.hpp, issue #211): complete, fitted to the help window in German and English, without two
// bindings on one key, and in step with the handlers that read keys (the input router, the rule pages, the tools).
#include "oa4/app/keymap.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "oa4/app/help_window.hpp"
#include "oa4/app/keybind_window.hpp"
#include "oa4/app/rule_page.hpp"
#include "oa4/app/rule_window.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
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
constexpr auto kLastAction = static_cast<int>(KeyAction::history_graph);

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
    // The help's lines: a heading per group (an empty line between groups), every binding of the game (the map
    // editor's rows are its own help's), in both languages.
    const auto game_rows =
        std::ranges::count_if(bindings, [](const KeyBinding& b) { return b.group != app::KeyGroup::editor; });
    for (const app::Language lang : kLanguages) {
        const std::vector<app::HelpLine> lines = app::help_lines(lang);
        CHECK(std::ranges::count(lines, app::HelpLine::Kind::heading, &app::HelpLine::kind) ==
              static_cast<std::ptrdiff_t>(app::kKeyGroupCount - 1));
        CHECK(std::ranges::count(lines, app::HelpLine::Kind::binding, &app::HelpLine::kind) == game_rows);
        CHECK(std::ranges::count(lines, app::HelpLine::Kind::blank, &app::HelpLine::kind) ==
              static_cast<std::ptrdiff_t>(app::kKeyGroupCount - 2));
    }
}

TEST_CASE("key table: no two bindings share a key where both act", "[app][keys]") {
    // Text entry takes every character (so H opens the help there only with F1); "any key" closes a message box.
    const auto overlaps = [](const KeyBinding& a, const KeyBinding& b) {
        // The map editor is its own program part: H is its Height tool there, F1 opens the help (the table's H is the
        // game's), so its contexts only meet each other, not the game's "anywhere" keys.
        const auto in_editor = [](const KeyBinding& x) {
            return x.context == KeyContext::editor || x.context == KeyContext::editor_station;
        };
        if (in_editor(a) != in_editor(b)) {
            return false;
        }
        return a.context == b.context || a.context == KeyContext::anywhere || b.context == KeyContext::anywhere;
    };
    const auto same = [](const KeyChord& x, const KeyChord& y) {
        if (x.kind != y.kind || x.mods != y.mods || x.kind == ChordKind::none || x.kind == ChordKind::any_key) {
            return false;
        }
        switch (x.kind) {
            case ChordKind::key:
                return x.key == y.key && (x.key != ui::Key::function || x.ch == y.ch);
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
        if (b.action != KeyAction::help && b.context != KeyContext::text_entry && b.context != KeyContext::editor) {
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

namespace {

// The key table is process-wide: every test of the overrides starts and ends with the defaults.
struct DefaultKeys {
    DefaultKeys() { app::set_key_overrides({}); }
    ~DefaultKeys() { app::set_key_overrides({}); }
    DefaultKeys(const DefaultKeys&) = delete;
    DefaultKeys& operator=(const DefaultKeys&) = delete;
};

ui::KeyInput ch(char c, std::uint8_t mods = 0) {
    return {.key = ui::Key::character,
            .ch = c,
            .shift_left = (mods & cm::shift) != 0,
            .ctrl = (mods & cm::ctrl) != 0,
            .alt = (mods & cm::alt) != 0};
}
ui::KeyInput fn(int n) {
    return {.key = ui::Key::function, .ch = static_cast<char>(n)};
}

}  // namespace

TEST_CASE("key overrides (#212): a rebound key is the table's key for the handlers and the help",
          "[app][keys][keybindings]") {
    const DefaultKeys defaults;
    app::KeyOverrideMap map;
    // The tools' variant key: the handlers ask key_char and the router matches the Shift variant too.
    CHECK(app::key_char(KeyAction::tool_variant) == 'r');
    REQUIRE(app::rebind_key(map, KeyAction::tool_variant, ch('x')).result == app::RebindResult::ok);
    CHECK(app::key_char(KeyAction::tool_variant) == 'x');
    CHECK(app::key_matches(KeyAction::tool_variant, ch('x')));
    CHECK(app::key_matches(KeyAction::tool_variant, ch('x', cm::shift)));
    CHECK_FALSE(app::key_matches(KeyAction::tool_variant, ch('r')));
    CHECK(app::key_overridden(KeyAction::tool_variant));
    CHECK(app::key_label(KeyAction::tool_variant, app::Language::de) == "X");
    CHECK(map == app::KeyOverrideMap{{"tool_variant", "x"}});

    // The help: F2 instead of F1 and H; the help window shows the new key and the hint names it.
    REQUIRE(app::rebind_key(map, KeyAction::help, fn(2)).result == app::RebindResult::ok);
    CHECK(app::key_matches(KeyAction::help, fn(2)));
    CHECK_FALSE(app::key_matches(KeyAction::help, {.key = ui::Key::f1}));
    CHECK_FALSE(app::key_matches(KeyAction::help, ch('h')));
    CHECK(app::key_label(KeyAction::help, app::Language::en) == "F2");
    const std::vector<app::HelpLine> lines = app::help_lines(app::Language::en);
    CHECK(std::ranges::find(lines, std::string{"F2"}, &app::HelpLine::keys) != lines.end());
    CHECK(app::help_hint(app::Language::en).back().find("F2") != std::string::npos);
    CHECK(map.size() == 2);

    // Unknown ids, other actions and bad texts in the file are ignored, the rest applies.
    app::set_key_overrides({{"nonsense", "a"}, {"satellite", "x"}, {"help", "??"}, {"fullscreen", "ctrl+f5"}});
    CHECK(app::key_matches(KeyAction::help, {.key = ui::Key::f1}));  // the bad text left the default
    CHECK_FALSE(app::key_overridden(KeyAction::satellite));
    CHECK(app::key_matches(KeyAction::fullscreen, {.key = ui::Key::function, .ch = 5, .ctrl = true}));
    CHECK_FALSE(app::key_matches(KeyAction::fullscreen, {.key = ui::Key::f11}));
    // A character action takes plain letters and digits only.
    app::set_key_overrides({{"tool_variant", "ctrl+x"}, {"super_project_turn", "f5"}});
    CHECK(app::key_char(KeyAction::tool_variant) == 'r');
    CHECK(app::key_char(KeyAction::super_project_turn) == 'r');
}

TEST_CASE("key overrides (#212): refused when another action of the context has the key", "[app][keys][keybindings]") {
    const DefaultKeys defaults;
    app::KeyOverrideMap map;
    // Q / E step the level in the tools: the variant key may not take them; help (everywhere) may not either.
    for (const char c : {'e', 'q'}) {
        const app::RebindOutcome r = app::rebind_key(map, KeyAction::tool_variant, ch(c));
        CHECK(r.result == app::RebindResult::conflict);
        CHECK(r.other == (c == 'e' ? KeyAction::level_up : KeyAction::level_down));
    }
    const app::RebindOutcome r = app::rebind_key(map, KeyAction::help, ch('e'));
    CHECK(r.result == app::RebindResult::conflict);
    CHECK(r.other == KeyAction::level_up);
    // Typing a name takes the letters, so the help (valid everywhere) may not use one.
    CHECK(app::rebind_key(map, KeyAction::help, ch('a')).result == app::RebindResult::conflict);
    // F1 with Ctrl is the diagnostics' key.
    CHECK(app::rebind_key(map, KeyAction::fullscreen, {.key = ui::Key::f1, .ctrl = true}).other ==
          KeyAction::diagnostics);
    // The same letter in another context is fine (E steps the level in the tools, not in the super project).
    CHECK(app::rebind_key(map, KeyAction::super_project_turn, ch('e')).result == app::RebindResult::ok);
    // Not a key, Esc (cancels), not rebindable.
    CHECK(app::rebind_key(map, KeyAction::help, {.key = ui::Key::other}).result == app::RebindResult::bad_key);
    CHECK(app::rebind_key(map, KeyAction::help, {.key = ui::Key::escape}).result == app::RebindResult::bad_key);
    CHECK(app::rebind_key(map, KeyAction::tool_variant, ch('x', cm::ctrl)).result == app::RebindResult::bad_key);
    CHECK(app::rebind_key(map, KeyAction::satellite, ch('x')).result == app::RebindResult::not_rebindable);
    // Nothing changed but the one accepted rebind; the defaults still hold.
    CHECK(map == app::KeyOverrideMap{{"super_project_turn", "e"}});
    CHECK(app::key_matches(KeyAction::help, {.key = ui::Key::f1}));
    CHECK(app::key_char(KeyAction::tool_variant) == 'r');
}

TEST_CASE("key overrides (#212): reset one key, reset all, the table's own key drops the entry",
          "[app][keys][keybindings]") {
    const DefaultKeys defaults;
    app::KeyOverrideMap map;
    REQUIRE(app::rebind_key(map, KeyAction::help, fn(3)).result == app::RebindResult::ok);
    REQUIRE(app::rebind_key(map, KeyAction::fullscreen, fn(4)).result == app::RebindResult::ok);
    REQUIRE(app::rebind_key(map, KeyAction::tool_variant, ch('x')).result == app::RebindResult::ok);
    CHECK(map.size() == 3);
    app::reset_key(map, KeyAction::help);
    CHECK(map.size() == 2);
    CHECK(app::key_matches(KeyAction::help, {.key = ui::Key::f1}));
    CHECK(app::key_matches(KeyAction::help, ch('h')));  // the table's two keys are back
    CHECK(app::key_matches(KeyAction::fullscreen, fn(4)));
    // Picking the table's key again leaves no override.
    REQUIRE(app::rebind_key(map, KeyAction::tool_variant, ch('r')).result == app::RebindResult::ok);
    CHECK_FALSE(map.contains("tool_variant"));
    app::reset_all_keys(map);
    CHECK(map.empty());
    CHECK(app::key_matches(KeyAction::fullscreen, {.key = ui::Key::f11}));
    CHECK_FALSE(app::key_overridden(KeyAction::fullscreen));
}

TEST_CASE("key overrides (#212): chord texts round-trip and the overrides persist in openA4.json",
          "[app][keys][keybindings][settings]") {
    const DefaultKeys defaults;
    for (const char* text : {"x", "7", "f1", "f2", "f11", "f12", "ctrl+f5", "alt+shift+x", "enter", "delete", "pageup",
                             "pagedown", "home", "end", "up", "space", "ctrl+alt+shift+left"}) {
        const std::optional<KeyChord> c = app::chord_from_text(text);
        REQUIRE(c);
        CHECK(app::chord_to_text(*c) == text);
    }
    for (const char* bad : {"", "F1", "ctrl+", "f13", "f0", "xx", "meta+x", "ctrl+ctrl"}) {
        CHECK_FALSE(app::chord_from_text(bad));
    }
    app::KeyOverrideMap map;
    REQUIRE(app::rebind_key(map, KeyAction::help, fn(2)).result == app::RebindResult::ok);
    REQUIRE(app::rebind_key(map, KeyAction::tool_variant, ch('x')).result == app::RebindResult::ok);
    const std::filesystem::path file = test::unique_root("oa4-keys-test") / "openA4.json";
    app::Settings s;
    s.key_overrides = map;
    REQUIRE(app::save_settings(file, s, nullptr));
    bool found = false;
    const app::Settings loaded = app::load_settings(file, found);
    CHECK(found);
    CHECK(loaded.key_overrides == map);
    CHECK(loaded == s);
    // Only overrides are stored: with none the file has no "keys" at all.
    s.key_overrides.clear();
    REQUIRE(app::save_settings(file, s, nullptr));
    std::ifstream in(file);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(text.find("keys") == std::string::npos);
    // A fresh start applies the stored overrides to the table.
    app::set_key_overrides(loaded.key_overrides);
    CHECK(app::key_matches(KeyAction::help, fn(2)));
}

TEST_CASE("reset settings (#212): --reset-settings backs the old file up next to it, the next load gives the defaults",
          "[app][settings][keybindings]") {
    const DefaultKeys defaults;
    const std::filesystem::path dir = test::unique_root("oa4-reset-settings-test");
    const std::filesystem::path file = dir / "openA4.json";
    CHECK(app::backup_and_reset_settings(file, "20261207-120000").empty());  // no file: nothing to do
    app::Settings s;
    s.speed = 77;
    s.key_overrides = {{"help", "f2"}};
    REQUIRE(app::save_settings(file, s, nullptr));
    const std::filesystem::path backup = app::backup_and_reset_settings(file, "20261207-120000");
    CHECK(backup == dir / "openA4.json.bak-20261207-120000");
    CHECK(std::filesystem::exists(backup));
    CHECK_FALSE(std::filesystem::exists(file));
    bool found = true;
    CHECK(app::load_settings(file, found) == app::Settings{});
    CHECK_FALSE(found);
    bool backup_found = false;
    CHECK(app::load_settings(backup, backup_found) == s);  // the backup is the old file
    // A second reset in the same second keeps both backups.
    REQUIRE(app::save_settings(file, s, nullptr));
    CHECK(app::backup_and_reset_settings(file, "20261207-120000") == dir / "openA4.json.bak-20261207-120000-2");
    // Without a given time stamp the name has the current local time.
    REQUIRE(app::save_settings(file, s, nullptr));
    const std::filesystem::path now = app::backup_and_reset_settings(file);
    CHECK(now.filename().string().starts_with("openA4.json.bak-"));
    CHECK(now.filename().string().size() == std::string{"openA4.json.bak-20261207-120000"}.size());
}

TEST_CASE("keybindings window: every binding is listed, every context has a title, the hint fits",
          "[app][keys][keybindings]") {
    const DefaultKeys defaults;
    for (const app::Language lang : kLanguages) {
        const std::vector<app::KeybindLine> lines = app::keybind_lines(lang);
        std::set<std::size_t> rows;
        std::size_t run = 0;  // lines of the current row
        for (const app::KeybindLine& l : lines) {
            CHECK(l.text.size() <= app::kKeybindTextColumns);
            run = l.kind == app::KeybindLine::Kind::binding ? 1 : l.kind == app::KeybindLine::Kind::more ? run + 1 : 0;
            CHECK(run <= app::kKeybindTextLines);
            if (l.kind == app::KeybindLine::Kind::binding) {
                rows.insert(l.row);
            }
        }
        CHECK(rows.size() == app::key_bindings().size());
        for (const std::string& h : app::keybind_hint(lang)) {
            CHECK(app::small_text_width(h) <= app::kKeybindHintWidth);
        }
        for (std::size_t c = 0; c <= static_cast<std::size_t>(KeyContext::editor_station); ++c) {
            CHECK_FALSE(app::key_context_title(static_cast<KeyContext>(c), lang).empty());
        }
    }
    // Rows whose handlers do not ask the table are listed but cannot be rebound.
    CHECK_FALSE(app::key_rebindable(KeyAction::satellite));
    CHECK_FALSE(app::key_rebindable(KeyAction::wheel_map));
    CHECK(app::key_rebindable(KeyAction::help));
}

TEST_CASE("key overrides (#244): the rule pages follow the player's keys, the old keys do nothing",
          "[app][keys][keybindings][rules]") {
    const DefaultKeys defaults;
    app::KeyOverrideMap map;
    for (const auto& [action, c] : {std::pair{KeyAction::entry_next, 'k'}, std::pair{KeyAction::entry_prev, 'j'},
                                    std::pair{KeyAction::rule_pin, 'p'}, std::pair{KeyAction::rule_scroll_down, '.'},
                                    std::pair{KeyAction::rule_scroll_up, ','}}) {
        REQUIRE(app::rebind_key(map, action, ch(c)).result == app::RebindResult::ok);
    }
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
    CHECK(handled == std::set<char>{'k', 'j', 'p', '.', ','});  // the old n, b, i, +, =, - are free
    // The help shows the effective keys.
    CHECK(app::key_label(KeyAction::entry_next, app::Language::en) == "K");
    const std::vector<app::HelpLine> lines = app::help_lines(app::Language::en);
    CHECK(std::ranges::find(lines, std::string{"K"}, &app::HelpLine::keys) != lines.end());
    CHECK(std::ranges::find(lines, std::string{"N"}, &app::HelpLine::keys) == lines.end());
}

TEST_CASE("key overrides (#244): conflicts are checked per context, Classic's table has no overrides",
          "[app][keys][keybindings]") {
    const DefaultKeys defaults;
    app::KeyOverrideMap map;
    // N is the rule pages' next entry: B, I and - are taken there; E is free there (it steps levels in the tools).
    CHECK(app::rebind_key(map, KeyAction::entry_next, ch('b')).other == KeyAction::entry_prev);
    CHECK(app::rebind_key(map, KeyAction::entry_next, ch('i')).other == KeyAction::rule_pin);
    CHECK(app::rebind_key(map, KeyAction::entry_next, ch('-')).other == KeyAction::rule_scroll_up);
    CHECK(app::rebind_key(map, KeyAction::entry_next, ch('e')).result == app::RebindResult::ok);
    // E / Q in the tools: R is the variant key.
    CHECK(app::rebind_key(map, KeyAction::level_up, ch('r')).other == KeyAction::tool_variant);
    CHECK(app::rebind_key(map, KeyAction::level_down, ch('z')).result == app::RebindResult::ok);
    CHECK(app::rebind_key(map, KeyAction::level_up, ch('x', cm::shift)).result == app::RebindResult::bad_key);
    // The fixed rows stay fixed.
    for (const KeyAction a : {KeyAction::mods_nav, KeyAction::volume_music, KeyAction::remove_held,
                              KeyAction::level_wheel, KeyAction::turbo, KeyAction::fast_forward_end}) {
        CHECK_FALSE(app::key_rebindable(a));
        CHECK(app::rebind_key(map, a, ch('x')).result == app::RebindResult::not_rebindable);
    }
    // A stored override of a fixed action is ignored; the Classic run clears all overrides (game_app.cpp).
    app::set_key_overrides({{"mods_nav", "x"}});
    CHECK_FALSE(app::key_overridden(KeyAction::mods_nav));
    app::set_key_overrides({});
    for (const KeyAction a : {KeyAction::level_up, KeyAction::level_down, KeyAction::entry_next, KeyAction::rule_pin}) {
        CHECK_FALSE(app::key_overridden(a));
    }
    CHECK(app::key_code_matches(KeyAction::level_up, 'e'));
    CHECK(app::key_code_matches(KeyAction::level_up, 'E'));
    CHECK_FALSE(app::key_code_matches(KeyAction::level_up, 'q'));
    CHECK(app::key_code_matches(KeyAction::rule_scroll_down, '='));
}
