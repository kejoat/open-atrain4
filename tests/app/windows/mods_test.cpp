// The mod manager (roadmap M8.11): System > Mods on synthetic mods (no game data). Behaviour of ModsPage (status,
// details, enable / disable / order / settings, D3 (c) lock in a running game, error mods with their reason, settings
// round trip) and the window at Classic 640x480 as pixel checks.
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../../mods/index_test_util.hpp"
#include "../../test_tmp.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/game_app.hpp"
#include "oa4/app/game_mods.hpp"
#include "oa4/app/mods_page.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/ui/system_menu.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using namespace oa4::ui::test;

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-mods-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void write_text(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}

std::string manifest(const std::string& id, const std::string& extra, const std::string& game = "*") {
    return R"({"manifest": 1, "id": ")" + id + R"(", "name": {"en": "Mod )" + id + R"(", "de": "Modus )" + id +
           R"("}, "version": "1.2.0", "authors": ["Test Author"], "license": "CC0-1.0", "game": ")" + game + R"(")" +
           extra + "}";
}

// a_cosmetic (texts, two settings), b_rules (rule patch, a setting), c_needs (missing dependency), d_future (needs a
// newer game), e_broken (no valid mod.json).
fs::path write_mods(const fs::path& root) {
    const fs::path mods = root / "mods";
    write_text(
        mods / "a_cosmetic" / "mod.json",
        manifest(
            "a_cosmetic",
            R"(, "description": {"en": "Only looks."}, "contents": {"texts": "texts"},)"
            R"( "settings": [{"id": "size", "type": "int", "default": 3, "min": 1, "max": 5, "name": "Size"},)"
            R"( {"id": "mode", "type": "choice", "default": "fast", "choices": ["fast", "slow"], "name": "Mode"}])"));
    write_text(mods / "a_cosmetic" / "texts" / "en.json", R"({"mod": {"hello": "HELLO"}})");
    write_text(
        mods / "b_rules" / "mod.json",
        manifest("b_rules", R"(, "contents": {"rules": ["rules/cash.json"]},)"
                            R"( "settings": [{"id": "bonus", "type": "bool", "default": false, "name": "Bonus"}])"));
    write_text(mods / "b_rules" / "rules" / "cash.json", R"({"set": {"economy.newgame.cash": 20000000}})");
    write_text(mods / "c_needs" / "mod.json",
               manifest("c_needs", R"(, "dependencies": {"missing_lib": ">=1.0.0"}, "contents": {"texts": "texts"})"));
    write_text(mods / "c_needs" / "texts" / "en.json", R"({"mod": {"x": "X"}})");
    write_text(mods / "d_future" / "mod.json", manifest("d_future", R"(, "contents": {"texts": "texts"})", ">=99.0.0"));
    write_text(mods / "d_future" / "texts" / "en.json", R"({"mod": {"x": "X"}})");
    write_text(mods / "e_broken" / "mod.json", "{ this is not json");
    return mods;
}

std::shared_ptr<const app::GameMods> load_mods(const fs::path& dir, const app::ModChoices& choices = {},
                                               const char* lang = "en") {
    return std::make_shared<const app::GameMods>(dir, lang, choices);
}

const app::ModRow* find_row(const app::ModsPage& page, std::string_view id) {
    for (const app::ModRow& r : page.rows()) {
        if (r.id == id) {
            return &r;
        }
    }
    return nullptr;
}

bool has_line(const std::vector<std::string>& lines, std::string_view part) {
    for (const std::string& l : lines) {
        if (l.find(part) != std::string::npos) {
            return true;
        }
    }
    return false;
}

void select_id(app::ModsPage& page, std::string_view id) {
    for (std::size_t i = 0; i < page.rows().size(); ++i) {
        if (page.rows()[i].id == id) {
            page.select(static_cast<int>(i));
            return;
        }
    }
    FAIL("no row " << id);
}

std::vector<std::string> ids_of(const app::ModsPage& page) {
    std::vector<std::string> ids;
    for (const app::ModRow& r : page.rows()) {
        ids.push_back(r.id);
    }
    return ids;
}

}  // namespace

