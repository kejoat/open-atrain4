// The mods' ui scripts in the game (roadmap M8.9 / M8.11 follow-up): dialogs of oa4.ui.dialog in the original's window
// style (text only, a choice of buttons, number fields, a long text that scrolls) with mouse, wheel and keyboard, de
// and en; the Extras entries on the mod's page of the Mods window; the per-mod settings page reaching the ui script;
// the in-game support bundle; and vanilla identity without mods. Synthetic mods and data only (no game data).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../../test_tmp.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/game_app.hpp"
#include "oa4/app/game_mods.hpp"
#include "oa4/app/mod_dialog.hpp"
#include "oa4/app/support_bundle.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/ui/system_menu.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using namespace oa4::ui::test;

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-mod-dialogs-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void write_text(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}

std::string read_text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

// 85 words of 7 letters: 15 lines at the scrolling width (6 words per line), the last one a single word.
std::string long_text() {
    std::string t;
    for (int i = 0; i < 85; ++i) {
        t += (i == 0 ? "" : " ") + std::string{"ABCDEFG"};
    }
    return t;
}

// The dialog mod: an info dialog when the map screen opens, Extras entries for a choice, an input dialog with two
// number fields, a long text and a report of its settings. Each on_close reports the answer as a message.
constexpr std::string_view kUiScript = R"lua(
oa4.on("ui.screen_opened", function(ev)
  if ev.name == "map" then
    oa4.ui.dialog{title = "t_info", text = "x_info", on_close = function(b) oa4.ui.message("r_info", b) end}
  end
end)
oa4.ui.extras_entry("e_choice", function()
  oa4.ui.dialog{title = "t_choice", text = "x_choice",
    buttons = {{id = "yes", label = "b_yes"}, {id = "no", label = "b_no"}, {id = "later", label = "b_later"}},
    on_close = function(b) oa4.ui.message("r_choice", b) end}
end)
oa4.ui.extras_entry("e_input", function()
  oa4.ui.dialog{title = "t_input", text = "x_input",
    fields = {{id = "amount", label = "f_amount", value = 50, min = 10, max = 500},
              {id = "years", label = "f_years", value = 2, min = 1, max = 10}},
    buttons = {{id = "ok", label = "b_ok"}, {id = "cancel", label = "b_cancel"}},
    on_close = function(b, v) oa4.ui.message("r_input", b, v.amount, v.years) end}
end)
oa4.ui.extras_entry("e_long", function()
  oa4.ui.dialog{title = "t_long", text = "x_long", on_close = function(b) oa4.ui.message("r_long", b) end}
end)
oa4.ui.extras_entry("e_settings", function()
  local s = oa4.mod.settings
  oa4.ui.message("r_settings", s.size, s.mode, s.loud)
end)
)lua";

fs::path write_dialog_mod(const fs::path& mods) {
    const fs::path dir = mods / "dlg";
    write_text(dir / "mod.json",
               R"({"manifest": 1, "id": "dlg", "name": {"en": "Dialogs", "de": "Dialoge"}, "version": "1.0.0",)"
               R"( "authors": ["Test"], "license": "CC0-1.0", "game": "*", "api": "1.0",)"
               R"( "contents": {"scripts": {"ui": "scripts/ui.lua"}, "texts": "texts"},)"
               R"( "settings": [{"id": "size", "type": "int", "default": 3, "min": 1, "max": 5, "name": "Size"},)"
               R"( {"id": "mode", "type": "choice", "default": "fast", "choices": ["fast", "slow"], "name": "Mode"},)"
               R"( {"id": "loud", "type": "bool", "default": false, "name": "Loud"}]})");
    write_text(dir / "scripts" / "ui.lua", std::string{kUiScript});
    write_text(dir / "texts" / "en.json",
               R"({"mod": {"t_info": "INFO", "x_info": "HELLO FROM THE MOD.", "r_info": "INFO %1",)"
               R"( "e_choice": "CHOICE", "t_choice": "QUESTION", "x_choice": "WHICH ONE?", "b_yes": "YES",)"
               R"( "b_no": "NO", "b_later": "LATER", "r_choice": "ANSWER %1",)"
               R"( "e_input": "INPUT", "t_input": "LOAN", "x_input": "HOW MUCH AND HOW LONG?",)"
               R"( "f_amount": "AMOUNT", "f_years": "YEARS", "b_ok": "OK", "b_cancel": "CANCEL",)"
               R"( "r_input": "INPUT %1 %2 %3", "e_long": "LONG", "t_long": "LONG TEXT", "x_long": ")" +
                   long_text() +
                   R"(", "r_long": "LONG %1", "e_settings": "SETTINGS", "r_settings": "SETTINGS %1 %2 %3"}})");
    write_text(dir / "texts" / "de.json",
               R"({"mod": {"t_info": "INFO", "x_info": "HALLO VOM MOD.", "r_info": "INFO %1",)"
               R"( "e_choice": "AUSWAHL", "t_choice": "FRAGE", "x_choice": "WELCHE?", "b_yes": "JA",)"
               R"( "b_no": "NEIN", "b_later": "SPAETER", "r_choice": "ANTWORT %1"}})");
    return dir;
}

