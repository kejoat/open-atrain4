// The game's app layer on synthetic data (no game files): pacing, texts, settings, sessions and the screen flow
// title -> new game -> map screen -> save -> load -> windows -> quit.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../ui/ui_test_support.hpp"
#include "oa4/app/game_app.hpp"
#include "oa4/app/pacing.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/core/log.hpp"
#include "oa4/save/save_set.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using namespace oa4::ui::test;

fs::path temp_dir(const char* name) {
    const fs::path dir = fs::temp_directory_path() / "oa4-app-test" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

// A map folder MAP01 with zeroed layers and a valid start date.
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
    Fixture()
        : l16(make_font(16, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")),
          s16(make_font(16, "")),
          f8(make_font(8, "")),
          fmt(make_fmt(25, {win(0, 272, 230, list_window_records()), win(1, 272, 230, list_window_records()),
                            win(24, 368, 112, {rec('D', {8, 9, 256, 13}, "")})})),
          dial(82, std::vector<formats::MessageRecord>(120, {0, 0, "TEXT"})),
          pname(36, std::vector<formats::MessageRecord>(40, {2, 1, "SPRECHER:"})),
          root(temp_dir("flow")) {
        pics.add("OVER05.256", 640, 480, 20);
        pics.add("MENUSYS2.256", 144, 192, 21);
        pics.add("MENURPT.256", 640, 32, 30);
        map_folder = write_map(root);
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

    app::AppConfig config() {
        return {.maps = {{.scenario = 1, .folder = map_folder, .name = "TESTSTADT"}},
                .dirs = app::user_dirs_at(root / "user"),
                .edition_language = app::Language::de,
                .persist_settings = false};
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
};

void click(app::GameApp& a, render::Point p, ui::Button b = ui::Button::left) {
    a.input().mouse_move(p);
    a.input().mouse_button(b, true);
    a.input().mouse_button(b, false);
    a.frame(0);
}

void alt_key(app::GameApp& a, char c) {
    a.input().key({.key = ui::Key::character, .ch = c, .alt = true});
    a.frame(0);
}

// System menu item n (0 = Neues Spiel) at x 248 + 20, y 13 + 20 n.
render::Point menu_item(int n) {
    return {268, 13 + 20 * n + 5};
}

}  // namespace

TEST_CASE("game speed pacing follows the measured reference pace", "[app][pacing]") {
    CHECK(app::tick_period_us(0) == 22'620);   // 44.2 ticks/s
    CHECK(app::tick_period_us(40) == 11'420);  // 87.6 ticks/s
    CHECK(app::tick_period_us(80) == 220);
    CHECK(app::tick_period_us(99) == 220);
    app::TickPacer p;
    CHECK(p.advance(11'419, 40, 1000) == 0);
    CHECK(p.advance(1, 40, 1000) == 1);  // the remainder carries over
    CHECK(p.advance(1'000'000, 80, 100) == 100);
    CHECK(p.advance(0, 80, 100) == 0);  // capped time is dropped
}

TEST_CASE("menu texts in the game's encoding", "[app][texts]") {
    CHECK(app::to_game_text("Börse") == "BgRSE");
    CHECK(app::to_game_text("Züge & Fähre, Straße") == "ZhGE & FfHRE, STRASSE");
    CHECK(app::text(app::Text::stocks, app::Language::de) == "BgRSE");
    CHECK(app::text(app::Text::stocks, app::Language::en) == "STOCKS");
    CHECK(app::format_dm(1'234'567, app::Language::de) == "1.234.567 DM");
    CHECK(app::format_dm(-1000, app::Language::en) == "-1,000 DM");
    CHECK(app::format_dm(0, app::Language::de) == "0 DM");
    CHECK(app::parse_language("en") == app::Language::en);
    CHECK_FALSE(app::parse_language("fr").has_value());
}

TEST_CASE("settings round trip, DIP.DAT defaults, user folders", "[app][settings]") {
    const fs::path dir = temp_dir("settings");
    bool found = true;
    CHECK(app::load_settings(dir / "missing.json", found) == app::Settings{});
    CHECK_FALSE(found);
    app::Settings s;
    s.language = app::Language::en;
    s.hour12 = true;
    s.speed = 62;
    s.extras.smooth_scrolling = true;
    REQUIRE(app::save_settings(dir / "openA4.json", s, nullptr));
    CHECK(app::load_settings(dir / "openA4.json", found) == s);
    CHECK(found);
    {
        std::ofstream bad(dir / "bad.json");
        bad << "{ nope";
    }
    CHECK(app::load_settings(dir / "bad.json", found) == app::Settings{});

    std::vector<std::uint8_t> dip(32, 0);
    dip[0x04] = 1;
    dip[0x0C] = 12;
    {
        std::ofstream out(dir / "DIP.DAT", std::ios::binary);
        out.write(reinterpret_cast<const char*>(dip.data()), static_cast<std::streamsize>(dip.size()));
    }
    const auto d = app::read_dip_dat(dir / "DIP.DAT");
    REQUIRE(d.has_value());
    CHECK(d->messages);
    CHECK(d->hour12);
    CHECK_FALSE(d->day_night);
    CHECK_FALSE(app::read_dip_dat(dir / "none.dat").has_value());

    const app::UserDirs u = app::resolve_user_dirs(dir / "user", {});
    CHECK(u.root == dir / "user");
    CHECK(u.slot_folder(3) == dir / "user" / "saves" / "SAV03");
    std::ofstream(dir / std::string{app::kPortableMarker}) << "";
    const app::UserDirs portable = app::resolve_user_dirs({}, dir);
    CHECK(portable.portable);
    CHECK(portable.root == dir / "userdata");
    REQUIRE(app::ensure_user_dirs(u, nullptr));
    CHECK(fs::is_directory(u.saves));
}

TEST_CASE("session: new game, ticks, save and load without the transport model", "[app][session]") {
    const fs::path root = temp_dir("session");
    const fs::path map = write_map(root);
    auto s = app::GameSession::new_game(map, 1, nullptr);
    REQUIRE(s != nullptr);
    CHECK(s->name() == "TESTSTADT");
    CHECK(s->scenario() == 1);
    CHECK(s->state().cash > 12'000'000);
    CHECK(s->state().month == 4);
    for (int i = 0; i < 312 * 5; ++i) {
        REQUIRE(s->tick() == sim::Outcome::running);
    }
    CHECK(s->state().hour == 5);
    const auto report = s->save(root / "SAV01");
    REQUIRE(report.ok());
    const app::SlotInfo info = app::read_slot_info(root / "SAV01");
    CHECK(info.used);
    CHECK(info.scenario == 1);
    CHECK(info.hour == 5);
    CHECK_FALSE(app::read_slot_info(root / "SAV02").used);

    auto loaded = app::GameSession::load(root / "SAV01", nullptr);
    CHECK(loaded->name() == "TESTSTADT");
    CHECK(loaded->state().day == 1);
    CHECK(loaded->state().hour == 6);  // load rules: next full hour (saves.md 4.4)
    CHECK(loaded->state().cash == s->state().cash);
    CHECK_THROWS_AS(app::GameSession::load(root / "nothing", nullptr), app::SessionError);
    CHECK_THROWS_AS(app::GameSession::new_game(map, 11, nullptr), app::SessionError);
}

TEST_CASE("screen flow: title, new game, map, save, load, windows, quit", "[app][flow]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    CHECK(a.wants_classic_canvas());
    a.set_canvas({640, 480});
    CHECK(a.screen() == app::Screen::title);
    CHECK(a.menu_open());
    CHECK(a.palette() == app::PaletteChoice{"PLTI.COL", 3});
    CHECK(a.list_rows(ui::system_menu::new_game)[0] == " TESTSTADT");

    // Neues Spiel -> list window 0 at (240,32) -> first row.
    click(a, menu_item(0));
    REQUIRE(a.list_open());
    click(a, {240 + 70, 32 + 30});
    REQUIRE(a.screen() == app::Screen::map);
    REQUIRE(a.session() != nullptr);
    CHECK_FALSE(a.wants_classic_canvas());
    a.set_canvas({800, 600});  // native canvas: the map screen is rebuilt
    a.frame(0);
    CHECK_FALSE(a.modal_open());
    CHECK(a.palette().file == "PLT1.COL");

    // One second at speed 40 = 87 ticks (pacing.hpp).
    a.frame(1'000'000);
    CHECK(a.session()->ticks() == 87);

    // Alt-S opens the System menu; the game stands still while it is open.
    alt_key(a, 's');
    REQUIRE(a.menu_open());
    a.frame(1'000'000);
    CHECK(a.session()->ticks() == 87);

    // Spiel sichern -> list window 1 at (240,80) -> slot 1.
    click(a, menu_item(2));
    REQUIRE(a.list_open());
    click(a, {240 + 70, 80 + 30});
    CHECK_FALSE(a.modal_open());
    const fs::path slot1 = fx.root / "user" / "saves" / "SAV01";
    CHECK(fs::exists(slot1 / "AV.DAT"));
    CHECK(fs::exists(slot1 / "CJ.DAT"));
    CHECK(fs::exists(slot1 / "OPENA4.JSON"));
    CHECK(a.list_rows(ui::system_menu::load_game)[0] == "MAP1 Y 001 APR 01 00:00");
    CHECK(a.list_rows(ui::system_menu::load_game)[1].empty());

    a.frame(3'000'000);
    const std::uint16_t hour_before = a.session()->state().hour;
    CHECK(a.session()->ticks() > 87);

    // Spiel laden -> list window 1 at (240,64) -> slot 1: back at the saved game (next full hour).
    alt_key(a, 's');
    click(a, menu_item(1));
    REQUIRE(a.list_open());
    click(a, {240 + 70, 64 + 30});
    REQUIRE(a.screen() == app::Screen::map);
    CHECK(a.session()->ticks() == 0);
    CHECK(a.session()->state().hour <= hour_before);
    a.frame(0);

    // An empty slot shows a notice and keeps the list open.
    alt_key(a, 's');
    click(a, menu_item(1));
    click(a, {240 + 70, 64 + 30 + 20});
    CHECK(a.message_open());
    click(a, {300, 200});
    a.frame(0);
    CHECK(a.list_open());
    click(a, {300, 200}, ui::Button::right);  // Esc: list closed
    click(a, {300, 200}, ui::Button::right);  // Esc: menu closed
    CHECK_FALSE(a.modal_open());

    // Bank before 9:00: the banker refuses with a message (economy.md 9.1), no window.
    alt_key(a, '9');
    a.frame(0);
    CHECK(a.message_open());
    CHECK_FALSE(a.window_open());
    click(a, {300, 200});
    a.frame(0);
    CHECK_FALSE(a.modal_open());

    // Bericht (Alt-5) opens the balance sheet; Esc closes it.
    alt_key(a, '5');
    REQUIRE(a.window_open());
    CHECK(a.window_name() == "report");
    click(a, {300, 200}, ui::Button::right);
    CHECK_FALSE(a.window_open());

    // A button without a window yet: a note, logged.
    alt_key(a, '4');  // Umsatz
    CHECK(a.window_open());
    click(a, {300, 200}, ui::Button::right);

    // Spieltakt from the menu changes the speed.
    alt_key(a, 's');
    click(a, menu_item(5));
    REQUIRE(a.window_name() == "speed");
    const render::Point at = ui::system_menu_subwindow_position(ui::system_menu::speed);
    click(a, {at.x + 300, at.y + 85});  // ">>"
    CHECK(a.settings().speed == 50);
    click(a, {300, 300}, ui::Button::right);
    CHECK_FALSE(a.window_open());

    // Beenden.
    alt_key(a, 's');
    click(a, menu_item(7));
    CHECK(a.quit_requested());
}

TEST_CASE("bank window: digits, term and a loan during office hours", "[app][bank]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    a.set_speed(80);
    // Run to 10:00 (Tuesday 1 April: a working day).
    while (a.session()->state().hour < 10) {
        a.frame(100'000);
        while (a.message_open()) {
            click(a, {300, 200});
        }
    }
    sim::GameState& st = a.session()->state();
    st.aktiva.fill(10'000'000);  // limit = 7 million units
    alt_key(a, '9');
    REQUIRE(a.window_name() == "bank");
    const render::Point o{(640 - 432) / 2, (480 - 300) / 2 + 0};
    // Cursor starts on the last digit; "<" twice, "+" once: 100 units; term 2 years; OK.
    const std::int32_t cash = st.cash;
    click(a, {o.x + 335, o.y + 80});
    click(a, {o.x + 335, o.y + 80});
    click(a, {o.x + 383, o.y + 80});
    click(a, {o.x + 240, o.y + 104});
    click(a, {o.x + 150, o.y + 276});
    CHECK(st.loan_slots[0].amount == 100);
    CHECK(st.loans == 100);
    CHECK(st.cash > cash);
    CHECK((st.loan_slots[0].due >> 16U) == 3);  // year 1 + 2
    click(a, {o.x + 270, o.y + 276});           // ENDE
    CHECK_FALSE(a.window_open());
}

TEST_CASE("market events become broker message boxes; unknown text ids log and show nothing", "[app][messages]") {
    Fixture fx;
    std::vector<formats::MessageRecord> names(40, {2, 1, "SPRECHER:"});
    names[0x1F] = {3, 1, "BROKER"};
    fx.pname = formats::MessageTable(36, std::move(names));
    std::vector<formats::MessageRecord> texts(120, {0, 0, "TEXT"});
    texts[0x15] = {0, 2, "KURSE FALLEN"};
    fx.dial = formats::MessageTable(82, std::move(texts));
    app::Settings settings;
    settings.messages = true;
    app::GameApp a(fx.resources(), fx.config(), settings);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    while (a.message_open()) {
        click(a, {300, 200});
    }
    REQUIRE(a.pending_messages() == 0);

    a.handle_events({{sim::EventKind::market_message, 0x15, 0x1F}});
    REQUIRE(a.pending_messages() == 1);
    const ui::ResolvedMessage& m = a.queued_messages().front();
    CHECK(m.portrait == 31);
    CHECK(m.title == "BROKER");
    CHECK(m.variant == 2);
    CHECK(m.picture == "F312.256");
    REQUIRE(m.lines.size() >= 1);
    CHECK(m.lines.front().find("KURSE") != std::string::npos);

    // Text id 0x7777 is outside DIAL: warning with the values, no box.
    const std::size_t before = a.pending_messages();
    a.handle_events({{sim::EventKind::market_message, 0x7777, 0x1F}});
    CHECK(a.pending_messages() == before);
    bool logged = false;
    for (const std::string& line : log::recent_lines()) {
        logged =
            logged || (line.find("dialog 30583") != std::string::npos && line.find("not shown") != std::string::npos);
    }
    CHECK(logged);
}