TEST_CASE("mod manager: every state is a row with its reason, nothing crashes", "[app][mods]") {
    const fs::path dir = write_mods(temp_dir("states"));
    app::ModsPage page(load_mods(dir), {}, app::Language::en, false);
    REQUIRE(page.rows().size() == 5);
    CHECK(ids_of(page) == std::vector<std::string>{"a_cosmetic", "b_rules", "c_needs", "d_future", "e_broken"});
    CHECK(find_row(page, "a_cosmetic")->state == app::ModState::on);
    CHECK_FALSE(find_row(page, "a_cosmetic")->game_affecting);
    CHECK(find_row(page, "a_cosmetic")->name == "Mod a_cosmetic");
    CHECK(find_row(page, "b_rules")->state == app::ModState::on);
    CHECK(find_row(page, "b_rules")->game_affecting);

    const app::ModRow* needs = find_row(page, "c_needs");
    REQUIRE(needs != nullptr);
    CHECK(needs->state == app::ModState::missing_dependency);
    CHECK(needs->reason.find("missing_lib") != std::string::npos);

    const app::ModRow* future = find_row(page, "d_future");
    REQUIRE(future != nullptr);
    CHECK(future->state == app::ModState::incompatible);
    CHECK(future->reason.find("99.0.0") != std::string::npos);

    const app::ModRow* broken = find_row(page, "e_broken");
    REQUIRE(broken != nullptr);
    CHECK(broken->state == app::ModState::error);
    CHECK_FALSE(broken->reason.empty());

    // The details name the reason and, for a broken package, the validation errors.
    page.select(4);
    CHECK(has_line(page.detail_lines(60), "STATUS: ERROR"));
    CHECK(has_line(page.detail_lines(60), "VALIDATION"));
    page.select(2);
    CHECK(has_line(page.detail_lines(60), "MISSING-LIB"));
    page.select(3);
    CHECK(has_line(page.detail_lines(60), "INCOMPATIBLE"));
}

TEST_CASE("mod manager: details list author, licence, rule keys, assets, settings", "[app][mods]") {
    const fs::path dir = write_mods(temp_dir("details"));
    app::ModsPage page(load_mods(dir), {}, app::Language::en, false);
    page.select(1);
    const std::vector<std::string> d = page.detail_lines(60);
    CHECK(has_line(d, "AUTHOR: TEST AUTHOR"));
    CHECK(has_line(d, "LICENCE: CC0-1.0"));
    CHECK(has_line(d, "RULES: ECONOMY.NEWGAME.CASH"));
    CHECK(has_line(d, "CHANGES THE GAME ITSELF"));
    page.select(0);
    const std::vector<std::string> c = page.detail_lines(60);
    CHECK(has_line(c, "TEXTS: TEXTS"));
    CHECK(has_line(c, "COSMETIC ONLY"));
    CHECK(has_line(c, "ONLY LOOKS."));

    app::ModsPage de(load_mods(dir, {}, "de"), {}, app::Language::de, false);
    CHECK(de.rows()[0].name == "Modus a_cosmetic");
    de.select(1);
    CHECK(has_line(de.detail_lines(60), "LIZENZ: CC0-1.0"));
    CHECK(has_line(de.detail_lines(60), "AENDERT DAS SPIEL SELBST"));
}