fs::path write_map(const fs::path& root) {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.stammkapital = 4000;
    const std::string name = "TESTSTADT";
    std::copy(name.begin(), name.end(), av.raw.begin() + save::av::name);
    set.set_av(av, save::AvWriteMode::preserve);
    const fs::path folder = root / "MAP01";
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    return folder;
}

std::vector<formats::FmtRecord> list_window_records() {
    std::vector<formats::FmtRecord> r{rec('D', {8, 9, 256, 13}, ""), rec('B', {8, 26, 48, 41}, "")};
    for (std::int32_t i = 0; i < 10; ++i) {
        r.push_back(rec('b', {64, 26 + 20 * i, 199, 18}, " PLAN"));
    }
    return r;
}

struct Fixture {
    explicit Fixture(bool with_mod = true)
        : l16(make_font(16, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")),
          s16(make_font(16, "")),
          f8(make_font(8, "")),
          fmt(make_fmt(25, {win(0, 272, 230, list_window_records()), win(1, 272, 230, list_window_records()),
                            win(24, 368, 112, {rec('D', {8, 9, 256, 13}, "")})})),
          dial(82, std::vector<formats::MessageRecord>(120, {0, 0, "TEXT"})),
          pname(36, std::vector<formats::MessageRecord>(40, {2, 1, "SPRECHER:"})),
          root(temp_dir("app")) {
        pics.add("OVER05.256", 640, 480, 20);
        pics.add("MENUSYS2.256", 144, 192, 21);
        pics.add("MENURPT.256", 640, 32, 30);
        map_folder = write_map(root);
        mods_dir = root / "user" / "mods";
        fs::create_directories(mods_dir);
        if (with_mod) {
            write_dialog_mod(mods_dir);
        }
    }

    app::AppResources resources() {
        app::AppResources r;
        r.ui = {.fmt = &fmt, .fonts = {&l16, &s16, &f8, &f8}, .dial = &dial, .pname = &pname, .pictures = &pics};
        r.cursor = test_cursor();
        for (std::size_t i = 0; i < 12; ++i) {
            r.clock_names.month[i] = "APR";
        }
        return r;
    }

    app::AppConfig config(const char* lang = "en", bool mods = true) {
        app::AppConfig c{.maps = {{.scenario = 1, .folder = map_folder, .name = "TESTSTADT"}},
                         .dirs = app::user_dirs_at(root / "user"),
                         .edition_language = app::Language::en,
                         .persist_settings = false};
        if (mods) {
            c.mods = std::make_shared<const app::GameMods>(mods_dir, lang);
        }
        c.open_folder = [this](const fs::path& p) {
            opened = p;
            return true;
        };
        return c;
    }

    formats::BitmapFont l16;
    formats::BitmapFont s16;
    formats::BitmapFont f8;
    formats::A4Fmt fmt;
    formats::MessageTable dial;
    formats::MessageTable pname;
    FakePictures pics;
    fs::path root;
    fs::path map_folder;
    fs::path mods_dir;
    fs::path opened;
};

void click(app::GameApp& a, render::Point p) {
    a.input().mouse_move(p);
    a.input().mouse_button(ui::Button::left, true);
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
}

void key(app::GameApp& a, char c) {
    a.input().key({.key = ui::Key::character, .ch = c});
    a.frame(0);
}

void backspace(app::GameApp& a) {
    a.input().key({.key = ui::Key::backspace});
    a.frame(0);
}

void esc(app::GameApp& a) {
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
}

// Point `(x, y)` of the open window.
render::Point in_window(const app::GameApp& a, std::int32_t x, std::int32_t y) {
    const render::Rect r = a.window_rect();
    return {r.x + x, r.y + y};
}

std::string last_message(const app::GameApp& a) {
    const std::vector<ui::ResolvedMessage> queued = a.queued_messages();  // a copy since the notice queue (batch 13)
    REQUIRE_FALSE(queued.empty());
    std::string out;
    for (const std::string& l : queued.back().lines) {
        out += (out.empty() ? "" : " ") + l;
    }
    return out;
}

// Closes message boxes until none is open or waiting.
void dismiss_messages(app::GameApp& a) {
    for (int i = 0; i < 8 && (a.pending_messages() > 0 || a.message_open()); ++i) {
        a.frame(0);
        click(a, {300, 200});
    }
    a.frame(0);
}

// A new game whose info dialog (ui.screen_opened) is on the screen.
void start_game(app::GameApp& a) {
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    REQUIRE(a.window_name() == "mod_dialog");
}

// Closes the info dialog with SPACE (its only button has the focus) and the message that reports it.
void close_info(app::GameApp& a) {
    key(a, ' ');
    CHECK(last_message(a) == "INFO OK");
    dismiss_messages(a);
    REQUIRE(a.window_name().empty());
}

// Mods window > EXTRAS > entry `index` (0 choice, 1 input, 2 long, 3 settings) with the keyboard; `next_frame`: one
// more frame, which opens the entry's dialog (or shows its message).
void run_extras(app::GameApp& a, int index, bool next_frame = true) {
    a.press(ui::system_menu::mods);
    REQUIRE(a.window_name() == "mods");
    key(a, 'x');
    for (int i = 0; i < index; ++i) {
        key(a, 'n');
    }
    key(a, ' ');  // the Mods window closes and the entry runs; its dialog opens with the next frame
    if (next_frame) {
        a.frame(0);
    }
}

// Layout of the input dialog (mod_dialog.cpp): one text line, two fields from y 58, buttons at y 128.
constexpr std::int32_t kFieldsY = 58;
constexpr std::int32_t kPlusX = 444;
constexpr std::int32_t kMinusX = 422;
constexpr std::int32_t kValueX = 298;
constexpr std::int32_t kButtonsY = 128;

}  // namespace

TEST_CASE("mod dialogs: a text dialog opens on the map screen in the original's style", "[app][mods][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_game(a);
    CHECK(a.modal_open());  // the game stands still while the dialog is open
    const render::Rect r = a.window_rect();
    CHECK(r.w == app::kModDialogWidth);
    const render::Framebuffer8& fb = a.framebuffer();
    a.input().mouse_move({0, 0});
    a.frame(0);
    CHECK(fb.at({r.x, r.y}) == ui::colour::black);                     // frame
    CHECK(fb.at({r.x + 20, r.y + 15}) == ui::colour::white);           // caption bar
    CHECK(fb.at({r.x + 3, r.y + r.h - 4}) == ui::colour::light_grey);  // body
    CHECK(fb.at({r.x + 16 + 3, r.y + 34 + 8}) == ui::colour::black);   // "H" of the text
    // One OK button (64 px) centred at the bottom, outlined: it has the keyboard focus.
    const std::int32_t by = r.h - 12 - 22;
    CHECK(fb.at({r.x + 208 + 4, r.y + by + 4}) == ui::colour::grey);
    CHECK(fb.at({r.x + 208 - 2, r.y + by + 4}) == ui::colour::black);
    close_info(a);
    CHECK_FALSE(a.modal_open());
}

TEST_CASE("mod dialogs: a choice of buttons with the mouse, Esc chooses the last button", "[app][mods][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_game(a);
    close_info(a);

    run_extras(a, 0);
    REQUIRE(a.window_name() == "mod_dialog");
    // YES 64, NO 64, LATER 64 with gaps of 6: from x (480 - 204) / 2 = 138.
    click(a, in_window(a, 138 + 64 + 6 + 20, 0));  // misses (caption): nothing happens
    REQUIRE(a.window_name() == "mod_dialog");
    const std::int32_t by = a.window_rect().h - 12 - 22;
    click(a, in_window(a, 138 + 64 + 6 + 20, by + 10));  // NO
    CHECK(last_message(a) == "ANSWER NO");
    dismiss_messages(a);

    run_extras(a, 0);
    REQUIRE(a.window_name() == "mod_dialog");
    esc(a);  // no "cancel" button: the last one
    CHECK(last_message(a) == "ANSWER LATER");
    dismiss_messages(a);

    run_extras(a, 0);
    key(a, 'n');  // focus YES -> NO -> LATER, B back to NO
    key(a, 'n');
    key(a, 'b');
    key(a, 'e');
    CHECK(last_message(a) == "ANSWER NO");
}

TEST_CASE("mod dialogs: number fields with keyboard, arrows and wheel; Esc is cancel", "[app][mods][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_game(a);
    close_info(a);

    run_extras(a, 1);
    REQUIRE(a.window_name() == "mod_dialog");
    const render::Framebuffer8& fb = a.framebuffer();
    a.input().mouse_move({0, 0});
    a.frame(0);
    // Two rows: label, white value box, down / up arrows; the first row has the marker.
    for (int i = 0; i < 2; ++i) {
        const std::int32_t y = kFieldsY + 22 * i;
        CHECK(fb.at(in_window(a, 16 + 12 + 3, y + 3 + 8)) == ui::colour::black);  // label
        CHECK(fb.at(in_window(a, kValueX + 4, y + 4)) == ui::colour::white);      // value box
        CHECK(fb.at(in_window(a, kMinusX + 2, y + 2)) == ui::colour::grey);
        CHECK(fb.at(in_window(a, kPlusX + 2, y + 2)) == ui::colour::grey);
    }
    CHECK(fb.at(in_window(a, 18, kFieldsY + 8)) == ui::colour::black);
    CHECK(fb.at(in_window(a, 18, kFieldsY + 22 + 8)) == ui::colour::light_grey);

    // Keyboard: type 75 into AMOUNT (the first digit replaces the value), B/N to YEARS, + twice, then 600 is clamped.
    key(a, '7');
    key(a, '5');
    key(a, 'n');
    key(a, '+');
    key(a, '+');
    CHECK(fb.at(in_window(a, 18, kFieldsY + 22 + 8)) == ui::colour::black);
    // Mouse: the up arrow of YEARS once more, the wheel over AMOUNT two notches up, one down.
    click(a, in_window(a, kPlusX + 10, kFieldsY + 22 + 10));
    a.wheel(0, 2.0F, false, in_window(a, 100, kFieldsY + 10));
    a.wheel(0, -1.0F, false, in_window(a, 100, kFieldsY + 10));
    // OK (64 px) and CANCEL (72 px): from x (480 - 142) / 2 = 169.
    click(a, in_window(a, 169 + 20, kButtonsY + 10));
    CHECK(last_message(a) == "INPUT OK 76 5");
    dismiss_messages(a);

    // Backspace edits the shown value; digits above the maximum are clamped when applied; Esc = "cancel".
    run_extras(a, 1);
    key(a, '9');
    key(a, '9');
    key(a, '9');  // 999 > 500
    key(a, 'n');  // applied: 500
    key(a, 'b');
    backspace(a);  // 500 -> 50
    key(a, 'n');
    esc(a);
    CHECK(last_message(a) == "INPUT CANCEL 50 2");
    dismiss_messages(a);

    // The minus arrow stops at the minimum.
    run_extras(a, 1);
    for (int i = 0; i < 3; ++i) {
        click(a, in_window(a, kMinusX + 10, kFieldsY + 22 + 10));
    }
    key(a, 'n');  // YEARS -> OK
    key(a, ' ');
    CHECK(last_message(a) == "INPUT OK 50 1");
}

TEST_CASE("mod dialogs: a long text scrolls with the arrows and the wheel", "[app][mods][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_game(a);
    close_info(a);
    run_extras(a, 2);
    REQUIRE(a.window_name() == "mod_dialog");
    const render::Framebuffer8& fb = a.framebuffer();
    a.input().mouse_move({0, 0});
    a.frame(0);
    CHECK(fb.at(in_window(a, 480 - 16 - 18 + 4, 34 + 4)) == ui::colour::grey);  // up arrow
    // Row 11 shows a full line (6 words): its second word is drawn ...
    const render::Point second_word = in_window(a, 16 + 9 * 8 + 3, 34 + 11 * 16 + 8);
    CHECK(fb.at(second_word) == ui::colour::black);
    // ... until the text is scrolled to its end: row 11 is the last line, a single word.
    a.wheel(0, -3.0F, false, in_window(a, 100, 60));
    CHECK(fb.at(second_word) == ui::colour::light_grey);
    click(a, in_window(a, 480 - 16 - 9, 34 + 9));  // up arrow: 3 lines back
    CHECK(fb.at(second_word) == ui::colour::black);
    key(a, ' ');
    CHECK(last_message(a) == "LONG OK");
}

TEST_CASE("mod dialogs: German texts and a resized canvas keeps the dialog", "[app][mods][ui]") {
    Fixture fx;
    app::Settings s;
    s.language = app::Language::de;
    app::GameApp a(fx.resources(), fx.config("de"), s);
    start_game(a);
    close_info(a);
    run_extras(a, 0);
    REQUIRE(a.window_name() == "mod_dialog");
    // A new canvas drops the windows: the dialog waits and opens again, its script still gets the answer.
    a.set_canvas({800, 600});
    CHECK(a.pending_mod_dialogs() == 1);
    a.frame(0);
    a.frame(0);
    REQUIRE(a.window_name() == "mod_dialog");
    CHECK(a.pending_mod_dialogs() == 0);
    key(a, ' ');  // JA
    CHECK(last_message(a) == "ANTWORT YES");
}

TEST_CASE("mod settings page: values chosen in the Mods window reach the ui script", "[app][mods][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    a.press(ui::system_menu::mods);
    REQUIRE(a.window_name() == "mods");
    key(a, 's');  // the settings page of the only mod: SIZE, MODE, LOUD
    key(a, '+');  // 3 -> 4
    key(a, 'n');
    key(a, ' ');  // fast -> slow
    key(a, 'n');
    key(a, 'e');  // off -> on
    esc(a);
    REQUIRE(a.mods() != nullptr);
    REQUIRE(a.new_game(0));
    a.frame(0);
    REQUIRE(a.window_name() == "mod_dialog");
    close_info(a);
    run_extras(a, 3, false);
    CHECK(a.window_name().empty());
    CHECK(last_message(a) == "SETTINGS 4 SLOW TRUE");
}

TEST_CASE("mods window: EXTRAS only in a running game for a mod with entries", "[app][mods][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    a.press(ui::system_menu::mods);
    REQUIRE(a.window_name() == "mods");
    const render::Framebuffer8& fb = a.framebuffer();
    a.input().mouse_move({635, 475});
    a.frame(0);
    CHECK(fb.at(in_window(a, 16 + 4, 332 + 4)) == ui::colour::light_grey);  // no EXTRAS on the title screen
    CHECK(fb.at(in_window(a, 118 + 4, 332 + 4)) == ui::colour::grey);       // SUPPORT-PAKET
    key(a, 'x');                                                            // nothing to show
    CHECK(a.window_name() == "mods");
    esc(a);

    start_game(a);
    close_info(a);
    a.press(ui::system_menu::mods);
    a.input().mouse_move({0, 0});
    a.frame(0);
    CHECK(fb.at(in_window(a, 16 + 4, 332 + 4)) == ui::colour::grey);  // EXTRAS
    click(a, in_window(a, 16 + 40, 332 + 11));
    // The entries as rows with the marker; a click on the second row runs it.
    CHECK(fb.at(in_window(a, 16 + 2, 34 + 6)) == ui::colour::black);
    click(a, in_window(a, 16 + 100, 34 + 18 + 8));
    a.frame(0);
    REQUIRE(a.window_name() == "mod_dialog");
    esc(a);
    CHECK(last_message(a) == "INPUT CANCEL 50 2");
}

TEST_CASE("support bundle from the Mods window: written to the user folder, shown, back to Mods", "[app][mods][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    a.press(ui::system_menu::mods);
    key(a, 'p');
    REQUIRE(a.window_name() == "support_bundle");
    const fs::path dir = app::support_dir(app::user_dirs_at(fx.root / "user"));
    std::vector<fs::path> bundles;
    for (const auto& e : fs::directory_iterator(dir)) {
        bundles.push_back(e.path());
    }
    REQUIRE(bundles.size() == 1);
    CHECK(bundles[0].filename().string().starts_with("opena4-support-"));
    const std::string manifest = read_text(bundles[0] / "manifest.txt");
    CHECK(manifest.find("OpenA4 support bundle") != std::string::npos);
    CHECK(manifest.find("mods.installed[1]: dlg 1.0.0 sha256:") != std::string::npos);
    CHECK(manifest.find("on, load order 1") != std::string::npos);
    // OPEN FOLDER opens the bundle's folder; OK returns to the Mods window.
    key(a, 'o');
    CHECK(fx.opened == bundles[0]);
    const render::Point ok = in_window(a, app::kSupportWindowSize.w - 16 - 32, app::kSupportWindowSize.h - 36 + 11);
    click(a, ok);
    CHECK(a.window_name() == "mods");
    esc(a);
    CHECK(a.window_name().empty());
}

TEST_CASE("support bundle: a folder that cannot be written is reported, nothing crashes", "[app][mods][ui]") {
    Fixture fx;
    write_text(fx.root / "user" / "support", "a file where the folder should be");
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    a.press(ui::system_menu::mods);
    key(a, 'p');
    REQUIRE(a.window_name() == "support_bundle");
    const render::Framebuffer8& fb = a.framebuffer();
    a.input().mouse_move({0, 0});
    a.frame(0);
    CHECK(fb.at(in_window(a, 16 + 4, app::kSupportWindowSize.h - 36 + 4)) == ui::colour::light_grey);  // no OPEN
    key(a, 'o');
    CHECK(fx.opened.empty());
    key(a, ' ');
    CHECK(a.window_name() == "mods");
}

TEST_CASE("mod ui without mods: the map screen is the same as without a mods folder", "[app][mods][ui]") {
    Fixture none(false);
    app::GameApp vanilla(none.resources(), none.config("en", false), app::Settings{});
    app::GameApp empty(none.resources(), none.config("en", true), app::Settings{});
    for (app::GameApp* a : {&vanilla, &empty}) {
        a->set_canvas({640, 480});
        REQUIRE(a->new_game(0));
        for (int i = 0; i < 3; ++i) {
            a->frame(0);
        }
        CHECK(a->window_name().empty());
        CHECK(a->pending_mod_dialogs() == 0);
        CHECK(a->pending_messages() == 0);
    }
    CHECK(std::ranges::equal(vanilla.framebuffer().pixels(), empty.framebuffer().pixels()));
}