TEST_CASE("mod manager: enable, disable and order are stored and survive a restart", "[app][mods]") {
    const fs::path dir = write_mods(temp_dir("persist"));
    const fs::path settings_file = dir.parent_path() / "openA4.json";
    app::ModsPage page(load_mods(dir), {}, app::Language::en, false);
    CHECK_FALSE(page.choices().enabled.has_value());  // nothing chosen yet: every installed mod is on

    page.select(0);
    REQUIRE(page.toggle());  // a_cosmetic off
    REQUIRE(page.choices().enabled.has_value());
    CHECK(*page.choices().enabled == std::vector<std::string>{"b_rules", "c_needs", "d_future"});
    CHECK(find_row(page, "a_cosmetic")->state == app::ModState::off);
    CHECK(find_row(page, "a_cosmetic")->reason.empty());
    CHECK(page.current()->id == "a_cosmetic");  // the selection follows the mod

    select_id(page, "a_cosmetic");
    REQUIRE(page.toggle());  // a_cosmetic on again, at the end
    CHECK(*page.choices().enabled == std::vector<std::string>{"b_rules", "c_needs", "d_future", "a_cosmetic"});

    select_id(page, "b_rules");
    CHECK_FALSE(page.move(-1));  // already first
    REQUIRE(page.move(1));
    CHECK(*page.choices().enabled == std::vector<std::string>{"c_needs", "b_rules", "d_future", "a_cosmetic"});
    CHECK(page.current()->id == "b_rules");

    app::Settings s;
    s.mods = page.choices();
    s.mods.defaults["b_rules"]["bonus"] = true;
    REQUIRE(app::save_settings(settings_file, s, nullptr));
    bool found = false;
    const app::Settings back = app::load_settings(settings_file, found);
    CHECK(found);
    CHECK(back.mods == s.mods);

    // The next start loads the mods with the stored selection: only the usable ones, in the stored order.
    const auto again = load_mods(dir, back.mods);
    REQUIRE(again->loaded() != nullptr);
    CHECK(again->loaded()->resolution().load_order_ids() == std::vector<std::string>{"b_rules", "a_cosmetic"});
    app::ModsPage reopened(again, back.mods, app::Language::en, false);
    CHECK(ids_of(reopened).front() == "c_needs");  // the stored order, unusable ones included
    CHECK(find_row(reopened, "c_needs")->state == app::ModState::missing_dependency);
}

TEST_CASE("mod manager: mod settings change defaults, defaults equal to the manifest's are dropped", "[app][mods]") {
    const fs::path dir = write_mods(temp_dir("settings"));
    app::ModsPage page(load_mods(dir), {}, app::Language::en, false);
    page.select(0);
    REQUIRE(page.has_settings());
    CHECK(page.setting_rows().size() == 2);
    CHECK(page.setting_rows()[0].value == "3");
    REQUIRE(page.step_setting(0, 1));
    CHECK(page.setting_rows()[0].value == "4");
    CHECK(std::get<std::int64_t>(page.choices().defaults.at("a_cosmetic").at("size")) == 4);
    REQUIRE(page.step_setting(0, 1));
    REQUIRE(page.step_setting(0, 1));  // 5 -> wraps to the minimum 1
    CHECK(page.setting_rows()[0].value == "1");
    REQUIRE(page.step_setting(0, -1));  // 1 -> wraps to 5
    CHECK(page.setting_rows()[0].value == "5");
    REQUIRE(page.step_setting(1, 1));  // choice: fast -> slow
    CHECK(page.setting_rows()[1].value == "slow");
    REQUIRE(page.step_setting(1, 1));  // back to the default: no entry left for it
    CHECK(page.choices().defaults.at("a_cosmetic").count("mode") == 0);
    CHECK_FALSE(page.game_change_pending());  // cosmetic

    page.select(1);
    REQUIRE(page.step_setting(0, 1));  // bonus on
    CHECK(page.setting_rows()[0].value == "ON");
    CHECK(page.game_change_pending());  // applies to the next new game

    // The new game starts the mod with the stored default.
    app::ModChoices choices = page.choices();
    const auto set = load_mods(dir, choices);
    const auto session_mods = app::SessionMods::for_new_game(*set);
    REQUIRE(session_mods->active_ids() == std::vector<std::string>{"b_rules"});
}

TEST_CASE("mod manager: a running game keeps game-changing mods fixed (D3 (c)), cosmetic ones change at once",
          "[app][mods]") {
    const fs::path dir = write_mods(temp_dir("running"));
    app::ModsPage page(load_mods(dir), {}, app::Language::en, true);
    page.select(1);  // b_rules
    CHECK(page.locked(*page.current()));
    CHECK_FALSE(page.toggle());
    CHECK_FALSE(page.message().empty());
    CHECK_FALSE(page.move(1));
    CHECK_FALSE(page.step_setting(0, 1));
    CHECK_FALSE(page.choices().enabled.has_value());
    CHECK(find_row(page, "b_rules")->state == app::ModState::on);

    page.select(0);  // a_cosmetic: allowed
    CHECK_FALSE(page.locked(*page.current()));
    REQUIRE(page.toggle());
    CHECK(find_row(page, "a_cosmetic")->state == app::ModState::off);
    CHECK_FALSE(page.game_change_pending());
}

TEST_CASE("mod manager: an empty or unreadable mods folder shows a hint", "[app][mods]") {
    const fs::path dir = temp_dir("empty") / "mods";
    app::ModsPage page(load_mods(dir), {}, app::Language::en, false);
    CHECK(page.rows().empty());
    CHECK(page.current() == nullptr);
    CHECK_FALSE(page.toggle());
    CHECK_FALSE(page.move(1));
    CHECK(has_line(page.detail_lines(40), "NO MODS INSTALLED"));
    app::ModsPage none(nullptr, {}, app::Language::en, false);
    CHECK(none.rows().empty());
}

// --- the window ---------------------------------------------------------------------------------------------------

namespace {

std::vector<formats::FmtRecord> list_window_records() {
    std::vector<formats::FmtRecord> r{rec('D', {8, 9, 256, 13}, ""), rec('B', {8, 26, 48, 41}, "")};
    for (std::int32_t i = 0; i < 10; ++i) {
        r.push_back(rec('b', {64, 26 + 20 * i, 199, 18}, " PLAN"));
    }
    return r;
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

struct Fixture {
    Fixture()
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
        mods_dir = write_mods(root / "user");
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

    app::AppConfig config(bool persist = false) {
        app::AppConfig c{.maps = {{.scenario = 1, .folder = map_folder, .name = "TESTSTADT"}},
                         .dirs = app::user_dirs_at(root / "user"),
                         .edition_language = app::Language::en,
                         .persist_settings = persist};
        c.mods = load_mods(mods_dir);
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

void esc(app::GameApp& a) {
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
}

// The window at Classic 640x480: 600x362 centred on the canvas.
constexpr render::Point kWin{20, 59};
render::Point at(std::int32_t x, std::int32_t y) {
    return {kWin.x + x, kWin.y + y};
}
render::Point row_centre(int slot) {
    return at(16 + 100, 34 + 18 * slot + 8);
}

}  // namespace

TEST_CASE("mods window at Classic 640x480: frame, list, status tags, details, buttons", "[app][mods][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    a.press(ui::system_menu::mods);
    REQUIRE(a.window_name() == "mods");
    a.input().mouse_move({635, 475});
    a.frame(0);
    const render::Framebuffer8& fb = a.framebuffer();

    CHECK(fb.at(at(0, 0)) == ui::colour::black);         // frame
    CHECK(fb.at(at(1, 1)) == ui::colour::dark);          // title bar edge
    CHECK(fb.at(at(3, 100)) == ui::colour::light_grey);  // window body
    CHECK(fb.at(at(20, 15)) == ui::colour::white);       // caption bar
    // Five rows: grey row buttons; the sixth slot has none.
    for (int slot = 0; slot < 5; ++slot) {
        CHECK(fb.at(at(16 + 150, 34 + 18 * slot + 8)) == ui::colour::grey);
    }
    CHECK(fb.at(at(16 + 150, 34 + 18 * 5 + 8)) == ui::colour::light_grey);
    // Selection marker at the first row, name and tag text in black (the test font has solid capitals).
    CHECK(fb.at(at(16 + 2, 34 + 6)) == ui::colour::black);
    CHECK(fb.at(at(16 + 2, 34 + 18 + 6)) == ui::colour::grey);
    CHECK(fb.at(at(16 + 12 + 3, 34 + 8)) == ui::colour::black);                // "M" of "MOD A_COSMETIC"
    CHECK(fb.at(at(16 + 230 - 4 - 3, 34 + 8)) == ui::colour::black);           // "N" of "ON"
    CHECK(fb.at(at(16 + 230 - 4 - 3, 34 + 18 * 2 + 8)) == ui::colour::black);  // "G" of "MISSING"
    // Details box: white with text at the top left, empty at the bottom right.
    CHECK(fb.at(at(272 + 290, 34 + 214)) == ui::colour::white);
    CHECK(fb.at(at(272 + 4 + 3, 34 + 2 + 8)) == ui::colour::black);
    // Scroll arrows (grey buttons with a black triangle) and the action buttons.
    CHECK(fb.at(at(248 + 2, 34 + 2)) == ui::colour::grey);
    CHECK(fb.at(at(566 + 2, 34 + 2)) == ui::colour::grey);
    CHECK(fb.at(at(16 + 4, 306 + 4)) == ui::colour::grey);   // ON/OFF
    CHECK(fb.at(at(118 + 4, 306 + 4)) == ui::colour::grey);  // up
    CHECK(fb.at(at(164 + 4, 306 + 4)) == ui::colour::grey);  // down
    CHECK(fb.at(at(210 + 4, 306 + 4)) == ui::colour::grey);  // settings
    CHECK(fb.at(at(352 + 4, 306 + 4)) == ui::colour::grey);  // open folder
    CHECK(fb.at(at(518 + 4, 306 + 4)) == ui::colour::grey);  // OK
}

TEST_CASE("mods window: mouse and keyboard change the selection, store it and close", "[app][mods][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(true), app::Settings{});
    a.set_canvas({640, 480});
    a.press(ui::system_menu::mods);
    REQUIRE(a.window_name() == "mods");
    const render::Framebuffer8& fb = a.framebuffer();

    click(a, row_centre(1));  // b_rules
    CHECK(fb.at(at(16 + 2, 34 + 18 + 6)) == ui::colour::black);
    CHECK(fb.at(at(16 + 2, 34 + 6)) == ui::colour::grey);
    key(a, 'b');  // keyboard: previous
    CHECK(fb.at(at(16 + 2, 34 + 6)) == ui::colour::black);

    click(a, at(16 + 48, 306 + 11));  // ON/OFF on a_cosmetic: off
    REQUIRE(a.settings().mods.enabled.has_value());
    CHECK(*a.settings().mods.enabled == std::vector<std::string>{"b_rules", "c_needs", "d_future"});
    bool found = false;
    CHECK(app::load_settings(fx.root / "user" / "openA4.json", found).mods == a.settings().mods);  // stored at once
    CHECK(found);

    click(a, row_centre(0));  // b_rules is first now: up does nothing, down moves it below c_needs
    key(a, 'u');
    key(a, 'd');
    CHECK(*a.settings().mods.enabled == std::vector<std::string>{"c_needs", "b_rules", "d_future"});

    key(a, 's');  // mod settings of b_rules: one boolean
    click(a, at(16 + 360 + 20, 34 + 8));
    CHECK(std::get<bool>(a.settings().mods.defaults.at("b_rules").at("bonus")));
    click(a, at(16 + 20, 306 + 11));  // back to the list
    key(a, 'o');                      // open the mods folder
    CHECK(fx.opened == fx.root / "user" / "mods");

    esc(a);
    CHECK(a.window_name().empty());
    // Closing rebuilds the installed set with the selection.
    REQUIRE(a.mods()->loaded() != nullptr);
    CHECK(a.mods()->choices() == a.settings().mods);
    CHECK(a.mods()->loaded()->resolution().load_order_ids() == std::vector<std::string>{"b_rules"});
}

TEST_CASE("mods window in a running game: game-changing mods stay fixed", "[app][mods][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    // The installed mods that cannot load (c_needs, d_future, e_broken) are named first, one message each (D5).
    CHECK(a.pending_messages() == 3);
    for (int i = 0; i < 8 && (a.pending_messages() > 0 || a.message_open()); ++i) {
        a.frame(0);
        click(a, {300, 200});
    }
    a.frame(0);
    REQUIRE_FALSE(a.modal_open());
    a.press(ui::system_menu::mods);
    REQUIRE(a.window_name() == "mods");
    key(a, 'n');  // b_rules
    key(a, 'e');  // refused: it changes the game itself
    CHECK_FALSE(a.settings().mods.enabled.has_value());
    key(a, 'b');  // a_cosmetic
    key(a, 'e');  // allowed
    REQUIRE(a.settings().mods.enabled.has_value());
    esc(a);
    CHECK(a.window_name().empty());
    REQUIRE(a.session() != nullptr);
    CHECK(a.session()->mods()->active_ids() == std::vector<std::string>{"b_rules"});  // the running game is unchanged
}

TEST_CASE("mods window: System menu entry opens it, German texts", "[app][mods][ui]") {
    Fixture fx;
    app::Settings s;
    s.language = app::Language::de;
    app::GameApp a(fx.resources(), fx.config(), s);
    a.set_canvas({640, 480});
    a.press(ui::system_menu::mods);
    REQUIRE(a.window_name() == "mods");
    esc(a);
    CHECK(a.window_name().empty());
}

TEST_CASE("mods window: the Online page (mod index) with its fields, list and buttons", "[app][mods][ui][index]") {
    Fixture fx;
    test::LocalIndex li;
    li.add("subsidy", "1.0.0");
    // The game checks the expiry against the real clock: an index generated now, valid for 30 days.
    li.index.generated =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    li.index.expires = li.index.generated + 30 * 86'400;
    li.publish();
    app::Settings s;
    s.mod_index = {.enabled = true,
                   .url = li.url(),
                   .public_key = mods::format_minisign_public_key(li.key.pub, "minisign public key")};
    app::AppConfig config = fx.config();
    config.dirs = app::user_dirs_at(li.tmp.path() / "user");
    app::GameApp a(fx.resources(), config, s);
    a.set_canvas({640, 480});
    a.press(ui::system_menu::mods);
    REQUIRE(a.window_name() == "mods");
    click(a, at(438 + 20, 306 + 11));  // ONLINE
    a.input().mouse_move({635, 475});
    a.frame(0);
    const render::Framebuffer8& fb = a.framebuffer();
    CHECK(fb.at(at(112 + 460, 34 + 9)) == ui::colour::white);      // address field (value box)
    CHECK(fb.at(at(112 + 460, 56 + 9)) == ui::colour::white);      // key field
    CHECK(fb.at(at(272 + 290, 80 + 150)) == ui::colour::white);    // details box
    CHECK(fb.at(at(16 + 150, 80 + 8)) == ui::colour::light_grey);  // no rows before CHECK: nothing was fetched
    CHECK(fb.at(at(244 + 4, 306 + 4)) == ui::colour::grey);        // CHECK
    CHECK(fb.at(at(346 + 4, 306 + 4)) == ui::colour::grey);        // INSTALL

    click(a, at(244 + 20, 306 + 11));  // CHECK: the worker reads the local index
    for (int i = 0; i < 2000 && fb.at(at(16 + 150, 80 + 8)) != ui::colour::grey; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        a.frame(0);
    }
    CHECK(fb.at(at(16 + 150, 80 + 8)) == ui::colour::grey);  // one row: the index's mod
    click(a, at(346 + 20, 306 + 11));                        // INSTALL the selected (first) mod
    for (int i = 0; i < 2000 && !fs::exists(config.dirs.mods / "subsidy-1.0.0.zip"); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        a.frame(0);
    }
    for (int i = 0; i < 50; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        a.frame(0);
    }
    CHECK(fs::exists(config.dirs.mods / "subsidy-1.0.0.zip"));
    key(a, 'q');  // back to the installed mods: the new package is listed (off until switched on)
    CHECK(fb.at(at(16 + 150, 34 + 8)) == ui::colour::grey);
    esc(a);
    CHECK(a.window_name().empty());
}
