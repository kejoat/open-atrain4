// The game's app layer on synthetic data (no game files): pacing, texts, settings, sessions and the screen flow
// title -> new game -> map screen -> save -> load -> windows -> quit.
#include <algorithm>
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "../formats/accred_writer.hpp"
#include "../formats/flic_builder.hpp"
#include "../formats/mux_writer.hpp"
#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "../ui/ui_test_support.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/app/display_fit.hpp"
#include "oa4/app/game_app.hpp"
#include "oa4/app/game_data.hpp"
#include "oa4/app/game_input.hpp"
#include "oa4/app/game_script.hpp"
#include "oa4/app/hd_layers.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/app/message_log.hpp"
#include "oa4/app/news_notices.hpp"
#include "oa4/app/pacing.hpp"
#include "oa4/app/pointer_input.hpp"
#include "oa4/app/replay.hpp"
#include "oa4/app/rule_page.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/app/windows/map_panel.hpp"
#include "oa4/app/windows/options_layout.hpp"
#include "oa4/content/png_decode.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/mods/mod_maps.hpp"
#include "oa4/mods/mod_setup.hpp"
#include "oa4/render/overlay.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/ui/disabled.hpp"
#include "oa4/ui/map_layout.hpp"
#include "oa4/ui/map_scroll.hpp"
#include "oa4/ui/message.hpp"
#include "oa4/ui/title_flow.hpp"
#include "oa4/world/exe_tables.hpp"
#include "oa4/world/game_tables.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using namespace oa4::ui::test;

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-app-test") / name;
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

// Window 84 (bank, 2 terms and the digit / OK buttons of A4.FMT): the boxes decide the hit ids 1000...
std::vector<formats::FmtRecord> bank_window_records() {
    return {rec('C', {85, 33, 60, 20}, "1"),  rec('C', {145, 33, 60, 20}, "2"),      rec('C', {205, 33, 60, 20}, "3"),
            rec('C', {216, 100, 19, 17}, ""), rec('C', {236, 100, 19, 17}, ""),      rec('C', {227, 79, 17, 20}, ""),
            rec('C', {227, 118, 17, 20}, ""), rec('C', {161, 149, 105, 20}, " <OK>")};
}

struct Fixture {
    explicit Fixture(const char* dir = "flow")
        : l16(make_font(16, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")),
          s16(make_font(16, "")),
          f8(make_font(8, "")),
          fmt(make_fmt(
              100,
              {win(0, 272, 230, list_window_records()),
               win(1, 272, 230, list_window_records()),
               win(2, 272, 225, list_window_records()),
               win(5, 144, 96,
                   {rec('D', {8, 9, 128, 13}, "INFO"), rec('B', {8, 28, 128, 18}, "GESAMTPLAN"),
                    rec('B', {8, 47, 128, 18}, "LINIEN"), rec('B', {8, 66, 128, 18}, "FAHRPLAENE")}),
               win(6, 560, 316, {}),
               win(7, 560, 316, {}),
               win(8, 560, 352, {}),
               win(9, 560, 36, {}),
               win(10, 240, 64,
                   {rec('D', {8, 9, 223, 13}, ""), rec('B', {8, 28, 27, 17}, ""), rec('B', {204, 28, 27, 17}, "")}),
               win(11, 200, 120,
                   {rec('D', {8, 9, 184, 13}, ""), rec('B', {8, 49, 59, 18}, "AUS"), rec('B', {67, 49, 60, 18}, "EIN"),
                    rec('C', {135, 70, 19, 17}, ""), rec('C', {155, 70, 19, 17}, ""), rec('C', {146, 49, 17, 20}, ""),
                    rec('C', {146, 88, 17, 20}, "")}),
               win(13, 192, 64, {rec('D', {8, 9, 175, 13}, ""), rec('B', {8, 26, 175, 18}, " <OK>")}),
               win(15, 448, 40, {rec('D', {24, 10, 400, 20}, " PAUSE")}),
               win(24, 368, 112, {rec('D', {8, 9, 256, 13}, "")}),
               win(29, 153, 80,
                   {rec('D', {8, 10, 51, 20}, "NAME"), rec('C', {60, 10, 84, 20}, ""), rec('B', {8, 34, 67, 20}, "OK"),
                    rec('B', {75, 34, 68, 20}, "NO")}),
               win(73, 280, 200, {}),
               win(74, 280, 232, {}),
               win(75, 280, 140, {}),
               win(76, 280, 100, {}),
               win(77, 280, 192, {}),
               win(83, 288, 176, {}),
               win(84, 272, 176, bank_window_records())})),
          dial(82, std::vector<formats::MessageRecord>(120, {0, 0, "TEXT"})),
          pname(36, std::vector<formats::MessageRecord>(40, {2, 1, "SPRECHER:"})),
          root(temp_dir(dir)) {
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

// #407: the confirmed quit first plays the original's tile wipe; the program ends (quit_requested) when it is done.
void play_exit_wipe(app::GameApp& a) {
    for (int i = 0; i < 400 && !a.quit_requested(); ++i) {
        a.frame(16'667);
    }
}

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

// System menu row n (0 = Neues Spiel) at x menu x + 20, y 13 + 20 n. The remake items sit in rows 4.. after Optionen:
// on the map screen Patches, Gameplay tweaks, Mods (Spielinfo = row 7; the lists, the log and the history are buttons
// of Spielinfo since #314), on the title also Karteneditor (row 7) and,
// outside Classic, Klassisch starten (row 8).
// The menu opens under the System button: x 248 on the title and the Classic map screen, centred on wider ones.
render::Point menu_item(int n, int menu_x = 248) {
    return {menu_x + 20, 13 + 20 * n + 5};
}
constexpr int kMenuX800 = (800 - 144) / 2;  // the System button of an 800 wide map screen
constexpr int kMapInfoRow = 7;
constexpr int kMapSpeedRow = 8;
constexpr int kMapQuitRow = 10;        // the lists and the log are in INFORMATION since #314
constexpr int kClassicMapQuitRow = 7;  // a Classic game has the original's rows only (#87)
// The remake's title menu: Neues Spiel, Spiel laden, Optionen, Patches, Spielregeln, Mods, Karteneditor, Spieltakt,
// Klassisch, Beenden (Spiel sichern, Spielinfo and Pause Prog. are hidden without a game).
constexpr int kTitleSpeedRow = 7;
constexpr int kTitleClassicRow = 8;  // KLASSISCH (remake mode only), directly above Beenden
constexpr int kTitleQuitRow = 9;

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

TEST_CASE("turbo (#204): click steps, labels and the scaled pace", "[app][pacing][turbo]") {
    // Clicks 2..6 on the running hourglass: x1.5, x2, x3, x4, x5; more clicks stay at x5.
    constexpr std::array<int, 7> kTenths{10, 15, 20, 30, 40, 50, 50};
    constexpr std::array<const char*, 7> kLabels{"X1", "X1.5", "X2", "X3", "X4", "X5", "X5"};
    int step = 0;
    for (std::size_t click = 0; click < kTenths.size(); ++click) {
        INFO("click " << click + 1);
        CHECK(app::turbo_tenths(step) == kTenths[click]);
        CHECK(app::turbo_label(step) == kLabels[click]);
        step = app::next_turbo_step(step);
    }
    CHECK(step == app::kTurboMaxStep);

    // x1.5 keeps its fraction: 22 frames of 1 ms at speed 80 are 22,000 x 1.5 / 220 = 150 ticks, not 22 x 6.
    app::TickPacer p;
    std::uint32_t ticks = 0;
    for (int i = 0; i < 22; ++i) {
        ticks += p.advance(1000, 80, 2000, 15);
    }
    CHECK(ticks == 150);
    // x5 = a fifth of the period; x1 is the old pace.
    CHECK(p.advance(220, 80, 2000, 50) == 5);
    CHECK(p.advance(220, 80, 2000) == 1);
}

TEST_CASE("turbo (#204): the frame's work cap stops the ticks at the deadline", "[app][pacing][turbo]") {
    std::int64_t clock = 0;
    int ran = 0;
    const auto now = [&] { return clock; };
    const auto tick = [&] {
        ++ran;
        clock += 100;  // every tick takes 100 ns
        return true;
    };
    CHECK(app::run_ticks_capped(50, 1'000, now, tick) == 10);  // 10 ticks reach the deadline
    CHECK(ran == 10);
    clock = 0;
    CHECK(app::run_ticks_capped(5, 1'000, now, tick) == 5);  // all fit
    clock = 0;
    CHECK(app::run_ticks_capped(5, 0, now, tick) == 1);  // a slow PC still gets one tick per frame
    ran = 0;
    CHECK(app::run_ticks_capped(5, 1'000'000, now, [&] { return ++ran < 3; }) == 3);  // a message stops at once
}

TEST_CASE("menu texts in the game's encoding", "[app][texts]") {
    CHECK(app::to_game_text("Börse") == "BgRSE");
    CHECK(app::to_game_text("Züge & Fähre, Straße") == "ZhGE & FfHRE, STRASSE");
    CHECK(app::text(app::Text::stocks, app::Language::de) == "BgRSE");
    CHECK(app::text(app::Text::stocks, app::Language::en) == "STOCKS");
    CHECK(app::text(app::Text::bug_fixes, app::Language::de) == "PATCHES");  // owner decision 2026-12-05
    CHECK(app::text(app::Text::bug_fixes, app::Language::en) == "PATCHES");
    CHECK(app::format_dm(1'234'567, app::Language::de) == "1.234.567 DM");
    CHECK(app::format_dm(-1000, app::Language::en) == "-1,000 DM");
    CHECK(app::format_dm(0, app::Language::de) == "0 DM");
    CHECK(app::parse_language("en") == app::Language::en);
    CHECK_FALSE(app::parse_language("fr").has_value());
}

TEST_CASE("monitor best fit: whole-number zoom keeps the UI at about the original's size", "[app][display]") {
    CHECK(app::best_fit_zoom(1920, 1080) == 2);  // canvas 960x540
    CHECK(app::best_fit_zoom(2560, 1440) == 3);  // canvas 853x480
    CHECK(app::best_fit_zoom(3840, 2160) == 4);  // canvas 960x540
    CHECK(app::best_fit_zoom(3440, 1440) == 3);  // ultrawide
    CHECK(app::best_fit_zoom(1280, 1024) == 2);  // 4:3-ish: canvas 640x512
    CHECK(app::best_fit_zoom(640, 480) == 1);
    CHECK(app::best_fit_zoom(1366, 768) == 1);
    CHECK(app::best_fit_zoom(1600, 900) == 1);  // 2 would give 450 lines
    CHECK(app::best_fit_zoom(1280, 800) == 1);  // 2 would give 400 lines
    CHECK(app::best_fit_zoom(0, 0) == 1);
    CHECK(app::best_fit_zoom(-5, 1080) == 1);
    for (int h = 480; h <= 4320; h += 7) {  // the canvas never drops below the UI minimum
        const int k = app::best_fit_zoom(h * 16 / 9, h);
        CHECK(k >= 1);
        CHECK((k == 1 || h / k >= 480));
    }
}

TEST_CASE("canvas scaling: the title screen uses the map screen's factor, so the System menu keeps its size",
          "[app][display]") {
    using render::AspectMode;
    const auto factor = [](render::Size window, bool title, bool classic, int zoom) {
        return render::compute_presentation(window, app::canvas_scaling(window, title, classic, zoom)).scale;
    };
    // 4K at zoom 3 (owner report 2026-12-05): the title was drawn 4x while the map screen was 3x.
    CHECK(factor({3840, 2160}, false, false, 3) == 3);
    CHECK(factor({3840, 2160}, true, false, 3) == 3);
    CHECK(app::canvas_scaling({3840, 2160}, true, false, 3).mode == AspectMode::fixed);
    CHECK(app::canvas_scaling({3840, 2160}, false, false, 3).mode == AspectMode::native);
    // Automatic zoom: the same factor on both screens as well.
    for (const render::Size w : {render::Size{1920, 1080}, render::Size{2560, 1440}, render::Size{3840, 2160},
                                 render::Size{1366, 768}, render::Size{3440, 1440}}) {
        INFO(w.w << "x" << w.h);
        CHECK(factor(w, true, false, 0) == factor(w, false, false, 0));
    }
    // A zoom too large for 640x480 on the title is capped by what fits; the Classic extra fits as before.
    CHECK(factor({1920, 1080}, true, false, 8) == 2);
    CHECK(factor({3840, 2160}, true, true, 3) == 4);
    CHECK(factor({3840, 2160}, false, true, 3) == 4);
}

TEST_CASE("settings round trip, DIP.DAT defaults, user folders", "[app][settings]") {
    const fs::path dir = temp_dir("settings");
    bool found = true;
    CHECK(app::load_settings(dir / "missing.json", found) == app::Settings{});
    CHECK_FALSE(found);
    app::Settings s;
    s.language = app::Language::en;
    s.hour12 = true;
    s.quick_menu = true;  // SYMBOLLEISTE EIN is kept between runs
    s.speed = 62;
    s.zoom = 3;
    s.music_volume = 40;
    s.effects_volume = 0;
    s.news_videos = false;
    s.mux_videos = false;                             // saved as "mux_videos"
    s.mouse_confine = true;                           // host setting "mouse_confine" (#178)
    s.mute = true;                                    // host setting "mute" (#448): no sound device
    s.record_replays = false;                         // #288
    s.music_source = app::audio::MusicSource::adlib;  // #289
    s.editor_ui_scale = 150;
    s.editor_expert = true;  // the map editor's expert mode is remembered (#71)
    s.extras.smooth_scrolling = true;
    CHECK(s.rules.vanilla());  // a fresh install: every fix and tweak off
    s.rules.fix.no_self_block = true;
    s.rules.tweak.start_capital = true;
    s.rules.tweak.start_capital_amount = 1234;
    REQUIRE(app::save_settings(dir / "openA4.json", s, nullptr));
    CHECK(app::load_settings(dir / "openA4.json", found) == s);
    CHECK(found);
    CHECK_FALSE(app::Settings{}.mouse_confine);  // off by default
    CHECK_FALSE(app::Settings{}.mute);           // #448: off by default
    CHECK(app::Settings{}.record_replays);       // #288: on by default
    CHECK(app::Settings{}.music_source == app::audio::MusicSource::automatic);
    {
        std::ofstream bad(dir / "music.json");
        bad << R"({"music_source": "tape", "record_replays": "no"})";  // an unknown source: automatic; a non-bool:
                                                                       // default
    }
    CHECK(app::load_settings(dir / "music.json", found).music_source == app::audio::MusicSource::automatic);
    CHECK(app::load_settings(dir / "music.json", found).record_replays);
    {
        // The retired cash floor (#137) becomes no rule and is not written again.
        std::ofstream old(dir / "floor.json");
        old << R"({"rules": {"tweak.cash_floor": true, "tweak.cash_floor.amount": 5, "tweak.no_tax": true}})";
    }
    const app::Settings floor = app::load_settings(dir / "floor.json", found);
    CHECK(floor.rules.tweak.no_tax);
    CHECK_FALSE(floor.rules.tweak.start_capital);
    REQUIRE(app::save_settings(dir / "floor.json", floor, nullptr));
    {
        std::ifstream in(dir / "floor.json");
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        CHECK(text.find("cash_floor") == std::string::npos);
    }
    {
        std::ofstream bad(dir / "bad.json");
        bad << "{ nope";
    }
    CHECK(app::load_settings(dir / "bad.json", found) == app::Settings{});
    {
        // The editor's UI scale: a damaged value is clamped (0 = automatic, else 75..250).
        std::ofstream odd(dir / "odd.json");
        odd << R"({"editor": {"ui_scale": 9000}})";
    }
    CHECK(app::load_settings(dir / "odd.json", found).editor_ui_scale == 250);
    {
        std::ofstream odd(dir / "odd2.json");
        odd << R"({"editor": {"ui_scale": 20}})";
    }
    CHECK(app::load_settings(dir / "odd2.json", found).editor_ui_scale == 75);
    CHECK(app::load_settings(dir / "missing.json", found).editor_ui_scale == 0);
    CHECK_FALSE(app::load_settings(dir / "missing.json", found).editor_expert);  // players start in simple mode

    std::vector<std::uint8_t> dip(32, 0);
    dip[0x04] = 1;
    dip[0x08] = 1;  // SYMBOLLEISTE EIN
    dip[0x0C] = 12;
    {
        std::ofstream out(dir / "DIP.DAT", std::ios::binary);
        out.write(reinterpret_cast<const char*>(dip.data()), static_cast<std::streamsize>(dip.size()));
    }
    const auto d = app::read_dip_dat(dir / "DIP.DAT");
    REQUIRE(d.has_value());
    CHECK(d->messages);
    CHECK(d->hour12);
    CHECK(d->quick_menu);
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

    // #236: the list minute is AV word 0x0E / 5, shown as 0 above 59 (saves.md 2.5).
    const auto patch_minute_word = [&](std::uint16_t word) {
        std::fstream f(root / "SAV01" / "AV.DAT", std::ios::binary | std::ios::in | std::ios::out);
        f.seekp(0x0E);
        const char b[2] = {static_cast<char>(word & 0xFF), static_cast<char>(word >> 8)};
        f.write(b, 2);
    };
    patch_minute_word(50);
    CHECK(app::read_slot_info(root / "SAV01").minute == 10);
    patch_minute_word(5 * 59);
    CHECK(app::read_slot_info(root / "SAV01").minute == 59);
    patch_minute_word(5 * 60);
    CHECK(app::read_slot_info(root / "SAV01").minute == 0);
    patch_minute_word(0);

    auto loaded = app::GameSession::load(root / "SAV01", nullptr);
    CHECK(loaded->name() == "TESTSTADT");
    CHECK(loaded->state().day == 1);
    CHECK(loaded->state().hour == 6);  // load rules: next full hour (saves.md 4.4)
    CHECK(loaded->state().cash == s->state().cash);
    CHECK_THROWS_AS(app::GameSession::load(root / "nothing", nullptr), app::SessionError);
    CHECK_THROWS_AS(app::GameSession::new_game(map, 11, nullptr), app::SessionError);
}

TEST_CASE("session: the building tools' variants and the office group are game state (AV 0x0106, 0x00C8)",
          "[app][session]") {
    const fs::path root = temp_dir("tool-choices");
    const fs::path map = write_map(root);
    auto s = app::GameSession::new_game(map, 1, nullptr);
    REQUIRE(s != nullptr);
    CHECK(s->tool_choices() == app::GameSession::ToolChoices{});  // the test map's AV holds zeros
    // A fresh COMO: HOTEL (tool 12) on MOTEL 1 (6), tool 13 on 2, tool 17 on 2, BUEROHAUS (18) on row 4 (3).
    const app::GameSession::ToolChoices como{.variants = {0, 0, 6, 2, 0, 0, 0, 2, 3, 0}, .tower_group = 1};
    s->set_tool_choices(como);
    REQUIRE(s->save(root / "SAV01").ok());
    auto loaded = app::GameSession::load(root / "SAV01", nullptr);
    CHECK(loaded->tool_choices() == como);
    // A variant beyond the tool's pictures reads as 0 (logged).
    app::GameSession::ToolChoices bad = como;
    bad.variants[0] = 2;  // FABRIK has two pictures: 0, 1
    bad.tower_group = 5;
    loaded->set_tool_choices(bad);
    CHECK(loaded->tool_choices().variants[0] == 0);
    CHECK(loaded->tool_choices().tower_group == 0);
    CHECK(loaded->tool_choices().variants[2] == 6);
}

// Zero-filled DGROUP windows over the model's ranges, with a news byte and the first building price set.
world::GameTables synthetic_model_tables() {
    world::GameTables t;
    for (const auto& r : sim::transport::kDsRanges) {
        t.transport.windows.push_back({r.begin, std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    for (const auto& r : sim::city::kCityDsRanges) {
        world::DgroupWindow w{r.begin, std::vector<std::uint8_t>(r.end - r.begin, 0)};
        if (r.begin <= sim::city::kDsNewsBegin && sim::city::kDsNewsBegin < r.end) {
            w.bytes[sim::city::kDsNewsBegin + 3 - r.begin] = 0x5A;
        }
        if (r.begin <= sim::city::kDsBuildingPrices && sim::city::kDsBuildingPrices < r.end) {
            w.bytes[sim::city::kDsBuildingPrices - r.begin] = 0xD2;  // 0x04D2 = 1234
            w.bytes[sim::city::kDsBuildingPrices + 1 - r.begin] = 0x04;
        }
        t.city_windows.push_back(std::move(w));
    }
    return t;
}

TEST_CASE("session: the city model starts from the tables in a new and a loaded game", "[app][session]") {
    const fs::path root = temp_dir("session-city");
    const fs::path map = write_map(root);
    const world::GameTables tables = synthetic_model_tables();
    auto s = app::GameSession::new_game(map, 1, &tables);
    REQUIRE(s != nullptr);
    REQUIRE(s->city() != nullptr);
    CHECK(s->city()->state.news.mem.at(3) == 0x5A);
    CHECK(s->city()->state.building_prices[0] == 1234);
    REQUIRE(s->save(root / "SAV01").ok());
    auto loaded = app::GameSession::load(root / "SAV01", &tables);
    REQUIRE(loaded->city() != nullptr);
    CHECK(loaded->city()->state.news.mem.at(3) == 0x5A);
    CHECK(loaded->city()->state.building_prices[0] == 1234);
}

// Shares outstanding of company i in market_tables() (DS:0x1AC2, city-and-market.md 4.1); small enough that the
// volume step's 16-bit percentage (outstanding x 10 < 65,536) does not wrap.
std::uint16_t outstanding_of(unsigned company) {
    return static_cast<std::uint16_t>(2'000 + (100 * company));
}

// synthetic_model_tables() with shares outstanding for every company.
world::GameTables market_tables() {
    world::GameTables t = synthetic_model_tables();
    for (world::DgroupWindow& w : t.city_windows) {
        for (unsigned i = 0; i < sim::kCompanyCount; ++i) {
            const std::uint32_t ds = sim::city::kDsOutstanding + (2 * i);
            if (w.ds <= ds && ds + 1 < w.ds + w.bytes.size()) {
                w.bytes[ds - w.ds] = static_cast<std::uint8_t>(outstanding_of(i) & 0xFFU);
                w.bytes[ds + 1 - w.ds] = static_cast<std::uint8_t>(outstanding_of(i) >> 8U);
            }
        }
    }
    return t;
}

// Owner report 2026-12-05: the Börse of a new game offered no shares of any company. The session ran the transport
// world alone, so the city/market model (new-game set-up, weekly volumes, daily prices, news) never ran in the game.
TEST_CASE("session: a new game runs the market set-up, so shares of every company are on offer",
          "[app][session][stock]") {
    const fs::path root = temp_dir("session-market");
    const fs::path map = write_map(root);
    const world::GameTables tables = market_tables();
    auto s = app::GameSession::new_game(map, 1, &tables);
    REQUIRE(s->city() != nullptr);
    CHECK(s->state().shares_held[0] == 6'000);  // scenario 1 (economy.md 12 step 7)
    const auto& volume = s->city()->state.market.volume;
    // Step 8: min(outstanding x rr(4, 10) / 100, free) divided by 5 for scenario 1; nobody holds other shares yet.
    for (unsigned i = 1; i < sim::kCompanyCount; ++i) {
        INFO("company " << i);
        CHECK(volume[i] >= outstanding_of(i) * 4U / 100U / 5U);
        CHECK(volume[i] <= outstanding_of(i) * 10U / 100U / 5U);
    }
    // The set-up's draws (subsidiary list, first prices, volume step) came from the game's own generator.
    CHECK(s->simulation().rng().state() != sim::Rng{}.state());

    // Monday 0:00 (the map starts on a Tuesday) draws the week's volumes again, now without the divisor.
    while (s->state().weekday != 0 || s->state().hour < 1) {
        REQUIRE(s->tick() == sim::Outcome::running);
    }
    for (unsigned i = 1; i < sim::kCompanyCount; ++i) {
        INFO("company " << i);
        CHECK(volume[i] >= outstanding_of(i) * 4U / 100U);
        CHECK(volume[i] <= outstanding_of(i) * 10U / 100U);
    }
}

TEST_CASE("session: the market state survives save and load; the weekly volumes are not saved",
          "[app][session][stock]") {
    const fs::path root = temp_dir("session-market-save");
    const fs::path map = write_map(root);
    const world::GameTables tables = market_tables();
    auto s = app::GameSession::new_game(map, 1, &tables);
    REQUIRE(s->city() != nullptr);
    for (int i = 0; i < 312 * 30; ++i) {  // past 4:00: the day's prices have moved
        REQUIRE(s->tick() == sim::Outcome::running);
    }
    auto& market = const_cast<sim::city::City*>(s->city())->state.market;  // NOLINT(*-const-cast): test set-up
    market.majority_a = 0x0006;                                            // companies 1 and 2 (news 8 shown)
    market.majority_b = 0x0001;                                            // company 16
    s->state().share_history[3][10] = 777;
    s->state().milestone2_level = 2;
    REQUIRE(s->save(root / "SAV01").ok());

    auto loaded = app::GameSession::load(root / "SAV01", &tables);
    REQUIRE(loaded->city() != nullptr);
    const sim::city::Market& m = loaded->city()->state.market;
    CHECK(m.trend == market.trend);
    CHECK(m.ref_index == market.ref_index);
    CHECK(m.outside_holder == market.outside_holder);
    CHECK(m.majority_a == 0x0006);
    CHECK(m.majority_b == 0x0001);
    CHECK(loaded->state().share_price == s->state().share_price);
    CHECK(loaded->state().share_history[3][10] == 777);
    CHECK(loaded->state().milestone2_level == 2);
    for (const std::uint16_t v : m.volume) {
        CHECK(v == 0);  // DS:0x1B0A is not in AV.DAT: a fresh start has nothing on offer until Monday
    }
}

// ADR 0014 amendment (2026-12-06): a played game draws with the nominal clock, whose tick count is saved in
// OPENA4.JSON, so a loaded game continues the same random sequence and two identical runs stay identical through save
// and load.
TEST_CASE("session: the nominal clock is the game's random term and continues through save and load",
          "[app][session][rng]") {
    const fs::path root = temp_dir("session-nominal");
    const fs::path map = write_map(root);
    const world::GameTables tables = market_tables();
    struct Run {
        std::array<std::uint16_t, sim::kCompanyCount> prices{};
        std::uint32_t rand_state = 0;
        std::uint64_t session_ticks = 0;
    };
    const auto run = [&](const std::string& slot) {
        auto s = app::GameSession::new_game(map, 1, &tables);
        REQUIRE(s->simulation().rng().source() == sim::TermSource::nominal_clock);
        for (int i = 0; i < 312 * 30; ++i) {
            REQUIRE(s->tick() == sim::Outcome::running);
        }
        const std::uint64_t saved_ticks = s->simulation().rng().session_ticks();
        CHECK(saved_ticks == 312U * 30U);
        REQUIRE(s->save(root / slot).ok());
        auto l = app::GameSession::load(root / slot, &tables);
        CHECK(l->simulation().rng().source() == sim::TermSource::nominal_clock);
        CHECK(l->simulation().rng().session_ticks() == saved_ticks);
        CHECK(l->simulation().rng().state() == s->simulation().rng().state());
        for (int i = 0; i < 7488 * 4; ++i) {  // four days with their 04:00 price draws
            REQUIRE(l->tick() == sim::Outcome::running);
        }
        Run r;
        r.prices = l->state().share_price;
        r.rand_state = l->simulation().rng().state();
        r.session_ticks = l->simulation().rng().session_ticks();
        return r;
    };
    const Run a = run("SAV01");
    const Run b = run("SAV02");
    CHECK(a.prices == b.prices);
    CHECK(a.rand_state == b.rand_state);
    CHECK(a.session_ticks == (312U * 30U) + (7488U * 4U));
    CHECK(b.session_ticks == a.session_ticks);

    // A save without the count (a vanilla save, an older release) starts the nominal clock at 0.
    fs::remove(root / "SAV02" / std::string{save::kSidecarFileName});
    auto vanilla = app::GameSession::load(root / "SAV02", &tables);
    CHECK(vanilla->simulation().rng().source() == sim::TermSource::nominal_clock);
    CHECK(vanilla->simulation().rng().session_ticks() == 0);
}

std::string env_value(const char* name) {
    std::string value;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, name) == 0 && raw != nullptr) {
        value = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv(name)) {  // NOLINT(concurrency-mt-unsafe)
        value = v;
    }
#endif
    return value;
}

std::vector<std::uint8_t> read_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The remake_extras ids of a save's sidecar (empty when it lists none).
std::vector<std::string> remake_extras(const fs::path& folder) {
    const std::vector<std::uint8_t> bytes = read_bytes(folder / std::string{save::kSidecarFileName});
    const save::Sidecar sc = save::Sidecar::from_json_text(std::string(bytes.begin(), bytes.end()));
    std::vector<std::string> out;
    if (const save::Json* e = sc.unknown.find("remake_extras"); e != nullptr && e->is_array()) {
        for (const save::Json& j : e->items()) {
            out.push_back(j.as_string());
        }
    }
    return out;
}

// The session hands its city out read-only; the test sets the flags the commands set.
sim::city::CityState& city_state(app::GameSession& s) {
    return const_cast<sim::city::City*>(s.city())->state;  // NOLINT(cppcoreguidelines-pro-type-const-cast)
}

// Issue #33: a game in which a Super Project bought out buildings (super-projects.md 12) is saved as remake-only with
// "sp_build_over"; the list survives a load and gains "build_over" when that extra is used later.
TEST_CASE("session: the super-project build over marks the save remake-only", "[app][session][sp_build_over]") {
    const fs::path root = temp_dir("session-sp-build-over");
    const fs::path map = write_map(root);
    const world::GameTables tables = synthetic_model_tables();
    auto s = app::GameSession::new_game(map, 1, &tables);
    REQUIRE(s->city() != nullptr);
    REQUIRE(s->save(root / "SAV01").ok());
    CHECK(remake_extras(root / "SAV01").empty());
    CHECK_FALSE(app::read_slot_info(root / "SAV01").remake_only);
    // As super_project_start with build_over leaves it after buying a building on the line.
    city_state(*s).sp_build_over_used = true;
    REQUIRE(s->save(root / "SAV02").ok());
    CHECK(remake_extras(root / "SAV02") == std::vector<std::string>{"sp_build_over"});
    CHECK(app::read_slot_info(root / "SAV02").remake_only);
    auto loaded = app::GameSession::load(root / "SAV02", &tables);
    city_state(*loaded).build_over_used = true;
    REQUIRE(loaded->save(root / "SAV03").ok());
    CHECK(remake_extras(root / "SAV03") == std::vector<std::string>{"sp_build_over", "build_over"});
    CHECK(app::read_slot_info(root / "SAV03").remake_only);
}

// Issue #191: a game in which the demolish tool took away a town house or field (tweak.demolish_town) is saved as
// remake-only with "demolish_town".
TEST_CASE("session: demolishing the town marks the save remake-only", "[app][session][demolish]") {
    const fs::path root = temp_dir("session-demolish-town");
    const fs::path map = write_map(root);
    const world::GameTables tables = synthetic_model_tables();
    auto s = app::GameSession::new_game(map, 1, &tables);
    REQUIRE(s->city() != nullptr);
    city_state(*s).demolish_town_used = true;
    REQUIRE(s->save(root / "SAV01").ok());
    CHECK(remake_extras(root / "SAV01") == std::vector<std::string>{"demolish_town"});
    CHECK(app::read_slot_info(root / "SAV01").remake_only);
}

TEST_CASE("session: reservations are saved in the sidecar and mark the save remake-only", "[app][session][reserve]") {
    const fs::path root = temp_dir("session-reserve");
    const fs::path map = write_map(root);
    const world::GameTables tables = synthetic_model_tables();
    auto s = app::GameSession::new_game(map, 1, &tables);
    REQUIRE(s->city() != nullptr);
    REQUIRE(s->save(root / "SAV01").ok());
    CHECK(remake_extras(root / "SAV01").empty());
    CHECK_FALSE(app::read_slot_info(root / "SAV01").remake_only);
    sim::city::CityState& state = city_state(*s);
    state.reservations = {{.tool = 12,
                           .variant = 3,
                           .group = 0,
                           .storeys = 0,
                           .x = 40,
                           .ys = 34,
                           .view_level = 15,
                           .level = 3,
                           .cells = {{40, 40}}},
                          {.tool = 16,
                           .variant = 2,
                           .group = 0,
                           .storeys = 0,
                           .x = 60,
                           .ys = 20,
                           .view_level = 9,
                           .level = 4,
                           .cells = {{60, 28}, {61, 28}, {60, 29}, {61, 29}}}};
    state.reservations_used = true;
    REQUIRE(s->save(root / "SAV02").ok());
    CHECK(remake_extras(root / "SAV02") == std::vector<std::string>{"reservations"});
    CHECK(app::read_slot_info(root / "SAV02").remake_only);
    auto loaded = app::GameSession::load(root / "SAV02", &tables);
    REQUIRE(loaded->city() != nullptr);
    CHECK(loaded->city()->state.reservations == state.reservations);
    CHECK(loaded->city()->state.reservations_used);
    // The sites go away and the game is saved again: the key keeps the (now empty) list and the marking stays.
    city_state(*loaded).reservations.clear();
    REQUIRE(loaded->save(root / "SAV03").ok());
    CHECK(remake_extras(root / "SAV03") == std::vector<std::string>{"reservations"});
    auto again = app::GameSession::load(root / "SAV03", &tables);
    CHECK(again->city()->state.reservations.empty());
}

// Issue #383: a bus 21..30 picked in the Spielinfo timetable (slot 52..61) is kept in the save's sidecar; the AV word
// keeps the last original vehicle, so a game without the pick still reads it.
TEST_CASE("session: a timetable vehicle bus 21..30 survives save and load", "[app][session][more_buses]") {
    const fs::path root = temp_dir("session-diagram-extra-bus");
    const fs::path map = write_map(root);
    const world::GameTables tables = synthetic_model_tables();
    sim::RuleOptions rules;
    rules.tweak.more_buses = true;
    auto s = app::GameSession::new_game(map, 1, &tables, rules);
    REQUIRE(s->network() != nullptr);
    s->set_diagram_vehicle(31);
    CHECK(s->diagram_vehicle() == 31);
    s->set_diagram_vehicle(57);
    CHECK(s->diagram_vehicle() == 57);
    REQUIRE(s->save(root / "SAV01").ok());
    auto loaded = app::GameSession::load(root / "SAV01", &tables);
    REQUIRE(loaded->network() != nullptr);
    CHECK(loaded->diagram_vehicle() == 57);
    // An original vehicle replaces the pick, also in the next save.
    loaded->set_diagram_vehicle(33);
    CHECK(loaded->diagram_vehicle() == 33);
    REQUIRE(loaded->save(root / "SAV02").ok());
    CHECK(app::GameSession::load(root / "SAV02", &tables)->diagram_vehicle() == 33);
    // The AV word of the first save still names the last original vehicle (the original reads a valid slot).
    CHECK(s->diagram_vehicle() == 57);
    s->set_diagram_vehicle(-1);  // refused (logged), the pick stays
    CHECK(s->diagram_vehicle() == 57);
}

// Issue #199: S-Bahn track on a station track other than platform 5 marks the save remake-only; the mark survives a
// load.
TEST_CASE("session: S-Bahn on any platform marks the save remake-only", "[app][session][monorail]") {
    const fs::path root = temp_dir("session-monorail-any-platform");
    const fs::path map = write_map(root);
    const world::GameTables tables = synthetic_model_tables();
    auto s = app::GameSession::new_game(map, 1, &tables);
    REQUIRE(s->network() != nullptr);
    // As track_drag leaves it after converting a station track 0..3 (tweak.monorail_any_platform).
    const_cast<sim::transport::Network*>(s->network())->monorail_station_track_used =  // NOLINT
        true;
    REQUIRE(s->save(root / "SAV01").ok());
    CHECK(remake_extras(root / "SAV01") == std::vector<std::string>{"monorail_station_track"});
    CHECK(app::read_slot_info(root / "SAV01").remake_only);
    auto loaded = app::GameSession::load(root / "SAV01", &tables);
    REQUIRE(loaded->save(root / "SAV02").ok());
    CHECK(remake_extras(root / "SAV02") == std::vector<std::string>{"monorail_station_track"});
}

// The session's new game against the sim run (`openA4-cli sim run`), which is in step with the original's true new game
// (city-and-market.md 11): A4_TEST_EXE = the unpatched _.EXE (its folder holds PLT1..3.COL, BASE.DAT, DIP.DAT),
// A4_TEST_MAPS = map folders MAPnn separated by ';'. Berlin's start cash is the original's (economy.md 12). The game
// draws with the nominal clock (ADR 0014 amendment): the random set-up values are those of `sim run --rng-clock
// nominal` (outside holder 293 on Berlin; the game clock gives 281).
TEST_CASE("session: a new game on the original maps starts like the sim run (A4_TEST_EXE, A4_TEST_MAPS)",
          "[app][session][stock][real]") {
    const std::string exe = env_value("A4_TEST_EXE");
    const std::string maps = env_value("A4_TEST_MAPS");
    if (exe.empty() || maps.empty()) {
        SKIP("A4_TEST_EXE or A4_TEST_MAPS not set");
    }
    const world::GameTables tables = world::read_exe_tables(formats::FileSource(exe));
    const fs::path game = fs::path(exe).parent_path();
    sim::city::BasePriceSource bases;
    const std::array<std::vector<std::uint8_t>, 3> plt{read_bytes(game / "PLT1.COL"), read_bytes(game / "PLT2.COL"),
                                                       read_bytes(game / "PLT3.COL")};
    REQUIRE(sim::city::set_base_inputs(bases, {plt[0], plt[1], plt[2]}, read_bytes(game / "BASE.DAT")) == 3);
    const std::vector<std::uint8_t> dip = read_bytes(game / "DIP.DAT");
    bases.day_night = dip.size() < 0x10 || (dip[0x0E] | dip[0x0F]) != 0;  // like the sim run
    std::istringstream list(maps);
    std::string folder;
    while (std::getline(list, folder, ';')) {
        if (folder.empty()) {
            continue;
        }
        INFO(folder);
        const unsigned scenario = save::scenario_from_folder_name(folder);
        REQUIRE(scenario >= 1);
        auto s = app::GameSession::new_game(folder, scenario, &tables, {}, {}, nullptr, &bases);
        REQUIRE(s->city() != nullptr);
        const sim::city::Market& m = s->city()->state.market;
        unsigned offered = 0;
        for (unsigned i = 1; i < sim::kCompanyCount; ++i) {
            offered += m.volume[i] != 0 ? 1U : 0U;
        }
        CHECK(offered == sim::kCompanyCount - 1);
        if (s->name() == "BERLIN") {
            CHECK(s->state().cash == 12'499'848);
            CHECK(m.outside_holder == 293);
            CHECK(m.volume[0] == 69);
        }
    }
}

// Saves of the original (A4_TEST_SAVES = folders separated by ';', only SAVnn ones are used) with the real tables
// (A4_TEST_EXE): the session takes CI/CE/CJ as they are and writes them back unchanged (saves.md 10).
TEST_CASE("session: the original's saves keep their news memory through load and save (A4_TEST_EXE, A4_TEST_SAVES)",
          "[app][session][news][real]") {
    const std::string exe = env_value("A4_TEST_EXE");
    const std::string saves = env_value("A4_TEST_SAVES");
    if (exe.empty() || saves.empty()) {
        SKIP("A4_TEST_EXE or A4_TEST_SAVES not set");
    }
    const world::GameTables tables = world::read_exe_tables(formats::FileSource(exe));
    CHECK(world::dgroup_text(tables.text_windows, 0x52D3).value_or("").ends_with("?"));
    CHECK_FALSE(world::dgroup_text(tables.text_windows, 0x5884).value_or("").empty());
    std::istringstream list(saves);
    std::string folder;
    int used = 0;
    while (std::getline(list, folder, ';')) {
        if (folder.empty() || !fs::exists(fs::path(folder) / "CJ.DAT")) {
            continue;
        }
        INFO(folder);
        ++used;
        auto s = app::GameSession::load(folder, &tables);
        REQUIRE(s->city() != nullptr);
        auto& nw = const_cast<sim::city::City*>(s->city())->state.news;  // NOLINT(*-const-cast): accessors
        const auto ci = read_bytes(fs::path(folder) / "CI.DAT");
        const auto ce = read_bytes(fs::path(folder) / "CE.DAT");
        const auto cj = read_bytes(fs::path(folder) / "CJ.DAT");
        REQUIRE(cj.size() >= 149);
        for (unsigned n = 1; n <= sim::city::kNewsIds; ++n) {
            CHECK(nw.ci(n) == ci[n - 1]);
            CHECK(nw.ce(n) == ce[n - 1]);
            CHECK(nw.cj(n) == cj[n - 1]);
        }
        const fs::path out = temp_dir("real-news") / "SAV01";
        REQUIRE(s->save(out).ok());
        CHECK(read_bytes(out / "CI.DAT") == ci);
        CHECK(read_bytes(out / "CE.DAT") == ce);
        CHECK(read_bytes(out / "CJ.DAT") == cj);
    }
    CHECK(used > 0);
}

TEST_CASE("screen flow: title, new game, map, save, load, windows, quit", "[app][flow]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    CHECK(a.wants_classic_canvas());
    a.set_canvas({640, 480});
    CHECK(a.screen() == app::Screen::title);
    CHECK(a.menu_open());
    CHECK(a.palette() == app::PaletteChoice{"PLTI.COL", 3});
    CHECK(a.list_rows(ui::system_menu::new_game)[0] == "PLAN TESTSTADT");
    CHECK(a.list_rows(ui::system_menu::new_game)[1] == "PLAN --------");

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

    // One second at speed 40 = 87 ticks (pacing.hpp); the start speed is 80, so set 40 first.
    a.set_speed(40);
    a.frame(1'000'000);
    CHECK(a.session()->ticks() == 87);

    // Alt-S opens the System menu; the game stands still while it is open.
    alt_key(a, 's');
    REQUIRE(a.menu_open());
    a.frame(1'000'000);
    CHECK(a.session()->ticks() == 87);

    // Spiel sichern -> list window 1 at (240,80) -> slot 1.
    click(a, menu_item(2, kMenuX800));
    REQUIRE(a.list_open());
    click(a, {ui::system_menu_slot_position(0, kMenuX800).x + 70, 80 + 30});
    // Modern asks for a name first (#263); Esc leaves the slot alone, the direct call saves without asking.
    REQUIRE(a.window_name() == "text_input");
    click(a, {300, 200}, ui::Button::right);
    CHECK_FALSE(fs::exists(fx.root / "user" / "saves" / "SAV01"));
    CHECK_FALSE(a.modal_open());
    REQUIRE(a.save_slot(1));
    const fs::path slot1 = fx.root / "user" / "saves" / "SAV01";
    CHECK(fs::exists(slot1 / "AV.DAT"));
    CHECK(fs::exists(slot1 / "CJ.DAT"));
    CHECK(fs::exists(slot1 / "OPENA4.JSON"));
    CHECK(fs::exists(slot1 / "SLOT.JSON"));
    // Modern rows (#263): one text field, the map name, the date and the value; an empty slot prints dashes.
    CHECK(a.list_rows(ui::system_menu::load_game)[0].starts_with("TESTSTADT\v"));
    CHECK(a.list_rows(ui::system_menu::load_game).size() == 1);  // #334: no empty slots, no padding

    a.frame(3'000'000);
    const std::uint16_t hour_before = a.session()->state().hour;
    CHECK(a.session()->ticks() > 87);

    // Spiel laden -> list window 1 at (240,64) -> slot 1: back at the saved game (next full hour).
    alt_key(a, 's');
    click(a, menu_item(1, kMenuX800));
    REQUIRE(a.list_open());
    click(a, {ui::system_menu_slot_position(0, kMenuX800).x + 70, 64 + 30});
    REQUIRE(a.screen() == app::Screen::map);
    CHECK(a.session()->ticks() == 0);
    CHECK(a.session()->state().hour <= hour_before);
    a.frame(0);

    // #225 (verified in DOSBox): saving into an occupied slot overwrites it at once, without a question.
    alt_key(a, 's');
    click(a, menu_item(2, kMenuX800));
    REQUIRE(a.list_open());
    click(a, {ui::system_menu_slot_position(0, kMenuX800).x + 70, 80 + 30});
    REQUIRE(a.window_name() == "text_input");
    click(a, {300, 200}, ui::Button::right);
    CHECK_FALSE(a.modal_open());
    REQUIRE(a.save_slot(1));  // the same slot again: overwritten at once, without a question
    CHECK(app::read_slot_meta(fx.root / "user" / "saves" / "SAV01").has_value());

    // An empty slot shows a notice and keeps the list open.
    alt_key(a, 's');
    click(a, menu_item(1, kMenuX800));
    click(a, {ui::system_menu_slot_position(0, kMenuX800).x + 70, 64 + 30 + 20});  // below the last entry: nothing
    CHECK_FALSE(a.message_open());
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

    // Bericht (Alt-5) opens the report windows 73-77 (G5); Esc closes them.
    alt_key(a, '5');
    REQUIRE(a.game_windows() == std::vector<std::string_view>{"report"});
    click(a, {300, 200}, ui::Button::right);
    CHECK(a.game_windows().empty());
    CHECK_FALSE(a.modal_open());

    // Umsatz (Alt-4) is the non-modal sales bar (package G4): each click steps its stage, the fourth closes it.
    alt_key(a, '4');
    a.frame(0);
    CHECK_FALSE(a.message_open());
    CHECK_FALSE(a.modal_open());
    CHECK(a.game_windows() == std::vector<std::string_view>{"sales_bar"});
    for (int i = 0; i < 3; ++i) {
        a.press(app::code::sales);
    }
    CHECK(a.game_windows().empty());
    a.frame(0);
    CHECK_FALSE(a.modal_open());

    // Spieltakt from the menu changes the speed. The menu stays drawn behind its sub-window (ui.md 5.3: the
    // original runs the window inside the menu loop) and has the input again when the window closes.
    alt_key(a, 's');
    const std::uint8_t menu_pixel = a.framebuffer().at({kMenuX800 + 2, 2});
    click(a, menu_item(kMapSpeedRow, kMenuX800));
    REQUIRE(a.window_name() == "speed");
    CHECK(a.menu_open());
    CHECK(a.framebuffer().at({kMenuX800 + 2, 2}) == menu_pixel);
    const render::Point at = ui::system_menu_slot_position(kMapSpeedRow, kMenuX800);
    a.set_speed(40);                    // the start speed 80 has no room to step up
    click(a, {at.x + 215, at.y + 36});  // the right arrow: one cell faster
    CHECK(a.settings().speed == 42);
    click(a, {300, 300}, ui::Button::right);
    CHECK_FALSE(a.window_open());
    a.frame(0);
    CHECK(a.menu_open());
    CHECK(a.framebuffer().at({kMenuX800 + 2, 2}) == menu_pixel);

    // Beenden, straight from the menu that is still open.
    click(a, menu_item(kMapQuitRow, kMenuX800));
    REQUIRE(a.window_name() == "quit");  // the confirmation window (ui.md 17)
    CHECK_FALSE(a.quit_requested());
    const render::Point quit_at = ui::system_menu_slot_position(kMapQuitRow, kMenuX800);
    click(a, {quit_at.x + 100, quit_at.y + 26 + 9});  // <OK>
    CHECK_FALSE(a.quit_requested());                  // the wipe plays first
    play_exit_wipe(a);
    CHECK(a.quit_requested());
}

TEST_CASE("map screen: every bottom-bar, sub-menu and tool event reaches its registry window", "[app][windows]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    // Stubs: a message box "<title>: not implemented yet"; a right click (Esc) closes it.
    std::vector<std::uint16_t> codes{app::code::subsidiaries, app::code::growth, app::code::stocks};
    // The track tools (G2a: k 0, 5, 20, 21, 24), the station tools (G2b: k 3, 8) and the building, land, airport and
    // port tools (G2c: k 10..19, 22, 23) are real tool sessions (tests/app/tools/*_tools_test.cpp), the vehicle tools
    // and schedules (G3: k 1, 2, 4, 6, 7, 9) real windows (vehicle_tools_test.cpp, schedule_tools_test.cpp), the Super
    // Projects (SP.1: k 25, 26) their dialogs.
    const auto track_tool = [](std::uint16_t k) { return k <= 26; };
    for (std::uint16_t k = 0; k <= 26; ++k) {
        if (!track_tool(k)) {
            codes.push_back(static_cast<std::uint16_t>(app::code::tool_first + k));
        }
    }
    for (const std::uint16_t c : codes) {
        INFO("event " << c);
        a.press(c);
        a.frame(0);
        if (c == app::code::growth) {  // implemented (G7): no stub message; a right click (Esc) closes it
            CHECK_FALSE(a.message_open());
            CHECK(a.game_windows() == std::vector<std::string_view>{"growth"});
            click(a, {300, 200}, ui::Button::right);
            a.frame(0);
            CHECK(a.game_windows().empty());
            CHECK_FALSE(a.modal_open());
            continue;
        }
        if (c == app::code::subsidiaries) {  // implemented (G6): needs the city model, which this fixture has not
            CHECK_FALSE(a.message_open());
            CHECK(a.game_windows().empty());
            continue;
        }
        CHECK(a.message_open());
        CHECK(a.game_windows().empty());
        click(a, {300, 200}, ui::Button::right);
        a.frame(0);
        CHECK_FALSE(a.modal_open());
    }
    // The left sub-menus (G1) are non-modal windows: no message, they stay open and the same button closes them.
    for (const std::uint16_t c : {app::code::trains, app::code::build, app::code::project}) {
        INFO("event " << c);
        a.press(c);
        a.frame(0);
        CHECK_FALSE(a.message_open());
        CHECK(a.game_windows().size() == 1);
        CHECK_FALSE(a.modal_open());
        a.press(c);
        a.frame(0);
        CHECK(a.game_windows().empty());
    }
    // The track and vehicle tools open their modal session (no stub message); a right click ends it. The schedules
    // (4, 9) open nothing without a vehicle (no transport model here).
    for (std::uint16_t k = 0; k <= 26; ++k) {
        if (track_tool(k) && k != 4 && k != 9) {
            INFO("tool " << k);
            a.press(static_cast<std::uint16_t>(app::code::tool_first + k));
            a.frame(0);
            CHECK_FALSE(a.message_open());
            CHECK(a.modal_open());
            REQUIRE_FALSE(a.game_windows().empty());
            CHECK(a.game_windows().back().substr(0, 5) == "tool_");
            click(a, {300, 200}, ui::Button::right);
            a.frame(0);
            CHECK_FALSE(a.modal_open());
        }
    }
    // Bericht (G5): the five windows 73-77; other clicks do nothing, a right click (Esc) closes them.
    a.press(app::code::report);
    a.frame(0);
    CHECK(a.game_windows() == std::vector<std::string_view>{"report"});
    click(a, {300, 200});
    CHECK(a.game_windows().size() == 1);
    click(a, {300, 200}, ui::Button::right);
    CHECK(a.game_windows().empty());
    CHECK_FALSE(a.modal_open());
    // The opening commands of ui.md 8.4 are in the replay journal (without the city model the market list and
    // growth commands are refused as unavailable, the Börse is closed at 0:00, but all are journaled).
    std::vector<std::string> journal;
    for (const sim::cmd::Issued& i : a.session()->simulation().journal()) {
        journal.emplace_back(sim::cmd::name(i.command));
    }
    CHECK(journal == std::vector<std::string>{"subsidiary_market_open", "growth_open", "stock_open",
                                              "super_project_open", "super_project_open", "report_open"});
    // A map click without a tool reaches the station window, silent until package G2b.
    click(a, {300, 200});
    a.frame(0);
    CHECK_FALSE(a.modal_open());
}

TEST_CASE("map screen: the Umsatz bar ends the map view above it, the camera limits follow (3df6:1ef0)",
          "[app][windows][sales]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    const auto bottom_limit = [&a] {
        for (int i = 0; i < 80; ++i) {
            a.press(0x32);  // the pad's "down": two rows per step, clamped
        }
        return a.camera().cell_y;
    };
    // Classic view 448 x 432 at stage 3: y up to 60 (maps.md "Camera limits").
    CHECK(bottom_limit() == 60);
    a.press(app::code::sales);
    a.press(app::code::sales);
    a.press(app::code::sales);  // stage 3: bottom 448 - 144 = 304
    REQUIRE(a.game_windows() == std::vector<std::string_view>{"sales_bar"});
    // ((16 - 304) / 8) + 115 = 79, even: 78 (verified in DOSBox, COMO: the camera went to 78 with the bar open).
    CHECK(bottom_limit() == 78);
    a.press(app::code::sales);  // closed: the camera is clamped back (DOSBox: 78 -> 60)
    CHECK(a.game_windows().empty());
    CHECK(a.camera().cell_y == 60);
}

TEST_CASE("map screen: a sub-menu tool cell acts on the release; the tool never sees that click", "[app][windows]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    a.press(app::code::trains);
    a.frame(0);
    REQUIRE(a.game_windows().size() == 1);
    // BAHNHOF = tool 3: the fourth cell of the upper grid (21, 26 + 19 k, 101 x 18). The button is held over several
    // frames, as a real click is: nothing opens before the release.
    const render::Point bahnhof{70, 26 + 19 * 3 + 9};
    a.input().mouse_move(bahnhof);
    a.input().mouse_button(ui::Button::left, true);
    for (int frame = 0; frame < 3; ++frame) {
        a.frame(0);
        CHECK(a.game_windows().size() == 1);
        CHECK_FALSE(a.modal_open());
    }
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
    REQUIRE(a.game_windows().size() == 2);
    CHECK(a.game_windows().back() == "tool_station");
    a.frame(0);
    a.frame(0);
    CHECK(a.game_windows().size() == 2);
    click(a, {300, 200}, ui::Button::right);  // Esc ends the session
    a.frame(0);
    CHECK(a.game_windows().size() == 1);
    // Pressed on the cell, released elsewhere: nothing opens.
    a.input().mouse_move(bahnhof);
    a.input().mouse_button(ui::Button::left, true);
    a.frame(0);
    a.input().mouse_move({300, 200});
    a.frame(0);
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
    a.frame(0);
    CHECK(a.game_windows().size() == 1);
    CHECK_FALSE(a.modal_open());
    // A click within one frame still opens the tool.
    click(a, bahnhof);
    CHECK(a.game_windows().size() == 2);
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
    REQUIRE(a.modal_open());  // windows 83 / 84 (package G9, tests/app/windows/bank_test.cpp has the pixels)
    // Cursor starts on the last digit; "<" twice, "+" once: 100 units; term 2 years; OK. Window 84 is at (320, 272).
    const std::int64_t cash = st.cash;
    click(a, {320 + 225, 272 + 108});
    click(a, {320 + 225, 272 + 108});
    click(a, {320 + 235, 272 + 89});
    click(a, {320 + 175, 272 + 43});
    click(a, {320 + 211, 272 + 159});
    CHECK(st.loan_slots[0].amount == 100);
    CHECK(st.loans == 100);
    CHECK(st.cash > cash);
    CHECK((st.loan_slots[0].due >> 16U) == 3);  // year 1 + 2
    click(a, {300, 100}, ui::Button::right);    // Esc
    CHECK_FALSE(a.modal_open());
}

TEST_CASE("bank window: the term click leaves no pointer imprint and does not block", "[app][bank]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    a.set_speed(80);
    while (a.session()->state().hour < 10) {
        a.frame(100'000);
        while (a.message_open()) {
            click(a, {300, 200});
        }
    }
    a.session()->state().aktiva.fill(10'000'000);
    alt_key(a, '9');
    REQUIRE(a.modal_open());
    // Issue #50: the pointer's save-under was taken before the green term button was painted, so moving the pointer
    // away restored the old grey button as a pointer-shaped imprint.
    const render::Point term{320 + 175, 272 + 43};
    const auto start = std::chrono::steady_clock::now();
    click(a, term);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    CHECK(elapsed < std::chrono::seconds(2));  // generous: the handler only redraws two windows
    a.input().mouse_move({300, 100});
    a.frame(0);
    a.frame(0);
    int foreign = 0;
    for (int dy = -8; dy <= 8; ++dy) {
        for (int dx = -8; dx <= 8; ++dx) {
            const std::uint8_t px = a.framebuffer().at({term.x + dx, term.y + dy});
            foreign += (px != 0xCB && px != ui::colour::white) ? 1 : 0;
        }
    }
    INFO("pixels that are neither green nor white around the click: " << foreign);
    CHECK(foreign == 0);
}

namespace {

// Issue #60: one app per run, started like the bank test. Run A leaves the software pointer on (like the player's
// game); run B hides it before every step, so nothing it does can leave stale pixels in a pointer save-under.
struct PointerRun {
    explicit PointerRun(const char* dir) : fx(dir), app(fx.resources(), fx.config(), app::Settings{}) {
        app.set_canvas({640, 480});
        REQUIRE(app.new_game(0));
        app.frame(0);
        for (int i = 0; i < 20 && (app.message_open() || app.picture_open()); ++i) {
            click(app, {300, 200});
        }
    }
    Fixture fx;
    app::GameApp app;
};

// One pointer step: move to `p`, optionally click, one frame. `hidden` = the reference run.
void pointer_step(PointerRun& r, bool hidden, render::Point p, bool press, int elapsed_us = 0) {
    if (hidden) {
        r.app.desktop()->hide_cursor();
    }
    r.app.input().mouse_move(p);
    if (press) {
        r.app.input().mouse_button(ui::Button::left, true);
        r.app.input().mouse_button(ui::Button::left, false);
    }
    r.app.frame(elapsed_us);
}

// Pixels that differ between the two canvases outside `skip` (the parked pointer's box in run A); first one in `first`.
int canvas_differences(const render::Framebuffer8& x, const render::Framebuffer8& y, render::Rect skip,
                       render::Point& first) {
    int n = 0;
    for (std::int32_t row = 0; row < x.height(); ++row) {
        const auto rx = x.row(row);
        const auto ry = y.row(row);
        if (std::equal(rx.begin(), rx.end(), ry.begin())) {
            continue;
        }
        for (std::int32_t col = 0; col < x.width(); ++col) {
            const bool in_skip = col >= skip.x && col < skip.x + skip.w && row >= skip.y && row < skip.y + skip.h;
            if (!in_skip && rx[static_cast<std::size_t>(col)] != ry[static_cast<std::size_t>(col)]) {
                first = n == 0 ? render::Point{col, row} : first;
                ++n;
            }
        }
    }
    return n;
}

}  // namespace

TEST_CASE("every window: clicks, hovers and ticks with the pointer shown leave no pointer imprint", "[app][pointer]") {
    struct Opener {
        std::string name;
        std::uint16_t press = 0;  // 0: game window by registry name
    };
    std::vector<Opener> openers;
    for (const app::WindowEntry& e : app::window_registry()) {
        openers.push_back({std::string(e.name), 0});
    }
    for (const std::uint16_t code :
         {ui::system_menu::bug_fixes, ui::system_menu::gameplay_tweaks, ui::system_menu::mods}) {
        openers.push_back({"press " + std::to_string(code), code});
    }
    int swept = 0;
    for (const Opener& o : openers) {
        INFO("window " << o.name);
        PointerRun a("pointer-a");
        PointerRun b("pointer-b");
        const auto is_open = [&](PointerRun& r) {
            const auto names = r.app.game_windows();
            const bool game = o.press == 0 && std::ranges::find(names, o.name) != names.end();
            return game || r.app.window_open() || r.app.modal_open();
        };
        const auto open = [&](PointerRun& r, bool hidden) {
            if (hidden) {
                r.app.desktop()->hide_cursor();
            }
            if (o.press != 0) {
                r.app.press(o.press);
            } else {
                r.app.open_game_window(o.name);
            }
            r.app.frame(0);
        };
        const auto park_at = [&](render::Rect area) {
            const render::Point far_corner{638, 462};
            const bool clash = area.x + area.w > far_corner.x - 4 && area.y + area.h > far_corner.y - 4;
            return clash ? render::Point{1, 1} : far_corner;
        };
        const auto compare = [&](render::Point park, std::string_view what) {
            for (const bool hidden : {false, true}) {
                PointerRun& r = hidden ? b : a;
                pointer_step(r, hidden, park, false);
                pointer_step(r, hidden, park, false);
            }
            const render::Rect box{park.x - 2, park.y - 2, 20, 20};
            render::Point first{};
            const int n = canvas_differences(a.app.framebuffer(), b.app.framebuffer(), box, first);
            INFO(what << ": " << n << " pixels differ, first at " << first.x << "," << first.y);
            CHECK(n == 0);
            return n == 0;
        };
        const std::vector<std::uint8_t> before(a.app.framebuffer().pixels().begin(),
                                               a.app.framebuffer().pixels().end());
        open(a, false);
        open(b, true);
        if (!is_open(a)) {
            continue;  // needs a map selection, or hands over to a message: nothing to click
        }
        // The window's area = what changed on the canvas when it opened.
        render::Rect area{};
        {
            std::int32_t x0 = 640, y0 = 480, x1 = -1, y1 = -1;
            const auto& fb = a.app.framebuffer();
            for (std::int32_t y = 0; y < fb.height(); ++y) {
                for (std::int32_t x = 0; x < fb.width(); ++x) {
                    if (fb.at({x, y}) != before[static_cast<std::size_t>(y * fb.width() + x)]) {
                        x0 = std::min(x0, x);
                        y0 = std::min(y0, y);
                        x1 = std::max(x1, x);
                        y1 = std::max(y1, y);
                    }
                }
            }
            if (x1 < 0) {
                continue;
            }
            area = {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
        }
        ++swept;
        const render::Point park = park_at(area);
        bool ok = compare(park, "after opening");
        // Click a grid over the window: every button, field, list row and arrow is hit by one of the points.
        for (std::int32_t y = area.y + 3; ok && y < area.y + area.h; y += 9) {
            for (std::int32_t x = area.x + 3; ok && x < area.x + area.w; x += 9) {
                for (const bool hidden : {false, true}) {
                    PointerRun& r = hidden ? b : a;
                    pointer_step(r, hidden, {x, y}, true);
                    for (int i = 0; i < 5 && r.app.message_open(); ++i) {
                        pointer_step(r, hidden, {300, 200}, true);
                    }
                }
                if (a.app.quit_requested() || b.app.quit_requested()) {
                    ok = false;
                    break;
                }
                if (!is_open(a) || !is_open(b)) {
                    open(a, false);
                    open(b, true);
                    if (!is_open(a)) {
                        ok = false;  // gone for good (needs another start)
                        break;
                    }
                }
                INFO("after a click at " << x << "," << y);
                ok = compare(park, "after the click");
            }
        }
        // Hover over the window and let the clock run: timers and refreshes repaint with the pointer inside.
        if (ok && is_open(a) && is_open(b)) {
            a.app.set_speed(40);
            b.app.set_speed(40);
            for (int i = 0; i < 6; ++i) {
                for (const bool hidden : {false, true}) {
                    PointerRun& r = hidden ? b : a;
                    pointer_step(r, hidden, {area.x + 4 + 7 * i, area.y + 4 + 5 * i}, false, 300'000);
                }
            }
            INFO("after hovering and ticks");
            compare(park, "after hover and ticks");
        }
    }
    CHECK(swept > 10);  // the sweep really covered the windows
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
    REQUIRE(a.pending_messages() >= 1);
    const ui::ResolvedMessage m = a.queued_messages().front();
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

namespace {

// PNAME with the secretary (record 0x23, portrait 30) and DIAL with two news texts (synthetic).
void secretary_texts(Fixture& fx) {
    std::vector<formats::MessageRecord> names(40, {2, 1, "SPRECHER:"});
    names[0x23] = {3, 0, "SEKRETAER:"};
    fx.pname = formats::MessageTable(36, std::move(names));
    std::vector<formats::MessageRecord> texts(210, {0, 0, "TEXT"});
    texts[0xA1] = {1, 1, "KURSE VERFOLGEN"};
    texts[0x8D] = {0, 0, "UNFALL"};
    fx.dial = formats::MessageTable(82, std::move(texts));
}

// DGROUP text windows of the EXE (world::GameTables::text_windows) with own synthetic strings.
void add_text(world::GameTables& t, std::uint32_t ds, const std::string& text) {
    std::vector<std::uint8_t> bytes(text.begin(), text.end());
    bytes.push_back(0);
    t.text_windows.push_back({static_cast<std::uint16_t>(ds), std::move(bytes)});
}

}  // namespace

TEST_CASE("news tables: the secretary's record per event and the picture names", "[app][news]") {
    CHECK(app::news_dialog(1) == 0x95);
    CHECK(app::news_dialog(3) == 0x8D);
    CHECK(app::news_dialog(6) == 0);
    CHECK(app::news_dialog(9) == 0xA1);
    CHECK(app::news_dialog(0x0E) == 0xA0);  // show_message drops it: picture only
    CHECK(app::news_dialog(0x7B) == 0xA9);
    CHECK(app::news_dialog(0x95) == 0);
    CHECK(app::news_dialog(0) == 0);
    CHECK(app::news_dialog(150) == 0);
    CHECK(app::news_picture(0x38) == "NEWS0056.256");
    CHECK(app::news_palette(0x95) == "NEWS0149.PAL");
    // English floppy (#274): JOURNAL<k> + TITRE<n> + PHOTO<m>, photo 8 for 0x1A / 0x3A / 0x79.
    CHECK(app::floppy_news_picture(0x38, 1) == "JOURNAL1+TITRE56+PHOTO56.256");
    CHECK(app::floppy_news_picture(0x1A, 0) == "JOURNAL0+TITRE26+PHOTO8.256");
    const auto parts = app::parse_floppy_news_picture("JOURNAL1+TITRE121+PHOTO8.256");
    REQUIRE(parts.has_value());
    CHECK(parts->journal == 1);
    CHECK(parts->titre == 121);
    CHECK(parts->photo == 8);
    CHECK_FALSE(app::parse_floppy_news_picture("NEWS0056.256").has_value());
    CHECK_FALSE(app::parse_floppy_news_picture("JOURNAL0.256").has_value());
    CHECK_FALSE(app::parse_floppy_news_picture("JOURNAL0+TITRE1+PHOTO.256").has_value());
}

TEST_CASE("news events: the newspaper with its palette and NEWS.VOC, then the secretary's message", "[app][news]") {
    Fixture fx;
    secretary_texts(fx);
    fx.pics.add("NEWS0009.256", 640, 480, 77);
    fx.pics.add("NEWS0014.256", 640, 480, 78);
    fx.pics.add("NEWS0006.256", 640, 480, 79);
    app::Settings settings;
    settings.messages = true;
    app::GameApp a(fx.resources(), fx.config(), settings);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    while (a.message_open()) {
        click(a, {300, 200});
    }
    REQUIRE_FALSE(a.modal_open());

    a.handle_events({{sim::EventKind::news, 9, 0}});
    REQUIRE(a.queued_notices().size() == 1);
    const app::GameApp::Notice n = a.queued_notices().front();
    CHECK(n.news == 9);
    CHECK(n.picture == "NEWS0009.256");
    CHECK(n.palette == app::PaletteChoice{"NEWS0009.PAL", app::PaletteChoice::kPalFile});
    CHECK(n.clip == "NEWS.VOC");
    CHECK(n.wait);
    REQUIRE(n.message.has_value());
    CHECK(n.message->title == "SEKRETAER:");
    CHECK(n.message->portrait == 30);
    CHECK(n.message->picture == "F301.256");
    CHECK(n.message->voice_clip == "130161.CD");  // portrait 30, record 161
    REQUIRE_FALSE(n.message->lines.empty());
    CHECK(n.message->lines.front() == "KURSE VERFOLGEN");
    CHECK(a.modal_open());  // the game stands still until it was shown

    a.frame(0);
    REQUIRE(a.picture_open());
    CHECK_FALSE(a.message_open());
    CHECK(a.framebuffer().at({320, 240}) == 77);
    CHECK(a.palette() == n.palette);
    click(a, {300, 200});  // answers the wait
    a.frame(0);            // buttons up: the picture goes, the message comes
    CHECK_FALSE(a.picture_open());
    REQUIRE(a.message_open());
    CHECK(a.framebuffer().at({320, 240}) != 77);
    CHECK(a.palette().file == "PLT1.COL");
    click(a, {300, 200});
    a.frame(0);
    CHECK_FALSE(a.modal_open());

    // Record 0xA0 (news 0x0E) and no record (news 6): the picture only.
    a.handle_events({{sim::EventKind::news, 0x0E, 0}, {sim::EventKind::news, 6, 0}});
    REQUIRE(a.queued_notices().size() == 2);
    CHECK(a.pending_messages() == 0);
    CHECK(a.queued_notices()[0].picture == "NEWS0014.256");
    CHECK(a.queued_notices()[1].picture == "NEWS0006.256");
    for (int i = 0; i < 20 && a.modal_open(); ++i) {
        click(a, {300, 200});
    }
    CHECK_FALSE(a.modal_open());
    CHECK_FALSE(a.message_open());
}

// Issue #301: the US standalone install has only NEWS0141 (its program reads that one fixed picture from C:\, which a
// normal install lacks, so the original shows the message alone). Classic and Modern do the same: no stand-in picture.
TEST_CASE("news events: a lone NEWS0141 is not a stand-in for the missing numbered pictures", "[app][news]") {
    Fixture fx;
    secretary_texts(fx);
    fx.pics.add("NEWS0141.256", 640, 480, 81);
    fx.pics.add("NEWS0014.256", 640, 480, 78);
    app::Settings settings;
    settings.messages = true;
    app::GameApp a(fx.resources(), fx.config(), settings);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    while (a.message_open()) {
        click(a, {300, 200});
    }
    a.handle_events({{sim::EventKind::news, 9, 0}, {sim::EventKind::news, 14, 0}});
    REQUIRE(a.queued_notices().size() == 2);
    CHECK(a.queued_notices()[0].picture == "NEWS0009.256");  // missing: the message alone shows
    CHECK(a.queued_notices()[1].picture == "NEWS0014.256");  // a numbered picture is used
}

// Issue #121: after a news picture on a widescreen canvas the message box showed as a black rectangle, and closing it
// (left or right click) left a black bar in the right panel. Pixel test against a run that shows the same message
// without a picture (the picture file missing: the message alone, show_next_message): while the box is up and after
// it closed, both canvases must be identical (pointer hidden in both). A tool window stays open meanwhile (its marks
// on the map must come back too); the Classic canvas is checked as well.
TEST_CASE("news picture on a widescreen canvas: afterwards the screen is exactly as without it, left or right close",
          "[app][news][pixels]") {
    for (const auto& [canvas, close] :
         {std::pair{render::Size{960, 540}, ui::Button::left}, std::pair{render::Size{960, 540}, ui::Button::right},
          std::pair{render::Size{640, 480}, ui::Button::right}}) {
        CAPTURE(canvas.w, close == ui::Button::left ? "left" : "right");
        Fixture fx_a("news-pixels-a");
        Fixture fx_b("news-pixels-b");
        secretary_texts(fx_a);
        secretary_texts(fx_b);
        fx_a.pics.add("NEWS0009.256", 640, 480, 77);  // run b has no picture: only the message
        app::Settings settings;
        settings.messages = true;
        app::GameApp a(fx_a.resources(), fx_a.config(), settings);
        app::GameApp b(fx_b.resources(), fx_b.config(), settings);
        for (app::GameApp* g : {&a, &b}) {
            g->set_canvas(canvas);
            // The canvas is cleared once: the synthetic map screen leaves parts of it undrawn, and the first game's
            // intro picture would stay there differently in the two runs. The second game has no intro.
            REQUIRE(g->new_game(0));
            for (int i = 0; i < 20 && g->modal_open(); ++i) {
                click(*g, {300, 200});
            }
            g->framebuffer().fill(0);
            REQUIRE(g->new_game(0));
            g->frame(0);
            for (int i = 0; i < 20 && g->modal_open(); ++i) {
                click(*g, {300, 200});
            }
            REQUIRE_FALSE(g->modal_open());
            g->open_game_window("tool_port");  // a tool window stays open under the news (owner's report)
            g->frame(0);
            g->handle_events({{sim::EventKind::news, 9, 0}});
            g->frame(0);
        }
        const auto open_windows = a.game_windows();
        CHECK(std::ranges::find(open_windows, std::string_view{"tool_port"}) != open_windows.end());
        CHECK(a.game_windows() == b.game_windows());
        REQUIRE(a.picture_open());
        CHECK(a.framebuffer().at({canvas.w / 2, canvas.h / 2}) == 77);
        click(a, {300, 200});  // answers the wait
        a.frame(0);            // buttons up: the picture goes, the message comes
        REQUIRE_FALSE(a.picture_open());
        REQUIRE(a.message_open());
        REQUIRE(b.message_open());
        for (app::GameApp* g : {&a, &b}) {
            g->input().mouse_move({300, 200});
            g->frame(0);
            g->frame(0);
            g->desktop()->hide_cursor();
        }
        render::Point first{};
        int n = canvas_differences(a.framebuffer(), b.framebuffer(), {}, first);
        INFO("message open: " << n << " pixels differ, first at " << first.x << "," << first.y);
        CHECK(n == 0);
        for (app::GameApp* g : {&a, &b}) {
            g->desktop()->show_cursor();
            click(*g, {300, 200}, close);
            g->frame(0);
            g->desktop()->hide_cursor();
        }
        CHECK_FALSE(a.message_open());
        CHECK(a.modal_open() == b.modal_open());
        n = canvas_differences(a.framebuffer(), b.framebuffer(), {}, first);
        INFO("message closed: " << n << " pixels differ, first at " << first.x << "," << first.y);
        CHECK(n == 0);
    }
}

TEST_CASE("news animation: RE_<n>.256 with RE_<n>.FLC over PLTJ.COL bank 3, unless news 3 or videos off",
          "[app][news][flic]") {
    using namespace formats::test;
    Fixture fx;
    secretary_texts(fx);
    fx.pics.add("RE_006.256", 640, 480, 66);
    fx.pics.add("NEWS0006.256", 640, 480, 79);
    fx.pics.add("RE_003.256", 640, 480, 63);
    fx.pics.add("NEWS0003.256", 640, 480, 73);
    fx.pics.files["RE_006.FLC"] =
        flic(false, 4, 2,
             {{color(formats::flic_chunk::color_256, 0, {252, 0, 0}), brun_fill(4, 2, 9)}, {brun_fill(4, 2, 10)}});
    app::Settings settings;
    settings.messages = true;
    app::GameApp a(fx.resources(), fx.config(), settings);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    while (a.message_open()) {
        click(a, {300, 200});
    }
    REQUIRE_FALSE(a.modal_open());

    a.handle_events({{sim::EventKind::news, 6, 0}});
    REQUIRE(a.queued_notices().size() == 1);
    const app::GameApp::Notice n = a.queued_notices().front();
    CHECK(n.picture == "RE_006.256");
    CHECK(n.animation == "RE_006.FLC");
    CHECK(n.palette == app::PaletteChoice{"PLTJ.COL", 3});
    CHECK(n.clip == "NEWS.VOC");
    a.frame(0);
    REQUIRE(a.picture_open());
    CHECK(a.framebuffer().at({100, 100}) == 66);
    CHECK(a.framebuffer().at({270, 90}) == 9);  // frame 0 at (270, 90) of the picture
    a.frame(ui::PictureShow::kFrameUs);
    CHECK(a.framebuffer().at({270, 90}) == 10);
    const app::GameApp::PaletteLayers layers = a.palette_layers();
    REQUIRE(layers.window_palette.has_value());
    CHECK(layers.window_palette->colors[0] == formats::Rgb{255, 0, 0});
    a.frame(ui::PictureShow::kFrameUs);  // past the last frame: the waits
    click(a, {300, 200});
    a.frame(0);
    CHECK(a.picture_open());  // the second wait
    click(a, {300, 200});
    a.frame(0);
    CHECK_FALSE(a.picture_open());
    CHECK_FALSE(a.palette_layers().window_palette.has_value());

    // News 3 never animates; a missing RE picture keeps the newspaper.
    a.handle_events({{sim::EventKind::news, 3, 0}, {sim::EventKind::news, 9, 0}});
    REQUIRE(a.queued_notices().size() == 2);
    CHECK(a.queued_notices()[0].picture == "NEWS0003.256");
    CHECK(a.queued_notices()[0].animation.empty());
    CHECK(a.queued_notices()[1].picture == "NEWS0009.256");
    CHECK(a.queued_notices()[1].animation.empty());

    // --no-news-anims (/NV) and the setting: the newspaper.
    app::AppConfig nv = fx.config();
    nv.news_videos = false;
    app::GameApp b(fx.resources(), nv, settings);
    b.set_canvas({640, 480});
    REQUIRE(b.new_game(0));
    b.handle_events({{sim::EventKind::news, 6, 0}});
    CHECK(b.queued_notices().back().picture == "NEWS0006.256");
    CHECK(b.queued_notices().back().animation.empty());
    app::Settings off = settings;
    off.news_videos = false;
    app::GameApp c(fx.resources(), fx.config(), off);
    c.set_canvas({640, 480});
    REQUIRE(c.new_game(0));
    c.handle_events({{sim::EventKind::news, 6, 0}});
    CHECK(c.queued_notices().back().picture == "NEWS0006.256");
}

TEST_CASE("news messages: the portrait flags of the event, and messages off keep the picture only", "[app][news]") {
    Fixture fx;
    secretary_texts(fx);
    fx.pics.add("NEWS0009.256", 640, 480, 77);
    app::Settings settings;
    settings.messages = true;
    app::GameApp a(fx.resources(), fx.config(), settings);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    // Flag 0x2556 (news 0x19 / 0x21) was set when news 9 fired: the secretary (portrait 0x1E) shows portrait 0x0C and
    // speaks no voice (ui.md 3 step 4).
    a.handle_events({{sim::EventKind::news, 9, 1}});
    REQUIRE(a.pending_messages() == 1);
    const ui::ResolvedMessage m = a.queued_messages().front();
    CHECK(m.portrait == 0x0C);
    CHECK(m.voice_clip.empty());

    app::Settings off;
    off.messages = false;
    app::GameApp b(fx.resources(), fx.config(), off);
    b.set_canvas({640, 480});
    REQUIRE(b.new_game(0));
    b.handle_events({{sim::EventKind::news, 9, 0}});
    REQUIRE(b.queued_notices().size() == 1);
    CHECK_FALSE(b.queued_notices().front().message.has_value());
    CHECK(b.queued_notices().front().picture == "NEWS0009.256");
}

TEST_CASE("first new game of a run: greeting over the title picture, then news 0x38; the second game has neither",
          "[app][news]") {
    Fixture fx;
    secretary_texts(fx);
    fx.pics.add("NEWS0056.256", 640, 480, 56);
    world::GameTables tables = market_tables();
    add_text(tables, 0x52D3, "HABEN SIE DIE ZEITUNG GELESEN ?");
    app::AppResources res = fx.resources();
    res.tables = &tables;
    app::Settings settings;
    settings.messages = true;
    app::GameApp a(res, fx.config(), settings);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    CHECK(a.session()->state().economy_phase == 1);  // news 0x38's effect (the synthetic map has phase 0)
    REQUIRE(a.queued_notices().size() >= 2);
    const app::GameApp::Notice intro = a.queued_notices()[0];
    CHECK(intro.picture == "OVER05.256");
    CHECK(intro.palette == app::PaletteChoice{"PLTI.COL", 3});
    CHECK_FALSE(intro.wait);
    REQUIRE(intro.message.has_value());
    CHECK(intro.message->portrait == 30);
    CHECK(intro.message->variant == 1);  // speaker 0x87 = secretary, variant 1
    CHECK(intro.message->lines.front() == "HABEN SIE DIE ZEITUNG GELESEN ?");
    CHECK(a.queued_notices()[1].news == 0x38);
    CHECK(a.queued_notices()[1].picture == "NEWS0056.256");
    CHECK_FALSE(a.queued_notices()[1].message.has_value());

    a.frame(0);
    REQUIRE(a.picture_open());
    REQUIRE(a.message_open());  // the greeting over the picture, with the picture's palette
    CHECK(a.framebuffer().at({320, 100}) == 20);
    CHECK(a.palette() == app::PaletteChoice{"PLTI.COL", 3});
    bool newspaper = false;
    for (int i = 0; i < 20 && a.modal_open(); ++i) {
        newspaper = newspaper || (a.picture_open() && a.framebuffer().at({320, 100}) == 56);
        click(a, {300, 200});
    }
    CHECK(newspaper);
    CHECK_FALSE(a.modal_open());

    REQUIRE(a.new_game(0));
    CHECK(a.session()->state().economy_phase == 0);
    CHECK(a.queued_notices().empty());
}

TEST_CASE("first new game on a widescreen canvas: the greeting's picture covers the screen, no map around it",
          "[app][news]") {
    // The original shows only OVER05 (whole screen, its palette) with the message: no map, no bottom bar, no panels
    // (headless capture 2026-12-06). Outside the centred 640x480 area: the title edge fill, or black with the extra
    // off.
    for (const bool edge : {true, false}) {
        CAPTURE(edge);
        Fixture fx;
        secretary_texts(fx);
        fx.pics.add("NEWS0056.256", 640, 480, 56);
        world::GameTables tables = market_tables();
        add_text(tables, 0x52D3, "HABEN SIE DIE ZEITUNG GELESEN ?");
        app::AppResources res = fx.resources();
        res.tables = &tables;
        app::Settings settings;
        settings.messages = true;
        settings.extras.classic_canvas = !edge;  // the edge fill is Modern's (#102)
        app::GameApp a(res, fx.config(), settings);
        a.set_canvas({960, 540});
        REQUIRE(a.new_game(0));
        a.frame(0);
        REQUIRE(a.picture_open());
        REQUIRE(a.message_open());
        const std::uint8_t outside = edge ? 20 : 0;  // the picture is one colour (20); black = the darkest entry
        for (const render::Point p :
             {render::Point{0, 0}, {10, 300}, {959, 539}, {900, 20}, {159, 100}, {800, 100}, {480, 5}, {480, 535}}) {
            CAPTURE(p.x, p.y);
            CHECK(a.framebuffer().at(p) == outside);
        }
        CHECK(a.framebuffer().at({480, 100}) == 20);  // the picture itself
        const auto layers = a.palette_layers();
        REQUIRE_FALSE(layers.window_areas.empty());
        if (edge) {
            CHECK(layers.window_areas.front() == render::Rect{0, 0, 960, 540});  // no dimmed map outside
            CHECK(layers.outside_percent > 0);
        } else {
            CHECK(layers.window_areas.front() == render::Rect{160, 30, 640, 480});
            CHECK(layers.outside_percent == 0);  // true black outside (#135)
        }
        // The newspaper (not under a message) and then the map screen again: outside is the map screen as it was.
        bool newspaper = false;
        for (int i = 0; i < 20 && a.modal_open(); ++i) {
            if (a.picture_open() && a.framebuffer().at({480, 100}) == 56) {
                newspaper = true;  // news pictures: black outside their area, also with the edge fill on
                CHECK(a.framebuffer().at({10, 300}) == 0);
                CHECK(a.framebuffer().at({480, 535}) == 0);
                CHECK(a.palette_layers().window_areas.front() == render::Rect{160, 30, 640, 480});
                CHECK(a.palette_layers().outside_percent == 0);
            }
            click(a, {300, 200});
        }
        CHECK(newspaper);
        REQUIRE_FALSE(a.modal_open());
        CHECK(a.palette_layers().window_areas.empty());
        if (edge) {
            CHECK(a.framebuffer().at({880, 200}) != 20);  // the map screen's own pixels, not the fill
        }
    }
}

// Issue #135: the airport news (animated, PLTJ.COL bank 3 plus the clip's colours) showed bright green around the
// 640x480 picture: the cover's palette index is not black in every picture palette. Converted like main.cpp's
// convert_frame, with palettes that have no black entry at all and index 0 bright green.
TEST_CASE("news picture on a widescreen canvas: true black outside, whatever the picture's palette",
          "[app][news][pixels]") {
    using namespace formats::test;
    Fixture fx;
    secretary_texts(fx);
    fx.pics.add("RE_006.256", 640, 480, 230);  // DAC entries from 224 keep PLTJ.COL bank 3 (ui.md 3.2)
    fx.pics.files["RE_006.FLC"] =
        flic(false, 4, 2,
             {{color(formats::flic_chunk::color_256, 0, {0, 252, 0}), brun_fill(4, 2, 9)}, {brun_fill(4, 2, 10)}});
    formats::Palette bright;
    for (std::size_t i = 0; i < bright.colors.size(); ++i) {
        bright.colors[i] = {static_cast<std::uint8_t>(40 + i % 200), 200, 60};
    }
    bright.colors[0] = {0, 255, 0};
    app::AppResources res = fx.resources();
    res.palettes = [&bright](const std::string& /*file*/, int /*bank*/) { return &bright; };
    app::Settings settings;
    settings.messages = true;
    app::GameApp a(res, fx.config(), settings);
    a.set_canvas({960, 540});
    REQUIRE(a.new_game(0));
    a.frame(0);
    for (int i = 0; i < 20 && a.modal_open(); ++i) {
        click(a, {300, 200});
    }
    REQUIRE_FALSE(a.modal_open());
    a.handle_events({{sim::EventKind::news, 6, 0}});
    a.frame(0);
    a.frame(200'000);  // the clip's palette chunk is applied
    REQUIRE(a.picture_open());
    const app::GameApp::PaletteLayers layers = a.palette_layers();
    REQUIRE(layers.window.has_value());
    const formats::Palette outside = render::dimmed_palette(bright, layers.outside_percent);
    const formats::Palette window = layers.window_palette ? *layers.window_palette : bright;
    app::HdComposer composer(nullptr);
    render::Rgba32Image rgba;
    composer.compose(a.framebuffer(), {}, {.base = &outside, .window = &window, .window_areas = layers.window_areas},
                     rgba);
    const auto rgb = [&rgba](render::Point p) {
        const std::size_t at = static_cast<std::size_t>(p.y) * rgba.pitch() + static_cast<std::size_t>(p.x) * 4;
        return std::array<int, 3>{rgba.bytes[at], rgba.bytes[at + 1], rgba.bytes[at + 2]};
    };
    for (const render::Point p :
         {render::Point{0, 0}, {10, 300}, {959, 539}, {159, 100}, {800, 100}, {480, 29}, {480, 510}}) {
        CAPTURE(p.x, p.y);
        CHECK(rgb(p) == std::array<int, 3>{0, 0, 0});
    }
    const formats::Rgb inside = window.colors[230];
    CHECK(rgb({480, 100}) == std::array<int, 3>{inside.r, inside.g, inside.b});  // the picture in its own palette
    CHECK(rgb({160, 30}) != std::array<int, 3>{0, 0, 0});
}

// Issue #110: in Modern the intro, news pictures and news clips are shown alone at the full window height (the focus
// view, like the Börse of #131); the greeting opens over the picture where the original puts it, the title edge fill
// goes into the window's bars. Classic is unchanged.
TEST_CASE("full-screen pictures in Modern: shown alone at the window height, greeting inside; not in Classic",
          "[app][news][focus]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Fixture fx;
        secretary_texts(fx);
        fx.pics.add("NEWS0009.256", 640, 480, 77);
        world::GameTables tables = market_tables();
        add_text(tables, 0x52D3, "HABEN SIE DIE ZEITUNG GELESEN ?");
        app::AppResources res = fx.resources();
        res.tables = &tables;
        app::Settings settings;
        settings.messages = true;
        settings.extras.classic_canvas = classic;
        app::GameApp a(res, fx.config(), settings);
        a.set_canvas(classic ? render::Size{640, 480} : render::Size{960, 540});
        REQUIRE(a.new_game(0));
        a.frame(0);
        REQUIRE(a.picture_open());
        REQUIRE(a.message_open());
        const render::Rect area{160, 30, 640, 480};
        if (classic) {
            CHECK_FALSE(a.focus_view().has_value());
            CHECK(a.edge_fill_picture() == nullptr);
        } else {
            REQUIRE(a.focus_view().has_value());
            CHECK(a.focus_view()->area == area);
            CHECK(a.desktop()->screen_area() == area);
            REQUIRE(a.edge_fill_picture() != nullptr);  // OVER05 fills the bars (TITELRAND FUELLEN, default on)
            CHECK(a.edge_fill_picture()->pixels.front() == 20);
            // The greeting at the original's (224, 336) of the picture.
            const auto l = a.palette_layers();
            CHECK(l.window_areas.back().x == area.x + 640 - ui::MessageBox::kWidthOffset);
            CHECK(l.window_areas.back().y == area.y + ui::MessageBox::kY);
        }
        for (int i = 0; i < 20 && a.modal_open(); ++i) {
            click(a, {area.x + 100, area.y + 100});
        }
        REQUIRE_FALSE(a.modal_open());
        CHECK_FALSE(a.focus_view().has_value());
        CHECK(a.edge_fill_picture() == nullptr);
        // A news picture: alone while it is up; its message afterwards opens over the map screen at the usual place.
        a.handle_events({{sim::EventKind::news, 9, 0}});
        a.frame(0);
        REQUIRE(a.picture_open());
        CHECK(a.focus_view().has_value() == !classic);
        CHECK(a.edge_fill_picture() == nullptr);  // news pictures: black bars
        click(a, {area.x + 100, area.y + 100});
        a.frame(0);
        REQUIRE(a.message_open());
        CHECK_FALSE(a.focus_view().has_value());
        CHECK(a.desktop()->screen_area() == render::Rect{0, 0, a.framebuffer().width(), a.framebuffer().height()});
    }
}

TEST_CASE("takeover warning: the EXE's own text from the secretary", "[app][news]") {
    Fixture fx;
    secretary_texts(fx);
    world::GameTables tables = market_tables();
    add_text(tables, 0x5884, "JEMAND KAUFT UNSERE AKTIEN");
    CHECK_FALSE(world::dgroup_text(tables.text_windows, 0x5885 + 40).has_value());
    CHECK(world::dgroup_text(tables.text_windows, 0x5885) == "EMAND KAUFT UNSERE AKTIEN");
    app::AppResources res = fx.resources();
    res.tables = &tables;
    app::Settings settings;
    settings.messages = true;
    app::GameApp a(res, fx.config(), settings);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    for (int i = 0; i < 20 && a.modal_open(); ++i) {
        click(a, {300, 200});
    }
    a.handle_events({{sim::EventKind::takeover_warning, 2400, 2405}});
    REQUIRE(a.pending_messages() == 1);
    const ui::ResolvedMessage m = a.queued_messages().front();
    CHECK(m.title == "SEKRETAER:");
    CHECK(m.variant == 0);
    CHECK(m.lines.front() == "JEMAND KAUFT UNSERE AKTIEN");
}

// Issue #173 (ui.md 3.3): the Christmas / New Year greeting is the EXE's own text DS:0x3222 / DS:0x3259 from the
// secretary variant 1 (speaker 0x87 + 1000, dialog 2 / 3 + 10, voice 1301002.CD / 1301003.CD), copied into the message
// buffer first, also with messages off. The German texts (54 / 38 bytes) stay inside its 60 bytes; a longer text
// overruns it like the start greeting of issue #160.
TEST_CASE("holiday greetings: the secretary's own text and the message buffer", "[app][news]") {
    const std::string christmas = "GESTATTEN SIE MIR, IHNEN FROHE WEIHNACHTEN ZU WUNSCHEN";  // 54 bytes, ends at 0x3258
    const std::string new_year = "ICH WUNSCHE IHNEN EIN GUTES NEUES JAHR";                   // 38 bytes
    for (const bool messages : {true, false}) {
        CAPTURE(messages);
        Fixture fx;
        secretary_texts(fx);
        world::GameTables tables = market_tables();
        add_text(tables, app::kChristmasText, christmas);
        add_text(tables, app::kNewYearText, new_year);
        app::AppResources res = fx.resources();
        res.tables = &tables;
        app::Settings settings;
        settings.messages = messages;
        app::GameApp a(res, fx.config(), settings);
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        a.frame(0);
        for (int i = 0; i < 20 && a.modal_open(); ++i) {
            click(a, {300, 200});
        }
        REQUIRE(a.session() != nullptr);
        REQUIRE(a.session()->city() != nullptr);
        const sim::city::CityState& cs = a.session()->city()->state;
        const auto x = cs.subs.x;
        const std::int16_t area = cs.tool_area_h;
        a.handle_events({{sim::EventKind::holiday_greeting, 2, 0}, {sim::EventKind::holiday_greeting, 3, 0}});
        CHECK(cs.subs.x == x);
        CHECK(cs.tool_area_h == area);
        if (!messages) {
            CHECK(a.pending_messages() == 0);
            continue;
        }
        REQUIRE(a.pending_messages() == 2);
        const ui::ResolvedMessage m = a.queued_messages().front();
        CHECK(m.title == "SEKRETAER:");
        CHECK(m.variant == 1);
        CHECK(m.portrait == 30);
        CHECK(m.voice_clip == "1301002.CD");
        CHECK(m.lines == std::vector<std::string>{"GESTATTEN SIE MIR, IHNEN FROHE", "WEIHNACHTEN ZU WUNSCHEN"});
        const ui::ResolvedMessage n = a.queued_messages().back();
        CHECK(n.voice_clip == "1301003.CD");
        CHECK(n.lines == std::vector<std::string>{"ICH WUNSCHE IHNEN EIN GUTES", "NEUES JAHR"});
    }
}

TEST_CASE("holiday greetings: a text of 60 bytes or more overruns the message buffer, also with messages off",
          "[app][news][quirk]") {
    {
        Fixture fx;
        secretary_texts(fx);
        world::GameTables tables = market_tables();
        add_text(tables, app::kChristmasText, std::string(60, 'X') + "AB" + "");
        app::AppResources res = fx.resources();
        res.tables = &tables;
        app::Settings settings;
        settings.messages = false;
        app::GameApp a(res, fx.config(), settings);
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        a.frame(0);
        for (int i = 0; i < 20 && a.modal_open(); ++i) {
            click(a, {300, 200});
        }
        REQUIRE(a.session()->city() != nullptr);
        a.handle_events({{sim::EventKind::holiday_greeting, 2, 0}});
        const sim::city::CityState& cs = a.session()->city()->state;
        CHECK(cs.tool_area_h == static_cast<std::int16_t>('A' | ('B' << 8)));
        CHECK(cs.subs.x[0] == 7);
        CHECK(cs.subs.x[1] == 0);  // the closing zero
        CHECK(a.pending_messages() == 0);
    }
}

// Issue #35: the closing message said only "DAS SPIEL IST VERLOREN." after a hostile takeover. It names the reason
// now, with the share counts the way the exchange shows them (x 10), and the log line holds the values.
TEST_CASE("game end: the lost message and the log name the takeover and the share counts", "[app][news]") {
    Fixture fx;
    secretary_texts(fx);
    world::GameTables tables = market_tables();
    app::AppResources res = fx.resources();
    res.tables = &tables;
    app::Settings settings;
    settings.messages = true;
    settings.language = app::Language::de;
    app::GameApp a(res, fx.config(), settings);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    for (int i = 0; i < 20 && a.modal_open(); ++i) {
        click(a, {300, 200});
    }
    REQUIRE(a.session()->city() != nullptr);
    // What news 0x17 leaves behind (city-and-market.md 6.3): the game-over bit; the holder above half of 2,000.
    auto& market = const_cast<sim::city::City*>(a.session()->city())->state.market;  // NOLINT(*-const-cast): set-up
    market.outside_holder = 1'500;
    a.session()->state().year_overflow = true;
    a.session()->state().takeover = true;
    const std::size_t before = a.pending_messages();
    a.frame(4'000'000);  // more than one game hour (312 ticks): check_game_end runs at sub-tick 0
    REQUIRE(a.pending_messages() > before);
    const std::vector<ui::ResolvedMessage> queued = a.queued_messages();  // a named copy: .back() of the temporary
    std::string all;                                                      // would dangle in the range-for (C++20)
    for (const std::string& line : queued.back().lines) {
        all += line + " ";
    }
    INFO(all);
    CHECK(all.find("15.000") != std::string::npos);  // 1,500 x 10, as the exchange shows holdings
    CHECK(all.find("20.000") != std::string::npos);
    CHECK(all.find("A-IV") != std::string::npos);
    bool logged = false;
    for (const std::string& line : log::recent_lines()) {
        logged =
            logged || line.find("reason 2 = hostile takeover: outside holder 1500 > half of the 2000 A-IV shares") !=
                          std::string::npos;
    }
    CHECK(logged);
}

TEST_CASE("milestones: the EXE format with the billions or the track threshold, from the secretary", "[app][news]") {
    Fixture fx;
    secretary_texts(fx);
    world::GameTables tables = market_tables();
    add_text(tables, 0x5B86, "KAPITAL UEBER %ld MILLIARDEN");
    add_text(tables, 0x5BBC, "STRECKE %ld EINHEITEN");
    app::AppResources res = fx.resources();
    res.tables = &tables;
    app::Settings settings;
    settings.messages = true;
    app::GameApp a(res, fx.config(), settings);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    for (int i = 0; i < 20 && a.modal_open(); ++i) {
        click(a, {300, 200});
    }
    a.handle_events({{sim::EventKind::milestone, 5, 0}, {sim::EventKind::milestone2, 2, 612}});
    const std::vector<ui::ResolvedMessage> m = a.queued_messages();
    REQUIRE(m.size() == 2);
    CHECK(m[0].lines.front() == "KAPITAL UEBER 5 MILLIARDEN");
    CHECK(m[0].portrait == 30);
    CHECK(m[0].variant == 1);  // speaker 0x46F = own text, secretary variant 1
    CHECK(m[1].lines.front() == "STRECKE 500 EINHEITEN");
}

TEST_CASE("a game loaded before the first new game of the run has no annual report (DS:0x255A)", "[app][news]") {
    Fixture fx;
    for (const bool fix : {false, true}) {
        INFO("fix " << fix);
        {
            app::Settings s;
            s.rules.fix.report_after_load = fix;
            app::GameApp a(fx.resources(), fx.config(), s);
            a.set_canvas({640, 480});
            REQUIRE(a.new_game(0));
            CHECK_FALSE(a.session()->state().new_game_setup);
            REQUIRE(a.save_slot(1));
        }
        app::GameApp b(fx.resources(), fx.config(), app::Settings{});
        b.set_canvas({640, 480});
        REQUIRE(b.load_slot(1));
        CHECK(b.session()->state().new_game_setup == !fix);  // the game's own options (sidecar) decide
        REQUIRE(b.new_game(0));
        REQUIRE(b.load_slot(1));
        CHECK_FALSE(b.session()->state().new_game_setup);
    }
}

TEST_CASE("session: the news memory goes into CI/CE/CJ and comes back on load; the rest is reset (saves.md 10)",
          "[app][session][news]") {
    const fs::path root = temp_dir("session-news");
    const fs::path map = write_map(root);
    const world::GameTables tables = market_tables();
    auto s = app::GameSession::new_game(map, 1, &tables);
    REQUIRE(s->city() != nullptr);
    auto& nw = const_cast<sim::city::City*>(s->city())->state.news;  // NOLINT(*-const-cast): test set-up
    nw.ci(0x50) = 3;
    nw.ce(7) = 2;
    nw.cj(9) = static_cast<std::uint8_t>(nw.cj(9) | 0x80U);
    nw.cj(0x20) = 0x5A;
    nw.cj(3) = static_cast<std::uint8_t>(nw.cj(3) | 0x80U);
    nw.ce(3) = 1;
    nw.ce(149) = 9;
    nw.pool(5, 2) = 0x47;  // group 1, cooldown 7: not saved
    nw.group[1] = 2;
    nw.flag[0x2556 - 0x253D] = 1;
    s->state().flag_bank_closed = true;
    REQUIRE(s->save(root / "SAV01").ok());
    const auto ci = read_bytes(root / "SAV01" / "CI.DAT");
    const auto ce = read_bytes(root / "SAV01" / "CE.DAT");
    const auto cj = read_bytes(root / "SAV01" / "CJ.DAT");
    REQUIRE(ci.size() == 149);
    REQUIRE(ce.size() == 149);
    REQUIRE(cj.size() == 149);
    CHECK(ci[0x50 - 1] == 3);
    CHECK(ce[7 - 1] == 2);
    CHECK(ce[149 - 1] == 9);
    CHECK((cj[9 - 1] & 0x80U) != 0);
    CHECK(cj[0x20 - 1] == 0x5A);

    auto l = app::GameSession::load(root / "SAV01", &tables);
    REQUIRE(l->city() != nullptr);
    const sim::city::News& ln = l->city()->state.news;
    for (unsigned n = 1; n <= sim::city::kNewsIds; ++n) {
        INFO("event " << n);
        CHECK(const_cast<sim::city::News&>(ln).ci(n) == ci[n - 1]);  // NOLINT(*-const-cast): accessor is non-const
        CHECK(const_cast<sim::city::News&>(ln).ce(n) == ce[n - 1]);  // NOLINT(*-const-cast)
        CHECK(const_cast<sim::city::News&>(ln).cj(n) == cj[n - 1]);  // NOLINT(*-const-cast)
    }
    // The pool comes from the EXE tables again, its cooldown cleared.
    // NOLINTNEXTLINE(*-const-cast)
    CHECK((const_cast<sim::city::News&>(ln).pool(5, 2) & 0x3FU) == 0);
    CHECK(ln.group == std::array<std::int8_t, 3>{});
    CHECK(ln.flag[0x2556 - 0x253D] == 0);
    CHECK_FALSE(l->state().flag_bank_closed);
    REQUIRE(l->network() != nullptr);
    CHECK(l->network()->news3_shown);  // the transport model's mirror of CJ[3] bit 7 and CE[3]
    CHECK(l->network()->news3_countdown == 1);
    // Saved again unchanged: byte-identical tables.
    REQUIRE(l->save(root / "SAV02").ok());
    CHECK(read_bytes(root / "SAV02" / "CI.DAT") == ci);
    CHECK(read_bytes(root / "SAV02" / "CE.DAT") == ce);
    CHECK(read_bytes(root / "SAV02" / "CJ.DAT") == cj);
}

namespace {

std::size_t fix_option_count() {
    std::size_t n = 0;
    for (const sim::OptionInfo& o : sim::option_catalogue()) {
        n += o.kind == sim::OptionKind::fix ? 1U : 0U;
    }
    return n;
}

std::size_t fixes_on(const sim::RuleOptions& r) {
    std::size_t n = 0;
    for (const sim::OptionInfo& o : sim::option_catalogue()) {
        n += o.kind == sim::OptionKind::fix && sim::option_flag(r, o) ? 1U : 0U;
    }
    return n;
}

const app::RuleRow* find_row(const std::vector<app::RuleRow>& rows, std::string_view id) {
    for (const app::RuleRow& r : rows) {
        if (r.info != nullptr && r.info->id == id) {
            return &r;
        }
    }
    return nullptr;
}

}  // namespace

TEST_CASE("rule page: every option has a label in both languages and a group", "[app][rules]") {
    std::size_t fixes = 0;
    for (const sim::OptionInfo& o : sim::option_catalogue()) {
        INFO(o.id);
        for (const app::Language lang : {app::Language::de, app::Language::en}) {
            const std::string label = app::rule_option_label(o.id, lang);
            CHECK_FALSE(label.empty());
            CHECK(label.size() <= 26);
            const std::string detail = app::rule_option_detail(o.id, lang);
            CHECK_FALSE(detail.empty());
            for (const std::string& line : app::wrap_text(detail, 54)) {
                CHECK(line.size() <= 54);
            }
        }
        if (o.kind == sim::OptionKind::fix) {
            const std::string_view id = o.id;
            const std::string_view area = id.substr(4, id.find('.', 4) - 4);
            bool found = false;
            for (const app::RuleGroup& g : app::rule_groups()) {
                found = found || g.area == area;
            }
            CHECK(found);
            ++fixes;
        }
    }
    CHECK(fixes == fix_option_count());
}

TEST_CASE("rule page: bug fixes (fix all, none, single toggle) and gameplay tweaks", "[app][rules]") {
    sim::RuleOptions opts;
    app::RulePage fixes(opts, app::Language::en, false, app::RuleMode::fixes);
    // Headings per area, every fix exactly once, no tweak.
    std::size_t fix_rows = 0;
    std::size_t headings = 0;
    for (const app::RuleRow& r : fixes.rows()) {
        headings += r.kind == app::RowKind::heading ? 1U : 0U;
        if (r.info != nullptr) {
            CHECK(r.info->kind == sim::OptionKind::fix);
            CHECK(r.value == "OFF");
            ++fix_rows;
        }
    }
    CHECK(fix_rows == fix_option_count());
    CHECK(fix_rows == 46);
    CHECK(headings == app::rule_groups().size());

    fixes.fix_all();
    CHECK(fixes_on(opts) == fix_option_count());
    CHECK(find_row(fixes.rows(), "fix.market.sell_fee")->value == "ON");
    fixes.clear_all();
    CHECK(opts.vanilla());

    fixes.activate(*find_row(fixes.rows(), "fix.transport.no_self_block"));  // a single toggle
    CHECK(fixes_on(opts) == 1);
    CHECK(opts.fix.no_self_block);
    fixes.activate(*find_row(fixes.rows(), "fix.transport.no_self_block"));
    CHECK(opts.vanilla());

    // Tweaks: a number appears with its switch and is typed in DM (a unit is 10 DM); the range is enforced.
    app::RulePage page(opts, app::Language::en, false, app::RuleMode::tweaks);
    for (const app::RuleRow& r : page.rows()) {
        CHECK(
            (r.info == nullptr ? r.kind == app::RowKind::heading || r.preset : r.info->kind == sim::OptionKind::tweak));
    }
    page.fix_all();  // not a tweak function: no effect
    CHECK(opts.vanilla());
    CHECK(find_row(page.rows(), "tweak.monthly_payment.amount") == nullptr);
    page.activate(*find_row(page.rows(), "tweak.monthly_payment"));
    CHECK(opts.tweak.monthly_payment);
    const auto amount_rows = page.rows();
    const app::RuleRow* amount = find_row(amount_rows, "tweak.monthly_payment.amount");
    REQUIRE(amount != nullptr);
    CHECK(amount->value == "50,000,000 DM");
    page.activate(*amount);
    for (const char c : std::string_view{"2500"}) {
        CHECK(page.key(c));
    }
    CHECK(opts.tweak.monthly_payment_amount == 5'000'000);  // typed digits count on commit (#104)
    CHECK(find_row(page.rows(), "tweak.monthly_payment.amount")->value == "2500_");
    CHECK(page.key(8));
    CHECK_FALSE(page.key('x'));
    page.finish_edit();  // Enter
    CHECK(opts.tweak.monthly_payment_amount == 25);
    CHECK(find_row(page.rows(), "tweak.monthly_payment.amount")->value == "250 DM");
    CHECK(page.hint().empty());
    // Esc restores the value; a commit with nothing typed keeps it.
    page.activate(*find_row(page.rows(), "tweak.monthly_payment.amount"));
    page.key('7');
    page.cancel_edit();
    CHECK_FALSE(page.editing());
    CHECK(opts.tweak.monthly_payment_amount == 25);
    page.activate(*find_row(page.rows(), "tweak.monthly_payment.amount"));
    page.finish_edit();
    CHECK(opts.tweak.monthly_payment_amount == 25);
    page.activate(*find_row(page.rows(), "tweak.higher_loan_limit"));
    page.activate(*find_row(page.rows(), "tweak.higher_loan_limit.percent"));
    for (const char c : std::string_view{"99999"}) {
        page.key(c);
    }
    page.finish_edit();
    CHECK(opts.tweak.loan_limit_percent == 1000);  // clamped to the catalogue's range, with a hint
    CHECK(page.hint() == "VALUE KEPT WITHIN 1 % TO 1000 %");
    page.clear_all();
    CHECK(opts.vanilla());

    // Fixes and tweaks pages leave each other's options alone.
    opts.tweak.no_tax = true;
    fixes.fix_all();
    fixes.clear_all();
    CHECK(opts.tweak.no_tax);

    // A running game's page (#148): no Fix all, a locked rule stays, a free one toggles.
    sim::RuleOptions fixed;
    app::RulePage ro(fixed, app::Language::de, true, app::RuleMode::fixes);
    ro.fix_all();
    ro.activate(*find_row(ro.rows(), "fix.market.stock_base_prices"));
    CHECK(fixed.vanilla());
    ro.activate(*find_row(ro.rows(), "fix.economy.saturating_cash"));
    CHECK(fixed.fix.saturating_cash);
}

TEST_CASE("rule page: the Endlosspiel preset switches the four game-end tweaks (#58)", "[app][rules][endless]") {
    const auto preset = [](const std::vector<app::RuleRow>& rows) -> const app::RuleRow* {
        for (const app::RuleRow& r : rows) {
            if (r.id == app::kPresetEndless) {
                return &r;
            }
        }
        return nullptr;
    };
    sim::RuleOptions opts;
    app::RulePage page(opts, app::Language::de, false, app::RuleMode::tweaks);
    const std::vector<app::RuleRow> rows = page.rows();
    const app::RuleRow* row = preset(rows);
    REQUIRE(row != nullptr);
    CHECK(row->label == app::to_game_text("Endlosspiel"));
    CHECK_FALSE(page.on(*row));
    // The preset heads the "Spielende" group, followed by the game ends there; no bankruptcy and no takeover sit in
    // MOGELN since #179, the preset still switches all four.
    const auto at = static_cast<std::size_t>(row - rows.data());
    REQUIRE(at >= 1);
    CHECK(rows[at - 1].kind == app::RowKind::heading);
    CHECK(rows[at - 1].label == app::to_game_text("Spielende"));
    for (std::size_t k = 0; k < 2; ++k) {
        REQUIRE(rows[at + 1 + k].info != nullptr);
        CHECK(rows[at + 1 + k].info->id == std::array<std::string_view, 2>{"tweak.no_win", "tweak.no_year_limit"}[k]);
    }
    CHECK_FALSE(app::rule_acts_at_new_game_only(app::kPresetEndless));
    CHECK_FALSE(app::rule_option_detail(app::kPresetEndless, app::Language::en).empty());

    page.activate(*row);
    CHECK(sim::endless_game(opts));
    CHECK(page.on(*preset(page.rows())));
    CHECK(preset(page.rows())->value == app::text(app::Text::on, app::Language::de));
    page.activate(*find_row(page.rows(), "tweak.no_takeover"));  // one switch off: the preset shows OFF
    CHECK_FALSE(page.on(*preset(page.rows())));
    page.activate(*preset(page.rows()));  // ON again: all four
    CHECK(sim::endless_game(opts));
    page.activate(*preset(page.rows()));  // OFF: all four off
    CHECK(opts.vanilla());

    // Read-only (a running game): the preset does not change the game's rules.
    sim::RuleOptions running;
    app::RulePage ro(running, app::Language::en, true, app::RuleMode::tweaks);
    ro.activate(*preset(ro.rows()));
    CHECK(running.vanilla());
}

TEST_CASE("fixes profile: round trip, new fixes follow all, migration of an old Fix all", "[app][rules][settings]") {
    const fs::path dir = temp_dir("fixes-profile");
    bool found = false;

    // Page buttons set the profile; a single toggle makes it custom.
    sim::RuleOptions opts;
    app::FixesProfile profile = app::FixesProfile::custom;
    app::RulePage page(opts, app::Language::en, false, app::RuleMode::fixes, &profile);
    page.fix_all();
    CHECK(profile == app::FixesProfile::all);
    page.clear_all();
    CHECK(profile == app::FixesProfile::none);
    page.activate(*find_row(page.rows(), "fix.market.sell_fee"));
    CHECK(profile == app::FixesProfile::custom);

    // Round trip of each profile.
    for (const app::FixesProfile p : {app::FixesProfile::all, app::FixesProfile::none, app::FixesProfile::custom}) {
        app::Settings s;
        s.fixes_profile = p;
        app::apply_fixes_profile(s.rules, p);
        REQUIRE(app::save_settings(dir / "p.json", s, nullptr));
        CHECK(app::load_settings(dir / "p.json", found) == s);
    }

    // A fix the file does not list (added by a later version) is on with "all", off with "custom".
    std::string keys;
    for (const sim::OptionInfo& info : sim::option_catalogue()) {
        if (info.kind == sim::OptionKind::fix && info.id != "fix.construction.super_project_cost") {
            keys += std::string{keys.empty() ? "" : ","} + "\"" + std::string{info.id} + "\":true";
        }
    }
    const auto write = [&](const char* name, const std::string& profile_json) {
        std::ofstream(dir / name) << "{" << profile_json << "\"rules\":{" << keys << "}}";
        return app::load_settings(dir / name, found);
    };
    const app::Settings all = write("all.json", R"("fixes_profile":"all",)");
    CHECK(all.fixes_profile == app::FixesProfile::all);
    CHECK(all.rules.fix.super_project_cost);
    CHECK(fixes_on(all.rules) == fix_option_count());
    const app::Settings custom = write("custom.json", R"("fixes_profile":"custom",)");
    CHECK_FALSE(custom.rules.fix.super_project_cost);
    CHECK(fixes_on(custom.rules) == fix_option_count() - 1);

    // Migration: no profile, a long list of fixes all on = an old Fix all.
    const app::Settings migrated = write("old.json", "");
    CHECK(migrated.fixes_profile == app::FixesProfile::all);
    CHECK(migrated.rules.fix.super_project_cost);
    // A few hand-picked fixes stay custom.
    {
        std::ofstream(dir / "few.json") << R"({"rules":{"fix.market.sell_fee":true,"fix.news.summer_mask":true}})";
    }
    const app::Settings few = app::load_settings(dir / "few.json", found);
    CHECK(few.fixes_profile == app::FixesProfile::custom);
    CHECK(fixes_on(few.rules) == 2);
}

TEST_CASE("fixes profile: a Classic run ignores the profile and gives it back to the file", "[app][rules][classic]") {
    app::Settings s;
    s.fixes_profile = app::FixesProfile::all;
    app::apply_fixes_profile(s.rules, s.fixes_profile);
    const app::Settings stored = s;
    // The canvas part alone (--classic sets it first) touches neither.
    app::apply_classic_run(s.extras);
    CHECK(s.fixes_profile == app::FixesProfile::all);
    CHECK(s.rules == stored.rules);
    // The whole run (#87): vanilla rules, the profile does not switch fixes on again.
    app::apply_classic_run(s);
    CHECK(s.rules.vanilla());
    CHECK(s.fixes_profile == app::FixesProfile::none);
    CHECK(app::apply_fixes_profile(s.rules, s.fixes_profile) == 0);
    // Before writing: the stored profile and fixes come back.
    app::keep_stored_classic_choice(s, stored);
    CHECK(s.fixes_profile == app::FixesProfile::all);
    CHECK(fixes_on(s.rules) == fix_option_count());
}

TEST_CASE("station rails (#116): stored in openA4.json, off in a Classic run, given back to the file",
          "[app][settings][classic][rails]") {
    const fs::path dir = temp_dir("station_rails_settings");
    app::Settings s;
    CHECK_FALSE(s.extras.station_rails);  // off by default: the original
    s.extras.station_rails = true;
    std::string error;
    REQUIRE(app::save_settings(dir / "openA4.json", s, &error));
    bool found = false;
    app::Settings loaded = app::load_settings(dir / "openA4.json", found);
    REQUIRE(found);
    CHECK(loaded.extras.station_rails);
    const app::Settings stored = loaded;
    app::apply_classic_run(loaded);
    CHECK_FALSE(loaded.extras.station_rails);
    app::keep_stored_classic_choice(loaded, stored);
    CHECK(loaded.extras.station_rails);
}

namespace {

// The open rule page (#103): row index of option `id`, and the centre of a part of a row (0 heading, 1 EIN or the value
// field, 2 AUS) or of a tool button, in canvas pixels. The part must be in view.
std::size_t rule_row(const app::GameApp& a, std::string_view id) {
    const app::RuleWindow* w = a.rule_window();
    REQUIRE(w != nullptr);
    std::size_t i = 0;
    while (i < w->rows().size() && w->rows()[i].id != id) {
        ++i;
    }
    INFO("rule " << id);
    REQUIRE(i < w->rows().size());
    return i;
}

render::Point centre_of(const app::GameApp& a, render::Rect r) {
    REQUIRE(r.h > 0);
    const render::Rect win = a.window_rect();
    return {win.x + r.x + r.w / 2, win.y + r.y + r.h / 2};
}

// Scrolls the open rule page with the wheel until rule `id` is wholly in view (heading and buttons).
void show_rule(app::GameApp& a, std::string_view id) {
    const std::size_t row = rule_row(a, id);
    const render::Rect win = a.window_rect();
    const render::Point inside{win.x + 100, win.y + 100};
    const auto shown = [&] {
        const app::RuleWindow::RowBoxes b = a.rule_window()->row_boxes(row);
        return b.heading.h == 13 && b.left.h == 18;
    };
    if (!shown()) {
        a.wheel(0, 1000, false, inside);  // to the top, then down stop by stop
    }
    for (int i = 0; i < 100 && !shown(); ++i) {
        a.wheel(0, -1, false, inside);
    }
    REQUIRE(shown());
}

render::Point rule_at(app::GameApp& a, std::string_view id, int part) {
    show_rule(a, id);
    const app::RuleWindow::RowBoxes b = a.rule_window()->row_boxes(rule_row(a, id));
    return centre_of(a, part == 0 ? b.heading : (part == 1 ? b.left : b.right));
}

render::Point rule_button(const app::GameApp& a, std::int32_t id) {
    return centre_of(a, a.rule_window()->button_box(id));
}

void key(app::GameApp& a, char c) {
    a.input().key({.key = ui::Key::character, .ch = c});
    a.frame(0);
}

}  // namespace

TEST_CASE("rule pages: the legend follows the mouse; a click on a heading or I pins a rule (#103)",
          "[app][rules][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    click(a, menu_item(3));  // Patches
    REQUIRE(a.window_name() == "rules");
    const app::RuleWindow& w = *a.rule_window();
    const std::size_t first = rule_row(a, "fix.economy.saturating_cash");
    const std::string label = app::to_small_text(w.rows()[first].label);
    const std::string hint = app::to_small_text(app::text(app::Text::rules_hint_new, a.language()));
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(w.legend().front() == hint);  // nothing under the mouse: the page's hint
    a.input().mouse_move(rule_at(a, "fix.economy.saturating_cash", 0));
    a.frame(0);
    CHECK(w.hovered() == static_cast<int>(first));
    REQUIRE(w.legend().size() > 2);
    CHECK(w.legend()[0] == label);
    CHECK(w.legend()[1].starts_with("ORIGINAL"));
    a.input().mouse_move(rule_at(a, "fix.economy.saturating_cash", 2));  // its AUS button: still that rule
    a.frame(0);
    CHECK(w.legend()[0] == label);
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(w.legend().front() == hint);
    // A click on the heading pins it (the rule stays off), a second one releases it.
    click(a, rule_at(a, "fix.economy.saturating_cash", 0));
    CHECK(w.pinned() == static_cast<int>(first));
    CHECK(a.new_game_rules().vanilla());
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(w.legend()[0] == label);
    click(a, rule_at(a, "fix.economy.saturating_cash", 0));
    CHECK(w.pinned() == -1);
    // Keys: N / B pick the next / previous rule (from the last one clicked), I pins it.
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(w.selected() == static_cast<int>(first));
    key(a, 'n');
    key(a, 'i');
    CHECK(w.pinned() == static_cast<int>(rule_row(a, "fix.economy.stop_upkeep_size")));
    key(a, 'b');
    key(a, 'i');
    CHECK(w.pinned() == static_cast<int>(first));
}

TEST_CASE("Spielregeln: MOGELN / CHEATS is the last group, the page lists the same rule keys (#179)", "[app][rules]") {
    // Every tweak switch (numbers show below their switch when it is on), the preset and the remake extras.
    sim::RuleOptions opts;
    std::set<std::string> expected{std::string{app::kPresetEndless},     std::string{app::kExtraAutoConnect},
                                   std::string{app::kExtraStationRails}, std::string{app::kExtraProjectMap},
                                   std::string{app::kExtraBuildOver},    std::string{app::kExtraSpBuildOver},
                                   std::string{app::kExtraReserve}};
    for (const sim::OptionInfo& o : sim::option_catalogue()) {
        if (o.id.starts_with("tweak.")) {
            expected.insert(std::string{o.id});
            if (o.is_switch()) {
                sim::set_option(opts, o.id, true);
            }
        }
    }
    for (const app::Language lang : {app::Language::de, app::Language::en}) {
        CAPTURE(app::language_code(lang));
        app::Extras ex;
        const app::RulePage page(opts, lang, false, app::RuleMode::tweaks, nullptr, &ex);
        const std::vector<app::RuleRow> rows = page.rows();
        std::set<std::string> listed;
        std::vector<std::string> groups;
        std::vector<std::string> last;  // the switches of the last group, in order
        for (const app::RuleRow& r : rows) {
            if (r.kind == app::RowKind::heading) {
                groups.push_back(r.label);
                last.clear();
            } else if (!r.id.empty()) {
                CHECK(listed.insert(std::string{r.id}).second);  // each key once
                if (r.kind != app::RowKind::number) {
                    last.push_back(std::string{r.id});
                }
            }
        }
        CHECK(listed == expected);
        REQUIRE_FALSE(groups.empty());
        CHECK(groups.back() == app::to_game_text(lang == app::Language::de ? "Mogeln" : "Cheats"));
        CHECK(std::ranges::count(groups, app::to_game_text(lang == app::Language::de ? "Börse" : "Stock market")) == 0);
        // The construction tweaks are split into lines and buildings (owner decision 2026-12-07), no old BAU group.
        CHECK(std::ranges::count(groups, app::to_game_text(lang == app::Language::de ? "Strecken" : "Routes")) == 1);
        CHECK(std::ranges::count(groups, app::to_game_text(lang == app::Language::de ? "Gebäude" : "Buildings")) == 1);
        CHECK(std::ranges::count(groups, app::to_game_text(lang == app::Language::de ? "Bau" : "Construction")) == 0);
        CHECK(last == std::vector<std::string>{"tweak.monthly_payment", "tweak.start_capital",
                                               "tweak.higher_loan_limit", "tweak.no_tax", "tweak.no_bankruptcy",
                                               "tweak.no_takeover"});
    }
}

TEST_CASE("rule pages in a running game: a click on a heading pins its description, marked light blue (#177)",
          "[app][rules][ui]") {
    // As the owner plays: 960 x 540, a running game, press and release in separate frames after the mouse came to rest
    // on the heading, then the mouse leaves the window. Free and locked rules alike.
    const render::Size c{960, 540};
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.set_canvas(c);
    a.frame(0);
    const render::Point away{8, 100};  // the left panel, outside the page
    const auto press_at = [&](render::Point p) {
        a.input().mouse_move(p);
        a.frame(0);
        a.input().mouse_button(ui::Button::left, true);
        a.frame(0);
        a.input().mouse_button(ui::Button::left, false);
        a.frame(0);
    };
    const std::map<std::string_view, std::string_view> other{
        {"tweak.bank_always_open", "tweak.no_tax"},
        {"tweak.start_capital", "tweak.monthly_payment"},
        {"fix.economy.leap_day_loans", "fix.economy.keep_tax_on_load"}};
    for (const auto& [page, id] :
         {std::pair{ui::system_menu::gameplay_tweaks, std::string_view{"tweak.bank_always_open"}},
          std::pair{ui::system_menu::gameplay_tweaks, std::string_view{"tweak.start_capital"}},
          std::pair{ui::system_menu::bug_fixes, std::string_view{"fix.economy.leap_day_loans"}}}) {
        CAPTURE(page, id);
        a.press(page);
        REQUIRE(a.window_name() == "rules");
        a.input().mouse_move(away);
        a.frame(0);
        const app::RuleWindow& w = *a.rule_window();
        const std::size_t row = rule_row(a, id);
        const std::string label = app::to_small_text(w.rows()[row].label);
        // The page hint says how to pin.
        CHECK(w.legend().front() == app::to_small_text(app::text(app::Text::rules_hint_running, a.language())));
        press_at(rule_at(a, id, 0));
        CHECK(w.pinned() == static_cast<int>(row));
        a.input().mouse_move(away);
        a.frame(0);
        CHECK(w.hovered() == -1);
        REQUIRE_FALSE(w.legend().empty());
        CHECK(w.legend()[0].starts_with(label));
        // The pinned heading is filled light blue (unlike the yellow hover), also with the mouse away.
        const render::Rect win = a.window_rect();
        const app::RuleWindow::RowBoxes b = w.row_boxes(row);
        CHECK(a.framebuffer().at({win.x + b.heading.x + 2, win.y + b.heading.y + 2}) == std::uint8_t{0x9B});
        // The pin holds while the mouse passes another rule.
        a.input().mouse_move(rule_at(a, other.at(id), 0));
        a.frame(0);
        CHECK(w.hovered() == static_cast<int>(rule_row(a, other.at(id))));
        CHECK(w.legend()[0].starts_with(label));
        // A second click releases it: no pin, no light blue (the legend keeps the last chosen rule for N / B / I).
        press_at(rule_at(a, id, 0));
        CHECK(w.pinned() == -1);
        a.input().mouse_move(away);
        a.frame(0);
        const app::RuleWindow::RowBoxes released = w.row_boxes(row);
        CHECK(a.framebuffer().at({win.x + released.heading.x + 2, win.y + released.heading.y + 2}) !=
              std::uint8_t{0x9B});
        a.input().key({.key = ui::Key::escape});
        a.frame(0);
        REQUIRE_FALSE(a.window_open());
    }
}

TEST_CASE("rule pages: the look of Optionen, EIN / AUS, ALLES EIN / AUS, new game stores options by id",
          "[app][rules][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    CHECK(a.new_game_rules().vanilla());  // a fresh install: everything off

    click(a, menu_item(3));  // Patches
    REQUIRE(a.window_name() == "rules");
    a.input().mouse_move({620, 470});
    a.frame(0);
    const render::Framebuffer8& fb = a.framebuffer();
    const render::Rect win = a.window_rect();
    CHECK(win.w == 428);  // Optionen's width with its scroll column
    CHECK(fb.at({win.x, win.y}) == ui::colour::black);
    CHECK(fb.at({win.x + 1, win.y + 1}) == ui::colour::dark);
    // A rule: the white heading bar with a grey outline, below it EIN (grey) and AUS (green: the rule is off) splitting
    // its column (two columns of 194, #147).
    const app::RuleWindow::RowBoxes b = a.rule_window()->row_boxes(rule_row(a, "fix.economy.saturating_cash"));
    CHECK(fb.at({win.x + b.heading.x, win.y + b.heading.y}) == ui::colour::grey);
    CHECK(fb.at({win.x + b.heading.x + 2, win.y + b.heading.y + 1}) == ui::colour::white);
    CHECK(b.heading.w == 194);
    CHECK(b.left.w + b.right.w + 1 == 194);
    CHECK(b.heading.x == 8);  // the first rule of a group starts the left column, the next one is right of it
    CHECK(a.rule_window()->row_boxes(rule_row(a, "fix.economy.stop_upkeep_size")).heading.x == 206);
    CHECK(fb.at({win.x + b.left.x + 2, win.y + b.left.y + 2}) == ui::colour::grey);
    CHECK(fb.at({win.x + b.right.x + 2, win.y + b.right.y + 2}) == 0xCB);
    const render::Rect all_on = a.rule_window()->button_box(app::RuleWindow::kAllOn);
    CHECK(fb.at({win.x + all_on.x + 2, win.y + all_on.y + 2}) == ui::colour::grey);

    // EIN, ALLES EIN, ALLES AUS.
    click(a, rule_at(a, "fix.economy.saturating_cash", 1));
    CHECK(fixes_on(a.new_game_rules()) == 1);
    CHECK(a.new_game_rules().fix.saturating_cash);
    CHECK(a.settings().rules == a.new_game_rules());  // remembered as the default of the next run
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(fb.at({win.x + b.left.x + 2, win.y + b.left.y + 2}) == 0xCB);
    {
        app::GameApp again(fx.resources(), fx.config(), a.settings());
        CHECK(again.new_game_rules().fix.saturating_cash);
    }
    click(a, rule_at(a, "fix.economy.saturating_cash", 1));  // EIN again: stays on
    CHECK(a.new_game_rules().fix.saturating_cash);
    click(a, rule_button(a, app::RuleWindow::kAllOn));
    CHECK(fixes_on(a.new_game_rules()) == fix_option_count());
    CHECK(a.settings().fixes_profile == app::FixesProfile::all);
    click(a, rule_button(a, app::RuleWindow::kAllOff));
    CHECK(a.new_game_rules().vanilla());
    // Keyboard: '+' and '-' scroll the list.
    key(a, '+');
    CHECK(a.rule_window()->offset() > 0);
    key(a, '-');
    CHECK(a.rule_window()->offset() == 0);
    click(a, rule_button(a, app::RuleWindow::kAllOn));  // ALLES EIN; OK returns to the System menu
    click(a, rule_button(a, app::RuleWindow::kOk));
    CHECK_FALSE(a.window_open());
    CHECK(a.menu_open());

    // The tweaks page: a switch, ALLES AUS resets it and leaves the fixes alone.
    click(a, menu_item(4));  // Spielregeln
    REQUIRE(a.window_name() == "rules");
    click(a, rule_at(a, "tweak.bank_always_open", 1));
    CHECK(a.new_game_rules().tweak.bank_always_open);
    click(a, rule_button(a, app::RuleWindow::kAllOff));
    CHECK_FALSE(a.new_game_rules().tweak.bank_always_open);
    CHECK(fixes_on(a.new_game_rules()) == fix_option_count());  // the fixes stay
    click(a, rule_button(a, app::RuleWindow::kOk));
    CHECK_FALSE(a.window_open());
    CHECK(a.menu_open());

    // New game with the chosen options: the session and the sidecar carry them by id.
    CHECK(a.new_game(0));
    REQUIRE(a.session() != nullptr);
    CHECK(a.session()->rules().fix.saturating_cash);
    CHECK_FALSE(a.session()->rules().vanilla());
    CHECK(a.save_slot(1));
    std::ifstream in(fx.root / "user" / "saves" / "SAV01" / "OPENA4.JSON");
    const std::string json((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(json.find("\"fix.economy.saturating_cash\": true") != std::string::npos);
    CHECK(json.find("\"fix.transport.no_self_block\": true") != std::string::npos);
    CHECK(json.find("\"vanilla\": false") != std::string::npos);

    // Running game: the pages have OK only, and a rule that may change mid-game changes the running game at once
    // (#148).
    alt_key(a, 's');
    click(a, menu_item(4));  // Patches
    a.frame(0);
    REQUIRE(a.window_name() == "rules");
    CHECK(a.rule_window()->button_box(app::RuleWindow::kAllOn).w == 0);
    const std::string hash = a.session()->rules_hash();
    const std::size_t journaled = a.session()->simulation().journal().size();
    click(a, rule_at(a, "fix.economy.saturating_cash", 2));
    CHECK_FALSE(a.session()->rules().fix.saturating_cash);  // AUS: the running game follows
    CHECK(a.session()->rules_hash() != hash);
    CHECK(a.settings().rules.fix.saturating_cash);  // the next new game's choice stays
    // ... through a set_rule command in the journal (replays carry it), one per change.
    const auto& journal = a.session()->simulation().journal();
    REQUIRE(journal.size() == journaled + 1);
    const auto* sent = std::get_if<sim::cmd::SetRule>(&journal.back().command);
    REQUIRE(sent != nullptr);
    CHECK(sent->option == sim::option_key("fix.economy.saturating_cash"));
    CHECK(sent->value == 0);
    click(a, rule_at(a, "fix.economy.saturating_cash", 2));  // AUS again: no change, no command
    CHECK(a.session()->simulation().journal().size() == journaled + 1);
    click(a, rule_at(a, "fix.economy.saturating_cash", 1));
    CHECK(a.session()->rules().fix.saturating_cash);
    CHECK(a.session()->rules_hash() == hash);
    CHECK(a.session()->simulation().journal().size() == journaled + 2);
    click(a, rule_button(a, app::RuleWindow::kOk));
    CHECK_FALSE(a.window_open());
}

TEST_CASE("rule pages in a running game: locked rules are dimmed, take no clicks and say why (#148)",
          "[app][rules][ui]") {
    // Every option has a decision; a number follows its switch; exactly these never change in a running game (the
    // `unless_*` ones depend on the game's state, cmd::rule_lock).
    const std::array<std::string_view, 3> locked{"tweak.start_capital", "tweak.real_time_rng",
                                                 "fix.market.stock_base_prices"};
    for (const sim::OptionInfo& o : sim::option_catalogue()) {
        CAPTURE(o.id);
        const std::string_view sw = o.is_switch() ? o.id : o.parent;
        const bool expect = std::ranges::find(locked, sw) != locked.end();
        CHECK(sim::mid_game_locked(sim::option_mid_game(o.id)) == expect);
        CHECK(sim::mid_game_note(sim::option_mid_game(o.id)).starts_with(expect ? "no: " : "yes"));
    }
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.press(ui::system_menu::gameplay_tweaks);
    REQUIRE(a.window_name() == "rules");
    a.input().mouse_move({620, 470});
    a.frame(0);
    const render::Rect win = a.window_rect();
    const render::Framebuffer8& fb = a.framebuffer();
    const app::RuleWindow& w = *a.rule_window();
    REQUIRE(w.rows()[rule_row(a, "tweak.start_capital")].locked);
    REQUIRE_FALSE(w.rows()[rule_row(a, "tweak.no_tax")].locked);
    REQUIRE_FALSE(w.rows()[rule_row(a, app::kExtraBuildOver)].locked);
    // Greyed (#168): the glyphs keep their shape, only their colours change. The locked rule's bar stays white with its
    // ink (title, NEUES SPIEL badge box) dark grey; the buttons are flat (the interior colour, grey outline), the
    // chosen AUS pale green with a green outline; no black is left. The free rule's bar and buttons are untouched.
    constexpr std::uint8_t kGreyInk = 0xC7;
    constexpr std::uint8_t kPaleGreen = 0xB0;
    constexpr std::uint8_t kGreen = 0xCB;
    show_rule(a, "tweak.start_capital");  // MOGELN, the last group (#179); the free monthly payment is the row above
    const app::RuleWindow::RowBoxes start = w.row_boxes(rule_row(a, "tweak.start_capital"));
    const app::RuleWindow::RowBoxes tax = w.row_boxes(rule_row(a, "tweak.monthly_payment"));
    REQUIRE(tax.heading.h == 13);
    const auto px = [&](render::Rect r, std::int32_t dx, std::int32_t dy) {
        return fb.at({win.x + r.x + dx, win.y + r.y + dy});
    };
    const auto count = [&](render::Rect r, std::uint8_t colour) {
        int n = 0;
        for (std::int32_t dy = 0; dy < r.h; ++dy) {
            for (std::int32_t dx = 0; dx < r.w; ++dx) {
                n += px(r, dx, dy) == colour ? 1 : 0;
            }
        }
        return n;
    };
    CHECK(px(start.heading, 20, 1) == ui::colour::white);
    CHECK(px(start.heading, 21, 1) == ui::colour::white);
    CHECK(count(start.heading, kGreyInk) > 100);  // title and badge box
    CHECK(count(start.heading, ui::colour::white) > 100);
    for (const render::Rect r : {start.heading, start.left, start.right}) {
        CHECK(count(r, ui::colour::black) == 0);
    }
    CHECK(px(start.left, 4, 3) == ui::colour::light_grey);
    CHECK(px(start.left, 0, 0) == ui::colour::grey);
    CHECK(count(start.left, kGreyInk) > 0);  // EIN
    CHECK(px(start.right, 4, 3) == kPaleGreen);
    CHECK(px(start.right, 0, 0) == kGreen);
    CHECK(count(start.right, kGreyInk) > 0);  // AUS
    CHECK(count(start.right, ui::colour::white) == 0);
    CHECK(px(tax.heading, 20, 1) == ui::colour::white);
    CHECK(px(tax.right, 4, 3) == kGreen);
    CHECK(count(tax.heading, kGreyInk) == 0);
    // No clicks: EIN of the locked rule leaves it off; the free one switches the running game.
    click(a, rule_at(a, "tweak.start_capital", 1));
    CHECK_FALSE(a.session()->rules().tweak.start_capital);
    click(a, rule_at(a, "tweak.no_tax", 1));
    CHECK(a.session()->rules().tweak.no_tax);
    CHECK_FALSE(a.new_game_rules().tweak.no_tax);  // the next new game's choice is not touched
    // A lock of the game's state (#148): 64-bit money on is free; off is locked while the money needs it.
    click(a, rule_at(a, "tweak.cash_64bit", 1));
    REQUIRE(a.session()->rules().tweak.cash_64bit);
    a.session()->state().cash = 3'000'000'000;
    a.input().mouse_move(rule_at(a, "tweak.no_tax", 0));  // the page redraws when the hovered rule changes
    a.frame(0);
    a.input().mouse_move(rule_at(a, "tweak.cash_64bit", 0));
    a.frame(0);
    CHECK(a.rule_window()->rows()[rule_row(a, "tweak.cash_64bit")].locked);
    const std::vector<std::string> money = a.rule_window()->legend();
    REQUIRE(money.size() > 2);
    CHECK(money[1].starts_with(app::to_small_text(app::text(app::Text::rule_locked, a.language())).substr(0, 20)));
    const std::size_t journaled = a.session()->simulation().journal().size();
    click(a, rule_at(a, "tweak.cash_64bit", 2));
    CHECK(a.session()->rules().tweak.cash_64bit);
    CHECK(a.session()->simulation().journal().size() == journaled);  // a locked rule sends nothing
    a.session()->state().cash = 1'000;
    a.input().mouse_move(rule_at(a, "tweak.no_tax", 0));
    a.frame(0);
    CHECK_FALSE(a.rule_window()->rows()[rule_row(a, "tweak.cash_64bit")].locked);
    // The legend says why, right below the rule's name.
    a.input().mouse_move(rule_at(a, "tweak.start_capital", 0));
    a.frame(0);
    const std::vector<std::string> legend = a.rule_window()->legend();
    REQUIRE(legend.size() > 2);
    CHECK(legend[1].starts_with(app::to_small_text(app::text(app::Text::rule_locked, a.language())).substr(0, 20)));
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
    CHECK_FALSE(a.window_open());
    // For a new game (the title, the new-game setup) the same rule is editable.
    sim::RuleOptions opts;
    app::RulePage page(opts, app::Language::de, false, app::RuleMode::tweaks);
    const std::vector<app::RuleRow> rows = page.rows();
    const auto it = std::ranges::find(rows, std::string_view{"tweak.start_capital"}, &app::RuleRow::id);
    REQUIRE(it != rows.end());
    CHECK_FALSE(it->locked);
    page.activate(*it);
    CHECK(opts.tweak.start_capital);
}

TEST_CASE("Modern locked rules are drawn at 30 % opacity over the interior, Classic keeps the grey look (#209)",
          "[app][rules][ui][pixels]") {
    // A ramp palette: entry i = (i, i, i), so a blend's expected index is its rounded value.
    const formats::Palette ramp = formats::greyscale_palette();
    const auto run = [&](bool classic) {  // the Classic page has no tweaks entry: its old grey look is the test above
        Fixture fx;
        app::AppResources res = fx.resources();
        res.palettes = [&ramp](const std::string& /*file*/, int /*bank*/) { return &ramp; };
        app::Settings settings;
        settings.extras.classic_canvas = classic;
        app::GameApp a(res, fx.config(), settings);
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        a.press(ui::system_menu::gameplay_tweaks);
        REQUIRE(a.window_name() == "rules");
        a.input().mouse_move({620, 470});
        a.frame(0);
        show_rule(a, "tweak.start_capital");
        const render::Rect win = a.window_rect();
        const app::RuleWindow::RowBoxes start = a.rule_window()->row_boxes(rule_row(a, "tweak.start_capital"));
        const auto px = [&](render::Rect r, std::int32_t dx, std::int32_t dy) {
            return a.framebuffer().at({win.x + r.x + dx, win.y + r.y + dy});
        };
        const auto expect = [&](std::uint8_t ink) {
            return static_cast<int>(
                std::lround(ui::kDisabledOpacity * ink + (1.0 - ui::kDisabledOpacity) * ui::colour::light_grey));
        };
        if (classic) {
            CHECK(px(start.heading, 20, 1) == ui::colour::white);  // the dark grey look keeps the bar white
            CHECK(px(start.left, 0, 0) == ui::colour::grey);
        } else {
            // The white bar and the grey EIN button are the normal look at 30 % over the interior.
            CHECK(std::abs(px(start.heading, 20, 1) - expect(ui::colour::white)) <= 1);
            CHECK(std::abs(px(start.left, 0, 0) - expect(ui::colour::grey)) <= 1);
            CHECK(std::abs(px(start.right, 0, 0) - expect(0xCB)) <= 1);
        }
    };
    run(false);
}

TEST_CASE("rule pages: Enter commits a value field and leaves it, Esc restores it (#104)", "[app][rules][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    click(a, menu_item(4));  // Spielregeln
    REQUIRE(a.window_name() == "rules");
    const auto type = [&](std::string_view digits) {
        for (const char c : digits) {
            key(a, c);
        }
    };
    click(a, rule_at(a, "tweak.monthly_payment", 1));
    REQUIRE(a.new_game_rules().tweak.monthly_payment);
    const render::Point amount = rule_at(a, "tweak.monthly_payment.amount", 1);
    click(a, amount);
    type("1234560");
    a.input().key({.key = ui::Key::enter});  // the mouse is still over the field: Enter must not restart it
    a.frame(0);
    CHECK(a.new_game_rules().tweak.monthly_payment_amount == 123'456);
    CHECK(a.settings().rules.tweak.monthly_payment_amount == 123'456);  // remembered
    CHECK(a.window_name() == "rules");
    // Esc while typing restores the value and keeps the page; the next Esc closes it.
    click(a, amount);
    type("9");
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
    CHECK(a.window_name() == "rules");
    CHECK(a.new_game_rules().tweak.monthly_payment_amount == 123'456);
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
    CHECK_FALSE(a.window_open());
}

TEST_CASE("rule pages: only the start capital acts at a new game only and carries the badge (#103, #137)",
          "[app][rules][ui]") {
    for (const sim::OptionInfo& o : sim::option_catalogue()) {
        CAPTURE(o.id);
        CHECK(app::rule_acts_at_new_game_only(o.id) == o.id.starts_with("tweak.start_capital"));
    }
    CHECK_FALSE(app::rule_acts_at_new_game_only(app::kExtraBuildOver));
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    click(a, menu_item(4));  // Spielregeln
    REQUIRE(a.window_name() == "rules");
    a.input().mouse_move({620, 470});
    a.frame(0);
    // The badge: a dark box at the right end of the heading bar, inside it.
    const render::Rect win = a.window_rect();
    show_rule(a, "tweak.start_capital");  // MOGELN (#179); the monthly payment (no badge) is the row above
    const app::RuleWindow::RowBoxes start = a.rule_window()->row_boxes(rule_row(a, "tweak.start_capital"));
    const app::RuleWindow::RowBoxes tax = a.rule_window()->row_boxes(rule_row(a, "tweak.monthly_payment"));
    REQUIRE(tax.heading.h == 13);
    const auto right_end = [&](render::Rect r) { return a.framebuffer().at({win.x + r.x + r.w - 6, win.y + r.y + 2}); };
    CHECK(right_end(start.heading) == ui::colour::black);
    CHECK(right_end(tax.heading) == ui::colour::white);
    a.input().mouse_move(rule_at(a, "tweak.start_capital", 0));
    a.frame(0);
    CHECK(a.rule_window()->legend()[0].ends_with(
        app::to_small_text(app::text(app::Text::rule_new_game_only, a.language()))));
}

TEST_CASE("rule pages layout: two columns without overlaps, every heading fits its bar, the legend every text (#147)",
          "[app][rules][ui]") {
    using app::RuleWindow;
    const std::array<std::string_view, 4> extras{app::kExtraAutoConnect, app::kExtraProjectMap, app::kExtraBuildOver,
                                                 app::kExtraSpBuildOver};
    for (const app::Language lang : {app::Language::de, app::Language::en}) {
        CAPTURE(app::language_code(lang));
        // Every name fits its 194-wide bar in the large label font (no small-font fallback, #176), next to the badge
        // where there is one, and speaks player words (no hex ids).
        const std::string badge = app::to_small_text(app::text(app::Text::rule_new_game_only, lang));
        std::vector<std::string_view> ids(extras.begin(), extras.end());
        for (const sim::OptionInfo& o : sim::option_catalogue()) {
            ids.push_back(o.id);
        }
        for (const std::string_view id : ids) {
            CAPTURE(id);
            const std::string caption = app::to_small_text(app::rule_option_label(id, lang));
            REQUIRE_FALSE(caption.empty());
            const sim::OptionInfo* info = sim::find_option(id);
            const bool badged = app::rule_acts_at_new_game_only(id) && (info == nullptr || info->is_switch());
            const app::RuleHeading h = app::rule_heading(caption, badged ? std::string_view{badge} : "");
            CHECK(h.width <= h.room);
            CHECK(caption.find("0X") == std::string::npos);
            CHECK(app::rule_option_detail(id, lang).find("0x") == std::string::npos);
            CHECK(h.x >= 4);
            CHECK(h.x + h.width <= 4 + h.room);
        }
        for (const app::RuleMode mode : {app::RuleMode::fixes, app::RuleMode::tweaks}) {
            CAPTURE(mode == app::RuleMode::fixes);
            // Every switch on, so every number row is shown too.
            sim::RuleOptions opts;
            for (const sim::OptionInfo& o : sim::option_catalogue()) {
                if (o.is_switch()) {
                    sim::set_option(opts, o.id, true);
                }
            }
            app::Extras ex;
            app::RulePage page(opts, lang, false, mode, nullptr, &ex);
            RuleWindow w(page);
            const render::Size size = w.fit({640, 4000});  // tall enough to show every row at once
            CHECK(size.w == app::kOptionsWidth);           // everything fits: no scroll column (#158)
            REQUIRE_FALSE(w.scrolls());
            std::vector<render::Rect> boxes;
            for (std::size_t i = 0; i < w.rows().size(); ++i) {
                if (w.rows()[i].kind == app::RowKind::heading) {
                    continue;
                }
                CAPTURE(w.rows()[i].id);
                const RuleWindow::RowBoxes b = w.row_boxes(i);
                for (const render::Rect r : {b.heading, b.left, b.right}) {
                    if (r.w == 0) {
                        continue;
                    }
                    CHECK(r.x >= 8);
                    CHECK(r.x + r.w <= 400);
                    CHECK(r.h > 0);
                    for (const render::Rect& q : boxes) {
                        CHECK_FALSE((r.x < q.x + q.w && q.x < r.x + r.w && r.y < q.y + q.h && q.y < r.y + r.h));
                    }
                    boxes.push_back(r);
                }
                CHECK(b.heading.w == 194);
                // The legend shows the whole description: no line cut off, nothing beyond its lines.
                w.hover(RuleWindow::kRowFirst + 3 * static_cast<std::int32_t>(i));
                const std::vector<std::string> legend = w.legend();
                CHECK(legend.size() <= RuleWindow::legend_capacity());
                for (const std::string& line : legend) {
                    CHECK(line.size() <= 64);
                    CHECK_FALSE(line.ends_with("..."));
                }
            }
            w.hover(0);
            CHECK(w.legend().size() <= RuleWindow::legend_capacity());
            CHECK_FALSE(w.legend().back().ends_with("..."));
        }
    }
    // #373: the legend is as tall as the longest description of its own page (Patches or Spielregeln, a new game or a
    // running one), so the rule list keeps the rest; shorter than the global maximum where a page needs less.
    for (const app::RuleMode mode : {app::RuleMode::fixes, app::RuleMode::tweaks}) {
        for (const bool read_only : {false, true}) {
            CAPTURE(mode);
            CAPTURE(read_only);
            const std::size_t lines = RuleWindow::legend_capacity(mode, read_only);
            CHECK(lines <= RuleWindow::legend_capacity());
            CHECK(lines >= 6);
            sim::RuleOptions o;
            for (const sim::OptionInfo& i : sim::option_catalogue()) {
                if (i.is_switch()) {
                    sim::set_option(o, i.id, true);
                }
            }
            app::Extras e;
            for (const app::Language lang : {app::Language::de, app::Language::en}) {
                app::RulePage pg(o, lang, read_only, mode, nullptr, &e);
                RuleWindow rw(pg);
                CHECK(rw.legend_lines() == lines);
                // 640x480: the whole description of every rule is shown, the list keeps at least 8 rows of 36.
                const render::Size small = rw.fit({640, 480});
                CHECK(small.h <= 432);
                for (std::size_t i = 0; i < rw.rows().size(); ++i) {
                    if (rw.rows()[i].kind == app::RowKind::heading) {
                        continue;
                    }
                    rw.hover(RuleWindow::kRowFirst + 3 * static_cast<std::int32_t>(i));
                    CHECK(rw.legend().size() <= lines);
                    for (const std::string& line : rw.legend()) {
                        CHECK_FALSE(line.ends_with("..."));
                    }
                }
                // A taller canvas gives the list more rows, the legend keeps its height.
                const std::int32_t view_small = small.h - (68 + static_cast<std::int32_t>(lines) * 10);
                CHECK(view_small >= 36 * 4);
                const render::Size tall = rw.fit({640, 1000});
                CHECK(tall.h >= small.h);
            }
        }
    }
    {
        // The Patches page needs fewer lines than the old shared maximum, so its list got taller (#373).
        const std::size_t old_shared = RuleWindow::legend_capacity();
        CHECK(RuleWindow::legend_capacity(app::RuleMode::fixes, false) < old_shared);
    }
    // A switch with a number keeps the number's cell free while it is off, so the rules below do not move.
    sim::RuleOptions opts;
    app::RulePage page(opts, app::Language::de, false, app::RuleMode::tweaks);
    const auto heading_y = [&](std::string_view id) {
        RuleWindow w(page);
        w.fit({640, 4000});
        for (std::size_t i = 0; i < w.rows().size(); ++i) {
            if (w.rows()[i].id == id) {
                return w.row_boxes(i).heading.y;
            }
        }
        return -1;
    };
    const std::int32_t off = heading_y("tweak.higher_loan_limit");
    sim::set_option(opts, "tweak.start_capital", true);
    sim::set_option(opts, "tweak.monthly_payment", true);
    CHECK(heading_y("tweak.higher_loan_limit") == off);
    CHECK(off > 0);
}
TEST_CASE("rule pages: the demolish-town switch is a buildings tweak, titled in the large font (#191)",
          "[app][rules]") {
    for (const app::Language lang : {app::Language::de, app::Language::en}) {
        CAPTURE(app::language_code(lang));
        const std::string caption = app::to_small_text(app::rule_option_label("tweak.demolish_town", lang));
        const app::RuleHeading h = app::rule_heading(caption, "");  // fits the large font (#176)
        CHECK(h.width <= h.room);
        sim::RuleOptions opts;
        app::Extras ex;
        const app::RulePage page(opts, lang, false, app::RuleMode::tweaks, nullptr, &ex);
        std::string heading;
        bool found = false;
        for (const app::RuleRow& r : page.rows()) {
            if (r.kind == app::RowKind::heading) {
                heading = r.label;
            } else if (r.id == "tweak.demolish_town") {
                found = true;
                CHECK(heading == app::to_game_text(lang == app::Language::de ? "Gebäude" : "Buildings"));
                CHECK(r.editable);
            }
        }
        CHECK(found);
    }
    CHECK(sim::option_mid_game("tweak.demolish_town") == sim::MidGame::allowed);
}

TEST_CASE("rule pages: the rule-changing extras are on the tweaks page, also in a running game (#101)",
          "[app][rules][settings]") {
    // The page model: grouped tweaks, the four extras in the construction group, labels and info texts in both
    // languages; a running game's page still switches them, "All off" clears them, the fixes page has none.
    sim::RuleOptions opts;
    app::Extras extras;
    const std::array<std::string_view, 4> ids{app::kExtraAutoConnect, app::kExtraProjectMap, app::kExtraBuildOver,
                                              app::kExtraSpBuildOver};
    for (const std::string_view id : ids) {
        for (const app::Language lang : {app::Language::de, app::Language::en}) {
            CHECK_FALSE(app::rule_option_label(id, lang).empty());
            CHECK_FALSE(app::rule_option_detail(id, lang).empty());
        }
    }
    const auto row_of = [](const std::vector<app::RuleRow>& rows, std::string_view id) -> const app::RuleRow* {
        for (const app::RuleRow& r : rows) {
            if (r.id == id) {
                return &r;
            }
        }
        return nullptr;
    };
    app::RulePage running(opts, app::Language::de, true, app::RuleMode::tweaks, nullptr, &extras);
    const std::vector<app::RuleRow> running_rows = running.rows();
    std::size_t tweaks = 0;
    for (const app::RuleRow& r : running_rows) {
        tweaks += r.info != nullptr && r.info->is_switch() ? 1U : 0U;
    }
    std::size_t catalogue_tweaks = 0;
    for (const sim::OptionInfo& o : sim::option_catalogue()) {
        catalogue_tweaks += o.kind == sim::OptionKind::tweak && o.is_switch() ? 1U : 0U;
    }
    CHECK(tweaks == catalogue_tweaks);  // every tweak in some group
    const app::RuleRow* build_over = row_of(running_rows, app::kExtraBuildOver);
    REQUIRE(build_over != nullptr);
    CHECK(build_over->editable);
    CHECK(build_over->label == "hBERBAUEN (SHIFT)");
    running.activate(*build_over);
    CHECK(extras.build_over);
    running.activate(*row_of(running_rows, "tweak.real_time_rng"));  // locked in a running game (#148)
    CHECK(opts.vanilla());
    running.activate(*row_of(running_rows, "tweak.no_tax"));  // may change mid-game
    CHECK(opts.tweak.no_tax);
    sim::set_option(opts, "tweak.no_tax", false);
    app::RulePage page(opts, app::Language::en, false, app::RuleMode::tweaks, nullptr, &extras);
    page.activate(*row_of(page.rows(), app::kExtraAutoConnect));
    CHECK(extras.auto_connect);
    page.clear_all();
    CHECK(extras == app::Extras{});
    app::RulePage fixes(opts, app::Language::en, false, app::RuleMode::fixes, nullptr, &extras);
    CHECK(row_of(fixes.rows(), app::kExtraBuildOver) == nullptr);
    app::RulePage classic(opts, app::Language::en, false, app::RuleMode::tweaks);  // no extras (Classic)
    CHECK(row_of(classic.rows(), app::kExtraBuildOver) == nullptr);

    // Settings: stored under "rule_extras"; a file from before (#101) has them in "extras" and is moved once.
    const fs::path dir = temp_dir("rule-extras");
    bool found = false;
    {
        std::ofstream(dir / "old.json")
            << R"({"extras":{"build_over":true,"auto_connect":true,"smooth_scrolling":true}})";
    }
    app::Settings s = app::load_settings(dir / "old.json", found);
    CHECK(s.extras.build_over);
    CHECK(s.extras.auto_connect);
    CHECK_FALSE(s.extras.project_map);
    CHECK(s.extras.smooth_scrolling);
    REQUIRE(app::save_settings(dir / "old.json", s, nullptr));
    std::ifstream in(dir / "old.json");
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const auto extras_at = text.find("\"extras\"");
    const auto rule_at = text.find("\"rule_extras\"");
    REQUIRE(rule_at != std::string::npos);
    CHECK(text.find("\"build_over\"") > rule_at);  // written under rule_extras only
    CHECK(text.find("\"build_over\"", rule_at) == text.rfind("\"build_over\""));
    CHECK(extras_at != std::string::npos);
    CHECK(app::load_settings(dir / "old.json", found) == s);
}

TEST_CASE("press(info) on the map screen without the System menu opens Spielinfo and returns",
          "[app][info][regression]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    REQUIRE_FALSE(a.menu_open());
    a.press(ui::system_menu::info);
    REQUIRE(a.window_name() == "info");
    for (int i = 0; i < 20; ++i) {  // bounded: a frame must never spin
        a.frame(0);
    }
    CHECK(a.window_name() == "info");
    click(a, {(640 - 352) / 2 + 40, (480 - 168) / 2 + 140 + 0}, ui::Button::right);  // right click = Esc
    CHECK_FALSE(a.window_open());
}

TEST_CASE("an executable other than a known build is explained, not read (#164, #174)", "[app][data]") {
    const std::vector<std::uint8_t> exe{'M', 'Z', 0, 0};
    CHECK_FALSE(world::is_supported_exe(exe));
    const std::string m = app::unsupported_exe_message("GAME/_.EXE", exe);
    CHECK(m.find("is not a program file OpenA4 knows (4 bytes") != std::string::npos);
    CHECK(m.find("German CD") != std::string::npos);
    CHECK(m.find("English floppy") != std::string::npos);
    CHECK(m.find("_.EXE.orig") != std::string::npos);
}

TEST_CASE("press(new_game / load / save) opens the System menu's list windows, on the title and in a game (#171)",
          "[app][flow][press]") {
    namespace sm = ui::system_menu;
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.screen() == app::Screen::title);
    a.press(sm::new_game);
    CHECK(a.list_item() == sm::new_game);
    a.press(sm::load_game);  // the open list closes first
    CHECK(a.list_item() == sm::load_game);
    a.press(sm::save_game);  // no game: SPIEL SICHERN has no box on the title
    CHECK_FALSE(a.list_open());
    CHECK(a.menu_open());

    REQUIRE(a.new_game(0));
    a.frame(0);
    REQUIRE_FALSE(a.menu_open());
    a.press(sm::save_game);  // the System menu opens first, like a click on SYSTEM
    CHECK(a.menu_open());
    CHECK(a.list_item() == sm::save_game);
    a.frame(0);
    CHECK(a.list_item() == sm::save_game);
    click(a, {300, 470}, ui::Button::right);  // right click = Esc: back to the menu
    CHECK_FALSE(a.list_open());
    CHECK(a.menu_open());
    a.press(sm::load_game);
    CHECK(a.list_item() == sm::load_game);
}

TEST_CASE("mod map: appears in the new-game list after the original maps and starts a game", "[app][mods]") {
    Fixture fx;
    // A mod "new_town" with one good map and one whose MB.DAT is too short (own synthetic files, no game data).
    const fs::path mod = fx.root / "mods" / "new_town";
    const fs::path good = write_map(mod / "maps" / "tmp");
    fs::rename(good, mod / "maps" / "Neustadt");
    fs::remove(mod / "maps" / "tmp");
    // Zeroed layers equal some files of the original maps; the original-file guard would reject them.
    for (const auto& e : fs::directory_iterator(mod / "maps" / "Neustadt")) {
        if (e.path().filename() == "AV.DAT") {
            continue;
        }
        std::string bytes(static_cast<std::size_t>(fs::file_size(e.path())), '\0');
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            bytes[i] = static_cast<char>((i * 7 + bytes.size()) % 13);
        }
        std::ofstream(e.path(), std::ios::binary | std::ios::trunc) << bytes;
    }
    fs::copy(mod / "maps" / "Neustadt", mod / "maps" / "Broken");
    {
        std::ofstream(mod / "mod.json") << R"({"manifest":1,"id":"new_town","name":"New town","version":"1.0.0",)"
                                           R"("authors":["Test"],"license":"MIT","game":"*"})";
        std::ofstream(mod / "maps" / "Neustadt" / "map.json") << R"({"name":{"de":"NEUSTADT","en":"NEW TOWN"},)"
                                                                 R"("scenario":2,"remake_only":{"start_cash":777000,)"
                                                                 R"("start_date":{"year":3,"month":1,"day":1}}})";
        std::ofstream(mod / "maps" / "Broken" / "map.json") << R"({"name":{"en":"BROKEN"}})";
        std::ofstream(mod / "maps" / "Broken" / "MB.DAT", std::ios::binary | std::ios::trunc) << "short";
    }
    const mods::LoadedMods loaded(fx.root / "mods", {.edition = {}, .enabled = std::nullopt});
    REQUIRE(loaded.resolution().load_order.size() == 1);
    content::Vfs vfs;
    vfs.mount(std::make_shared<content::DataLayer>(fx.root));
    loaded.mount(vfs, content::kGameContent);
    const mods::ModMapScan scan = mods::find_mod_maps(vfs, &loaded.originals());
    REQUIRE(scan.maps.size() == 2);

    app::GameData game;
    game.maps = fx.config().maps;
    CHECK(app::add_mod_maps(game, scan, app::Language::de) == 1);  // Broken: MB.DAT has 5 bytes
    REQUIRE(game.maps.size() == 2);
    CHECK(game.maps[1].mod == "new_town");
    CHECK(game.maps[1].scenario == 2);

    app::AppConfig config = fx.config();
    config.maps = game.maps;
    app::GameApp a(fx.resources(), config, app::Settings{});
    a.set_canvas({640, 480});
    const auto rows = a.list_rows(ui::system_menu::new_game);
    CHECK(rows[0] == "PLAN TESTSTADT");
    CHECK(rows[1] == "PLAN --------");  // the mod map is on its own drive (M:)
    REQUIRE(a.new_game(1));
    CHECK(a.screen() == app::Screen::map);
    REQUIRE(a.session() != nullptr);
    CHECK(a.session()->scenario() == 2);
    CHECK(a.session()->name() == "TESTSTADT");  // the AV.DAT name field of the map itself
    // #422: map.json's remake-only start cash and date apply in Modern and mark the save remake-only.
    CHECK(a.session()->state().year == 3);
    CHECK(a.session()->state().cash < 12'000'000);
    CHECK(a.session()->replay_origin().start.cash == 777'000);
    const fs::path saved = fx.root / "saved422";
    REQUIRE(a.session()->save(saved).ok());
    save::IoReport report;
    save::SaveSet back = save::SaveSet::read(saved, save::SetKind::save, report);
    CHECK(back.sidecar().remake_only);
    CHECK_FALSE(back.sidecar().vanilla);
    {
        app::Settings classic;
        classic.extras.classic_canvas = true;
        app::GameApp c(fx.resources(), config, classic);
        REQUIRE(c.new_game(1));
        CHECK(c.session()->state().year == 1);  // Classic starts like the original
        CHECK_FALSE(c.session()->replay_origin().start.cash.has_value());
    }
}

namespace {

// An editor-style map folder `<maps>/<folder>`: the 13 files of write_map (own name) and the map object of OPENA4.JSON.
fs::path write_own_map(const fs::path& maps, const std::string& folder, const std::string& name,
                       std::optional<std::int64_t> cash, bool date, std::uint16_t scenario = 0) {
    const fs::path tmp = write_map(maps / (folder + ".tmp"));
    save::IoReport report;
    save::SaveSet set = save::SaveSet::read(tmp, save::SetKind::map, report);
    save::AvImage av = set.av();
    std::fill(av.raw.begin() + save::av::name, av.raw.begin() + save::av::name + 16, '\0');
    std::copy(name.begin(), name.end(), av.raw.begin() + save::av::name);
    av.set_word(save::av::scenario, scenario);
    set.set_av(av, save::AvWriteMode::preserve);
    save::Json info = save::Json::object();
    if (cash || date) {
        save::Json r = save::Json::object();
        if (cash) {
            r.set("start_cash", save::Json::number(*cash));
        }
        if (date) {
            save::Json d = save::Json::object();
            d.set("year", save::Json::number(3));
            d.set("month", save::Json::number(1));
            d.set("day", save::Json::number(1));
            r.set("start_date", std::move(d));
        }
        info.set("remake_only", std::move(r));
    }
    set.sidecar().unknown.set("map", std::move(info));
    const fs::path out = maps / folder;
    set.write(out, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    fs::remove_all(maps / (folder + ".tmp"));
    return out;
}

}  // namespace

TEST_CASE(
    "own maps: the editor's saved maps are listed after the others, start like a shipped map and honour the "
    "remake-only start values",
    "[app][own_maps]") {
    Fixture fx;
    const fs::path maps = fx.root / "editor" / "maps";
    write_own_map(maps, "aaa-plain", "MEINPLAN", std::nullopt, false);
    write_own_map(maps, "bbb-rich", "MEINREICH", 777'000, true, 2);
    write_own_map(maps, "aaa-blank", "NEW MAP", std::nullopt, false);  // default name: the folder name is shown (#423)
    // Invalid ones are skipped: a short file, a folder without map files, a plain file.
    const fs::path broken = write_own_map(maps, "ccc-broken", "KAPUTT", std::nullopt, false);
    std::ofstream(broken / "MB.DAT", std::ios::binary | std::ios::trunc) << "short";
    fs::create_directories(maps / "ddd-empty");
    std::ofstream(maps / "note.txt") << "not a folder";

    app::GameData game;
    game.maps = fx.config().maps;
    CHECK(app::add_own_maps(game, maps) == 3);
    CHECK(app::add_own_maps(game, fx.root / "no-such-folder") == 0);
    REQUIRE(game.maps.size() == 4);
    CHECK(game.maps[1].own);
    CHECK(game.maps[1].name == "aaa-blank");  // sorted by the shown name, "aaa-blank" before "MEINPLAN"
    CHECK(game.maps[2].name == "MEINPLAN");
    CHECK(game.maps[2].scenario == 1);  // AV word 0: slot 1's rules
    CHECK(game.maps[3].scenario == 2);
    CHECK_FALSE(game.maps[2].start.cash.has_value());
    CHECK(game.maps[3].start.cash == 777'000);
    REQUIRE(game.maps[3].start.date.has_value());
    CHECK((*game.maps[3].start.date)[0] == 3);

    app::AppConfig config = fx.config();
    config.maps = game.maps;
    {
        app::GameApp a(fx.resources(), config, app::Settings{});  // Modern
        a.set_canvas({640, 480});
        namespace sm = ui::system_menu;
        a.press(sm::new_game);
        CHECK(a.list_rows(sm::new_game)[9] == "EIGENE KARTEN >>");  // the first screen points at the own maps
        click(a, {240 + 28, 32 + 46});                              // the drive box: D: the original's, U: the own maps
        const auto rows = a.list_rows(sm::new_game);
        REQUIRE(rows.size() == 4);               // no padding rows; the last one leads back
        CHECK(rows[0] == "EIGENE AAA-BLANK\v");  // the separator = Modern row layout, room for the thumbnail (#431)
        CHECK(rows[1] == "EIGENE MEINPLAN\v");
        CHECK(rows[3] == "<< ORIGINALKARTEN");
        REQUIRE(a.new_game(3));
        REQUIRE(a.session() != nullptr);
        CHECK(a.session()->scenario() == 2);
        CHECK(a.session()->name() == "MEINREICH");
        CHECK(a.session()->state().year == 3);
        CHECK(a.session()->state().cash < 12'000'000);
    }
    {
        // #434: the hovered own map shows a 128 x 128 preview left of the list; leaving the row puts the title back.
        std::vector<std::uint8_t> rgba(256 * 256 * 4, 255);
        for (std::size_t i = 0; i < rgba.size(); i += 4) {
            rgba[i] = 220;
            rgba[i + 1] = 20;
            rgba[i + 2] = 20;
        }
        const std::vector<std::uint8_t> png = oa4::formats::encode_png_rgba(256, 256, rgba);
        const fs::path thumb = config.maps[1].folder / "THUMB.PNG";
        std::ofstream(thumb, std::ios::binary) << std::string(png.begin(), png.end());
        const formats::Palette ramp = formats::greyscale_palette();
        app::AppResources res = fx.resources();
        res.palettes = [&ramp](const std::string& /*file*/, int /*bank*/) { return &ramp; };
        app::GameApp a(res, config, app::Settings{});
        a.set_canvas({640, 480});
        namespace sm = ui::system_menu;
        a.press(sm::new_game);
        click(a, {240 + 28, 32 + 46});  // the own maps
        a.input().mouse_move({600, 400});
        a.frame(0);
        const render::Point in_preview{56 + 64, 40 + 64};  // centre of the 128 px picture, left of the 240 px window
        const std::uint8_t plain = a.framebuffer().at(in_preview);
        a.input().mouse_move({350, 67});  // first row: AAA-BLANK = config.maps[1]
        a.frame(0);
        const std::uint8_t shown = a.framebuffer().at(in_preview);
        CHECK(shown != plain);
        a.input().mouse_move({350, 87});  // second row: no THUMB.PNG, no preview
        a.frame(0);
        CHECK(a.framebuffer().at(in_preview) == plain);
        a.input().mouse_move({350, 67});
        a.frame(0);
        CHECK(a.framebuffer().at(in_preview) == shown);
        a.input().mouse_move({600, 400});  // off the list
        a.frame(0);
        CHECK(a.framebuffer().at(in_preview) == plain);
    }
    {
        app::GameApp a(fx.resources(), config, app::Settings{});
        REQUIRE(a.new_game(1));
        CHECK(a.session()->state().year == 1);  // no overrides: the original's start
        CHECK(a.session()->state().cash > 12'000'000);
    }
    {
        app::Settings classic;
        classic.extras.classic_canvas = true;
        app::GameApp a(fx.resources(), config, classic);
        a.set_canvas({640, 480});
        namespace sm = ui::system_menu;
        a.press(sm::new_game);
        click(a, {240 + 28, 32 + 46});  // the drive box: only one drive in Classic, nothing to switch to
        const auto rows = a.list_rows(sm::new_game);
        CHECK(rows[0] == "PLAN TESTSTADT");
        CHECK(rows[1] == "PLAN --------");
        CHECK(rows[9] == "PLAN --------");  // no link to the own maps in Classic
    }
    {
        // No own maps yet: the list says how to make some.
        app::AppConfig none = fx.config();
        app::GameApp a(fx.resources(), none, app::Settings{});
        a.set_canvas({640, 480});
        namespace sm = ui::system_menu;
        a.press(sm::new_game);
        CHECK(a.list_rows(sm::new_game)[9] == "EIGENE KARTEN >>");
        click(a, {240 + 28, 32 + 46});
        const auto rows = a.list_rows(sm::new_game);
        REQUIRE(rows.size() == 4);
        CHECK(rows[0] == "NOCH KEINE EIGENE");
        CHECK(rows[2] == "SPEICHERN UNTER...");
    }
}

namespace {

// A started game on an 800x600 map screen.
void start_map_game(app::GameApp& a) {
    a.set_canvas({640, 480});
    click(a, menu_item(0));
    click(a, {240 + 70, 32 + 30});
    REQUIRE(a.screen() == app::Screen::map);
    a.set_canvas({800, 600});
    a.frame(0);
}

std::vector<std::uint8_t> snapshot(app::GameApp& a) {
    const auto p = a.framebuffer().pixels();
    return {p.begin(), p.end()};
}

}  // namespace

TEST_CASE("slider value maps the mouse x to even steps from 0 to the maximum", "[app][slider]") {
    CHECK(app::slider_value(10, 17, 318, 80, 2) == 0);  // left of the track
    CHECK(app::slider_value(17, 17, 318, 80, 2) == 0);
    CHECK(app::slider_value(17 + 159, 17, 318, 80, 2) == 40);
    CHECK(app::slider_value(17 + 318, 17, 318, 80, 2) == 80);
    CHECK(app::slider_value(900, 17, 318, 80, 2) == 80);  // right of the track
    CHECK(app::slider_value(17 + 100, 17, 318, 80, 2) % 2 == 0);
}

TEST_CASE("speed window: a click on a slider cell sets the speed, the arrows step by one cell", "[app][slider]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map_game(a);
    alt_key(a, 's');
    click(a, menu_item(kMapSpeedRow, kMenuX800));
    REQUIRE(a.window_name() == "speed");
    const render::Point at = ui::system_menu_slot_position(kMapSpeedRow, kMenuX800);
    const auto cell = [&](int c) { return render::Point{at.x + 38 + 4 * c + 1, at.y + 36}; };
    REQUIRE(a.settings().speed == 80);  // the original's start speed (#208)

    click(a, cell(10));
    CHECK(a.settings().speed == 20);
    click(a, cell(40));
    CHECK(a.settings().speed == 80);
    click(a, cell(0));
    CHECK(a.settings().speed == 0);
    click(a, {at.x + 215, at.y + 36});  // faster
    CHECK(a.settings().speed == 2);
    click(a, {at.x + 20, at.y + 36});  // slower
    CHECK(a.settings().speed == 0);
    click(a, {at.x + 20, at.y + 36});  // stays at the lower end
    CHECK(a.settings().speed == 0);
    click(a, {at.x + 100, at.y + 4});  // outside the controls: no change, the window stays
    CHECK(a.settings().speed == 0);
    CHECK(a.window_name() == "speed");
    click(a, {300, 300}, ui::Button::right);
    CHECK_FALSE(a.window_open());
}

TEST_CASE("hover highlight of a bottom-bar/top-bar button is stable while the game ticks", "[app][hover]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map_game(a);
    const auto before = snapshot(a);  // cursor away from the buttons

    a.input().mouse_move({300, 8});  // over "System" (flags 11: index inversion)
    a.frame(0);
    const auto hovered = snapshot(a);
    CHECK(hovered != before);
    const auto ticks_before = a.session()->ticks();

    // Frame N+1 runs simulation ticks and repaints the map view and the clock; the pixels must not change.
    a.frame(1'000'000);
    CHECK(a.session()->ticks() > ticks_before);
    CHECK(snapshot(a) == hovered);
    a.frame(0);
    CHECK(snapshot(a) == hovered);

    a.input().mouse_move({420, 300});  // leaving restores the plain button (a row of the bar, clear of the clock)
    a.frame(0);
    const auto left = snapshot(a);
    for (std::size_t x = 250; x < 390; ++x) {
        CHECK(left[8 * 800 + x] == before[8 * 800 + x]);
    }
}

TEST_CASE("System button: the original's hit box in Classic, the whole picture in Modern (#99)", "[app][ui][system]") {
    Fixture fx;
    for (const bool full : {true, false}) {
        CAPTURE(full);
        app::Settings s;
        s.extras.classic_canvas = !full;  // the full areas are Modern's, no option (#99)
        app::GameApp a(fx.resources(), fx.config(), s);
        start_map_game(a);
        const std::int32_t x = kMenuX800;  // MENUSYS1 of the 800-wide map screen, hit box x + 2 .. x + 141, y 4..12
        const auto before = snapshot(a);
        a.input().mouse_move({x + 70, 1});  // outside the original box: no highlight either way
        a.frame(0);
        for (std::int32_t px = x; px < x + 60; ++px) {  // left of the cursor picture
            CHECK(a.framebuffer().at({px, 8}) == before[8 * 800 + static_cast<std::size_t>(px)]);
        }
        for (const render::Point p :
             {render::Point{x + 70, 0}, render::Point{x + 70, 3}, render::Point{x + 70, 13}, render::Point{x + 70, 15},
              render::Point{x, 8}, render::Point{x + 1, 8}, render::Point{x + 142, 8}, render::Point{x + 143, 8}}) {
            CAPTURE(p.x - x, p.y);
            click(a, p);
            CHECK(a.menu_open() == full);
            if (a.menu_open()) {
                click(a, {500, 300}, ui::Button::right);
                REQUIRE_FALSE(a.menu_open());
            }
        }
        for (const render::Point p : {render::Point{x + 70, 4}, render::Point{x + 70, 12}, render::Point{x + 2, 8},
                                      render::Point{x + 141, 8}}) {
            CAPTURE(p.x - x, p.y);
            click(a, p);
            CHECK(a.menu_open());
            click(a, {500, 300}, ui::Button::right);
            REQUIRE_FALSE(a.menu_open());
        }
        click(a, {x + 70, 16});  // the map below the button
        CHECK_FALSE(a.menu_open());
    }
}

TEST_CASE("Left edge: x 0 opens the left panels in Modern, not in Classic (#99)", "[app][ui][edge]") {
    Fixture fx;
    for (const bool full : {true, false}) {
        CAPTURE(full);
        app::Settings s;
        s.extras.classic_canvas = !full;
        app::GameApp a(fx.resources(), fx.config(), s);
        start_map_game(a);
        click(a, {0, 100});                                  // ZUEGE & BUSSE strip, first pixel column
        CHECK(a.game_windows().size() == (full ? 1U : 0U));  // the sub-menu window opened
    }
}

TEST_CASE("Neues Spiel list: more than ten maps grow the window outside Classic; Classic keeps the original's ten rows",
          "[app][title][scroll]") {
    Fixture fx;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        app::AppConfig cfg = fx.config();
        for (int i = 0; i < 24; ++i) {
            cfg.maps.push_back({.scenario = 1, .folder = fx.map_folder, .name = "TESTSTADT"});
        }
        app::Settings s;
        s.extras.classic_canvas = classic;
        app::GameApp a(fx.resources(), cfg, s);
        a.set_canvas({640, 480});
        click(a, menu_item(0));
        a.input().mouse_move({620, 470});
        a.frame(0);
        const render::Framebuffer8& fb = a.framebuffer();
        // 480 rows minus the 32 of the bottom bar: the window at y 32 may end at 448, i.e. 10 + 9 rows of 19.
        const std::int32_t bottom = classic ? 32 + 229 : 32 + 229 + 9 * 19;
        CHECK(fb.at({240 + 271, bottom}) == ui::colour::black);
        CHECK(fb.at({240 + 271, bottom + 1}) == 20);  // OVER05 below the window
        CHECK((fb.at({300, 32 + 240}) == 20) == classic);
        // Row 15 (entry 14): a new game in the grown window, the title picture in Classic.
        click(a, {240 + 70, 32 + 26 + 19 * 14 + 5});
        CHECK((a.screen() == app::Screen::map) == !classic);
    }
}

namespace {

// Optionen outside Classic (ui.md 17, #147): centred on the screen, 408 x kOptionsContentHeight without a scroll
// column when the canvas has room for it with 16 rows above and below; on fewer rows (the 640 x 480 title) 428 wide
// with the scroll column. Buttons are found by their hit id in the Modern layout (options_layout.hpp).
constexpr std::int32_t kOptW = app::kOptionsWidth;
constexpr std::int32_t kOptH = app::kOptionsContentHeight;
// Original ids (economy.md 13.1) and the remake sections' (1019 + 2 k left, + 1 right).
constexpr std::uint16_t kOpt12h = 1000;
constexpr std::uint16_t kOpt24h = 1001;
constexpr std::uint16_t kOptOhne = 1002;
constexpr std::uint16_t kOptSpring = 1003;
constexpr std::uint16_t kOptQuickOn = 1010;
constexpr std::uint16_t kOptMessagesOff = 1011;
constexpr std::uint16_t kOptMessagesOn = 1012;
enum OptSection : int {
    kOptLanguage,
    kOptSmooth,
    kOptEdge,
    kOptWheel,
    kOptDrag,
    kOptGhost,
    kOptOneClick,
    kOptRightClick,
    kOptVideos,
    kOptNews,
    kOptBetterMenus,
    kOptMouse,     // MAUS IM FENSTER (#178), the last of the on/off pairs
    kOptPictures,  // four buttons: BMP (CLASSIC) / BMP / PNG / JPG (#181), the ids 1019 + 2 k + mode
    kOptCount,
};
constexpr std::uint16_t opt_section(int k, bool left) {
    return static_cast<std::uint16_t>(1019 + 2 * k + (left ? 0 : 1));
}
// The volume sliders (#97): cell c at x kOptCellX + 4 c, 3 x 17, below the bars at y 153 and 201.
constexpr std::int32_t kOptCellX = 35;
constexpr std::int32_t kOptMusicCellsY = app::kOptionsVolumeY + 15;
constexpr std::int32_t kOptEffectsCellsY = app::kOptionsVolumeY + app::kOptionsVolumePitch + 15;

// The window's size on a canvas: the whole content, else the room (the canvas less the top bar and the bottom margin,
// #158) with the scroll column.
render::Size opt_size(render::Size canvas) {
    const std::int32_t room = app::settings_page_room(canvas.h);
    return room >= kOptH ? render::Size{kOptW, kOptH} : render::Size{app::kOptionsScrollWidth, room};
}

// The window's top-left on a canvas: centred in the centred 640 x 480 dialog area (as GameApp::window_position; a
// window taller than 480 rows rounds its negative half towards zero), moved up off the bottom bar (#158).
render::Point opt_origin(render::Size canvas) {
    const render::Size s = opt_size(canvas);
    const std::int32_t centred = (canvas.h - 480) / 2 + (480 - s.h) / 2;
    return {(canvas.w - 640) / 2 + (640 - s.w) / 2, std::min(centred, canvas.h - ui::kBottomBarHeight - s.h)};
}

// The content row at the window's top when it is scrolled to the end (0 when everything fits).
std::int32_t opt_end(render::Size canvas) {
    return kOptH - opt_size(canvas).h;
}

render::Rect opt_box(std::uint16_t id, app::Language lang = app::Language::de) {
    return app::options_button_box(app::options_modern_records(app::options_builtin_records(), lang), id);
}

// A screen point inside button `id` of the window at `o`, its content scrolled by `offset` rows.
render::Point opt_at(render::Point o, std::uint16_t id, std::int32_t offset = 0) {
    const render::Rect b = opt_box(id);
    return {o.x + b.x + std::min(20, b.w / 2), o.y + b.y + 5 - offset};
}

// True when button `id` is painted green (the chosen one).
bool opt_chosen(const render::Framebuffer8& fb, render::Point o, std::uint16_t id, std::int32_t offset = 0) {
    const render::Rect b = opt_box(id);
    return fb.at({o.x + b.x + 2, o.y + b.y + 2 - offset}) == 0xCB;
}

}  // namespace

TEST_CASE("Optionen: centred, ordered by use, every original and remake button at its place, chosen = green",
          "[app][options][ui]") {
    Fixture fx;
    app::Settings settings;
    settings.messages = true;
    app::GameApp a(fx.resources(), fx.config(), settings);
    a.set_canvas({640, 480});
    click(a, menu_item(2));  // Optionen
    REQUIRE(a.window_name() == "options");
    a.input().mouse_move({620, 470});
    a.frame(0);
    const render::Framebuffer8& fb = a.framebuffer();
    // Centred on the 640 x 480 screen (#147) and off the bottom bar (#158); the content is taller than the 432 rows of
    // room, so the window is 428 wide with the scroll column and as tall as the room.
    const render::Point o = opt_origin({640, 480});
    const render::Size size = opt_size({640, 480});
    REQUIRE(size.h == 432);
    REQUIRE(o.y == 16);
    CHECK(fb.at({o.x, o.y}) == ui::colour::black);
    CHECK(fb.at({o.x + 1, o.y + 1}) == ui::colour::dark);
    CHECK(fb.at({o.x + 3, o.y + 3}) == ui::colour::light_grey);
    CHECK(fb.at({o.x + size.w - 1, o.y + size.h - 1}) == ui::colour::black);
    CHECK(fb.at({o.x + size.w, o.y + 100}) != ui::colour::black);
    // MUSIK first, top left (bar at y 9: grey outline, white inside); ZEITANZEIGE tops the right column.
    CHECK(fb.at({o.x + 8, o.y + 9}) == ui::colour::grey);
    CHECK(fb.at({o.x + 9, o.y + 10}) == ui::colour::white);
    CHECK(opt_box(kOptSpring).y == 27);
    CHECK(opt_box(kOpt24h).x == 272);
    CHECK(opt_box(kOpt24h).y == 27);
    CHECK(opt_chosen(fb, o, kOptMessagesOn));  // NACHRICHT: EIN chosen (green)
    CHECK_FALSE(opt_chosen(fb, o, kOptMessagesOff));
    CHECK(opt_chosen(fb, o, kOptSpring));  // MUSIK: the first season (the shipped value)
    CHECK(opt_chosen(fb, o, kOpt24h));     // 24 ST. chosen (the 12-hour clock is off)
    CHECK_FALSE(opt_chosen(fb, o, kOpt12h));
    // No divider any more between the top block and the rows of two (#147).
    for (const std::int32_t x : {20, 150, 300, 390}) {
        CHECK(fb.at({o.x + x, o.y + 244}) == ui::colour::light_grey);
    }
    // Remake sections: language Deutsch chosen = left button, smooth scrolling off = right.
    CHECK(opt_chosen(fb, o, opt_section(kOptLanguage, true)));
    CHECK_FALSE(opt_chosen(fb, o, opt_section(kOptLanguage, false)));
    CHECK(opt_chosen(fb, o, opt_section(kOptSmooth, false)));
    CHECK(opt_chosen(fb, o, opt_section(kOptGhost, true)));  // BAUVORSCHAU EIN (on by default)

    click(a, opt_at(o, kOptMessagesOff));
    CHECK_FALSE(a.settings().messages);
    click(a, opt_at(o, kOpt12h));
    CHECK(a.settings().hour12);
    CHECK(opt_chosen(fb, o, kOpt12h));
    click(a, opt_at(o, opt_section(kOptLanguage, false)));  // language: English
    CHECK(a.language() == app::Language::en);
    // No English game data in the fixture: a note says so (#169); a click on the box closes it.
    REQUIRE(a.message_open());
    click(a, {580, 440});  // inside the box, beside Optionen
    REQUIRE_FALSE(a.message_open());
    a.frame(0);  // the box waits for a frame without a click before Optionen has the input again
    click(a, opt_at(o, opt_section(kOptSmooth, true)));
    CHECK(a.settings().extras.smooth_scrolling);
    click(a, opt_at(o, opt_section(kOptGhost, false)));
    CHECK_FALSE(a.settings().extras.ghost_preview);
    CHECK(opt_chosen(fb, o, opt_section(kOptOneClick, true)));  // one-click messages on (default), above the end's view
    // The wheel over the window (not over a slider) scrolls the whole content to its end.
    a.wheel(0, -30, false, {o.x + 300, o.y + 40});
    const std::int32_t end = opt_end({640, 480});
    click(a, opt_at(o, opt_section(kOptDrag, true), end));
    CHECK(a.settings().extras.drag_scrolling);
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(opt_chosen(fb, o, opt_section(kOptRightClick, true), end));   // right click closes the sub-menu on
    CHECK(opt_chosen(fb, o, opt_section(kOptBetterMenus, true), end));  // better menus on (default, #114)
    CHECK(opt_chosen(fb, o, opt_section(kOptPictures, true), end));     // BMP (CLASSIC) chosen by default (#181)
    CHECK(opt_chosen(fb, o, opt_section(kOptVideos, true), end));       // VIDEOS on (default)
    CHECK(opt_chosen(fb, o, opt_section(kOptNews, true), end));         // news animations on (default)
    click(a, opt_at(o, opt_section(kOptOneClick, false), end));
    CHECK_FALSE(a.settings().extras.one_click_messages);
    click(a, opt_at(o, opt_section(kOptRightClick, false), end));
    CHECK_FALSE(a.settings().extras.right_click_closes_menu);
    click(a, opt_at(o, opt_section(kOptBetterMenus, false), end));
    CHECK_FALSE(a.settings().extras.better_menus);
    // The picture row's four buttons are the four modes (#181): button to mode to the stored pair.
    const std::array<std::pair<bool, content::ImageFormat>, 4> modes{{{false, content::ImageFormat::bmp},
                                                                      {true, content::ImageFormat::bmp},
                                                                      {true, content::ImageFormat::png},
                                                                      {true, content::ImageFormat::jpg}}};
    for (const int m : {1, 2, 3, 0}) {
        const auto id = static_cast<std::uint16_t>(opt_section(kOptPictures, true) + m);
        click(a, opt_at(o, id, end));
        CAPTURE(m);
        CHECK(a.settings().extras.better_pictures == modes[static_cast<std::size_t>(m)].first);
        CHECK(a.settings().extras.picture_format == modes[static_cast<std::size_t>(m)].second);
        CHECK(opt_chosen(a.framebuffer(), o, id, end));
        CHECK(app::picture_mode(a.settings().extras) == static_cast<app::PictureMode>(m));
    }
    CHECK_FALSE(a.settings().mouse_confine);  // off by default (#178)
    click(a, opt_at(o, opt_section(kOptMouse, true), end));
    CHECK(a.settings().mouse_confine);
    click(a, opt_at(o, opt_section(kOptMouse, false), end));
    CHECK_FALSE(a.settings().mouse_confine);
    click(a, opt_at(o, opt_section(kOptVideos, false), end));
    CHECK_FALSE(a.settings().mux_videos);
    click(a, opt_at(o, opt_section(kOptVideos, true), end));  // and ON again
    CHECK(a.settings().mux_videos);
    click(a, opt_at(o, opt_section(kOptNews, false), end));  // news animations OFF: the /NV
    CHECK_FALSE(a.settings().news_videos);
    CHECK_FALSE(a.settings().extras.build_over);  // not in Optionen any more (#101)
    CHECK_FALSE(a.settings().extras.auto_connect);
    // Back to the top.
    a.wheel(0, 10, false, {o.x + 300, o.y + 40});
    click(a, opt_at(o, kOptOhne));  // MUSIK: OHNE, the long button below the seasons
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(opt_chosen(fb, o, kOptOhne));
    CHECK_FALSE(opt_chosen(fb, o, kOptSpring));
    CHECK(opt_chosen(fb, o, kOptMessagesOff));
    CHECK(opt_chosen(fb, o, opt_section(kOptLanguage, false)));  // English chosen
    // There is no Classic row (#92): Classic is chosen per launch (KLASSISCH / --classic), never from Optionen.
    CHECK_FALSE(a.settings().extras.classic_canvas);
    for (const char ch : {'k', 'K', 'c', 'C'}) {
        a.input().key({.key = ui::Key::character, .ch = ch});
        a.frame(0);
        CHECK_FALSE(a.settings().extras.classic_canvas);
    }
    click(a, {630, 470}, ui::Button::right);  // Esc / right click closes it, the title shows its menu again
    CHECK_FALSE(a.window_open());
    a.frame(0);
    CHECK(a.menu_open());
}

TEST_CASE("Optionen layout: no overlaps, inside the window, every caption and label fits its box (#147)",
          "[app][options][ui]") {
    const auto width8l = [](const std::string& s) {
        std::int32_t w = 0;
        for (const char c : s) {
            w += c == ' ' ? 4 : 9;
        }
        return w;
    };
    for (const app::Language lang : {app::Language::de, app::Language::en}) {
        CAPTURE(app::language_code(lang));
        const std::vector<formats::FmtRecord> recs = app::options_modern_records(app::options_builtin_records(), lang);
        std::vector<render::Rect> boxes;
        for (std::size_t i = 0; i < recs.size(); ++i) {
            const formats::FmtRecord& r = recs[i];
            CAPTURE(i, r.type, r.text);
            if (r.type == 'D' || r.type == 'B' || r.type == 'E') {
                const render::Rect b{r.numbers[0], r.numbers[1], r.numbers[2], r.numbers[3]};
                CHECK(b.x >= 8);
                CHECK(b.x + b.w <= 400);  // the original block's right edge x 399
                CHECK(b.y >= 9);
                CHECK(b.y + b.h <= kOptH - 11);
                boxes.push_back(b);
                if (r.type == 'B' && !r.text.empty()) {
                    CHECK(static_cast<std::int32_t>(r.text.size()) * 8 <= b.w - 2);  // ASC16L, advance 8
                }
            }
            if (r.type == '6') {
                // The caption in the bar before it: inside, the composed umlaut dots (2 rows above, #146) too.
                REQUIRE(i > 0);
                const formats::FmtRecord& bar = recs[i - 1];
                REQUIRE(bar.type == 'D');
                CHECK(r.numbers[0] >= bar.numbers[0] + 4);
                CHECK(r.numbers[0] + width8l(r.text) <= bar.numbers[0] + bar.numbers[2] - 4);
                CHECK(r.numbers[1] - 2 > bar.numbers[1]);
                CHECK(r.numbers[1] + 8 < bar.numbers[1] + bar.numbers[3]);
            }
        }
        // The slider cells and ticks between the arrows.
        for (int k = 0; k < 2; ++k) {
            boxes.push_back({kOptCellX, k == 0 ? kOptMusicCellsY : kOptEffectsCellsY, 4 * 51 - 1, 17 + 5});
        }
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            for (std::size_t j = i + 1; j < boxes.size(); ++j) {
                const render::Rect& p = boxes[i];
                const render::Rect& q = boxes[j];
                const bool overlap = p.x < q.x + q.w && q.x < p.x + p.w && p.y < q.y + q.h && q.y < p.y + p.h;
                CAPTURE(i, j, p.x, p.y, p.w, p.h, q.x, q.y, q.w, q.h);
                CHECK_FALSE(overlap);
            }
        }
    }
    // The most used options on top (owner's order): MUSIK, the volumes, then the right column ZEITANZEIGE, RASTER,
    // SYMBOLLEISTE, TAG/NACHT, SPRACHE; the rest below them.
    CHECK(opt_box(kOptSpring).y < kOptMusicCellsY);
    const std::array<std::uint16_t, 5> right{kOpt24h, 1008, kOptQuickOn, 1014, opt_section(kOptLanguage, true)};
    for (std::size_t i = 0; i < right.size(); ++i) {
        CHECK(opt_box(right[i]).x == 272);
        CHECK(opt_box(right[i]).y == 27 + 48 * static_cast<std::int32_t>(i));
    }
    for (int k = kOptSmooth; k < kOptCount; ++k) {
        CHECK(opt_box(opt_section(k, true)).y > kOptEffectsCellsY + 17);
    }
    CHECK(opt_box(kOptMessagesOn).y > kOptEffectsCellsY + 17);
}

namespace {

// An audio sink that only remembers the gains it was given.
class GainSink final : public app::audio::AudioSink {
public:
    void play(app::audio::Channel /*c*/, std::span<const std::int16_t> /*s*/, std::uint32_t /*rate*/,
              std::uint16_t /*channels*/) override {}
    void queue(app::audio::Channel /*c*/, std::span<const std::int16_t> /*s*/) override {}
    void stop(app::audio::Channel /*c*/) override {}
    [[nodiscard]] std::size_t queued_samples(app::audio::Channel /*c*/) const override { return 0; }
    void set_volume(app::audio::Channel c, float gain) override { gains[static_cast<std::size_t>(c)] = gain; }
    [[nodiscard]] float music() const { return gains[static_cast<std::size_t>(app::audio::Channel::music)]; }
    [[nodiscard]] float effects() const { return gains[static_cast<std::size_t>(app::audio::Channel::effects)]; }
    std::array<float, 2> gains{1.0F, 1.0F};
};

}  // namespace

TEST_CASE("Optionen: the volume sliders under MUSIK change, play, drag, wheel and save the volumes (#97)",
          "[app][options][audio]") {
    Fixture fx;
    GainSink sink;
    app::AppResources res = fx.resources();
    res.audio_out = &sink;
    app::AppConfig config = fx.config();
    config.persist_settings = true;
    const fs::path file = config.dirs.config_file();
    REQUIRE(app::ensure_user_dirs(config.dirs, nullptr));
    app::GameApp a(res, config, app::Settings{});
    a.set_canvas({640, 480});
    click(a, menu_item(2));  // Optionen
    REQUIRE(a.window_name() == "options");
    const render::Point o = opt_origin({640, 480});
    const auto cell = [&o](bool music, int c) {
        return render::Point{o.x + kOptCellX + 4 * c + 1, o.y + (music ? kOptMusicCellsY : kOptEffectsCellsY) + 8};
    };
    const render::Framebuffer8& fb = a.framebuffer();
    a.input().mouse_move({620, 470});
    a.frame(0);
    // Under OHNE, as wide as the MUSIK block: the heading bar, then - / the cells / +; 100 = the last cell black.
    const std::int32_t bar = app::kOptionsVolumeY;
    CHECK(fb.at({o.x + 8, o.y + bar}) == ui::colour::grey);
    CHECK(fb.at({o.x + 9, o.y + bar + 1}) == ui::colour::white);
    CHECK(fb.at({o.x + 263, o.y + bar}) == ui::colour::grey);
    CHECK(fb.at(cell(true, 50)) == ui::colour::black);
    CHECK(fb.at(cell(true, 49)) == ui::colour::grey);
    CHECK(fb.at({o.x + 8 + 2, o.y + kOptMusicCellsY + 2}) == ui::colour::grey);  // the - arrow
    CHECK(a.settings().music_volume == 100);
    click(a, cell(true, 45));  // a cell sets 2 c
    CHECK(a.settings().music_volume == 90);
    CHECK(sink.music() == 0.9F);
    CHECK(sink.effects() == 1.0F);
    click(a, {o.x + 8 + 10, o.y + kOptMusicCellsY + 8});  // music -: one cell
    CHECK(a.settings().music_volume == 88);
    click(a, {o.x + 240 + 10, o.y + kOptMusicCellsY + 8});  // music +
    CHECK(a.settings().music_volume == 90);
    // Drag: the cells report while the button is held.
    a.input().mouse_move(cell(false, 40));
    a.input().mouse_button(ui::Button::left, true);
    a.frame(0);
    CHECK(a.settings().effects_volume == 80);
    a.input().mouse_move(cell(false, 30));
    a.frame(0);
    CHECK(a.settings().effects_volume == 60);
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
    CHECK(sink.effects() == 0.6F);
    // Cell 0 = off: the knob in the stopped colour.
    click(a, cell(false, 0));
    CHECK(a.settings().effects_volume == 0);
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(fb.at(cell(false, 0)) == 0xCC);
    // The wheel over a slider scrolls the page like anywhere else and leaves the volume alone (#182).
    a.wheel(0, -3, false, cell(false, 20));
    CHECK(a.settings().effects_volume == 0);
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(fb.at({o.x + 407 + 6, o.y + 30 + 5}) != ui::colour::white);  // the scroll thumb left the top
    a.wheel(0, 10, false, {o.x + 300, o.y + 40});
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(fb.at({o.x + 407 + 6, o.y + 30 + 5}) == ui::colour::white);  // back at the top
    CHECK(fb.at({o.x + 8, o.y + bar}) == ui::colour::grey);
    // Keys: - / + music, , / . effects, 10 per key; the ends clamp at 0 and 100.
    for (int i = 0; i < 12; ++i) {
        a.input().key({.key = ui::Key::character, .ch = '-'});
        a.frame(0);
    }
    CHECK(a.settings().music_volume == 0);
    CHECK(sink.music() == 0.0F);
    a.input().key({.key = ui::Key::character, .ch = '+'});
    a.frame(0);
    CHECK(a.settings().music_volume == 10);
    a.input().key({.key = ui::Key::character, .ch = '.'});
    a.frame(0);
    CHECK(a.settings().effects_volume == 10);
    a.input().key({.key = ui::Key::character, .ch = ','});
    a.frame(0);
    CHECK(a.settings().effects_volume == 0);
    click(a, {300, 300}, ui::Button::right);
    CHECK_FALSE(a.window_open());
    // Saved: a new run reads the values back.
    bool found = false;
    const app::Settings stored = app::load_settings(file, found);
    CHECK(found);
    CHECK(stored.music_volume == 10);
    CHECK(stored.effects_volume == 0);
}
TEST_CASE("Optionen: NEWS-CLIPS switches the news animations and is saved (the /NV as a setting)",
          "[app][options][news]") {
    Fixture fx;
    app::AppConfig config = fx.config();
    config.persist_settings = true;
    const fs::path file = config.dirs.config_file();
    REQUIRE(app::ensure_user_dirs(config.dirs, nullptr));
    app::GameApp a(fx.resources(), config, app::Settings{});
    a.set_canvas({640, 480});
    click(a, menu_item(2));  // Optionen
    REQUIRE(a.window_name() == "options");
    const render::Point o = opt_origin({640, 480});
    a.wheel(0, -30, false, {o.x + 300, o.y + 40});  // NEWS-CLIPS is in the last row: scroll to the end
    const std::int32_t end = opt_end({640, 480});
    a.input().mouse_move({620, 470});
    a.frame(0);
    const render::Framebuffer8& fb = a.framebuffer();
    const std::uint16_t on = opt_section(kOptNews, true);
    const std::uint16_t off = opt_section(kOptNews, false);
    CHECK(opt_chosen(fb, o, on, end));  // EIN: the original's default
    click(a, opt_at(o, off, end));      // AUS
    CHECK_FALSE(a.settings().news_videos);
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(opt_chosen(fb, o, off, end));
    CHECK_FALSE(opt_chosen(fb, o, on, end));
    bool found = false;
    CHECK_FALSE(app::load_settings(file, found).news_videos);  // saved at once
    CHECK(found);
    click(a, opt_at(o, on, end));  // EIN again
    CHECK(a.settings().news_videos);
    CHECK(app::load_settings(file, found).news_videos);
    click(a, {300, 300}, ui::Button::right);
    CHECK_FALSE(a.window_open());
}

namespace {

// The frame's top-left and bottom-right corners: black outline, the dark corner pixel inside, nothing of it outside.
void check_frame(const render::Framebuffer8& fb, render::Rect r) {
    CHECK(fb.at({r.x, r.y}) == ui::colour::black);
    CHECK(fb.at({r.x + 1, r.y + 1}) == ui::colour::dark);
    CHECK(fb.at({r.x + r.w - 1, r.y + r.h - 1}) == ui::colour::black);
    CHECK(fb.at({r.x + 3, r.y + 3}) == ui::colour::light_grey);
}

}  // namespace

TEST_CASE("Optionen, Patches and Spielregeln are centred on every screen and fit it (#147)", "[app][options][ui]") {
    // Optionen shows its whole content where the canvas has room for it, else it scrolls (480 rows: 428 x 432).
    // 4:3, 16:9 and 21:9 canvases (zoom 1 and 2 of the usual windows) on the map screen; the title is always 640 x 480.
    const std::array<render::Size, 4> canvases{
        {render::Size{640, 480}, render::Size{1280, 720}, render::Size{1720, 720}, render::Size{854, 480}}};
    for (const bool map : {false, true}) {
        for (const render::Size c : canvases) {
            if (!map && c.w != 640) {
                continue;
            }
            CAPTURE(map, c.w, c.h);
            Fixture fx;
            app::GameApp a(fx.resources(), fx.config(), app::Settings{});
            a.set_canvas({640, 480});
            if (map) {
                REQUIRE(a.new_game(0));
            }
            a.set_canvas(c);
            a.frame(0);
            const render::Point mouse{c.w - 4, c.h - 4};
            // Optionen: centred.
            a.press(ui::system_menu::options);
            REQUIRE(a.window_name() == "options");
            a.input().mouse_move(mouse);
            a.frame(0);
            const render::Point o = opt_origin(c);
            const render::Size s = opt_size(c);
            CHECK(o.x >= 0);
            CHECK(o.y >= 16);
            check_frame(a.framebuffer(), {o.x, o.y, s.w, s.h});
            CHECK(std::abs(o.x - (c.w - o.x - s.w)) <= 1);
            // Centred, or moved up so that the bottom bar stays free (#158).
            CHECK((std::abs(o.y - (c.h - o.y - s.h)) <= 1 || c.h - (o.y + s.h) == ui::kBottomBarHeight));
            click(a, mouse, ui::Button::right);  // closes Optionen
            REQUIRE_FALSE(a.window_name() == "options");
            // Patches and Spielregeln: centred, at most the screen less the top bar and the bottom bar.
            for (const std::uint16_t page : {ui::system_menu::bug_fixes, ui::system_menu::gameplay_tweaks}) {
                CAPTURE(page);
                a.press(page);
                REQUIRE(a.window_name() == "rules");
                a.input().mouse_move(mouse);
                a.frame(0);
                const render::Rect r = a.window_rect();
                CHECK(r.y >= 16);
                CHECK(r.y + r.h <= c.h - ui::kBottomBarHeight);
                CHECK(std::abs(r.x - (c.w - r.x - r.w)) <= 1);
                CHECK((std::abs(r.y - (c.h - r.y - r.h)) <= 1 || c.h - (r.y + r.h) == ui::kBottomBarHeight));
                check_frame(a.framebuffer(), r);
                a.input().key({.key = ui::Key::escape});
                a.frame(0);
                REQUIRE_FALSE(a.window_open());
            }
        }
    }
}

namespace {

// The rule page of `page` opened on the map screen, drawn with the mouse outside it.
void open_rule_page(app::GameApp& a, std::uint16_t page, render::Point mouse) {
    a.press(page);
    REQUIRE(a.window_name() == "rules");
    a.input().mouse_move(mouse);
    a.frame(0);
}

// Optionen at `c`: its frame where opt_origin / opt_size say, the scroll column (right of x 408) only when it scrolls.
void check_options_fit(app::GameApp& a, render::Size c) {
    const render::Point o = opt_origin(c);
    const render::Size s = opt_size(c);
    const bool scrolls = s.h < kOptH;
    CHECK((s.w == app::kOptionsScrollWidth) == scrolls);
    check_frame(a.framebuffer(), {o.x, o.y, s.w, s.h});
    CHECK(o.y >= ui::kTopBarHeight);
    CHECK(c.h - (o.y + s.h) >= ui::kBottomBarHeight);  // the bottom bar stays free
}

}  // namespace

TEST_CASE("settings pages use the canvas height and scroll only when they do not fit (#158)", "[app][options][ui]") {
    // 480 rows scroll (432 rows of room); 1440 rows show everything at once (Spielregeln outgrew 1080 with the
    // construction groups of batch 35 and 1200 with the count-limit switches of #363); the bottom bar always stays
    // free.
    const std::array<render::Size, 3> canvases{
        {render::Size{640, 480}, render::Size{960, 540}, render::Size{2560, 1440}}};
    std::array<int, 2> shown_before{};  // rules wholly in view per page on the previous (smaller) canvas
    for (const render::Size c : canvases) {
        CAPTURE(c.w, c.h);
        Fixture fx;
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        a.set_canvas(c);
        a.frame(0);
        const render::Point mouse{c.w - 4, c.h - 4};
        CHECK(app::settings_page_room(c.h) == c.h - 48);
        // Optionen: 432 rows at 480 (scrolls), 492 at 540 (scrolls by 97 rows), the whole 700 rows at 1200.
        a.press(ui::system_menu::options);
        REQUIRE(a.window_name() == "options");
        a.input().mouse_move(mouse);
        a.frame(0);
        check_options_fit(a, c);
        CHECK((opt_size(c).h == kOptH) == (c.h == 1440));
        const render::Point o = opt_origin(c);
        a.wheel(0, -30, false, {o.x + 300, o.y + 40});  // to the end; nothing moves when everything fits
        a.input().mouse_move(mouse);
        a.frame(0);
        CHECK(opt_chosen(a.framebuffer(), o, opt_section(kOptNews, true), opt_end(c)));  // the last row, in view
        click(a, mouse, ui::Button::right);
        REQUIRE_FALSE(a.window_name() == "options");
        // Patches and Spielregeln: 428 x 432 with the scroll column at 480; a scrolling page fills the room, more rules
        // in view the taller the canvas; one that fits is as tall as its content, 408 wide without the column, every
        // rule in view and the wheel moves nothing (Spielregeln at 1200).
        for (const std::uint16_t page : {ui::system_menu::bug_fixes, ui::system_menu::gameplay_tweaks}) {
            CAPTURE(page);
            open_rule_page(a, page, mouse);
            const app::RuleWindow& w = *a.rule_window();
            const render::Rect r = a.window_rect();
            CHECK(r.y >= ui::kTopBarHeight);
            CHECK(c.h - (r.y + r.h) >= ui::kBottomBarHeight);
            check_frame(a.framebuffer(), r);
            CHECK(r.w == (w.scrolls() ? app::kOptionsScrollWidth : app::kOptionsWidth));
            CHECK((r.h == app::settings_page_room(c.h)) == w.scrolls());
            if (c.h == 480) {
                CHECK(w.scrolls());
                CHECK(r.h == 432);
            }
            if (c.h == 1440 && page == ui::system_menu::gameplay_tweaks) {
                CHECK_FALSE(w.scrolls());
            }
            int shown = 0;
            for (std::size_t i = 0; i < w.rows().size(); ++i) {
                shown += !w.rows()[i].id.empty() && w.row_boxes(i).heading.h == 13 ? 1 : 0;
            }
            int& before = shown_before[page == ui::system_menu::bug_fixes ? 0 : 1];
            // 60 more rows can end inside a switch with its two parameter rows (#190's land surcharge): then 540 shows
            // as many whole rules as 480; 1200 always shows more.
            if (c.h == 1440) {
                CHECK(shown > before);
            } else {
                CHECK(shown >= before);
            }
            before = shown;
            a.wheel(0, -10, false, {r.x + 100, r.y + 100});
            CHECK((w.offset() > 0) == w.scrolls());
            a.input().key({.key = ui::Key::escape});
            a.frame(0);
            REQUIRE_FALSE(a.window_open());
        }
    }
}

TEST_CASE("settings pages at 960x540 leave the bottom bar free (#158)", "[app][options][ui]") {
    // Play-test D: at 960 x 540 (1920 x 1080 at zoom 2) Optionen covered the top of the bottom bar. Every settings page
    // ends above it now, the bar's pixels stay as they were.
    const render::Size c{960, 540};
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.set_canvas(c);
    const render::Point mouse{8, 100};  // over the left panel, away from the bar and the pages
    a.input().mouse_move(mouse);
    a.frame(0);
    const auto bar_rows = [&] {
        std::vector<std::uint8_t> rows;
        for (std::int32_t y = c.h - ui::kBottomBarHeight; y < c.h; ++y) {
            for (std::int32_t x = 0; x < c.w; ++x) {
                rows.push_back(a.framebuffer().at({x, y}));
            }
        }
        return rows;
    };
    const std::vector<std::uint8_t> bar = bar_rows();
    CHECK(app::settings_page_room(c.h) == 492);
    a.press(ui::system_menu::options);
    REQUIRE(a.window_name() == "options");
    a.input().mouse_move(mouse);
    a.frame(0);
    check_options_fit(a, c);
    CHECK(opt_size(c) == render::Size{app::kOptionsScrollWidth, 492});  // scrolls by 23 rows
    CHECK(opt_origin(c).y == ui::kTopBarHeight);
    CHECK(bar_rows() == bar);
    click(a, mouse, ui::Button::right);  // closes Optionen
    REQUIRE_FALSE(a.window_name() == "options");
    a.input().mouse_move(mouse);
    a.frame(0);
    for (const std::uint16_t page : {ui::system_menu::bug_fixes, ui::system_menu::gameplay_tweaks}) {
        CAPTURE(page);
        open_rule_page(a, page, mouse);
        const render::Rect r = a.window_rect();
        CHECK(r.y >= ui::kTopBarHeight);
        CHECK(r.y + r.h <= c.h - ui::kBottomBarHeight);
        check_frame(a.framebuffer(), r);
        CHECK(bar_rows() == bar);
        a.input().key({.key = ui::Key::escape});
        a.frame(0);
        REQUIRE_FALSE(a.window_open());
    }
}

TEST_CASE("a canvas change lays an open settings page out again (#158)", "[app][options][ui]") {
    const render::Size small{640, 480};
    const render::Size tall{2560, 1440};
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas(small);
    REQUIRE(a.new_game(0));
    a.frame(0);
    // Optionen over the System menu: both open again, Optionen at the new size; and back.
    alt_key(a, 's');
    REQUIRE(a.menu_open());
    a.press(ui::system_menu::options);
    REQUIRE(a.window_name() == "options");
    for (const render::Size c : {tall, small}) {
        CAPTURE(c.h);
        a.set_canvas(c);
        a.input().mouse_move({c.w - 4, c.h - 4});
        a.frame(0);
        REQUIRE(a.window_name() == "options");
        CHECK(a.menu_open());
        check_options_fit(a, c);
    }
    click(a, {600, 470}, ui::Button::right);
    REQUIRE_FALSE(a.window_name() == "options");
    a.frame(0);
    CHECK(a.menu_open());  // the menu has the input again, as before the change
    click(a, {600, 470}, ui::Button::right);
    a.frame(0);
    REQUIRE_FALSE(a.modal_open());
    // A rule page keeps its state: scrolled at 480, everything in view at 1080, scrolling again at 480.
    open_rule_page(a, ui::system_menu::gameplay_tweaks, {630, 470});
    key(a, '+');
    REQUIRE(a.rule_window()->offset() > 0);
    a.set_canvas(tall);
    a.input().mouse_move({tall.w - 4, tall.h - 4});
    a.frame(0);
    REQUIRE(a.window_name() == "rules");
    CHECK_FALSE(a.rule_window()->scrolls());
    CHECK(a.rule_window()->offset() == 0);
    CHECK(a.window_rect().w == app::kOptionsWidth);
    CHECK(tall.h - (a.window_rect().y + a.window_rect().h) >= ui::kBottomBarHeight);
    check_frame(a.framebuffer(), a.window_rect());
    a.set_canvas(small);
    a.input().mouse_move({630, 470});
    a.frame(0);
    REQUIRE(a.window_name() == "rules");
    CHECK(a.rule_window()->scrolls());
    CHECK(a.window_rect() == render::Rect{106, 16, app::kOptionsScrollWidth, 432});
    check_frame(a.framebuffer(), a.window_rect());
}

// --- graphics rows of Optionen (issue #180) ------------------------------------------------------------------------

namespace {

// The canvas and factor of the map screen for `format` in a window of `window` pixels at `zoom`.
render::Presentation format_canvas(render::Size window, app::DisplayFormat format, std::int32_t zoom) {
    return render::compute_presentation(window, app::canvas_scaling(window, false, false, zoom, format));
}

}  // namespace

TEST_CASE("graphics: FORMAT gives the canvas its shape at every window size (#180)", "[app][options][display]") {
    using F = app::DisplayFormat;
    struct Case {
        render::Size window;
        std::int32_t zoom;
        F format;
        render::Size canvas;
        std::int32_t scale;
    };
    // The zoom is the best-fit one (1080 -> 2, 1440 -> 3); a shape that leaves less than 640 x 480 at it lowers it.
    const std::array<Case, 22> cases{{
        {{1920, 1080}, 2, F::automatic, {960, 540}, 2},  {{1920, 1080}, 2, F::r4_3, {720, 540}, 2},
        {{1920, 1080}, 2, F::r16_9, {960, 540}, 2},      {{1920, 1080}, 2, F::r16_10, {864, 540}, 2},
        {{1920, 1080}, 2, F::r21_9, {1920, 822}, 1},     {{1920, 1080}, 2, F::r32_9, {1920, 540}, 1},
        {{3440, 1440}, 3, F::automatic, {1146, 480}, 3}, {{3440, 1440}, 3, F::r4_3, {640, 480}, 3},
        {{3440, 1440}, 3, F::r16_9, {853, 480}, 3},      {{3440, 1440}, 3, F::r16_10, {768, 480}, 3},
        {{3440, 1440}, 3, F::r21_9, {1120, 480}, 3},     {{3440, 1440}, 3, F::r32_9, {1720, 483}, 2},
        {{2560, 1440}, 3, F::r4_3, {640, 480}, 3},       {{2560, 1440}, 3, F::r21_9, {1280, 548}, 2},
        {{1280, 720}, 0, F::automatic, {1280, 720}, 1},  {{1280, 720}, 0, F::r4_3, {960, 720}, 1},
        {{1280, 720}, 0, F::r16_10, {1152, 720}, 1},     {{1280, 720}, 0, F::r21_9, {1280, 548}, 1},
        {{1280, 720}, 0, F::r32_9, {1280, 480}, 1},  // 1280 x 360 would be below 480 rows: clamped, cut off
        {{3840, 2160}, 4, F::r16_9, {960, 540}, 4},      {{3840, 2160}, 4, F::r4_3, {720, 540}, 4},
        {{3840, 2160}, 4, F::r32_9, {1920, 540}, 2},
    }};
    for (const Case& c : cases) {
        CAPTURE(c.window.w, c.window.h, c.zoom, app::format_label(c.format));
        const render::Presentation p = format_canvas(c.window, c.format, c.zoom);
        CHECK(p.logical == c.canvas);
        CHECK(p.scale == c.scale);
        // Centred: the bars on both sides differ by at most one pixel.
        CHECK(std::abs(p.dest.x - (c.window.w - p.dest.x - p.dest.w)) <= 1);
        CHECK(std::abs(p.dest.y - (c.window.h - p.dest.y - p.dest.h)) <= 1);
        if (c.format != F::automatic && c.canvas.h > 480) {
            CHECK(app::fits_format(p.logical, c.format));  // unless the 480-row minimum cut the shape
        }
    }
    // The title stays 640 x 480 at the map screen's factor; the Classic canvas ignores the format.
    const render::ScalingSettings title = app::canvas_scaling({1920, 1080}, true, false, 2, F::r4_3);
    CHECK(render::compute_presentation({1920, 1080}, title).logical == render::Size{640, 480});
    CHECK(render::compute_presentation({1920, 1080}, title).scale == 2);
    const render::ScalingSettings classic = app::canvas_scaling({3440, 1440}, false, true, 3, F::r21_9);
    CHECK(render::compute_presentation({3440, 1440}, classic).logical == render::Size{640, 480});
    CHECK(render::compute_presentation({3440, 1440}, classic).scale == 3);
}

TEST_CASE("graphics: AUFLOESUNG lists the sizes of the chosen format, largest first (#180)",
          "[app][options][display]") {
    using F = app::DisplayFormat;
    CHECK(app::fits_format({2560, 1080}, F::r21_9));
    CHECK(app::fits_format({3440, 1440}, F::r21_9));
    CHECK(app::fits_format({3840, 1600}, F::r21_9));
    CHECK(app::fits_format({1366, 768}, F::r16_9));
    CHECK(app::fits_format({1920, 1200}, F::r16_10));
    CHECK(app::fits_format({5120, 1440}, F::r32_9));
    CHECK(app::fits_format({1024, 768}, F::r4_3));
    CHECK_FALSE(app::fits_format({1280, 1024}, F::r4_3));  // 5:4
    CHECK_FALSE(app::fits_format({1920, 1200}, F::r16_9));
    CHECK_FALSE(app::fits_format({1920, 1080}, F::r16_10));
    CHECK_FALSE(app::fits_format({}, F::automatic));
    for (const render::Size s : app::window_sizes({})) {
        int formats = 0;
        for (const F f : app::kDisplayFormats) {
            formats += f != F::automatic && app::fits_format(s, f) ? 1 : 0;
        }
        CAPTURE(s.w, s.h);
        CHECK(formats == 1);  // every usual size has exactly one format
    }
    // A monitor's modes (with a double and a 5:4 one): filtered, each once, largest first.
    const std::vector<render::Size> modes{{1920, 1080}, {1280, 1024}, {3440, 1440}, {1024, 768},  {1920, 1080},
                                          {2560, 1080}, {800, 600},   {1280, 720},  {1680, 1050}, {640, 480}};
    CHECK(app::resolution_choices(modes, F::r21_9) == std::vector<render::Size>{{3440, 1440}, {2560, 1080}});
    CHECK(app::resolution_choices(modes, F::r16_9) == std::vector<render::Size>{{1920, 1080}, {1280, 720}});
    CHECK(app::resolution_choices(modes, F::r4_3) == std::vector<render::Size>{{1024, 768}, {800, 600}, {640, 480}});
    CHECK(app::resolution_choices(modes, F::r16_10) == std::vector<render::Size>{{1680, 1050}});
    CHECK(app::resolution_choices(modes, F::r32_9).empty());
    const std::vector<render::Size> all = app::resolution_choices(modes, F::automatic);
    CHECK(all.size() == 9);
    CHECK(all.front() == render::Size{3440, 1440});
    CHECK(all.back() == render::Size{640, 480});
    // Window sizes: only those that fit the display's usable area (a 1080p screen less its task bar).
    const std::vector<render::Size> windows = app::window_sizes({1920, 1040});
    CHECK(std::ranges::find(windows, render::Size{1920, 1080}) == windows.end());
    CHECK(std::ranges::find(windows, render::Size{1600, 900}) != windows.end());
    CHECK(std::ranges::all_of(windows, [](render::Size s) { return s.w <= 1920 && s.h <= 1040; }));
    // A size another mode or format does not list becomes AUTO.
    CHECK(app::listed_resolution({1920, 1080}, all) == render::Size{1920, 1080});
    CHECK(app::listed_resolution({1920, 1200}, all) == render::Size{});
    // Labels and the keys of openA4.json.
    CHECK(app::resolution_label({}) == "AUTO");
    CHECK(app::resolution_label({3440, 1440}) == "3440 X 1440");
    CHECK(app::resolution_key({}) == "auto");
    CHECK(app::parse_resolution("2560x1080") == render::Size{2560, 1080});
    CHECK(app::parse_resolution("auto") == render::Size{});
    CHECK(app::parse_resolution("320x200") == render::Size{});  // below 640 x 480
    CHECK(app::parse_resolution("19x20x30") == render::Size{});
    for (const F f : app::kDisplayFormats) {
        CHECK(app::parse_display_format(app::format_key(f)) == f);
    }
    CHECK_FALSE(app::parse_display_format("5:4").has_value());
}

TEST_CASE("graphics: the settings keep FORMAT, AUFLOESUNG and the screen mode (#180)", "[app][options][display]") {
    Fixture fx("graphics-settings");
    const fs::path file = fx.root / "openA4.json";
    app::Settings s;
    s.fullscreen = true;
    s.display_format = app::DisplayFormat::r21_9;
    s.resolution = {3440, 1440};
    REQUIRE(app::save_settings(file, s, nullptr));
    bool found = false;
    const app::Settings back = app::load_settings(file, found);
    CHECK(found);
    CHECK(app::display_of(back) == app::display_of(s));
    // Defaults (an older file without the keys) and junk: AUTO.
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << R"({"fullscreen": false, "display_format": "5:4", "resolution": "huge"})";
    }
    const app::Settings junk = app::load_settings(file, found);
    CHECK(junk.display_format == app::DisplayFormat::automatic);
    CHECK(junk.resolution == render::Size{});
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << R"({"speed": 40})";
    }
    CHECK(app::display_of(app::load_settings(file, found)) == app::DisplaySettings{});
}

namespace {

constexpr render::Size kTitle{640, 480};

// Optionen on the 640 x 480 title, scrolled to the end (the graphics rows are the last).
void open_options_at_end(app::GameApp& a) {
    click(a, menu_item(2));
    REQUIRE(a.window_name() == "options");
    const render::Point o = opt_origin(kTitle);
    a.wheel(0, -20, false, {o.x + 300, o.y + 40});
    a.input().mouse_move({630, 470});
    a.frame(0);
}

// A point in row `r` of the drop-down list opened from button `id` with `rows` rows, the title window scrolled to
// the end; placed as options.cpp does: below the button when there is room, else above it, else as low as it fits.
render::Point drop_row(std::uint16_t id, int rows, int r) {
    const render::Point o = opt_origin(kTitle);
    const std::int32_t win_h = opt_size(kTitle).h;
    const render::Rect b = opt_box(id);
    const std::int32_t h = 27 + rows * 19 - 1 + 9;
    std::int32_t y = b.y - opt_end(kTitle) + b.h + 1;
    if (y + h > win_h - 4) {
        y = b.y - opt_end(kTitle) - 1 - h;
    }
    if (y < 4) {
        y = std::max(4, win_h - 4 - h);
    }
    return {o.x + b.x + 20, o.y + y + 27 + 19 * r + 5};
}

// The JA / NEIN buttons of BEHALTEN?, centred over the window.
render::Point confirm_button(render::Size canvas, bool keep) {
    const render::Point o = opt_origin(canvas);
    const render::Size s = opt_size(canvas);
    const render::Point pos{(s.w - 208) / 2, (s.h - 64) / 2};
    return {o.x + pos.x + (keep ? 16 : 208 - 16 - 84) + 10, o.y + pos.y + 34 + 5};
}

void press_key(app::GameApp& a, ui::Key k) {
    a.input().key({.key = k});
    a.frame(0);
}

}  // namespace

TEST_CASE("graphics: GRAFIK, FORMAT and AUFLOESUNG in Optionen; drop-down lists by mouse, keys and wheel (#180)",
          "[app][options][display]") {
    // Last rows of the Modern content: GRAFIK in a row of its own below NEWS-CLIPS and MAUS IM FENSTER (#178, #181),
    // FORMAT | AUFLÖSUNG below it, as wide as their column.
    const render::Rect news = opt_box(opt_section(kOptNews, true));
    const render::Rect full = opt_box(app::kOptionsFullscreen);
    const render::Rect format = opt_box(app::kOptionsFormat);
    const render::Rect res = opt_box(app::kOptionsResolution);
    CHECK(full.y == news.y + 37);
    CHECK(full.x == 8);
    CHECK(opt_box(app::kOptionsWindowed).x == 8 + 97);
    CHECK(format.y == full.y + 37);
    CHECK(format.x == 8);
    CHECK(res.x == 206);
    CHECK(format.w == 194);
    CHECK(res.w == 194);
    CHECK(format.y == res.y);
    const render::Rect autosave = opt_box(app::kOptionsAutosave);  // #260: the row below FORMAT / AUFLÖSUNG
    CHECK(autosave.y == format.y + 37);
    CHECK(autosave.x == 8);
    CHECK(autosave.w == 194);
    CHECK(autosave.y + autosave.h + 11 + 111 == app::kOptionsContentHeight);
    // AUTO-PAUSE (#267) beside AUTOSAVE (the message log moved to INFORMATION, #314), COLOUR-BLIND MODE below it.
    const render::Rect auto_pause = opt_box(app::kOptionsAutoPause);
    const render::Rect colour_blind = opt_box(app::kOptionsColourBlind);
    const render::Rect pack = opt_box(app::kOptionsLanguagePack);
    CHECK(auto_pause.y == autosave.y);
    CHECK(auto_pause.x == 206);
    CHECK(auto_pause.w == 194);
    CHECK(colour_blind.y == autosave.y + 37);
    CHECK(colour_blind.x == 8);
    // LARGER TEXT (#286) right of COLOUR-BLIND MODE, LANGUAGE PACK (#269) left in the row below.
    const render::Rect larger = opt_box(app::kOptionsLargerText);
    CHECK(larger.y == colour_blind.y);
    CHECK(larger.x == 206);
    CHECK(larger.w == 194);
    CHECK(pack.y == larger.y + 37);
    CHECK(pack.x == 8);
    CHECK(pack.w == 194);
    // AUFZEICHNEN (#288) right of LANGUAGE PACK; MUSIKQUELLE (#289) alone in the last row, as wide as the page.
    const render::Rect replays_button = opt_box(app::kOptionsReplays);
    const render::Rect music_button = opt_box(app::kOptionsMusicSource);
    CHECK(replays_button.y == pack.y);
    CHECK(replays_button.x == 206);
    CHECK(music_button.y == pack.y + 37);
    CHECK(music_button.x == 8);
    CHECK(music_button.w == 392);
    CHECK(music_button.y + music_button.h + 11 == app::kOptionsContentHeight);
    // The captions in the large label font with the real umlaut (composed from O and two dots, #146).
    const std::vector<formats::FmtRecord> de =
        app::options_modern_records(app::options_builtin_records(), app::Language::de,
                                    {.format = app::DisplayFormat::r21_9, .resolution = {3440, 1440}});
    const auto has = [](const std::vector<formats::FmtRecord>& recs, char type, std::string_view t) {
        return std::ranges::any_of(recs, [&](const formats::FmtRecord& r) { return r.type == type && r.text == t; });
    };
    CHECK(has(de, '6', "GRAFIK"));
    CHECK(has(de, '6', "AUFLgSUNG"));
    CHECK(has(de, '6', "FORMAT"));
    CHECK(has(de, 'B', "VOLLBILD"));
    CHECK(has(de, 'B', "FENSTER"));
    CHECK(has(de, 'B', "21:9"));
    CHECK(has(de, 'B', "3440 X 1440"));
    const std::vector<formats::FmtRecord> en =
        app::options_modern_records(app::options_builtin_records(), app::Language::en);
    CHECK(has(en, '6', "GRAPHICS"));
    CHECK(has(en, '6', "ASPECT RATIO"));
    CHECK(has(en, '6', "RESOLUTION"));
    CHECK(has(en, 'B', "FULLSCREEN"));
    CHECK(has(en, 'B', "WINDOW"));
    CHECK(has(en, 'B', "AUTO"));
    // #249: both clock buttons have an English label that fits their box (the German page keeps 24 ST. / 12 ST.).
    CHECK(has(en, 'B', "24 HRS"));
    CHECK(has(en, 'B', "AM / PM"));
    CHECK(has(de, 'B', "24 ST."));
    for (const formats::FmtRecord& r : en) {
        if (r.type == 'B' && (r.text == "24 HRS" || r.text == "AM / PM")) {
            CHECK(static_cast<std::int32_t>(r.text.size()) * 8 <= r.numbers[2] - 2);
        }
    }
    // An edition's window with an empty 24 h label gets the built-in English one too.
    std::vector<formats::FmtRecord> blank = app::options_builtin_records();
    blank[3].text.clear();
    CHECK(has(app::options_modern_records(blank, app::Language::en), 'B', "24 HRS"));
    // #386: the English floppy's own 24 h label ("24 HOURS", 64 px) does not fit the half-width button: the short one.
    std::vector<formats::FmtRecord> floppy = app::options_builtin_records();
    floppy[2].text = "AM / PM";
    floppy[3].text = "24 HOURS";
    const std::vector<formats::FmtRecord> floppy_en = app::options_modern_records(floppy, app::Language::en);
    CHECK(has(floppy_en, 'B', "24 HRS"));
    CHECK_FALSE(has(floppy_en, 'B', "24 HOURS"));

    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas(kTitle);
    a.set_display_info({}, {});  // no display information: every usual window size
    open_options_at_end(a);
    const render::Framebuffer8& fb = a.framebuffer();
    const render::Point o = opt_origin(kTitle);
    const std::int32_t end = opt_end(kTitle);
    CHECK(opt_chosen(fb, o, app::kOptionsWindowed, end));  // a window: FENSTER green
    CHECK_FALSE(opt_chosen(fb, o, app::kOptionsFullscreen, end));
    // The drop-down button shows its arrow at the right end.
    CHECK(fb.at({o.x + format.x + format.w - 8 - 4, o.y + format.y - end + 7}) == ui::colour::black);
    // FORMAT: the list of six, AUTO marked; Esc closes only the list.
    click(a, opt_at(o, app::kOptionsFormat, end));
    REQUIRE(a.window_name() == "options");
    a.input().mouse_move({630, 470});
    a.frame(0);
    CHECK(fb.at(drop_row(app::kOptionsFormat, 6, 0)) == 0xCB);  // AUTO, the current value
    CHECK(fb.at(drop_row(app::kOptionsFormat, 6, 1)) == ui::colour::grey);
    press_key(a, ui::Key::escape);
    REQUIRE(a.window_name() == "options");
    CHECK(opt_chosen(fb, o, app::kOptionsWindowed, end));  // the content again
    // Keys: Down twice marks 16:9, Up once 4:3, Enter picks it; BEHALTEN? (10) then waits.
    click(a, opt_at(o, app::kOptionsFormat, end));
    a.input().mouse_move({630, 470});
    press_key(a, ui::Key::down);
    press_key(a, ui::Key::down);
    CHECK(fb.at(drop_row(app::kOptionsFormat, 6, 2)) == 0xCB);
    press_key(a, ui::Key::up);
    CHECK(fb.at(drop_row(app::kOptionsFormat, 6, 1)) == 0xCB);
    press_key(a, ui::Key::enter);
    CHECK(a.settings().display_format == app::DisplayFormat::r4_3);
    CHECK(a.display_confirm_seconds() == 10);
    key(a, 'j');  // J = JA
    // The wheel moves the mark of a short list; a click on a row picks it.
    click(a, opt_at(o, app::kOptionsFormat, end));
    a.wheel(0, -3, false, drop_row(app::kOptionsFormat, 6, 0));  // from 4:3 (1) three down: 21:9
    a.input().mouse_move({630, 470});
    a.frame(0);
    CHECK(fb.at(drop_row(app::kOptionsFormat, 6, 4)) == 0xCB);
    click(a, drop_row(app::kOptionsFormat, 6, 5));  // 32:9
    CHECK(a.settings().display_format == app::DisplayFormat::r32_9);
    key(a, 'j');  // J = JA
    click(a, opt_at(o, app::kOptionsFormat, end));
    click(a, drop_row(app::kOptionsFormat, 6, 0));  // AUTO
    CHECK(a.settings().display_format == app::DisplayFormat::automatic);
    key(a, 'j');  // J = JA
    // AUFLÖSUNG in a window: AUTO and the usual sizes, more than the list shows (12 rows): it scrolls with its arrows
    // and the wheel, the keys move the mark and the rows along.
    click(a, opt_at(o, app::kOptionsResolution, end));
    a.input().mouse_move({630, 470});
    a.frame(0);
    const std::vector<render::Size> sizes =
        app::resolution_choices(app::window_sizes({}), app::DisplayFormat::automatic);
    REQUIRE(sizes.size() + 1 > 12);
    CHECK(fb.at(drop_row(app::kOptionsResolution, 12, 0)) == 0xCB);   // AUTO, at the top
    a.wheel(0, -2, false, drop_row(app::kOptionsResolution, 12, 3));  // two entries down: AUTO out of sight
    a.input().mouse_move({630, 470});
    a.frame(0);
    CHECK(fb.at(drop_row(app::kOptionsResolution, 12, 0)) == 0xCB);  // the mark kept in view: now the first row
    click(a, drop_row(app::kOptionsResolution, 12, 1));              // entry 3 = the third size
    CHECK(a.settings().resolution == sizes[2]);
    key(a, 'j');
    click(a, opt_at(o, app::kOptionsResolution, end));
    a.input().mouse_move({630, 470});
    press_key(a, ui::Key::end);
    press_key(a, ui::Key::enter);  // the last entry: the smallest size
    CHECK(a.settings().resolution == render::Size{640, 480});
    key(a, 'j');  // J = JA
    click(a, opt_at(o, app::kOptionsResolution, end));
    press_key(a, ui::Key::home);
    press_key(a, ui::Key::enter);
    CHECK(a.settings().resolution == render::Size{});  // AUTO
    key(a, 'j');                                       // J = JA
    // A right click closes the list, a second one Optionen.
    click(a, opt_at(o, app::kOptionsResolution, end));
    click(a, {630, 470}, ui::Button::right);
    REQUIRE(a.window_name() == "options");
    click(a, {630, 470}, ui::Button::right);
    CHECK_FALSE(a.window_open());
}

TEST_CASE("graphics: a change applies at once and is undone without BEHALTEN? (#180)", "[app][options][display]") {
    Fixture fx;
    app::AppConfig config = fx.config();
    config.persist_settings = true;
    const fs::path file = config.dirs.config_file();
    REQUIRE(app::ensure_user_dirs(config.dirs, nullptr));
    app::GameApp a(fx.resources(), config, app::Settings{});
    a.set_canvas(kTitle);
    a.set_display_info({{2560, 1440}, {1920, 1080}, {1280, 1024}, {1280, 720}}, {2560, 1400});
    open_options_at_end(a);
    const render::Point o = opt_origin(kTitle);
    const std::int32_t end = opt_end(kTitle);
    bool found = false;
    // VOLLBILD: at once, the file keeps the old value until the answer.
    click(a, opt_at(o, app::kOptionsFullscreen, end));
    CHECK(a.settings().fullscreen);
    CHECK(a.display_confirm_seconds() == 10);
    CHECK_FALSE(app::load_settings(file, found).fullscreen);
    // BEHALTEN? takes every click: the other buttons do nothing meanwhile.
    click(a, opt_at(o, app::kOptionsWindowed, end));
    CHECK(a.settings().fullscreen);
    // The countdown: 3 s later 7 are left, after 10 s the change is undone.
    a.frame(3'000'000);
    CHECK(a.display_confirm_seconds() == 7);
    a.frame(6'900'000);
    CHECK(a.display_confirm_seconds() == 1);
    a.frame(200'000);
    CHECK_FALSE(a.display_confirm_seconds().has_value());
    CHECK_FALSE(a.settings().fullscreen);
    REQUIRE(a.window_name() == "options");
    a.input().mouse_move({630, 470});
    a.frame(0);
    CHECK(opt_chosen(a.framebuffer(), o, app::kOptionsWindowed, end));
    // Fullscreen with a display mode of 16:9: JA keeps both and stores them.
    click(a, opt_at(o, app::kOptionsFullscreen, end));
    click(a, confirm_button(kTitle, true));
    CHECK_FALSE(a.display_confirm_seconds().has_value());
    CHECK(app::load_settings(file, found).fullscreen);
    click(a, opt_at(o, app::kOptionsFormat, end));
    click(a, drop_row(app::kOptionsFormat, 6, 2));  // 16:9
    click(a, confirm_button(kTitle, true));
    click(a, opt_at(o, app::kOptionsResolution, end));
    a.input().mouse_move({630, 470});
    press_key(a, ui::Key::down);  // AUTO, 2560 x 1440, 1920 x 1080, 1280 x 720 (the 5:4 mode is no 16:9)
    press_key(a, ui::Key::enter);
    CHECK(a.settings().resolution == render::Size{2560, 1440});
    // Two changes in a row go back to the state before the first; NEIN (or Esc) answers at once.
    click(a, opt_at(o, app::kOptionsFormat, end));  // BEHALTEN? is up: nothing opens
    press_key(a, ui::Key::escape);
    CHECK(a.settings().resolution == render::Size{});
    CHECK(app::load_settings(file, found).display_format == app::DisplayFormat::r16_9);
    click(a, opt_at(o, app::kOptionsResolution, end));
    press_key(a, ui::Key::down);
    press_key(a, ui::Key::enter);
    click(a, opt_at(o, app::kOptionsWindowed, end));  // ignored: BEHALTEN? is up
    click(a, confirm_button(kTitle, false));
    CHECK(a.settings().resolution == render::Size{});
    CHECK(a.settings().fullscreen);
    // A format change drops a resolution the new shape does not have.
    click(a, opt_at(o, app::kOptionsResolution, end));
    press_key(a, ui::Key::down);
    press_key(a, ui::Key::enter);
    a.input().key({.key = ui::Key::character, .ch = 'j'});  // J = JA
    a.frame(0);
    CHECK(a.settings().resolution == render::Size{2560, 1440});
    CHECK_FALSE(a.display_confirm_seconds().has_value());
    click(a, opt_at(o, app::kOptionsFormat, end));
    click(a, drop_row(app::kOptionsFormat, 6, 1));  // 4:3: no 2560 x 1440
    CHECK(a.settings().resolution == render::Size{});
    press_key(a, ui::Key::enter);  // Enter = JA
    CHECK_FALSE(a.display_confirm_seconds().has_value());
    const app::Settings stored = app::load_settings(file, found);
    CHECK(stored.display_format == app::DisplayFormat::r4_3);
    CHECK(stored.resolution == render::Size{});
    CHECK(stored.fullscreen);
    // F11: stored at once, no question.
    a.toggle_fullscreen();
    CHECK_FALSE(a.settings().fullscreen);
    CHECK_FALSE(a.display_confirm_seconds().has_value());
    CHECK_FALSE(app::load_settings(file, found).fullscreen);
}

TEST_CASE("graphics: a FORMAT change is written to openA4.json only once it is kept (#254)",
          "[app][options][display]") {
    Fixture fx;
    app::AppConfig config = fx.config();
    config.persist_settings = true;
    const fs::path file = config.dirs.config_file();
    REQUIRE(app::ensure_user_dirs(config.dirs, nullptr));
    app::GameApp a(fx.resources(), config, app::Settings{});
    a.set_canvas(kTitle);
    a.set_display_info({{2560, 1440}, {1920, 1080}, {1280, 1024}, {1280, 720}}, {2560, 1400});
    open_options_at_end(a);
    const render::Point o = opt_origin(kTitle);
    const std::int32_t end = opt_end(kTitle);
    const auto stored_format = [&] {
        bool found = false;
        return app::load_settings(file, found).display_format;
    };
    const auto pick_16_9 = [&] {
        click(a, opt_at(o, app::kOptionsFormat, end));
        click(a, drop_row(app::kOptionsFormat, 6, 2));
    };
    // The change is live at once, the file keeps the old value while BEHALTEN? waits.
    pick_16_9();
    CHECK(a.settings().display_format == app::DisplayFormat::r16_9);
    CHECK(a.display_confirm_seconds().has_value());
    CHECK(stored_format() == app::DisplayFormat::automatic);
    // NEIN: undone, the file is unchanged.
    click(a, confirm_button(kTitle, false));
    CHECK(a.settings().display_format == app::DisplayFormat::automatic);
    CHECK(stored_format() == app::DisplayFormat::automatic);
    // No answer: the countdown undoes it, the file is unchanged.
    pick_16_9();
    a.frame(10'500'000);
    CHECK_FALSE(a.display_confirm_seconds().has_value());
    CHECK(a.settings().display_format == app::DisplayFormat::automatic);
    CHECK(stored_format() == app::DisplayFormat::automatic);
    // A second setting changed while BEHALTEN? waits (F11) must not carry the format into the file either.
    pick_16_9();
    a.toggle_fullscreen();
    CHECK(stored_format() == app::DisplayFormat::automatic);
    // JA: kept and stored.
    click(a, confirm_button(kTitle, true));
    CHECK(stored_format() == app::DisplayFormat::r16_9);
}

TEST_CASE("graphics: on the map screen the new canvas lays Optionen out again with BEHALTEN? (#180)",
          "[app][options][display]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas(kTitle);
    REQUIRE(a.new_game(0));
    const render::Size wide{960, 540};
    a.set_canvas(wide);
    a.frame(0);
    a.press(ui::system_menu::options);
    REQUIRE(a.window_name() == "options");
    const render::Point o = opt_origin(wide);
    a.wheel(0, -20, false, {o.x + 300, o.y + 40});
    click(a, opt_at(o, app::kOptionsFormat, opt_end(wide)));
    a.input().mouse_move({wide.w - 4, wide.h - 4});
    press_key(a, ui::Key::down);
    press_key(a, ui::Key::enter);  // 4:3
    REQUIRE(a.settings().display_format == app::DisplayFormat::r4_3);
    // main.cpp: the next frame's canvas has the new shape (a 1920 x 1080 window at zoom 2).
    const render::Size canvas = format_canvas({1920, 1080}, a.settings().display_format, 2).logical;
    REQUIRE(canvas == render::Size{720, 540});
    a.set_canvas(canvas);
    a.input().mouse_move({canvas.w - 4, canvas.h - 4});
    a.frame(0);
    REQUIRE(a.window_name() == "options");
    CHECK(a.display_confirm_seconds() == 10);
    check_options_fit(a, canvas);
    // BEHALTEN? is drawn: its JA button (grey) answers.
    const render::Point yes = confirm_button(canvas, true);
    CHECK(a.framebuffer().at(yes) == ui::colour::grey);
    click(a, yes);
    CHECK_FALSE(a.display_confirm_seconds().has_value());
    CHECK(a.settings().display_format == app::DisplayFormat::r4_3);
    // NEIN goes back: the canvas follows and Optionen opens once more.
    click(a, opt_at(opt_origin(canvas), app::kOptionsFormat, opt_end(canvas)));
    a.input().mouse_move({canvas.w - 4, canvas.h - 4});
    press_key(a, ui::Key::home);
    press_key(a, ui::Key::enter);  // AUTO
    a.set_canvas({960, 540});
    a.frame(0);
    REQUIRE(a.window_name() == "options");
    click(a, confirm_button({960, 540}, false));
    CHECK(a.settings().display_format == app::DisplayFormat::r4_3);
}

namespace {

// The left-panel pictures for the SYMBOLLEISTE tests: one index per picture.
constexpr std::uint8_t kC1A = 41;
constexpr std::uint8_t kC3A = 43;
constexpr std::uint8_t kC4A = 45;
constexpr std::uint8_t kQuick = 47;

void add_left_panel_pictures(Fixture& fx) {
    fx.pics.add("MENUC1A.256", 32, 216, kC1A);
    fx.pics.add("MENUC1B.256", 128, 216, 42);
    fx.pics.add("MENUC3A.256", 32, 216, kC3A);
    fx.pics.add("MENUC3B.256", 128, 216, 44);
    fx.pics.add("MENUC4A.256", 32, 216, kC4A);
    fx.pics.add("MENUC4B.256", 128, 216, 46);
    fx.pics.add("MENUQK.256", 32, 432, kQuick);
}

bool has_window(const app::GameApp& a, std::string_view name) {
    const std::vector<std::string_view> w = a.game_windows();
    return std::find(w.begin(), w.end(), name) != w.end();
}

}  // namespace

TEST_CASE(
    "Bottom edge: the bottom bar's buttons and corners react at the last pixel row in Modern, not in Classic (#311)",
    "[app][ui][edge]") {
    Fixture fx;
    for (const bool full : {true, false}) {
        CAPTURE(full);
        for (const render::Size size : {render::Size{800, 600}, render::Size{1280, 600}}) {
            CAPTURE(size.w, size.h);
            const std::int32_t bar_x = (size.w - 640) / 2;
            const std::int32_t last = size.h - 1;
            std::vector<std::pair<render::Point, std::string_view>> probes{{{bar_x + 60, last}, "sales_bar"},
                                                                           {{bar_x + 160, last}, "report"}};
            // The bar's left padding (original x 0..15) belongs to Umsatz: with the panels down to the screen bottom
            // the corner itself is the left panel's.
            probes.push_back({{bar_x + 2, last}, "sales_bar"});
            for (const auto& [p, window] : probes) {
                CAPTURE(p.x, p.y, window);
                app::Settings s;
                s.extras.classic_canvas = !full;
                app::GameApp a(fx.resources(), fx.config(), s);
                start_map_game(a);
                a.set_canvas(size);
                a.frame(0);
                const bool before = has_window(a, window);
                click(a, p);
                CHECK((has_window(a, window) && !before) == full);
            }
        }
    }
}

TEST_CASE("Right edge: no right-panel box reaches the panel's last pixel column, Modern or Classic (#357)",
          "[app][ui][edge]") {
    for (const bool modern : {true, false}) {
        CAPTURE(modern);
        const app::PanelGeometry g{.x_sat = 480, .column = 592, .trim_fast_edge = modern, .bmp = modern};
        for (const int window : {0, 1}) {
            for (const ui::HitEntry& e : app::panel_hit_table(window, g)) {
                if (e.kind != ui::kHitEnd && e.id != 0 && e.x1 >= g.column) {
                    CHECK(e.x2 <= g.column + 41);  // the original's own boxes end at c + 40/41: 6 columns stay dead
                }
            }
        }
    }
}

TEST_CASE("Symbolleiste: EIN swaps the left panels for MENUQK at once, its cells start tools, 0x80..0x83 do nothing",
          "[app][options][ui][g1]") {
    Fixture fx;
    add_left_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    const render::Framebuffer8& fb = a.framebuffer();
    CHECK_FALSE(a.settings().quick_menu);  // DIP.DAT default AUS
    CHECK(fb.at({10, 100}) == kC1A);
    CHECK(fb.at({10, 300}) == kC3A);
    // Both sub-menus open (PROJEKT as the lower one), then Optionen > SYMBOLLEISTE EIN (270c:0000 case 0x3F2).
    a.press(app::code::trains);
    a.press(app::code::project);  // Modern: closes BUSSE & ZÜGE (#206)
    CHECK_FALSE(has_window(a, "submenu_trains"));
    REQUIRE(has_window(a, "submenu_project"));
    a.press(ui::system_menu::options);
    REQUIRE(a.window_name() == "options");
    click(a, opt_at(opt_origin({640, 480}), kOptQuickOn));
    CHECK(a.settings().quick_menu);
    // The sub-menus closed, Optionen stays open, and the icon strip is drawn while it is open (verified headless:
    // capture with Optionen still open, MENUQK at (0, 16) pixel for pixel).
    CHECK(a.window_name() == "options");
    CHECK_FALSE(has_window(a, "submenu_trains"));
    CHECK_FALSE(has_window(a, "submenu_project"));
    CHECK(fb.at({10, 16}) == kQuick);
    CHECK(fb.at({10, 300}) == kQuick);
    CHECK(fb.at({10, 447}) == kQuick);
    click(a, {300, 440}, ui::Button::right);  // Esc closes Optionen
    CHECK_FALSE(a.window_open());
    a.frame(0);
    CHECK(fb.at({10, 100}) == kQuick);
    // The map view keeps its left edge (x 32): MENUQK is as wide as the text panels.
    CHECK(fb.at({32, 100}) != kQuick);
    // The labels (BUSSE & ZÜGE at the top, BAUEN below the icons) do nothing, the codes 0x80..0x83 are ignored.
    click(a, {8, 30});
    click(a, {8, 420});
    a.press(app::code::trains);
    a.press(app::code::build);
    CHECK(a.game_windows().empty());
    CHECK(fb.at({10, 100}) == kQuick);
    // An icon cell starts its tool (DS:0x3140; BAHNHOF = tool 3, the fourth cell of the first column).
    click(a, {8, 73 + 3 * 18 + 8});
    REQUIRE_FALSE(a.game_windows().empty());
    CHECK(a.game_windows().back() == "tool_station");
    click(a, {300, 200}, ui::Button::right);  // Esc ends the session; the strip stays
    a.frame(0);
    CHECK(a.game_windows().empty());
    CHECK(fb.at({10, 100}) == kQuick);
    // SYMBOLLEISTE AUS: the A pictures again, MENUC4A since PROJEKT was the last lower button (DS:0x0EEE).
    a.press(ui::system_menu::options);
    REQUIRE(a.window_name() == "options");
    click(a, opt_at(opt_origin({640, 480}), static_cast<std::uint16_t>(kOptQuickOn - 1)));  // SYMBOLLEISTE AUS
    CHECK_FALSE(a.settings().quick_menu);
    CHECK(fb.at({10, 100}) == kC1A);
    CHECK(fb.at({10, 300}) == kC4A);
    click(a, {300, 440}, ui::Button::right);
    a.press(app::code::trains);
    CHECK(has_window(a, "submenu_trains"));
}

TEST_CASE("right click closes the sub-menu opened last (comfort option); the original and Classic keep it open",
          "[app][options][ui][g1]") {
    for (const bool on : {true, false}) {
        INFO("option " << on);
        Fixture fx;
        add_left_panel_pictures(fx);
        app::Settings s;
        s.extras.right_click_closes_menu = on;
        s.extras.classic_canvas = true;  // two open sub-menus only exist in Classic (#206)
        app::GameApp a(fx.resources(), fx.config(), s);
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        a.frame(0);
        const render::Framebuffer8& fb = a.framebuffer();
        a.press(app::code::trains);
        a.press(app::code::build);
        a.press(app::code::sales);  // a non-modal window after them: it stays
        REQUIRE(has_window(a, "submenu_trains"));
        REQUIRE(has_window(a, "submenu_build"));
        click(a, {300, 150}, ui::Button::right);  // on the map
        a.frame(0);
        CHECK(has_window(a, "submenu_trains"));
        CHECK(has_window(a, "submenu_build") != on);
        CHECK(has_window(a, "sales_bar"));
        CHECK(a.game_windows().size() == (on ? 2U : 3U));
        if (on) {
            CHECK(fb.at({10, 300}) == kC3A);  // the closed look again
        }
        a.input().key({.key = ui::Key::escape});  // Esc is the same event
        a.frame(0);
        CHECK(has_window(a, "submenu_trains") != on);
        if (on) {
            CHECK(fb.at({10, 100}) == kC1A);
        }
        // A tool session still ends on the right click, its sub-menu stays (the session ends first). With the option
        // off BAUEN is still open and PROJEKT only switches that panel.
        a.press(app::code::project);
        const std::vector<std::string_view> before = a.game_windows();
        click(a, {70, 249 + 9});  // TUNNEL, the first cell of the PROJEKT grid
        REQUIRE(a.game_windows().back() == "tool_tunnel");
        click(a, {300, 150}, ui::Button::right);
        a.frame(0);
        CHECK(a.game_windows() == before);
    }
}

TEST_CASE("Modern: opening a left sub-menu closes the other one; Classic keeps both open (#206)", "[app][ui][g1]") {
    const std::array<std::pair<std::uint16_t, const char*>, 3> menus{{{app::code::trains, "submenu_trains"},
                                                                      {app::code::build, "submenu_build"},
                                                                      {app::code::project, "submenu_project"}}};
    for (const bool classic : {false, true}) {
        for (const auto& [first, first_name] : menus) {
            for (const auto& [second, second_name] : menus) {
                if (first == second) {
                    continue;
                }
                INFO(first_name << " then " << second_name << (classic ? " (Classic)" : " (Modern)"));
                Fixture fx;
                add_left_panel_pictures(fx);
                app::Settings s;
                s.extras.classic_canvas = classic;
                app::GameApp a(fx.resources(), fx.config(), s);
                a.set_canvas({640, 480});
                REQUIRE(a.new_game(0));
                a.frame(0);
                a.press(first);
                REQUIRE(has_window(a, first_name));
                a.press(second);
                if (first != app::code::trains && second != app::code::trains) {
                    // BAUEN and PROJEKT share the lower panel: the open window just switches its picture.
                    CHECK(has_window(a, first_name));
                    CHECK_FALSE(has_window(a, second_name));
                    continue;
                }
                CHECK(has_window(a, second_name));
                CHECK(has_window(a, first_name) == classic);
            }
        }
    }
}

TEST_CASE("Symbolleiste: a stored EIN draws MENUQK from the start, lengthened on a widescreen canvas",
          "[app][options][ui][g1]") {
    Fixture fx;
    add_left_panel_pictures(fx);
    app::Settings s;
    s.quick_menu = true;
    app::GameApp a(fx.resources(), fx.config(), s);
    a.set_canvas({1280, 720});
    REQUIRE(a.new_game(0));
    a.frame(0);
    const render::Framebuffer8& fb = a.framebuffer();
    CHECK(fb.at({10, 16}) == kQuick);
    CHECK(fb.at({10, 700}) == kQuick);  // the strip runs down to the bottom like the lower text panel
    // The cells keep their place at the top (the panel is lengthened below them).
    click(a, {23, 183 + 8});  // PROJEKT column: tool 20 (TUNNEL)
    REQUIRE_FALSE(a.game_windows().empty());
    CHECK(a.game_windows().back() == "tool_tunnel");
}

TEST_CASE("rule pages: the legend shows the rule of each visible row, also scrolled (owner bug)", "[app][rules][ui]") {
    for (const app::RuleMode mode : {app::RuleMode::fixes, app::RuleMode::tweaks}) {
        CAPTURE(mode == app::RuleMode::fixes);
        Fixture fx;
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        a.set_canvas({640, 480});
        click(a, menu_item(mode == app::RuleMode::fixes ? 3 : 4));
        REQUIRE(a.window_name() == "rules");
        const app::RuleWindow& w = *a.rule_window();
        for (const bool scrolled : {false, true}) {
            if (scrolled) {
                key(a, '+');
                CHECK(w.offset() > 0);
            }
            int seen = 0;
            for (std::size_t i = 0; i < w.rows().size(); ++i) {
                const app::RuleWindow::RowBoxes b = w.row_boxes(i);
                if (w.rows()[i].id.empty() || b.heading.h < 13) {
                    continue;  // a group heading or a rule not wholly in view
                }
                INFO("row " << i);
                a.input().mouse_move(centre_of(a, b.heading));
                a.frame(0);
                CHECK(w.hovered() == static_cast<int>(i));
                CHECK(w.legend()[0].starts_with(app::to_small_text(w.rows()[i].label)));
                ++seen;
            }
            CHECK(seen >= 4);
        }
    }
}
TEST_CASE("System menu: Mods opens the mod manager, the map editor only on the title", "[app][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    click(a, menu_item(5));  // Mods
    CHECK(a.window_name() == "mods");
    CHECK_FALSE(a.menu_open());
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
    CHECK(a.window_name().empty());
    CHECK(a.menu_open());    // back to the System menu on the title screen
    click(a, menu_item(6));  // Karteneditor
    CHECK(a.editor_requested());
    CHECK(a.quit_requested());

    app::GameApp g(fx.resources(), fx.config(), app::Settings{});
    g.set_canvas({640, 480});
    REQUIRE(g.new_game(0));
    g.frame(0);
    while (g.message_open()) {
        click(g, {300, 200});
    }
    alt_key(g, 's');
    click(g, menu_item(7));  // on the map screen row 7 is Spielinfo
    CHECK(g.window_name() == "info");
    CHECK_FALSE(g.editor_requested());
}

TEST_CASE("System menu: the title hides the rows without a function, the wheel steps the game speed",
          "[app][ui][speed]") {
    Fixture fx;
    app::Settings st;
    st.speed = 40;  // not 80: the start speed leaves no room to step up
    app::GameApp a(fx.resources(), fx.config(), st);
    a.set_canvas({640, 480});
    REQUIRE(a.menu_open());
    const int speed = a.settings().speed;
    // The wheel over Spieltakt: up = faster, down = slower, two per notch like the arrows; elsewhere nothing.
    a.wheel(0, 1, false, menu_item(kTitleSpeedRow));
    CHECK(a.settings().speed == speed + 2);
    a.wheel(0, -2, false, menu_item(kTitleSpeedRow));
    CHECK(a.settings().speed == speed - 2);
    a.wheel(0, 1, false, menu_item(kTitleClassicRow));
    CHECK(a.settings().speed == speed - 2);
    // Classic keeps the original's behaviour.
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp c(fx.resources(), fx.config(), classic);
    c.set_canvas({640, 480});
    const int classic_speed = c.settings().speed;
    c.wheel(0, 1, false, menu_item(5));
    CHECK(c.settings().speed == classic_speed);
}

// A running game on an 800x600 canvas with every opening message closed.
void start_game_800(app::GameApp& g) {
    g.set_canvas({640, 480});
    REQUIRE(g.new_game(0));
    g.set_canvas({800, 600});
    g.frame(0);
    for (int i = 0; i < 30 && g.modal_open(); ++i) {
        click(g, {400, 300});
    }
    REQUIRE_FALSE(g.modal_open());
}

TEST_CASE("wheel routing: the in-game System menu's Spieltakt row takes the wheel, the map zoom does not (#106)",
          "[app][wheel][ui][speed]") {
    Fixture fx;
    app::Settings st;
    st.speed = 40;  // not 80: the start speed leaves no room to step up
    app::GameApp g(fx.resources(), fx.config(), st);
    start_game_800(g);
    alt_key(g, 's');
    REQUIRE(g.menu_open());
    const int speed = g.settings().speed;
    const auto zoom = g.map_zoom();
    g.wheel(0, 1, false, menu_item(kMapSpeedRow, kMenuX800));
    CHECK(g.settings().speed == speed + 2);
    g.wheel(0, -1, false, menu_item(kMapSpeedRow, kMenuX800));
    CHECK(g.settings().speed == speed);
    g.wheel(0, -1, false, menu_item(kMapInfoRow, kMenuX800));  // another row
    g.wheel(0, -1, false, {300, 300});                         // the map behind the menu
    CHECK(g.settings().speed == speed);
    CHECK(g.map_zoom() == zoom);
}

// The window pixel in the middle of canvas pixel p (a mouse event of main.cpp carries window pixels).
std::pair<float, float> window_px(const app::PointerMapping& m, render::Point p) {
    const render::Point w = render::logical_to_window(m.where, p);
    const float half = static_cast<float>(m.where.scale) / 2;
    return {static_cast<float>(w.x) + half, static_cast<float>(w.y) + half};
}

void wheel_at(app::GameApp& a, const app::PointerMapping& m, render::Point p, float dy) {
    const auto [x, y] = window_px(m, p);
    app::wheel_event(a, m, 0, dy, x, y, false);
}

TEST_CASE("wheel event path: window pixels reach the canvas pixel under the pointer, bars clamp", "[app][wheel]") {
    app::PointerMapping m;
    m.where = {.logical = {800, 600}, .dest = {160, 40, 1600, 1200}, .scale = 2};
    CHECK(app::window_to_canvas(m, 160.0F, 40.0F) == render::Point{0, 0});
    CHECK(app::window_to_canvas(m, 161.9F, 41.9F) == render::Point{0, 0});
    CHECK(app::window_to_canvas(m, 162.0F, 42.0F) == render::Point{1, 1});
    CHECK(app::window_to_canvas(m, 10.0F, 2000.0F) == render::Point{0, 599});  // on the bars
    const auto [x, y] = window_px(m, {123, 456});
    CHECK(app::window_to_canvas(m, x, y) == render::Point{123, 456});
}

TEST_CASE("wheel event path: the Spieltakt row and the Spieltakt window's slider step the speed in Modern (#183)",
          "[app][wheel][ui][speed]") {
    Fixture fx;
    app::Settings at40;
    at40.speed = 40;  // room both ways (a new game starts at 80, the fastest, #208)
    app::GameApp g(fx.resources(), fx.config(), at40);
    start_map_game(g);
    // The canvas at 2x in a window with bars, the event in window pixels: the same path as an SDL wheel event.
    app::PointerMapping m;
    m.where = {.logical = {800, 600}, .dest = {160, 40, 1600, 1200}, .scale = 2};
    alt_key(g, 's');
    REQUIRE(g.menu_open());
    REQUIRE(g.settings().speed == 40);
    wheel_at(g, m, menu_item(kMapSpeedRow, kMenuX800), 1);
    CHECK(g.settings().speed == 42);

    click(g, menu_item(kMapSpeedRow, kMenuX800));
    REQUIRE(g.window_name() == "speed");
    const render::Point at = ui::system_menu_slot_position(kMapSpeedRow, kMenuX800);
    const render::Point slider{at.x + 38 + 4 * 20 + 1, at.y + 36};
    wheel_at(g, m, slider, 1);  // up = faster, one cell (2) per notch like the arrows
    CHECK(g.settings().speed == 44);
    wheel_at(g, m, slider, -3);
    CHECK(g.settings().speed == 38);
    wheel_at(g, m, {at.x + 5, at.y + 5}, 0.5F);  // anywhere over the window; half notches add up
    CHECK(g.settings().speed == 38);
    wheel_at(g, m, {at.x + 5, at.y + 5}, 0.5F);
    CHECK(g.settings().speed == 40);
    wheel_at(g, m, slider, 50);  // stops at the fast end
    CHECK(g.settings().speed == 80);
    wheel_at(g, m, {at.x + 300, at.y + 200}, -1);  // outside the window: nothing
    CHECK(g.settings().speed == 80);
    CHECK(g.window_name() == "speed");
}

TEST_CASE("wheel event path: the Classic Spieltakt window ignores the wheel like the DOS original (#183)",
          "[app][wheel][ui][speed][classic]") {
    Fixture fx;
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp c(fx.resources(), fx.config(), classic);
    c.set_canvas({640, 480});
    app::PointerMapping m;
    m.where = {.logical = {640, 480}, .dest = {320, 60, 1280, 960}, .scale = 2};
    REQUIRE(c.menu_open());
    click(c, menu_item(5));
    REQUIRE(c.window_name() == "speed");
    const int speed = c.settings().speed;
    const render::Point at = ui::system_menu_slot_position(5);
    const auto cell = [&](int i) { return render::Point{at.x + 38 + 4 * i + 1, at.y + 36}; };
    wheel_at(c, m, cell(20), 1);
    wheel_at(c, m, cell(20), -2);
    CHECK(c.settings().speed == speed);
    click(c, cell(10));  // the slider is where the wheel was
    CHECK(c.settings().speed == 20);
}

TEST_CASE("wheel routing: the map zoom works only over the map view (#130)", "[app][wheel][ui]") {
    Fixture fx;
    app::Settings no_magnify;
    no_magnify.extras.max_magnify = 1;
    app::GameApp g(fx.resources(), fx.config(), no_magnify);
    start_game_800(g);
    const render::Rect view = g.magnifier().view;
    REQUIRE(view.w > 0);
    CAPTURE(view.x, view.y, view.w, view.h);
    const render::SatelliteGeometry sat = g.satellite_view(0).geometry();
    const std::vector<render::Point> elsewhere{
        {400, 6},                                        // the System button
        {400, 592},                                      // the bottom bar
        {(sat.x1 + sat.x2) / 2, (sat.y1 + sat.y2) / 2},  // the satellite map
        {(sat.x1 + sat.x2) / 2, sat.bar_y1 + 2},         // its scroll bar
        {2, 100},                                        // left of the view
    };
    for (const render::Point p : elsewhere) {
        CAPTURE(p.x, p.y);
        g.wheel(0, -1, false, p);
        CHECK(g.map_zoom() == ui::kMapZoomFull);
    }
    g.wheel(0, -1, false, {view.x + view.w / 2, view.y + view.h / 2});
    CHECK(g.map_zoom() == ui::kMapZoomHalf);
}

TEST_CASE("Alt + wheel over the map steps the view level and shows the EBENE window while Alt is held (#210, #326)",
          "[app][wheel][level]") {
    Fixture fx;
    app::GameApp g(fx.resources(), fx.config(), app::Settings{});
    start_game_800(g);
    const render::Rect view = g.magnifier().view;
    const render::Point at{view.x + view.w / 2, view.y + view.h / 2};
    const auto zoom = g.map_zoom();
    REQUIRE(g.map_window(0).level == 15);
    CHECK_FALSE(g.level_peek_shown());
    g.set_alt_held(true);
    g.wheel(0, -1, false, at);  // down
    CHECK(g.map_window(0).level == 14);
    CHECK(g.level_peek_shown());
    CHECK(g.map_zoom() == zoom);  // Alt takes the wheel from the zoom
    g.wheel(0, 3, false, at);     // up, clamped at 15
    CHECK(g.map_window(0).level == 15);
    g.wheel(0, 1, false, at);
    CHECK(g.map_window(0).level == 15);
    g.wheel(0, -20, false, at);  // clamped at 0
    CHECK(g.map_window(0).level == 0);
    g.wheel(0, -1, false, at);
    CHECK(g.map_window(0).level == 0);
    // #326: the window stays while Alt is held and closes when Alt is released.
    g.frame(5'000'000, true);
    CHECK(g.level_peek_shown());
    g.set_alt_held(false);
    CHECK_FALSE(g.level_peek_shown());
    // Without Alt the wheel zooms again and the level stays.
    g.wheel(0, -1, false, at);
    CHECK(g.map_zoom() != zoom);
    CHECK(g.map_window(0).level == 0);
    CHECK_FALSE(g.level_peek_shown());
}

TEST_CASE("Alt + wheel: an EBENE window opened by hand stays open, a map tool steps its level (#210)",
          "[app][wheel][level]") {
    Fixture fx;
    app::GameApp g(fx.resources(), fx.config(), app::Settings{});
    start_game_800(g);
    const render::Rect view = g.magnifier().view;
    const render::Point at{view.x + view.w / 2, view.y + view.h / 2};
    REQUIRE(g.open_game_window("view_level"));
    g.set_alt_held(true);
    g.wheel(0, -1, false, at);
    CHECK_FALSE(g.level_peek_shown());
    for (int i = 0; i < 4; ++i) {
        g.frame(1'000'000, true);
    }
    CHECK(g.window_name() == "view_level");  // still open
}

namespace {
std::vector<std::uint8_t> frame_pixels(app::GameApp& a) {
    return {a.framebuffer().pixels().begin(), a.framebuffer().pixels().end()};
}
}  // namespace

TEST_CASE("Alt + wheel: closing the level window leaves no remnant on the map (#325, #326)", "[app][wheel][level]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    app::GameApp b(fx.resources(), fx.config(), app::Settings{});
    start_game_800(a);
    start_game_800(b);
    const render::Rect view = a.magnifier().view;
    const render::Point at{view.x + view.w / 2, view.y + view.h / 2};
    // Reference: the same level step with the window already gone before the map is repainted.
    b.set_alt_held(true);
    b.wheel(0, -1, false, at);
    b.set_alt_held(false);
    b.frame(0, true);
    // The window is shown over the map while Alt is held, the map is repainted under it, Alt up closes it.
    a.set_alt_held(true);
    a.wheel(0, -1, false, at);
    a.frame(0, true);
    CHECK(a.level_peek_shown());
    a.set_alt_held(false);
    a.frame(0, true);
    CHECK_FALSE(a.level_peek_shown());
    CHECK(a.map_window(0).level == 14);
    CHECK(frame_pixels(a) == frame_pixels(b));
}

TEST_CASE("Alt + wheel: opening the level window by hand closes the shown one first (#325)", "[app][wheel][level]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    app::GameApp b(fx.resources(), fx.config(), app::Settings{});
    start_game_800(a);
    start_game_800(b);
    const render::Rect view = a.magnifier().view;
    const render::Point at{view.x + view.w / 2, view.y + view.h / 2};
    // Reference: open the window and close it again, no Alt + wheel.
    REQUIRE(b.open_game_window("view_level"));
    b.input().key({.key = ui::Key::escape});
    b.frame(0, true);
    b.frame(0, true);
    a.set_alt_held(true);
    a.wheel(0, -1, false, at);
    a.frame(0, true);
    REQUIRE(a.level_peek_shown());
    REQUIRE(a.open_game_window("view_level"));
    CHECK_FALSE(a.level_peek_shown());
    a.wheel(0, 1, false, at);  // back up inside the window
    a.set_alt_held(false);
    a.input().key({.key = ui::Key::escape});
    a.frame(0, true);
    a.frame(0, true);
    CHECK(a.window_name().empty());
    CHECK(a.map_window(0).level == 15);
    CHECK(frame_pixels(a) == frame_pixels(b));
}

TEST_CASE("Alt + wheel: a map tool in the foreground takes the level step (#210)", "[app][wheel][level]") {
    Fixture fx;
    app::GameApp g(fx.resources(), fx.config(), app::Settings{});
    start_game_800(g);
    const render::Rect view = g.magnifier().view;
    const render::Point at{view.x + view.w / 2, view.y + view.h / 2};
    REQUIRE(g.open_game_window("tool_port"));
    const int before = g.map_window(0).level;
    g.set_alt_held(true);
    g.wheel(0, -1, false, at);
    CHECK(g.map_window(0).level == before - 1);
    CHECK(g.level_peek_shown());
}

TEST_CASE("arrow keys scroll the map in Modern, not in Classic or over a window (#256)", "[app][keys][scroll]") {
    Fixture fx;
    app::GameApp g(fx.resources(), fx.config(), app::Settings{});
    start_game_800(g);
    CHECK(g.map_arrows_ready());
    const render::Camera before = g.camera();
    CHECK(g.arrow_scroll(render::ScrollDir::right, true, false));  // what the executable sends for the arrow key
    g.frame(100'000, true);
    static_cast<void>(g.arrow_scroll(render::ScrollDir::right, false, false));
    CHECK(g.camera() != before);
    // The keys are the table's: the default arrows, or the player's own, and only those.
    const ui::KeyInput right{.key = ui::Key::right};
    CHECK(app::key_matches(app::KeyAction::map_arrow_right, right));
    app::set_key_overrides({{"map_arrow_right", "d"}});
    CHECK_FALSE(app::key_matches(app::KeyAction::map_arrow_right, right));
    CHECK(app::key_matches(app::KeyAction::map_arrow_right, {.key = ui::Key::character, .ch = 'd'}));
    app::set_key_overrides({});
    // Classic: the arrows stay the pointer keys of the original.
    app::GameApp classic_app(fx.resources(), fx.config(), [] {
        app::Settings c;
        c.extras.classic_canvas = true;
        return c;
    }());
    start_game_800(classic_app);
    CHECK_FALSE(classic_app.map_arrows_ready());  // Classic: the arrows move the pointer, as in the original
}

TEST_CASE("Alt + wheel in the Classic canvas does nothing special (#210)", "[app][wheel][level]") {
    Fixture fx;
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp g(fx.resources(), fx.config(), classic);
    start_game_800(g);
    const render::Rect view = g.magnifier().view;
    g.set_alt_held(true);
    g.wheel(0, -1, false, {view.x + view.w / 2, view.y + view.h / 2});
    CHECK(g.map_window(0).level == 15);
    CHECK_FALSE(g.level_peek_shown());
}

TEST_CASE("satellite scroll bar: the thumb follows a pressed pointer in the remake, a click only in Classic (#129)",
          "[app][ui][satellite]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Fixture fx;
        world::GameTables tables = market_tables();
        tables.satellite.panel_width = {48, 96, 160};
        tables.satellite.thumb_step = {12, 4, 2};
        tables.satellite.thumb_left = {1, 7, 31};
        tables.satellite.thumb_right = {3, 7, 31};
        app::AppResources res = fx.resources();
        res.tables = &tables;
        app::Settings settings;
        settings.extras.classic_canvas = classic;
        app::GameApp g(res, fx.config(), settings);
        g.set_canvas({640, 480});
        REQUIRE(g.new_game(0));
        g.frame(0);
        for (int i = 0; i < 30 && g.modal_open(); ++i) {
            click(g, {300, 200});
        }
        REQUIRE_FALSE(g.modal_open());
        REQUIRE(g.satellite_view(0).drawn());
        const render::SatelliteGeometry sat = g.satellite_view(0).geometry();
        const std::int32_t y = sat.bar_y1 + 2;
        g.input().mouse_move({sat.x1 + 2, y});
        g.input().mouse_button(ui::Button::left, true);
        g.frame(0);
        const int pressed = g.map_window(0).sat_scroll;
        g.input().mouse_move({sat.x2 - 2, y});  // dragged to the right end, button still down
        g.frame(0);
        const int dragged = g.map_window(0).sat_scroll;
        g.input().mouse_button(ui::Button::left, false);
        g.frame(0);
        g.input().mouse_move({sat.x1 + 2, y});  // released: no further scrolling
        g.frame(0);
        if (classic) {
            CHECK(dragged == pressed);
        } else {
            CHECK(dragged > pressed);
        }
        CHECK(g.map_window(0).sat_scroll == dragged);
    }
}

TEST_CASE("System menu: KLASSISCH only on the remake's title screen", "[app][ui][classic]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    click(a, menu_item(kTitleClassicRow));
    CHECK(a.classic_restart_requested());
    CHECK(a.quit_requested());
    CHECK_FALSE(a.editor_requested());
    CHECK_FALSE(a.settings().extras.classic_canvas);  // for one run: nothing is stored

    // Classic: see "System menu: the Classic title has only the original's rows".
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp c(fx.resources(), fx.config(), classic);
    c.set_canvas({640, 480});
    click(c, menu_item(kTitleClassicRow));
    CHECK_FALSE(c.classic_restart_requested());
    CHECK_FALSE(c.quit_requested());
    c.press(ui::system_menu::classic_restart);  // not even as an event
    CHECK_FALSE(c.classic_restart_requested());

    // A running game has no such row: row 8 of the map screen's menu is Spieltakt.
    app::GameApp g(fx.resources(), fx.config(), app::Settings{});
    g.set_canvas({640, 480});
    REQUIRE(g.new_game(0));
    g.frame(0);
    while (g.message_open()) {
        click(g, {300, 200});
    }
    alt_key(g, 's');
    click(g, menu_item(kMapSpeedRow));
    CHECK(g.window_name() == "speed");
    g.press(ui::system_menu::classic_restart);
    CHECK_FALSE(g.classic_restart_requested());
    CHECK_FALSE(g.quit_requested());
}

TEST_CASE("System menu: the Classic title has only the original's rows", "[app][ui][classic]") {
    namespace sm = ui::system_menu;
    Fixture fx;
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp c(fx.resources(), fx.config(), classic);
    c.set_canvas({640, 480});
    REQUIRE(c.menu_open());
    // The original's rows at the original's places: Spieltakt row 5, Beenden row 7 (Spielinfo, row 4, needs a game).
    click(c, menu_item(5));
    CHECK(c.window_name() == "speed");
    click(c, {300, 300}, ui::Button::right);
    c.frame(0);
    REQUIRE(c.menu_open());
    click(c, menu_item(7));
    CHECK(c.window_name() == "quit");
    click(c, {300, 300}, ui::Button::right);
    c.frame(0);
    // The remake items are not even events there.
    for (const std::uint16_t id : {sm::bug_fixes, sm::gameplay_tweaks, sm::mods, sm::map_editor, sm::classic_restart}) {
        CAPTURE(id);
        c.press(id);
        c.frame(0);
        CHECK(c.window_name().empty());
        CHECK_FALSE(c.editor_requested());
        CHECK_FALSE(c.classic_restart_requested());
        CHECK_FALSE(c.quit_requested());
    }

    // A game in Classic has the original's rows too (#87): Spielinfo is row 4, Spieltakt 5, Beenden 7, and the remake
    // items are no events there either.
    REQUIRE(c.new_game(0));
    c.frame(0);
    while (c.message_open()) {
        click(c, {300, 200});
    }
    alt_key(c, 's');
    click(c, menu_item(4));
    CHECK(c.window_name() == "info");
    click(c, {300, 300}, ui::Button::right);
    c.frame(0);
    for (const std::uint16_t id : {sm::bug_fixes, sm::gameplay_tweaks, sm::mods}) {
        CAPTURE(id);
        c.press(id);
        c.frame(0);
        CHECK(c.window_name() != "rules");
        CHECK(c.window_name() != "mods");
    }
    if (!c.menu_open()) {
        alt_key(c, 's');
    }
    click(c, menu_item(5));
    CHECK(c.window_name() == "speed");
}

TEST_CASE("Classic run (#87): vanilla rules and no mods whatever is stored; the file stays as it was",
          "[app][classic][settings]") {
    Fixture fx;
    app::AppConfig config = fx.config();
    config.persist_settings = true;
    const fs::path file = config.dirs.config_file();
    REQUIRE(app::ensure_user_dirs(config.dirs, nullptr));
    app::Settings stored;
    stored.fixes_profile = app::FixesProfile::all;  // #84: "all" must not switch fixes on in Classic (#87)
    app::apply_fixes_profile(stored.rules, stored.fixes_profile);
    stored.rules.fix.report_after_load = true;
    stored.extras.build_over = true;
    stored.mods.enabled = std::vector<std::string>{"some-mod"};
    REQUIRE(app::save_settings(file, stored, nullptr));

    bool found = false;
    app::Settings run = app::load_settings(file, found);
    REQUIRE(found);
    REQUIRE_FALSE(run.rules.vanilla());
    app::apply_classic_run(run);
    CHECK(run.rules.vanilla());
    CHECK(run.mods.enabled.has_value());
    CHECK(run.mods.enabled->empty());  // an empty list: no mod at all (nullopt would load every installed one)
    CHECK_FALSE(run.extras.build_over);
    app::GameApp a(fx.resources(), config, run);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    CHECK(a.session()->rules().vanilla());
    CHECK_FALSE(a.session()->rules().fix.report_after_load);

    a.frame(0);
    while (a.message_open()) {
        click(a, {300, 200});
    }
    alt_key(a, 's');
    click(a, menu_item(3));  // Optionen
    REQUIRE(a.window_name() == "options");
    a.input().key({.key = ui::Key::character, .ch = '-'});  // music volume: a change that is written
    a.frame(0);
    const app::Settings after = app::load_settings(file, found);
    CHECK(after.rules == stored.rules);
    CHECK(after.fixes_profile == app::FixesProfile::all);
    CHECK(after.mods == stored.mods);
    CHECK(after.extras.build_over);
    CHECK_FALSE(after.extras.classic_canvas);
}

TEST_CASE("Classic run (#87): a save with remake rules is refused, a vanilla save loads", "[app][classic][settings]") {
    Fixture fx;
    {
        app::Settings s;
        s.rules.fix.report_after_load = true;
        app::GameApp m(fx.resources(), fx.config(), s);
        m.set_canvas({640, 480});
        REQUIRE(m.new_game(0));
        REQUIRE(m.save_slot(2));
        app::GameApp v(fx.resources(), fx.config(), app::Settings{});
        v.set_canvas({640, 480});
        REQUIRE(v.new_game(0));
        REQUIRE(v.save_slot(3));
    }
    app::Settings classic;
    app::apply_classic_run(classic);
    app::GameApp c(fx.resources(), fx.config(), classic);
    c.set_canvas({640, 480});
    CHECK_FALSE(c.load_slot(2));
    CHECK(c.session() == nullptr);
    CHECK(c.load_slot(3));
    CHECK(c.session() != nullptr);
}

TEST_CASE("settings: Classic is never stored, an old stored Classic choice does not lock the player in",
          "[app][classic][settings]") {
    const fs::path dir = temp_dir("classic_migration");
    bool found = false;
    {
        std::ofstream out(dir / "old.json");
        out << R"({"extras":{"classic_canvas":true,"ghost_preview":false}})";
    }
    app::Settings s = app::load_settings(dir / "old.json", found);
    CHECK_FALSE(s.extras.classic_canvas);
    CHECK(s.extras.ghost_preview);
    // Even a Settings value with Classic on never writes it: the next start is Modern.
    app::apply_classic_run(s.extras);
    REQUIRE(app::save_settings(dir / "new.json", s, nullptr));
    CHECK_FALSE(app::load_settings(dir / "new.json", found).extras.classic_canvas);
}

TEST_CASE("Classic for one run (--classic): settings written during it keep the stored choice",
          "[app][classic][settings]") {
    Fixture fx;
    app::AppConfig config = fx.config();
    config.persist_settings = true;
    const fs::path file = config.dirs.config_file();
    REQUIRE(app::ensure_user_dirs(config.dirs, nullptr));
    app::Settings s;
    app::apply_classic_run(s.extras);
    CHECK(s.extras.classic_canvas);
    CHECK_FALSE(s.extras.ghost_preview);
    CHECK_FALSE(s.extras.one_click_messages);
    app::GameApp a(fx.resources(), config, s);
    a.set_canvas({640, 480});
    click(a, menu_item(3));  // Optionen
    REQUIRE(a.window_name() == "options");
    a.input().key({.key = ui::Key::character, .ch = '-'});  // music volume: a change that is written
    a.frame(0);
    CHECK(a.settings().extras.classic_canvas);  // the run stays Classic
    bool found = false;
    const app::Settings stored = app::load_settings(file, found);
    REQUIRE(found);
    CHECK(stored.music_volume == 90);
    CHECK_FALSE(stored.extras.classic_canvas);  // the next plain start is the remake
    CHECK(stored.extras.ghost_preview);
    CHECK(stored.extras.one_click_messages);
}

TEST_CASE("mod errors: the app names a mod that cannot start and one that is suspended (D5)", "[app][mods][ui]") {
    Fixture fx;
    // Own synthetic Lua mods: one whose main script does not compile, one that fails in every hourly handler.
    const fs::path mods_dir = fx.root / "mods";
    const auto lua_mod = [&mods_dir](const std::string& id, const std::string& script) {
        fs::create_directories(mods_dir / id / "scripts");
        std::ofstream(mods_dir / id / "mod.json")
            << R"({"manifest":1,"id":")" << id << R"(","name":"Test","version":"1.0.0","authors":["Test"],)"
            << R"("license":"MIT","game":"*","api":"1.0","contents":{"scripts":{"sim":"scripts/main.lua"}}})";
        std::ofstream(mods_dir / id / "scripts" / "main.lua") << script;
    };
    lua_mod("broken", "this is not lua");
    lua_mod("failing", R"(oa4.on("time.hour", function(ev) error("no " .. ev.hour) end))");
    app::AppConfig config = fx.config();
    REQUIRE(app::ensure_user_dirs(config.dirs, nullptr));
    config.mods = std::make_shared<const app::GameMods>(mods_dir);
    app::Settings settings;
    settings.messages = false;  // mod notices are shown anyway
    settings.language = app::Language::en;
    app::GameApp a(fx.resources(), config, settings);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    const auto text_of = [](const ui::ResolvedMessage& m) {
        std::string text;
        for (const std::string& line : m.lines) {
            text += line + " ";
        }
        return text;
    };
    REQUIRE(a.pending_messages() == 1);
    INFO(text_of(a.queued_messages().front()));
    CHECK(text_of(a.queued_messages().front()).find("MOD BROKEN 1.0.0 (BROKEN) CANNOT START") != std::string::npos);
    a.frame(0);
    click(a, {300, 200});
    a.frame(0);
    REQUIRE_FALSE(a.modal_open());
    // Three failing hours suspend it; the app takes the notice after the tick and stops there.
    for (int i = 0; i < 200 && a.pending_messages() == 0; ++i) {
        a.frame(100'000);
    }
    REQUIRE(a.pending_messages() == 1);
    const std::string text = text_of(a.queued_messages().front());
    INFO(text);
    CHECK(text.find("MOD FAILING 1.0.0 (FAILING) SUSPENDED: 3 SCRIPT ERRORS") != std::string::npos);
}

TEST_CASE("load with a missing mod: the app says which mods are missing or changed", "[app][mods][ui]") {
    Fixture fx;
    // A data mod that patches the start cash (own synthetic content).
    const fs::path mods_dir = fx.root / "mods";
    fs::create_directories(mods_dir / "rich_start" / "rules");
    std::ofstream(mods_dir / "rich_start" / "mod.json")
        << R"({"manifest":1,"id":"rich_start","name":"Rich start","version":"1.0.0","authors":["Test"],)"
           R"("license":"MIT","game":"*","contents":{"rules":["rules/cash.json"]}})";
    std::ofstream(mods_dir / "rich_start" / "rules" / "cash.json") << R"({"set":{"economy.newgame.cash":30000000}})";
    app::AppConfig config = fx.config();
    REQUIRE(app::ensure_user_dirs(config.dirs, nullptr));
    config.mods = std::make_shared<const app::GameMods>(mods_dir);
    {
        app::GameApp a(fx.resources(), config, app::Settings{});
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        CHECK(a.session()->state().cash == 30'000'000);
        REQUIRE(a.save_slot(1));
    }
    fs::remove_all(mods_dir / "rich_start");
    config.mods = std::make_shared<const app::GameMods>(mods_dir);
    app::GameApp a(fx.resources(), config, app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.load_slot(1));
    REQUIRE(a.pending_messages() >= 1);
    std::string text;
    const ui::ResolvedMessage last = a.queued_messages().back();
    for (const std::string& line : last.lines) {
        text += line + " ";
    }
    CHECK(text.find("RICH_START") != std::string::npos);
    CHECK(a.session()->mods()->kept().size() == 1);
}

TEST_CASE("Pause Prog.: window 11 programs a date, banner 15 stops the game when the clock reaches it",
          "[app][pause][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map_game(a);
    alt_key(a, 's');
    click(a, menu_item(9, kMenuX800));  // Pause Prog.
    REQUIRE(a.window_name() == "pause_program");
    const render::Point at = ui::system_menu_slot_position(9, kMenuX800);
    const render::Framebuffer8& fb = a.framebuffer();
    a.input().mouse_move({620, 470});
    a.frame(0);
    CHECK(fb.at({at.x, at.y}) == ui::colour::black);
    CHECK(fb.at({at.x + 8 + 2, at.y + 49 + 2}) == 0xCB);  // AUS is chosen first
    click(a, {at.x + 67 + 20, at.y + 49 + 9});            // EIN
    CHECK(fb.at({at.x + 67 + 2, at.y + 49 + 2}) == 0xCB);
    CHECK(fb.at({at.x + 8 + 2, at.y + 49 + 2}) != 0xCB);
    CHECK(a.system_state().pause.on);
    // The date starts with the game's: 1 April, year 1. Year + 1 (up arrow), month - 1 with the left arrow choosing it.
    CHECK(a.system_state().pause.year == 1);
    click(a, {at.x + 146 + 8, at.y + 49 + 10});  // up: the year is chosen first
    CHECK(a.system_state().pause.year == 2);
    click(a, {at.x + 135 + 8, at.y + 70 + 8});   // left: month
    click(a, {at.x + 146 + 8, at.y + 88 + 10});  // down
    CHECK(a.system_state().pause.month == 3);
    click(a, {at.x + 135 + 8, at.y + 70 + 8});   // left: day
    click(a, {at.x + 146 + 8, at.y + 88 + 10});  // down: wraps to the last day of March
    CHECK(a.system_state().pause.day == 31);
    click(a, {at.x + 155 + 8, at.y + 70 + 8});   // right: month
    click(a, {at.x + 155 + 8, at.y + 70 + 8});   // right: year
    click(a, {at.x + 146 + 8, at.y + 88 + 10});  // down: year 1 again, March 31 of year 1 is before the game date
    CHECK(a.system_state().pause.year == 1);
    click(a, {300, 300}, ui::Button::right);
    CHECK_FALSE(a.window_open());
    // Back in the System menu (it stays under its sub-windows, ui.md 5.3); a second right click closes it.
    a.frame(0);
    REQUIRE(a.menu_open());
    click(a, {300, 300}, ui::Button::right);
    CHECK_FALSE(a.menu_open());
    // The programmed date (31 March, year 1) is in the past: the next tick fires the banner once.
    a.frame(100'000);
    REQUIRE(a.window_name() == "pause_banner");
    CHECK_FALSE(a.system_state().pause.on);
    const std::uint64_t ticks = a.session()->ticks();
    a.frame(1'000'000);
    CHECK(a.session()->ticks() == ticks);  // the game stands still under the banner
    click(a, {300, 300});
    CHECK_FALSE(a.window_open());
    a.frame(100'000);
    CHECK(a.session()->ticks() > ticks);
    CHECK(a.window_name().empty());
}

TEST_CASE("Beenden: the confirmation window quits only with OK", "[app][quit][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    click(a, menu_item(kTitleQuitRow));  // Beenden on the title (after Patches, ..., Spieltakt, Klassisch)
    REQUIRE(a.window_name() == "quit");
    CHECK_FALSE(a.quit_requested());
    const render::Point at = ui::system_menu_slot_position(kTitleQuitRow);
    click(a, {300, 300}, ui::Button::right);  // cancel
    CHECK_FALSE(a.quit_requested());
    a.frame(0);
    CHECK(a.menu_open());
    click(a, menu_item(kTitleQuitRow));
    REQUIRE(a.window_name() == "quit");
    click(a, {at.x + 100, at.y + 26 + 9});  // <OK>
    play_exit_wipe(a);
    CHECK(a.quit_requested());
}

// #407: the exit animation in detail (the original's tile wipe 2767:045e, then the palette fade to black).
namespace {
constexpr std::int64_t kWipePassUs = 11'000;

// Title screen, Beenden -> <OK>; the canvas is filled with index 7 so the black outlines show.
void start_exit_wipe(app::GameApp& a, int quit_row = kTitleQuitRow) {
    click(a, menu_item(quit_row));
    REQUIRE(a.window_name() == "quit");
    const render::Point at = ui::system_menu_slot_position(quit_row);
    click(a, {at.x + 100, at.y + 26 + 9});  // <OK>
    a.frame(0);                             // the quit window closes, the wipe starts
    REQUIRE_FALSE(a.quit_requested());
    a.desktop()->canvas().framebuffer().fill(7);
}
}  // namespace

namespace {
// Share of black pixels on the canvas (the wipe fills it with index 7 first).
double black_share(app::GameApp& a) {
    const auto& fb = a.framebuffer();
    long black = 0;
    for (int y = 0; y < fb.height(); ++y) {
        for (int x = 0; x < fb.width(); ++x) {
            black += fb.at({x, y}) == 0 ? 1 : 0;
        }
    }
    return static_cast<double>(black) / (static_cast<double>(fb.width()) * fb.height());
}

// Steps in 1 ms frames; returns the ms until the palette fade starts (the wipe has finished), 0 if it never does.
int ms_until_fade(app::GameApp& a, int limit_ms) {
    for (int ms = 1; ms <= limit_ms; ++ms) {
        a.frame(1000);
        if (a.palette_layers().fade_percent < 100) {
            return ms;
        }
    }
    return 0;
}
}  // namespace

TEST_CASE("exit wipe: edge tiles first, black share grows about linearly (#425), then a 0.5 s fade, cursor hidden",
          "[app][quit][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    start_exit_wipe(a);
    CHECK_FALSE(a.desktop()->cursor().visible());
    CHECK(a.palette_layers().fade_percent == 100);
    const auto px = [&](int x, int y) { return a.framebuffer().at({x, y}); };
    int ms = 0;
    const auto run_to = [&](int target_ms) {
        for (; ms < target_ms; ++ms) {
            a.frame(1000);
        }
    };
    run_to(13);  // pass 1 (12.6 ms): the border ring (start 21) drew its outermost outline, the centre tiles (42) not
    CHECK(px(0, 0) == 0);
    CHECK(px(280, 200) == 7);
    // Measured in the original (70 Hz capture, 640x480): 31 % black after 0.14 s, 59 % after 0.27 s, 87 % after 0.40 s,
    // all black at 0.47 s: about linear (a constant pass time would give about 53 % after 0.1 s).
    run_to(140);
    CHECK(black_share(a) == Catch::Approx(0.31).margin(0.07));
    CHECK(px(280, 200) == 7);  // the centre tile has not started
    run_to(270);
    CHECK(black_share(a) == Catch::Approx(0.59).margin(0.07));
    run_to(400);
    CHECK(black_share(a) == Catch::Approx(0.87).margin(0.07));
    const int fade_at = ms + ms_until_fade(a, 1000);
    CHECK(fade_at > 440);  // 0.47 s in the original
    CHECK(fade_at < 520);
    CHECK(black_share(a) == 1.0);
    CHECK_FALSE(a.desktop()->cursor().visible());
    for (int i = 0; i < 250; ++i) {
        a.frame(1000);
    }
    const int mid = a.palette_layers().fade_percent;
    CHECK(mid > 30);
    CHECK(mid < 70);
    CHECK_FALSE(a.quit_requested());
    for (int i = 0; i < 260; ++i) {
        a.frame(1000);
    }
    CHECK(a.quit_requested());
}

TEST_CASE("exit wipe: every tile of a wider canvas has finished before the fade starts, in about the same time",
          "[app][quit][ui]") {
    for (const render::Size size : {render::Size{960, 540}, render::Size{1720, 720}, render::Size{640, 480}}) {
        CAPTURE(size.w, size.h);
        Fixture fx;
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        a.set_canvas(size);
        start_exit_wipe(a);
        const int ms = ms_until_fade(a, 2000);
        REQUIRE(ms > 0);
        CHECK(ms < 520);  // never slower than the 640x480 wipe (0.47 s)
        CHECK(black_share(a) == 1.0);
    }
}

TEST_CASE("exit wipe: the confirm window is wiped with the picture, not closed first", "[app][quit][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    click(a, menu_item(kTitleQuitRow));
    REQUIRE(a.window_name() == "quit");
    const render::Point at = ui::system_menu_slot_position(kTitleQuitRow);
    const render::Point probe{at.x + 8, at.y + 8};
    const std::uint8_t with_window = a.framebuffer().at(probe);
    click(a, {at.x + 100, at.y + 26 + 9});  // <OK>
    a.frame(0);
    REQUIRE_FALSE(a.quit_requested());
    CHECK_FALSE(a.desktop()->cursor().visible());
    CHECK(a.framebuffer().at(probe) == with_window);  // the window is still in the picture
    play_exit_wipe(a);
    CHECK(a.quit_requested());
}

TEST_CASE("exit wipe: Modern skips on a key or click, Classic does not", "[app][quit][ui]") {
    {
        Fixture fx;
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        a.set_canvas({640, 480});
        start_exit_wipe(a);
        a.frame(kWipePassUs);
        CHECK_FALSE(a.quit_requested());
        a.input().key({.key = ui::Key::character, .ch = 'x'});
        a.frame(0);
        CHECK(a.quit_requested());
    }
    {
        Fixture fx;
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        a.set_canvas({640, 480});
        start_exit_wipe(a);
        a.input().mouse_button(ui::Button::left, true);
        a.input().mouse_button(ui::Button::left, false);
        a.frame(kWipePassUs);
        CHECK(a.quit_requested());
    }
    {
        app::Settings classic;
        classic.extras.classic_canvas = true;
        Fixture fx;
        app::GameApp a(fx.resources(), fx.config(), classic);
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        a.frame(0);
        while (a.message_open()) {
            click(a, {300, 200});
        }
        alt_key(a, 's');
        REQUIRE(a.menu_open());
        click(a, menu_item(kClassicMapQuitRow));
        REQUIRE(a.window_name() == "quit");
        const render::Point quit_at = ui::system_menu_slot_position(kClassicMapQuitRow);
        click(a, {quit_at.x + 100, quit_at.y + 26 + 9});  // <OK>
        a.frame(0);
        REQUIRE_FALSE(a.quit_requested());
        a.input().key({.key = ui::Key::enter});
        a.input().mouse_button(ui::Button::left, true);
        a.input().mouse_button(ui::Button::left, false);
        a.frame(kWipePassUs);
        CHECK_FALSE(a.quit_requested());
        play_exit_wipe(a);
        CHECK(a.quit_requested());
    }
}

TEST_CASE("Beenden in a game: <HAUPTMENUE> ends it to the title screen, an unsaved game asks first",
          "[app][quit][ui]") {
    Fixture fx;
    app::AppResources res = fx.resources();
    for (int n = 1; n <= app::audio::music::max_number; ++n) {
        res.sounds.tracks[n] = fs::path{"no-such-track.flac"};  // pending, never audible
    }
    app::GameApp a(res, fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    CHECK(a.on_title_screen());
    CHECK(a.audio().director().current() == 0);  // a fresh start: no music on the title
    click(a, menu_item(0));                      // Neues Spiel -> first row
    REQUIRE(a.list_open());
    click(a, {240 + 70, 32 + 30});
    REQUIRE(a.screen() == app::Screen::map);
    a.set_canvas({800, 600});
    a.frame(1'000'000);
    REQUIRE(a.session()->ticks() > 0);

    const render::Point quit_at = ui::system_menu_slot_position(kMapQuitRow, kMenuX800);
    const render::Point strip{quit_at.x + 100, quit_at.y + 46 + 9};
    alt_key(a, 's');
    click(a, menu_item(kMapQuitRow, kMenuX800));
    REQUIRE(a.window_name() == "quit");
    click(a, strip);  // unsaved: the first click only asks
    CHECK(a.window_name() == "quit");
    CHECK(a.session() != nullptr);
    click(a, strip);
    a.frame(0);
    CHECK(a.on_title_screen());
    CHECK(a.session() == nullptr);
    // #107: the title is as after a program start, not the game-end piece (track 10, which loops).
    CHECK(a.audio().director().current() == 0);
    CHECK(a.audio().playing_track() == 0);
    CHECK_FALSE(a.quit_requested());
    CHECK(a.game_windows().empty());
    CHECK_FALSE(a.window_open());
    CHECK(a.menu_open());

    // A new game starts clean.
    click(a, menu_item(0));
    REQUIRE(a.list_open());
    click(a, {240 + 70, 32 + 30});
    REQUIRE(a.screen() == app::Screen::map);
    a.frame(0);
    CHECK(a.session()->ticks() == 0);
    CHECK_FALSE(a.modal_open());

    // A saved game leaves with one click; the title screen's own Beenden has no strip.
    REQUIRE(a.save_slot(1));
    alt_key(a, 's');
    click(a, menu_item(kMapQuitRow, kMenuX800));
    REQUIRE(a.window_name() == "quit");
    click(a, strip);
    a.frame(0);
    CHECK(a.on_title_screen());
    CHECK(a.session() == nullptr);
    // The games just left were recorded (#266): the title menu has its WIEDERGABE row now, one above Beenden.
    constexpr int kQuitRowWithReplays = kTitleQuitRow + 1;
    click(a, menu_item(kQuitRowWithReplays));
    REQUIRE(a.window_name() == "quit");
    const render::Point title_quit = ui::system_menu_slot_position(kQuitRowWithReplays);
    click(a, {title_quit.x + 100, title_quit.y + 46 + 9});
    CHECK(a.window_name() == "quit");
    CHECK_FALSE(a.quit_requested());
}

TEST_CASE("Beenden in a Classic game: the original's window only, no <HAUPTMENUE> row", "[app][quit][ui][classic]") {
    Fixture fx;
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp a(fx.resources(), fx.config(), classic);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    while (a.message_open()) {
        click(a, {300, 200});
    }
    alt_key(a, 's');
    REQUIRE(a.menu_open());
    const render::Point quit_at = ui::system_menu_slot_position(kClassicMapQuitRow);
    // Window 13 is 192 x 64 (capture title/11); the remake row would paint the 9 rows under it.
    const auto strip = [&] {
        std::vector<std::uint8_t> px;
        for (int y = quit_at.y + 64; y < quit_at.y + 73; ++y) {
            for (int x = quit_at.x; x < quit_at.x + 192; ++x) {
                px.push_back(a.framebuffer().at({x, y}));
            }
        }
        return px;
    };
    const std::vector<std::uint8_t> before = strip();
    click(a, menu_item(kClassicMapQuitRow));
    REQUIRE(a.window_name() == "quit");
    CHECK(strip() == before);
    click(a, {quit_at.x + 100, quit_at.y + 46 + 9});  // where <HAUPTMENUE> would be: nothing
    CHECK(a.window_name() == "quit");
    CHECK(a.session() != nullptr);
}

TEST_CASE("settings: the wheel mode defaults to zoom, persists and reads the old switch", "[app][settings][wheel]") {
    const fs::path dir = temp_dir("wheel_settings");
    bool found = false;
    CHECK(app::Settings{}.extras.wheel == app::WheelMode::zoom);
    app::Settings s;
    s.extras.wheel = app::WheelMode::scroll;
    REQUIRE(app::save_settings(dir / "openA4.json", s, nullptr));
    CHECK(app::load_settings(dir / "openA4.json", found).extras.wheel == app::WheelMode::scroll);
    s.extras.wheel = app::WheelMode::zoom;
    REQUIRE(app::save_settings(dir / "openA4.json", s, nullptr));
    CHECK(app::load_settings(dir / "openA4.json", found) == s);
    // Files of earlier versions: "mouse_wheel": true was the scrolling wheel, false / missing the default.
    const auto read = [&](const char* json) {
        {
            std::ofstream out(dir / "old.json");
            out << json;
        }
        return app::load_settings(dir / "old.json", found).extras.wheel;
    };
    CHECK(read(R"({"extras":{"mouse_wheel":true}})") == app::WheelMode::scroll);
    CHECK(read(R"({"extras":{"mouse_wheel":false}})") == app::WheelMode::zoom);
    CHECK(read(R"({"extras":{"wheel":"scroll","mouse_wheel":false}})") == app::WheelMode::scroll);
    CHECK(read(R"({"extras":{}})") == app::WheelMode::zoom);
}

TEST_CASE("settings: the comfort options are on in the remake, off in the Classic reference, and persist",
          "[app][settings]") {
    const fs::path dir = temp_dir("comfort_settings");
    bool found = false;
    CHECK(app::Settings{}.extras.one_click_messages);
    CHECK(app::Settings{}.extras.right_click_closes_menu);
    app::Settings s;
    s.extras.one_click_messages = false;
    s.extras.right_click_closes_menu = false;
    REQUIRE(app::save_settings(dir / "openA4.json", s, nullptr));
    CHECK(app::load_settings(dir / "openA4.json", found) == s);
    s.extras.one_click_messages = true;
    s.extras.right_click_closes_menu = true;
    REQUIRE(app::save_settings(dir / "openA4.json", s, nullptr));
    CHECK(app::load_settings(dir / "openA4.json", found) == s);
    const auto read = [&](const char* json) {
        {
            std::ofstream out(dir / "old.json");
            out << json;
        }
        const app::Extras e = app::load_settings(dir / "old.json", found).extras;
        return std::pair{e.one_click_messages, e.right_click_closes_menu};
    };
    CHECK(read(R"({"extras":{}})") == std::pair{true, true});
    // A Classic choice of an older version is dropped: the presets are the remake's again (issue #47).
    CHECK(read(R"({"extras":{"classic_canvas":true}})") == std::pair{true, true});
    CHECK(app::load_settings(dir / "old.json", found).extras.right_click_closes_menu);
    CHECK(read(R"({"extras":{"classic_canvas":true,"one_click_messages":false,"right_click_closes_menu":false}})") ==
          std::pair{true, true});
    CHECK_FALSE(read(R"({"extras":{"one_click_messages":false}})").first);
    // The full edge areas are no setting since #99: a stored value is ignored (logged) and not written again.
    CHECK(read(R"({"extras":{"full_system_button":false}})") == std::pair{true, true});
    REQUIRE(app::save_settings(dir / "new.json", app::load_settings(dir / "old.json", found), nullptr));
    std::ifstream in(dir / "new.json");
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    CHECK(text.find("full_system_button") == std::string::npos);
}

TEST_CASE("settings: the stock exchange refresh moved from the extras to the fix fix.ui.boerse_refresh (#100)",
          "[app][settings][rules]") {
    const fs::path dir = temp_dir("boerse_fix");
    bool found = false;
    CHECK_FALSE(app::Settings{}.rules.fix.boerse_refresh);  // a fix: off unless chosen, on with "Fix all"
    const auto read = [&](const char* json) {
        {
            std::ofstream out(dir / "old.json");
            out << json;
        }
        return app::load_settings(dir / "old.json", found);
    };
    CHECK(read(R"({"extras":{"boerse_refresh":true}})").rules.fix.boerse_refresh);  // custom: the stored value
    CHECK_FALSE(read(R"({"extras":{"boerse_refresh":false}})").rules.fix.boerse_refresh);
    CHECK_FALSE(read(R"({"extras":{"boerse_refresh":true},"rules":{},"fixes_profile":"none"})")  // the profile decides
                    .rules.fix.boerse_refresh);
    CHECK(read(R"({"extras":{"boerse_refresh":false},"rules":{},"fixes_profile":"all"})").rules.fix.boerse_refresh);
    // Written as the fix, not as an extra any more.
    app::Settings s = read(R"({"extras":{"boerse_refresh":true}})");
    REQUIRE(app::save_settings(dir / "new.json", s, nullptr));
    std::ifstream in(dir / "new.json");
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    CHECK(text.find("\"fix.ui.boerse_refresh\": true") != std::string::npos);
    CHECK(text.find("\"boerse_refresh\": true") == std::string::npos);
    // In a game the Börse asks the game's rules: Classic runs have vanilla rules, so it stays the original's.
    app::Settings classic = s;
    app::apply_classic_run(classic);
    CHECK_FALSE(classic.rules.fix.boerse_refresh);
}

TEST_CASE("settings: the ghost preview (P2) is on in the remake, off in the Classic reference, and persists",
          "[app][settings][ghost]") {
    const fs::path dir = temp_dir("ghost_settings");
    bool found = false;
    CHECK(app::Settings{}.extras.ghost_preview);
    app::Settings s;
    s.extras.ghost_preview = false;
    REQUIRE(app::save_settings(dir / "openA4.json", s, nullptr));
    CHECK(app::load_settings(dir / "openA4.json", found) == s);
    // Files without the key: on, unless the player chose the Classic canvas.
    const auto read = [&](const char* json) {
        {
            std::ofstream out(dir / "old.json");
            out << json;
        }
        return app::load_settings(dir / "old.json", found).extras.ghost_preview;
    };
    CHECK(read(R"({"extras":{}})"));
    CHECK(read(R"({"extras":{"classic_canvas":true}})"));  // a stored Classic choice is dropped (issue #47)
    CHECK(read(R"({"extras":{"classic_canvas":true,"ghost_preview":false}})"));
    CHECK_FALSE(read(R"({"extras":{"ghost_preview":false}})"));
}

TEST_CASE("settings: the title edge fill is no setting since #102; a stored key is ignored and not written",
          "[app][settings][edge_fill]") {
    const fs::path dir = temp_dir("edge_fill_settings");
    bool found = false;
    {
        std::ofstream out(dir / "old.json");
        out << R"({"extras":{"title_edge_fill":false,"smooth_scrolling":true}})";
    }
    const app::Settings s = app::load_settings(dir / "old.json", found);
    CHECK(s.extras.smooth_scrolling);
    REQUIRE(app::save_settings(dir / "new.json", s, nullptr));
    std::ifstream in(dir / "new.json");
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    CHECK(text.find("title_edge_fill") == std::string::npos);
}
TEST_CASE("title edge fill: the title picture in Modern while the title shows it, none in Classic (#102)",
          "[app][edge_fill]") {
    const auto title_canvas = [](bool fill, bool& has_picture) {
        Fixture fx;
        app::Settings settings;
        settings.extras.classic_canvas = !fill;  // always on in Modern, never in Classic
        app::GameApp a(fx.resources(), fx.config(), settings);
        a.set_canvas({640, 480});
        a.frame(0);
        const formats::IndexedImage* picture = a.edge_fill_picture();
        has_picture = picture != nullptr;
        if (picture != nullptr) {
            // The fake's OVER05 itself (index 20 everywhere), not the canvas with the menu on it.
            CHECK(picture->width == 640);
            CHECK(picture->height == 480);
            CHECK(std::ranges::all_of(picture->pixels, [](std::uint8_t i) { return i == 20; }));
        }
        const auto px = a.framebuffer().pixels();
        std::vector<std::uint8_t> out(px.begin(), px.end());
        // The map screen never fills its bars.
        REQUIRE(a.new_game(0));
        a.set_canvas({800, 600});
        a.frame(0);
        CHECK(a.edge_fill_picture() == nullptr);
        return out;
    };
    bool on = false;
    bool off = true;
    (void)title_canvas(true, on);
    (void)title_canvas(false, off);
    CHECK(on);
    CHECK_FALSE(off);
}

TEST_CASE("map wheel: zooms between full and half size, scroll mode and the Classic canvas do not",
          "[app][wheel][ui]") {
    {
        Fixture fx;
        app::Settings no_magnify;  // the magnified levels have their own test
        no_magnify.extras.max_magnify = 1;
        app::GameApp a(fx.resources(), fx.config(), no_magnify);
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        a.set_canvas({800, 600});
        a.frame(0);
        CHECK(a.map_zoom() == ui::kMapZoomFull);
        a.wheel(0, 1, false, {300, 300});  // up at full size: nothing further in
        CHECK(a.map_zoom() == ui::kMapZoomFull);
        a.wheel(0, -0.5F, false, {300, 300});  // half a notch is not a step yet
        CHECK(a.map_zoom() == ui::kMapZoomFull);
        a.wheel(0, -0.5F, false, {300, 300});
        CHECK(a.map_zoom() == ui::kMapZoomHalf);
        a.frame(0);
        a.wheel(0, 1, false, {300, 300});
        CHECK(a.map_zoom() == ui::kMapZoomFull);
    }
    for (const bool classic : {false, true}) {
        Fixture fx;
        app::Settings settings;
        settings.extras.wheel = classic ? app::WheelMode::zoom : app::WheelMode::scroll;
        settings.extras.classic_canvas = classic;
        app::GameApp a(fx.resources(), fx.config(), settings);
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        a.frame(0);
        a.wheel(0, -1, false, {300, 300});
        CHECK(a.map_zoom() == ui::kMapZoomFull);
    }
}

TEST_CASE("rule pages: the mouse wheel scrolls the list one row per notch", "[app][rules][wheel][ui]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    click(a, menu_item(3));
    REQUIRE(a.window_name() == "rules");
    const app::RuleWindow& w = *a.rule_window();
    REQUIRE(w.scrolls());
    CHECK(w.offset() == 0);
    a.wheel(0, -1, false, {200, 200});  // down: one row, like the down arrow
    const std::int32_t one = w.offset();
    CHECK(one > 0);
    a.wheel(0, 1, false, {200, 200});
    CHECK(w.offset() == 0);
    a.wheel(0, 1, false, {200, 200});  // already at the top
    CHECK(w.offset() == 0);
}

namespace {

// Paints each map-view pixel with a value from its position in the view, so the canvas shows where it came from.
class PositionPainter final : public app::MapPainter {
public:
    void draw(render::Framebuffer8& fb, const world::MapData& /*map*/, const render::MapViewport& view) override {
        last = view;
        ++calls;
        for (std::int32_t y = view.redraw.y; y < view.redraw.y + view.redraw.h; ++y) {
            for (std::int32_t x = view.redraw.x; x < view.redraw.x + view.redraw.w; ++x) {
                fb.put({x, y}, value({x - view.origin.x, y - view.origin.y}));
            }
        }
    }
    static std::uint8_t value(render::Point p) { return static_cast<std::uint8_t>(1 + ((p.x + 7 * p.y) % 200)); }
    render::MapViewport last{};
    int calls = 0;
};

}  // namespace

TEST_CASE("map wheel: beyond full size the view is magnified 2x and 3x around the mouse", "[app][wheel][magnify]") {
    Fixture fx;
    PositionPainter painter;
    app::AppResources res = fx.resources();
    res.painter = &painter;
    app::GameApp a(std::move(res), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.set_canvas({960, 540});
    a.frame(0);
    const render::Rect view = a.magnifier().view;
    REQUIRE(view.w > 0);
    CAPTURE(view.x, view.y, view.w, view.h);
    const render::Point mouse{400, 250};
    // Down to half size, then up through full, 2x and 3x; one more notch stays at 3x.
    a.wheel(0, -1, false, mouse);
    CHECK(a.map_zoom() == ui::kMapZoomHalf);
    std::vector<std::int32_t> magnify;
    for (int i = 0; i < 4; ++i) {
        a.wheel(0, 1, false, mouse);
        CHECK(a.map_zoom() == ui::kMapZoomFull);
        magnify.push_back(a.map_magnify());
    }
    CHECK(magnify == std::vector<std::int32_t>{1, 2, 3, 3});
    a.frame(0);
    // The renderer drew the source picture (view / 3) at native size; the canvas shows it 3x with nearest neighbour.
    const render::Magnifier m = a.magnifier();
    CHECK(m.factor == 3);
    CHECK(painter.last.redraw == m.source_rect());
    CHECK(painter.last.zoom == 1);
    CHECK(a.map_viewport().redraw == m.source_rect());
    for (const render::Point p : {render::Point{view.x, view.y}, mouse, render::Point{view.x + 100, view.y + 47}}) {
        CHECK(a.framebuffer().at(p) == PositionPainter::value(m.to_source(p)));
    }
    // Picking maps through the magnification: the canvas point and its source point agree.
    CHECK(m.to_canvas(m.to_source(mouse)).x <= mouse.x);
    // Zoom out again: back to full size, the plain view.
    a.wheel(0, -2, false, mouse);
    CHECK(a.map_magnify() == 1);
    a.frame(0);
    CHECK(painter.last.redraw == view);
    CHECK(a.framebuffer().at(mouse) == PositionPainter::value({mouse.x - view.x, mouse.y - view.y}));
}

TEST_CASE("map wheel: magnification setting, Classic canvas and scroll mode", "[app][wheel][magnify]") {
    const auto run = [](app::Settings settings, int notches) {
        Fixture fx;
        app::GameApp a(fx.resources(), fx.config(), settings);
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        a.set_canvas({960, 540});
        a.frame(0);
        a.wheel(0, static_cast<float>(notches), false, {400, 250});
        return a.map_magnify();
    };
    CHECK(run(app::Settings{}, 5) == 3);
    app::Settings two;
    two.extras.max_magnify = 2;
    CHECK(run(two, 5) == 2);
    app::Settings none;
    none.extras.max_magnify = 1;
    CHECK(run(none, 5) == 1);
    app::Settings classic;
    classic.extras.classic_canvas = true;
    CHECK(run(classic, 5) == 1);
    app::Settings scroll;
    scroll.extras.wheel = app::WheelMode::scroll;
    CHECK(run(scroll, 5) == 1);

    // Stored in openA4.json ("extras": {"magnify": n}), clamped to 1..3; default 3. Never in a save.
    const fs::path dir = temp_dir("magnify_settings");
    bool found = false;
    REQUIRE(app::save_settings(dir / "openA4.json", two, nullptr));
    CHECK(app::load_settings(dir / "openA4.json", found).extras.max_magnify == 2);
    {
        std::ofstream out(dir / "old.json");
        out << R"({"extras":{"magnify":9}})";
    }
    CHECK(app::load_settings(dir / "old.json", found).extras.max_magnify == 3);
    {
        std::ofstream out(dir / "old.json");
        out << R"({"extras":{}})";
    }
    CHECK(app::load_settings(dir / "old.json", found).extras.max_magnify == 3);
}

TEST_CASE("report: the Bericht windows move with the centred bottom bar in widescreen", "[app][windows][layout]") {
    for (const bool wide : {false, true}) {
        INFO("wide " << wide);
        Fixture fx;
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        if (wide) {
            a.set_canvas({960, 540});
        }
        a.frame(0);
        const std::uint8_t before = a.framebuffer().at({32 + 1, 16 + 1});
        a.press(app::code::report);
        a.frame(0);
        REQUIRE(a.window_name() == "report");
        // Window 73's frame at (32, 16) of the original screen, moved by (bar x, bar y - 448) = (160, 60).
        const render::Point o = wide ? render::Point{160, 60} : render::Point{0, 0};
        CHECK(a.framebuffer().at({o.x + 32, o.y + 16}) == ui::colour::black);
        CHECK(a.framebuffer().at({o.x + 312 + 279, o.y + 256 + 191}) == ui::colour::black);
        if (wide) {
            CHECK(a.framebuffer().at({32 + 1, 16 + 1}) == before);
        }
    }
}

TEST_CASE("Boerse in widescreen: its palette inside the centred 640x480 area, the dimmed map palette outside",
          "[app][stock][palette]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map_game(a);
    a.set_canvas({1920, 1080});
    a.frame(0);
    while (a.session()->state().hour < 10) {  // office hours on a working day
        REQUIRE(a.session()->tick() == sim::Outcome::running);
    }
    const app::GameApp::PaletteLayers before = a.palette_layers();
    CHECK_FALSE(before.window.has_value());
    CHECK(before.outside_percent == 100);
    REQUIRE(a.open_game_window("stock_market"));
    const app::GameApp::PaletteLayers l = a.palette_layers();
    REQUIRE(l.window.has_value());
    CHECK(*l.window == app::PaletteChoice{"PLTJ.COL", 2});
    CHECK(l.screen == before.screen);  // the map keeps its own palette outside
    REQUIRE(!l.window_areas.empty());
    CHECK(l.window_areas.front() == render::Rect{640, 300, 640, 480});
    CHECK(l.outside_percent == 50);
    CHECK(a.palette() == app::PaletteChoice{"PLTJ.COL", 2});
    click(a, {960, 540}, ui::Button::right);  // Esc closes the Börse: one palette again
    CHECK_FALSE(a.palette_layers().window.has_value());
    CHECK(a.palette() == before.screen);
}

// Issue #131: in Modern the Börse (full screen in the original, ui.md 15.1) is shown alone, its 640x480 area scaled to
// the window height; the other screens of the bottom bar are windows over the map screen and keep the map around
// them. Broker messages open inside the area, where the original puts them on its 640x480 screen.
TEST_CASE("Boerse in Modern widescreen: shown alone at the window height, its messages inside; not in Classic",
          "[app][stock][focus]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Fixture fx;
        secretary_texts(fx);
        app::Settings settings;
        settings.extras.classic_canvas = classic;
        settings.messages = true;
        app::GameApp a(fx.resources(), fx.config(), settings);
        start_map_game(a);
        a.set_canvas(classic ? render::Size{640, 480} : render::Size{1920, 1080});
        a.frame(0);
        for (int i = 0; i < 20 && a.modal_open(); ++i) {
            click(a, {300, 200});
        }
        while (a.session()->state().hour < 10) {  // office hours on a working day
            REQUIRE(a.session()->tick() == sim::Outcome::running);
        }
        CHECK_FALSE(a.focus_view().has_value());
        for (const char* other : {"report", "growth", "bank", "subsidiaries"}) {
            CAPTURE(other);
            if (a.open_game_window(other)) {
                a.frame(0);
                CHECK_FALSE(a.focus_view().has_value());  // windows over the map screen
                click(a, {960, 540}, ui::Button::right);
                a.frame(0);
            }
        }
        REQUIRE(a.open_game_window("stock_market"));
        a.frame(0);
        if (classic) {
            CHECK_FALSE(a.focus_view().has_value());
            continue;
        }
        const render::Rect area{640, 300, 640, 480};
        REQUIRE(a.focus_view().has_value());
        CHECK(*a.focus_view() == render::FocusView{.area = area, .display = {640, 480}});
        CHECK(a.desktop()->screen_area() == area);
        // A message while the Börse is up (news 9 without its picture: the message alone) opens at the original's
        // (224, 336) of the area.
        a.handle_events({{sim::EventKind::news, 9, 0}});
        a.frame(0);
        REQUIRE(a.message_open());
        CHECK(a.desktop()->screen_area() == area);
        const app::GameApp::PaletteLayers l = a.palette_layers();
        REQUIRE(l.window_areas.size() >= 2);
        CHECK(l.window_areas.back().x == area.x + 640 - ui::MessageBox::kWidthOffset);
        CHECK(l.window_areas.back().y == area.y + ui::MessageBox::kY);
        click(a, {area.x + 100, area.y + 100});  // the wait table lies over the area's top-left 640x400 too
        CHECK_FALSE(a.message_open());
        for (int i = 0; i < 5 && a.modal_open(); ++i) {  // Esc closes the Börse (and anything the click opened)
            click(a, {960, 540}, ui::Button::right);
            a.frame(0);
        }
        CHECK_FALSE(a.focus_view().has_value());
        CHECK(a.desktop()->screen_area() == render::Rect{0, 0, 1920, 1080});
    }
}

TEST_CASE("intro videos play over the title screen; Esc skips a list, the title follows", "[app][video]") {
    namespace mx = oa4::test::mux;
    Fixture fx;
    const fs::path media = temp_dir("media");
    const auto video = [](std::uint8_t colour) {
        mx::Bytes b;
        mx::chunk(b, formats::mux_chunk::palette, mx::Bytes(768, 0xFC));
        mx::chunk(b, formats::mux_chunk::frame,
                  mx::frame_record(0, mx::encode(mx::Bytes(640U * 480U, colour), nullptr), false));
        return mx::mux_file(640, 480, {b, mx::end_block()});
    };
    const auto write = [&](const char* name, const mx::Bytes& bytes) {
        std::ofstream out(media / name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };
    const auto text = [](std::string_view s) { return mx::Bytes(s.begin(), s.end()); };
    write("MUXS1.CFG", text("a.mux\r\n"));
    write("MUXS2HP.CFG", text("b.mux\r\n"));
    write("A.MUX", video(33));
    write("B.MUX", video(44));
    app::AppResources res = fx.resources();
    res.find_media = [media](std::string_view name) -> std::optional<fs::path> {
        const fs::path p = media / std::string(name);
        return fs::exists(p) ? std::optional<fs::path>(p) : std::nullopt;
    };
    app::AppConfig cfg = fx.config();
    cfg.intro_videos = true;
    app::GameApp a(res, cfg, app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.video_playing());
    a.frame(0);
    CHECK(a.framebuffer().at({100, 100}) == 33);
    REQUIRE(a.video_palette() != nullptr);
    CHECK(a.video_palette()->colors[5] == formats::Rgb{255, 255, 255});
    a.input().key({.key = ui::Key::escape});
    a.frame(0);  // MUXS1 skipped: the German list starts
    REQUIRE(a.video_playing());
    CHECK(a.framebuffer().at({100, 100}) == 44);
    a.frame(200'000);  // past its single frame: done, back to the title
    CHECK_FALSE(a.video_playing());
    CHECK(a.video_palette() == nullptr);
    CHECK(a.on_title_screen());
}

// Issue #95: a 320x200 (mode 13h) video was stretched to 640x480 on the canvas with every row repeated 2 or 3 times,
// which made its lettering uneven, and shown at the title's whole-number size. Modern doubles every row and column
// exactly (640x400) and shows that part alone at the window height in the 4:3 of the original's monitor (the rows
// stretched evenly by the presentation); Classic keeps the canvas stretch.
TEST_CASE("320x200 videos: Modern doubles rows evenly and shows them alone in 4:3; Classic keeps the stretch",
          "[app][video][focus]") {
    namespace mx = oa4::test::mux;
    const fs::path media = temp_dir("media-lowres");
    mx::Bytes pixels(320U * 200U);
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        pixels[i] = static_cast<std::uint8_t>(i / 320 + 1);  // row y has colour y + 1
    }
    mx::Bytes b;
    mx::chunk(b, formats::mux_chunk::palette, mx::Bytes(768, 0xFC));
    mx::chunk(b, formats::mux_chunk::frame, mx::frame_record(0, mx::encode(pixels, nullptr), false));
    const mx::Bytes file = mx::mux_file(320, 200, {b, mx::end_block()});
    {
        std::ofstream out(media / "A.MUX", std::ios::binary);
        out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
        std::ofstream(media / "MUXS1.CFG", std::ios::binary) << "a.mux\r\n";
    }
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Fixture fx;
        app::AppResources res = fx.resources();
        res.find_media = [media](std::string_view name) -> std::optional<fs::path> {
            const fs::path p = media / std::string(name);
            return fs::exists(p) ? std::optional<fs::path>(p) : std::nullopt;
        };
        app::AppConfig cfg = fx.config();
        cfg.intro_videos = true;
        app::Settings settings;
        settings.extras.classic_canvas = classic;
        app::GameApp a(res, cfg, settings);
        a.set_canvas({640, 480});
        REQUIRE(a.video_playing());
        a.frame(0);
        const auto& fb = a.framebuffer();
        if (classic) {
            CHECK_FALSE(a.focus_view().has_value());
            for (const std::int32_t y : {0, 1, 2, 3, 239, 240, 477, 479}) {
                CAPTURE(y);
                CHECK(fb.at({100, y}) == y * 200 / 480 + 1);
            }
            continue;
        }
        REQUIRE(a.focus_view().has_value());
        CHECK(*a.focus_view() == render::FocusView{.area = {0, 40, 640, 400}, .display = {640, 480}});
        CHECK(fb.at({100, 39}) == 0);
        CHECK(fb.at({100, 440}) == 0);
        for (std::int32_t k = 0; k < 200; ++k) {
            CAPTURE(k);
            CHECK(fb.at({100, 40 + 2 * k}) == k + 1);
            CHECK(fb.at({101, 41 + 2 * k}) == k + 1);
        }
        // 1080p: 1440 x 1080 at x 240, the 640x400 part enlarged x2 and its rows stretched by 1.2.
        const auto p = render::focus_presentation({1920, 1080}, *a.focus_view());
        CHECK(p.image.dest == render::Rect{240, 0, 1440, 1080});
        CHECK(p.image.logical == render::Size{1280, 800});
    }
}

TEST_CASE("Optionen VIDEOS off: no intro, the title screen stays; Classic plays them anyway", "[app][video]") {
    namespace mx = oa4::test::mux;
    Fixture fx;
    const fs::path media = temp_dir("media-off");
    mx::Bytes b;
    mx::chunk(b, formats::mux_chunk::palette, mx::Bytes(768, 0xFC));
    mx::chunk(b, formats::mux_chunk::frame,
              mx::frame_record(0, mx::encode(mx::Bytes(640U * 480U, 33), nullptr), false));
    const mx::Bytes file = mx::mux_file(640, 480, {b, mx::end_block()});
    {
        std::ofstream out(media / "A.MUX", std::ios::binary);
        out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
        std::ofstream(media / "MUXS1.CFG", std::ios::binary) << "a.mux\r\n";
    }
    app::AppResources res = fx.resources();
    res.find_media = [media](std::string_view name) -> std::optional<fs::path> {
        const fs::path p = media / std::string(name);
        return fs::exists(p) ? std::optional<fs::path>(p) : std::nullopt;
    };
    app::AppConfig cfg = fx.config();
    cfg.intro_videos = true;
    {
        app::Settings on;
        on.mux_videos = true;  // the default
        app::GameApp a(res, cfg, on);
        a.set_canvas({640, 480});
        CHECK(a.video_playing());
    }
    {
        app::Settings off;
        off.mux_videos = false;
        app::GameApp a(res, cfg, off);
        a.set_canvas({640, 480});
        // The state of a skipped intro: no video, no palette of it, the title screen is up.
        CHECK_FALSE(a.video_playing());
        CHECK(a.video_palette() == nullptr);
        CHECK(a.on_title_screen());
    }
    {
        app::Settings classic;
        classic.mux_videos = false;
        classic.extras.classic_canvas = true;  // Classic ignores the switch
        app::GameApp a(res, cfg, classic);
        a.set_canvas({640, 480});
        CHECK(a.video_playing());
    }
}

namespace {

std::uint8_t accred_picture(int, int) {
    return 7;
}
std::uint8_t accred_sprite(int, int) {
    return 9;
}

}  // namespace

TEST_CASE("intro: --skip-registration leaves out the identification form, also in Classic", "[app][video][accred]") {
    namespace mx = oa4::test::mux;
    namespace acc = oa4::test::accred;
    Fixture fx;
    const fs::path media = temp_dir("media-accred-skip");
    const auto video = [](std::uint8_t colour) {
        mx::Bytes b;
        mx::chunk(b, formats::mux_chunk::palette, mx::Bytes(768, 0xFC));
        mx::chunk(b, formats::mux_chunk::frame,
                  mx::frame_record(0, mx::encode(mx::Bytes(640U * 480U, colour), nullptr), false));
        return mx::mux_file(640, 480, {b, mx::end_block()});
    };
    const auto write = [&](const char* name, const mx::Bytes& bytes) {
        std::ofstream out(media / name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };
    const auto text = [](std::string_view t) { return mx::Bytes(t.begin(), t.end()); };
    write("MUXS1.CFG", text("a.mux\r\n"));
    write("MUXS2HP.CFG", text("b.mux\r\n"));
    write("A.MUX", video(33));
    write("B.MUX", video(44));
    write("ACCRED.LBM", acc::lbm_file(accred_picture));
    write("SWITCH.VSC", acc::vsc_file({{20, 90, accred_sprite}, {20, 90, accred_sprite}, {64, 100, accred_sprite}}));
    write("ACCRED.EXE", acc::exe_with_font(200));
    for (const bool skip : {false, true}) {
        INFO("skip " << skip);
        app::AppResources res = fx.resources();
        res.find_media = [media](std::string_view name) -> std::optional<fs::path> {
            const fs::path p = media / std::string(name);
            return fs::exists(p) ? std::optional<fs::path>(p) : std::nullopt;
        };
        app::AppConfig cfg = fx.config();
        cfg.intro_videos = true;
        cfg.skip_registration = skip;
        app::Settings classic;
        classic.extras.classic_canvas = true;
        app::GameApp a(res, cfg, classic);
        a.set_canvas({640, 480});
        a.frame(0);
        CHECK(a.framebuffer().at({100, 100}) == 33);
        a.input().key({.key = ui::Key::escape});
        a.frame(0);  // MUXS1 skipped
        REQUIRE(a.video_playing());
        a.frame(0);
        // Without the flag the form (colour 7) follows, with it the second list (44) starts at once.
        CHECK(a.framebuffer().at({100, 100}) == (skip ? 44 : 7));
    }
}

TEST_CASE("intro: the identification form runs between the two video lists and ends with OK", "[app][video][accred]") {
    namespace mx = oa4::test::mux;
    namespace acc = oa4::test::accred;
    Fixture fx;
    const fs::path media = temp_dir("media-accred");
    const auto video = [](std::uint8_t colour) {
        mx::Bytes b;
        mx::chunk(b, formats::mux_chunk::palette, mx::Bytes(768, 0xFC));
        mx::chunk(b, formats::mux_chunk::frame,
                  mx::frame_record(0, mx::encode(mx::Bytes(640U * 480U, colour), nullptr), false));
        return mx::mux_file(640, 480, {b, mx::end_block()});
    };
    const auto write = [&](const char* name, const mx::Bytes& bytes) {
        std::ofstream out(media / name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };
    const auto text = [](std::string_view t) { return mx::Bytes(t.begin(), t.end()); };
    write("MUXS1.CFG", text("a.mux\r\n"));
    write("MUXS2HP.CFG", text("b.mux\r\n"));
    write("A.MUX", video(33));
    write("B.MUX", video(44));
    write("ACCRED.LBM", acc::lbm_file(accred_picture));
    write("SWITCH.VSC", acc::vsc_file({{20, 90, accred_sprite}, {20, 90, accred_sprite}, {64, 100, accred_sprite}}));
    write("ACCRED.EXE", acc::exe_with_font(200));
    app::AppResources res = fx.resources();
    res.find_media = [media](std::string_view name) -> std::optional<fs::path> {
        const fs::path p = media / std::string(name);
        return fs::exists(p) ? std::optional<fs::path>(p) : std::nullopt;
    };
    app::AppConfig cfg = fx.config();
    cfg.intro_videos = true;
    cfg.persist_settings = true;
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp a(res, cfg, classic);
    a.set_canvas({640, 480});
    a.frame(0);
    CHECK(a.framebuffer().at({100, 100}) == 33);
    a.input().key({.key = ui::Key::escape});
    a.frame(0);  // MUXS1 skipped: the form
    REQUIRE(a.video_playing());
    a.frame(0);
    CHECK(a.framebuffer().at({100, 100}) == 7);  // ACCRED.LBM
    REQUIRE(a.video_palette() != nullptr);
    CHECK(a.video_palette()->colors[7] != formats::Rgb{});
    // Classic is exact: Esc does not leave the form (Modern's would).
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
    CHECK(a.framebuffer().at({100, 100}) == 7);
    click(a, {40, 170});   // Mr
    click(a, {300, 175});  // name field
    for (const char c : std::string("x")) {
        a.input().key({.key = ui::Key::character, .ch = c});
    }
    for (int i = 0; i < 5; ++i) {
        a.input().key({.key = ui::Key::enter});  // x, forename, address 1, address 2, code
        a.frame(0);
    }
    a.frame(0);
    CHECK(a.input().position() == render::Point{594, 235});  // the pointer jumped onto OK
    a.input().mouse_button(ui::Button::left, true);
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);  // OK: the second list starts
    REQUIRE(a.video_playing());
    a.frame(0);
    CHECK(a.framebuffer().at({100, 100}) == 44);
    a.frame(200'000);
    CHECK_FALSE(a.video_playing());
    CHECK(a.on_title_screen());
    std::ifstream name_dat(cfg.dirs.root / "NAME.DAT", std::ios::binary);
    REQUIRE(name_dat);
    const std::string bytes((std::istreambuf_iterator<char>(name_dat)), std::istreambuf_iterator<char>());
    CHECK(bytes == std::string("masculin \0", 10));
}

namespace {

// A synthetic map folder <parent>/<folder>: the zeroed map of write_map() with `name` in AV.DAT and MA.DAT filled
// with `grid` (so maps with another `grid` are other maps, ones with the same are duplicates).
void write_named_map(const fs::path& parent, const std::string& folder, const std::string& name, char grid) {
    const fs::path tmp = parent / ("tmp-" + folder);
    fs::rename(write_map(tmp), parent / folder);
    fs::remove_all(tmp);
    const fs::path av = parent / folder / "AV.DAT";
    std::string bytes(static_cast<std::size_t>(fs::file_size(av)), '\0');
    std::ifstream(av, std::ios::binary).read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const std::string field = (name + std::string(16, ' ')).substr(0, 16);
    std::copy(field.begin(), field.end(), bytes.begin() + 0x20);
    std::ofstream(av, std::ios::binary | std::ios::trunc) << bytes;
    const fs::path ma = parent / folder / "MA.DAT";
    const std::string layer(static_cast<std::size_t>(fs::file_size(ma)), grid);  // size before the truncating open
    std::ofstream(ma, std::ios::binary | std::ios::trunc) << layer;
}

// An imported edition (docs/installer.md layout): manifest with `priority`, the required game files (empty
// placeholders) in files/<game>; returns files/.
fs::path write_edition(const fs::path& root, const std::string& id, int priority, const std::string& game) {
    const fs::path dir = root / "editions" / id;
    const fs::path game_dir = game.empty() ? dir / "files" : dir / "files" / game;
    fs::create_directories(game_dir);
    std::ofstream(dir / "manifest.tsv") << "# synthetic\nformat\t1\nid\t" << id << "\npriority\t" << priority << "\n";
    for (const std::string& f : app::required_game_files()) {
        std::ofstream(game_dir / f) << id;
    }
    std::ofstream(game_dir / "_.EXE") << id;
    return dir / "files";
}

}  // namespace

TEST_CASE("imported editions: the preferred edition's files, the maps of every edition, a duplicate once",
          "[app][data][import]") {
    const fs::path root = temp_dir("editions");
    // Alphabetical order (en-floppy-a < us-cd-ceo) is not the preference order (priority 20 before 40).
    const fs::path cd = write_edition(root, "us-cd-ceo", 20, "HD");
    const fs::path floppy = write_edition(root, "en-floppy-a", 40, "");
    write_named_map(cd, "MAP01", "ALPHA", 1);
    write_named_map(cd, "MAP02", "BETA", 2);
    write_named_map(floppy, "MAP01", "GAMMA", 3);
    write_named_map(floppy, "MAP03", "BETA TOO", 2);  // the CD's BETA under another name: listed once
    write_named_map(floppy, "MAP04", "DELTA", 4);

    const viewer::DataSet data = viewer::DataSet::scan(root);
    CHECK(data.editions() == std::vector<std::string>{"us-cd-ceo", "en-floppy-a"});
    const app::GameData g = app::discover_game_data(data);
    CHECK(g.game_dir == cd / "HD");
    CHECK(g.language == app::Language::en);
    REQUIRE(g.maps.size() == 4);
    CHECK(g.maps[0].name == "ALPHA");
    CHECK(g.maps[0].edition == "us-cd-ceo");
    CHECK(g.maps[1].name == "BETA");
    CHECK(g.maps[2].name == "GAMMA");
    CHECK(g.maps[2].edition == "en-floppy-a");
    CHECK(g.maps[2].scenario == 1);  // the folder number in its own edition
    CHECK(g.maps[3].name == "DELTA");
    CHECK(g.maps[3].scenario == 4);
}

TEST_CASE("new-game list: the drive box cycles D: (preferred edition), M: (mod maps) and C: (other editions)",
          "[app][title]") {
    Fixture fx;
    app::AppConfig config = fx.config();
    config.maps = {{.scenario = 1, .folder = fx.map_folder, .name = "ALPHA", .edition = "de-cd"},
                   {.scenario = 2, .folder = fx.map_folder, .name = "BETA", .edition = "de-cd"},
                   {.scenario = 5, .folder = fx.map_folder, .name = "GAMMA", .edition = "en-floppy-a"},
                   {.scenario = 3, .folder = fx.map_folder, .name = "DELTA", .mod = "town"}};
    app::GameApp a(fx.resources(), config, app::Settings{});
    a.set_canvas({640, 480});
    const auto first_rows = [&a] {
        const auto rows = a.list_rows(ui::system_menu::new_game);
        REQUIRE(rows.size() >= 3);
        return std::vector<std::string>(rows.begin(), rows.begin() + 3);
    };
    CHECK(first_rows() == std::vector<std::string>{"PLAN ALPHA", "PLAN BETA", "PLAN --------"});
    click(a, menu_item(0));
    REQUIRE(a.list_open());
    const render::Point drive_box{240 + 8 + 20, 32 + 26 + 20};
    click(a, drive_box);
    CHECK(first_rows() == std::vector<std::string>{"PLAN DELTA", "PLAN --------", "PLAN --------"});
    click(a, drive_box);
    CHECK(a.list_rows(ui::system_menu::new_game)[0] == "NOCH KEINE EIGENE");  // U: own maps, none yet (Modern)
    click(a, drive_box);
    CHECK(first_rows() == std::vector<std::string>{"PLAN GAMMA", "PLAN --------", "PLAN --------"});
    click(a, drive_box);
    CHECK(first_rows()[0] == "PLAN ALPHA");
    // Closing and opening the list starts at D: again; a row starts the map of the shown drive.
    click(a, {300, 300}, ui::Button::right);
    click(a, menu_item(0));
    REQUIRE(a.list_open());
    CHECK(first_rows()[0] == "PLAN ALPHA");
    click(a, drive_box);
    click(a, drive_box);
    click(a, drive_box);
    click(a, {240 + 70, 32 + 30});  // first row of C:
    REQUIRE(a.screen() == app::Screen::map);
    REQUIRE(a.session() != nullptr);
    CHECK(a.session()->scenario() == 5);
}

TEST_CASE("new-game list: more than ten maps scroll with the wheel in Classic; a row starts the map it shows",
          "[app][title][scroll]") {
    Fixture fx;
    app::AppConfig config = fx.config();
    config.maps.clear();
    for (unsigned i = 0; i < 12; ++i) {
        config.maps.push_back(
            {.scenario = (i % 10) + 1, .folder = fx.map_folder, .name = std::string(1, static_cast<char>('A' + i))});
    }
    app::Settings settings;
    settings.extras.classic_canvas = true;  // outside Classic the window grows to twelve rows instead
    app::GameApp a(fx.resources(), config, settings);
    a.set_canvas({640, 480});
    const auto rows = a.list_rows(ui::system_menu::new_game);
    REQUIRE(rows.size() == 12);
    CHECK(rows[11] == "PLAN L");
    CHECK(a.list_rows(ui::system_menu::load_game).size() == 10);  // ten save slots, as in the original

    click(a, menu_item(0));
    a.wheel(0, -2, false, {300, 100});   // two notches down: entries 2..11
    a.wheel(0, 5, false, {300, 100});    // five up: back at the top
    a.wheel(0, -1, false, {300, 100});   // one down: entries 1..10
    click(a, {240 + 70, 32 + 30 + 20});  // second row: entry 2 ("C", scenario 3)
    REQUIRE(a.screen() == app::Screen::map);
    REQUIRE(a.session() != nullptr);
    CHECK(a.session()->scenario() == 3);
}

// Optional: A4_TEST_DATA = an imported data folder of the German CD plus the English floppy (build A).
TEST_CASE("real import of CD + floppy lists the floppy-only maps once (A4_TEST_DATA)", "[app][data][real]") {
    const std::string root = env_value("A4_TEST_DATA");
    if (root.empty() || !fs::is_directory(fs::path(root) / "editions" / "en-floppy-a") ||
        !fs::is_directory(fs::path(root) / "editions" / "de-cd")) {
        SKIP("A4_TEST_DATA not set or not an import of de-cd + en-floppy-a");
    }
    const app::GameData g = app::discover_game_data(viewer::DataSet::scan(root));
    std::vector<std::string> names;
    for (const app::MapEntry& m : g.maps) {
        names.push_back(m.name);
    }
    REQUIRE(g.maps.size() == 12);
    CHECK(g.maps[0].edition == "de-cd");
    CHECK(g.maps[10].name == "COME");
    CHECK(g.maps[10].scenario == 1);
    CHECK(g.maps[11].name == "VANCOUVER");
    CHECK(g.maps[11].scenario == 4);
    CHECK(std::ranges::find(names, "CLEVELAND") == names.end());
    CHECK(g.language == app::Language::de);
}

// Issue #28: every remake text must survive the conversion to the game font. The 16-pixel fonts draw codes 0x20-0x5F
// and f/g/h/i (Ae Oe Ue sharp s); the 8-pixel fonts end at 0x63, so draw_text8 composes f/g/h itself (#146);
// to_small_text only spells the sharp s.
namespace {

void require_drawable(const std::string& label, std::string_view source, bool small) {
    const std::string game =
        small ? oa4::app::to_small_text(oa4::app::to_game_text(source)) : oa4::app::to_game_text(source);
    const auto questions = [](std::string_view s) { return std::count(s.begin(), s.end(), '?'); };
    INFO(label << ": \"" << source << "\" -> \"" << game << "\"");
    CHECK(questions(game) == questions(source));  // '?' marks a dropped or unmapped character
    for (const char ch : game) {
        const auto code = static_cast<unsigned char>(ch);
        const bool ok = (code >= 0x20 && code <= 0x5F) || (code >= 'f' && code <= (small ? 'h' : 'i'));
        CHECK(ok);
    }
}

}  // namespace

TEST_CASE("every remake text maps to drawable game font codes", "[app][texts]") {
    using oa4::app::Language;
    for (const Language lang : {Language::de, Language::en}) {
        for (int i = 0; i < static_cast<int>(oa4::app::Text::count_); ++i) {
            const std::string game = oa4::app::text(static_cast<oa4::app::Text>(i), lang);
            const std::string label = "Text " + std::to_string(i);
            for (const bool small : {false, true}) {
                const std::string shown = small ? oa4::app::to_small_text(game) : game;
                INFO(label << " small=" << small << ": " << shown);
                for (const char ch : shown) {
                    const auto code = static_cast<unsigned char>(ch);
                    CHECK(code >= 0x20);
                    CHECK(code <= (small ? 0x68 : 0x69));
                }
            }
            // No character without a glyph (to_game_text writes '?' for those); a '?' of the text itself is fine.
            const std::string_view source = oa4::app::text_utf8(static_cast<oa4::app::Text>(i), lang);
            CHECK(std::ranges::count(game, '?') == std::ranges::count(source, '?'));
        }
        for (const auto& g : oa4::app::rule_groups()) {
            require_drawable("rule group", lang == Language::de ? g.de : g.en, false);
        }
        for (const auto& info : oa4::sim::option_catalogue()) {
            for (const std::string& t :
                 {oa4::app::rule_option_label(info.id, lang), oa4::app::rule_option_detail(info.id, lang)}) {
                CHECK(t.find('?') == std::string::npos);
                for (const char ch : t) {
                    const auto code = static_cast<unsigned char>(ch);
                    CHECK(((code >= 0x20 && code <= 0x5F) || (code >= 'f' && code <= 'i') || code == '\n'));
                }
            }
        }
    }
    CHECK(oa4::app::to_small_text(oa4::app::to_game_text("Überbauen")) == "hBERBAUEN");
    CHECK(oa4::app::to_small_text(oa4::app::to_game_text("Börse Größe")) == "BgRSE GRgSSE");
}

TEST_CASE("remake message texts fit the message box (issue #85)", "[app][texts][ui]") {
    using oa4::app::Language;
    using oa4::app::Text;
    CHECK_FALSE(oa4::ui::message_text_fits(
        "ONE TWO THREE FOUR FIVE SIX SEVEN EIGHT NINE TEN ELEVEN TWELVE THIRTEEN FOURTEEN FIFTEEN SIXTEEN"));
    CHECK_FALSE(oa4::ui::message_text_fits(std::string(32, 'X') + ". Y"));  // 33rd column is outside the row
    CHECK(oa4::ui::message_text_fits("SHORT TEXT."));

    // The widest share counts the exchange can show (x 10): 11 characters each, both languages.
    const std::vector<std::string> widest{"999.999.999", "999,999,999", "95.560", "185.000", "1", "185,000"};
    const std::array<Text, 11> ids{Text::game_won,       Text::game_lost,          Text::game_lost_bankrupt,
                                   Text::game_lost_year, Text::game_lost_takeover, Text::bank_closed,
                                   Text::no_loan_slot,   Text::load_failed,        Text::save_failed,
                                   Text::slot_empty,     Text::ghost_refused};
    for (const Language lang : {Language::de, Language::en}) {
        for (const Text id : ids) {
            for (const std::string& a : widest) {
                for (const std::string& b : widest) {
                    const std::string filled = oa4::app::fill_text(oa4::app::text(id, lang), {a, b});
                    INFO("text " << static_cast<int>(id) << " lang " << oa4::app::language_code(lang) << ": "
                                 << filled);
                    CHECK(oa4::ui::message_text_fits(filled));
                }
            }
        }
    }
}

TEST_CASE("picture messages are short, pathless and use only drawable glyphs (issue #184)", "[app][texts][ui]") {
    using oa4::app::Language;
    using oa4::app::Text;
    const std::string path = R"(C:\Users\Some Person\AppData\Local\OpenA4\Export\a4map_20261207-175257.jpg)";
    const std::string file = oa4::app::to_message_value("A4MAP-20261207-175257-12.JPG", 30);
    const std::string folder = oa4::app::to_message_value("Ünïcode_Export_Folder_Name_Very_Long", 20);
    CHECK(folder.size() <= 20);
    CHECK(oa4::app::to_message_value(path, 200).find('\\') == std::string::npos);
    CHECK(oa4::app::to_message_value("a_b\\c").find_first_of("\\_") == std::string::npos);
    const std::string reason = oa4::app::to_message_value(std::string(300, 'x'), 60);
    CHECK(reason.size() == 60);
    for (const Language lang : {Language::de, Language::en}) {
        for (const std::string& f : {oa4::app::fill_text(oa4::app::text(Text::picture_saved, lang), {file, folder}),
                                     oa4::app::fill_text(oa4::app::text(Text::picture_failed, lang), {reason})}) {
            INFO(f);
            CHECK(oa4::ui::message_text_fits(f));
            CHECK(f.find('\\') == std::string::npos);
        }
    }
}

namespace {

// The other texts of #169 for the fixture: window 84 in English, the rest as the data's.
app::OriginalTexts english_bank(const formats::A4Fmt& data, app::TextSource source) {
    std::vector<formats::FmtWindow> windows = data.windows();
    windows[84].records[0].text = "1 YEAR";
    app::OriginalTexts en{.language = app::Language::en,
                          .source = source,
                          .fmt = formats::A4Fmt(windows),
                          .clock = app::english_clock_names(),
                          .windows = std::vector<bool>(windows.size(), false)};
    en.windows[84] = true;
    return en;
}

void switch_language(app::GameApp& a, app::Language to) {
    click(a, menu_item(2));  // Optionen
    REQUIRE(a.window_name() == "options");
    const render::Point o = opt_origin({640, 480});
    click(a, opt_at(o, opt_section(kOptLanguage, to == app::Language::de)));
    REQUIRE(a.language() == to);
}

}  // namespace

TEST_CASE("original windows: English menus show the English texts, German menus and Classic the data's (#169)",
          "[app][texts]") {
    Fixture fx("texts169");
    const app::OriginalTexts en = english_bank(fx.fmt, app::TextSource::own_labels);
    app::AppResources res = fx.resources();
    res.other_texts = &en;
    app::Settings s;
    SECTION("English menus") {
        s.language = app::Language::en;
        app::GameApp a(res, fx.config(), s);
        a.set_canvas({640, 480});
        a.frame(0);
        CHECK(a.window_language(84) == app::Language::en);
        CHECK(a.window_language(83) == app::Language::de);  // no English texts: the window stays German as a whole
        CHECK(a.window_language(-1) == app::Language::de);
        REQUIRE(a.desktop() != nullptr);
        CHECK(a.desktop()->resources().fmt == &en.fmt);
        CHECK(a.desktop()->resources().dial == &fx.dial);  // the own labels leave the messages in German
        CHECK(a.desktop()->resources().pname == &fx.pname);
    }
    SECTION("German menus") {
        s.language = app::Language::de;
        app::GameApp a(res, fx.config(), s);
        a.set_canvas({640, 480});
        a.frame(0);
        CHECK(a.window_language(84) == app::Language::de);
        CHECK(a.desktop()->resources().fmt == &fx.fmt);
    }
    SECTION("Classic keeps the imported data whatever the menu language") {
        s.language = app::Language::en;
        s.extras.classic_canvas = true;
        app::GameApp a(res, fx.config(), s);
        a.set_canvas({640, 480});
        a.frame(0);
        CHECK(a.window_language(84) == app::Language::de);
        CHECK(a.window_language(83) == app::Language::de);
        CHECK(a.desktop()->resources().fmt == &fx.fmt);
        CHECK(a.desktop()->resources().dial == &fx.dial);
    }
    SECTION("a switch in Optionen swaps the texts at once") {
        app::GameApp a(res, fx.config(), s);
        a.set_canvas({640, 480});
        a.frame(0);
        CHECK(a.desktop()->resources().fmt == &fx.fmt);
        switch_language(a, app::Language::en);
        CHECK(a.desktop()->resources().fmt == &en.fmt);
        CHECK(a.window_language(84) == app::Language::en);
    }
}

TEST_CASE("original windows: an imported English edition brings its messages, no note (#169)", "[app][texts]") {
    Fixture fx("texts169ed");
    app::OriginalTexts en = english_bank(fx.fmt, app::TextSource::edition);
    en.edition = "en-floppy-a";
    en.dial = formats::MessageTable(82, std::vector<formats::MessageRecord>(120, {0, 0, "ENGLISH"}));
    app::AppResources res = fx.resources();
    res.other_texts = &en;
    app::GameApp a(res, fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    a.frame(0);
    switch_language(a, app::Language::en);
    CHECK_FALSE(a.message_open());  // the English texts are there: nothing to say
    CHECK(a.desktop()->resources().dial == &*en.dial);
    CHECK(a.desktop()->resources().pname == &fx.pname);  // no PNAME.TXT in these edition texts: the data's
}

TEST_CASE("original windows: a switch to a language without game data shows a note once per switch (#169)",
          "[app][texts]") {
    Fixture fx("texts169note");
    const app::OriginalTexts en = english_bank(fx.fmt, app::TextSource::own_labels);
    app::AppResources res = fx.resources();
    res.other_texts = &en;
    app::GameApp a(res, fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    a.frame(0);
    switch_language(a, app::Language::en);
    REQUIRE(a.message_open());
    click(a, {580, 440});  // inside the box, beside Optionen
    REQUIRE_FALSE(a.message_open());
    a.frame(0);  // the box waits for a frame without a click before Optionen has the input again
    // Other settings changed: no second note.
    const render::Point o = opt_origin({640, 480});
    click(a, opt_at(o, kOpt12h));
    CHECK(a.settings().hour12);
    CHECK_FALSE(a.message_open());
    // Back to the data's language: nothing missing.
    click(a, opt_at(o, opt_section(kOptLanguage, true)));
    CHECK(a.language() == app::Language::de);
    CHECK_FALSE(a.message_open());
    // English again: the note again.
    click(a, opt_at(o, opt_section(kOptLanguage, false)));
    CHECK(a.message_open());
}

namespace {

// The satellite and train panel pictures in plain colours: 41 for MENUSAT<stage>, 42 for MENUSAT<A|B|C>.
void add_panel_pictures(Fixture& fx) {
    for (int stage = 1; stage <= 3; ++stage) {
        const auto w = static_cast<std::uint32_t>(ui::satellite_panel_width(stage));
        fx.pics.add("MENUSAT" + std::to_string(stage) + ".256", w, 216, 41);
        fx.pics.add(std::string{"MENUSAT"} + static_cast<char>('A' + stage - 1) + ".256", w, 216, 42);
    }
}

void start_wide(app::GameApp& a, render::Size size) {
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.set_canvas(size);
    a.frame(0);
}

TEST_CASE("bench scroll (#468): the held-key scroll moves the camera although smooth scrolling is off",
          "[app][scroll][bench]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::Settings settings;
    REQUIRE_FALSE(settings.extras.smooth_scrolling);
    app::GameApp a(fx.resources(), fx.config(), settings);
    start_wide(a, {1350, 1080});
    const render::Point start = a.camera().pixel();
    a.scroll_key_held(render::ScrollDir::right, true);
    for (int i = 0; i < 20; ++i) {
        a.frame(16000);
    }
    const render::Point before = a.camera().pixel();
    CHECK((before.x == start.x && before.y == start.y));  // the key was ignored
    a.force_smooth_scrolling();
    a.scroll_key_held(render::ScrollDir::right, true);
    for (int i = 0; i < 20; ++i) {
        a.frame(16000);
    }
    const render::Point after = a.camera().pixel();
    CHECK((after.x != before.x || after.y != before.y));
    CHECK_FALSE(a.settings().extras.smooth_scrolling);
}

}  // namespace

TEST_CASE("map edge (#132): a view under the centred bottom bar has the limits of a view ending at the bar",
          "[app][camera][layout]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {960, 540});
    for (int i = 0; i < 80; ++i) {
        a.press(0x32);  // the pad's "down", clamped
    }
    // The view runs to y 540 under the bar's sides; the limits use 16..508 (the bar's top): ((16 - 508) / 8) - 1 +
    // 115 = 53, even 52 (with the whole view it would be 48 and the last rows would lie behind the bar).
    CHECK(a.camera().cell_y == 52);
}

TEST_CASE("dual view (#126): the Modern layout over 4:3, 16:9, 16:10, 21:9 and 32:9 canvases", "[app][dual][layout]") {
    constexpr std::array<render::Size, 6> kSizes{
        {{640, 480}, {1024, 768}, {1920, 1080}, {1680, 1050}, {2560, 1080}, {3840, 1080}}};
    for (const render::Size size : kSizes) {
        INFO(size.w << "x" << size.h);
        Fixture fx;
        add_panel_pictures(fx);
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        start_wide(a, size);
        a.press(app::panel::dual_on);
        a.frame(0);
        REQUIRE(a.dual_view());
        const ui::MapScreenLayout l = ui::compute_map_screen_layout(size, a.map_window(0).stage);
        const std::int32_t split = a.dual_split();
        const std::int32_t panel = split - ui::satellite_panel_width(a.map_window(1).stage);
        // Both views keep a usable width and the middle panel column sits in the middle between them.
        CHECK(panel - 32 >= app::kDualMinView);
        CHECK(l.satellite_x - split >= app::kDualMinView);
        CHECK(std::abs((panel - 32) - (l.satellite_x - split)) <= 1);
        // The column is drawn with its full height, down to the bottom bar.
        CHECK(a.framebuffer().at({panel + 1, 20}) == 41);
        CHECK(a.framebuffer().at({panel + 1, l.bottom_row.y - 1}) == 42);
        // The split button of window 1 moves the column one step left, or opens a third view where three fit (#187);
        // TEILEN in the main view removes every other view (#321); the square button no longer splits (#320).
        a.press(app::panel::split_left);
        if (a.map_views() == 3) {
            a.press(app::panel::split_left_2);  // TEILEN in the third view removes it again
            CHECK(a.map_views() == 2);
        } else {
            CHECK(a.dual_split() <= split);
        }
        a.press(app::panel::split_right);  // the square button: the overlay menu, no change of views
        a.frame(0);
        CHECK(a.dual_view());
        a.input().key({.key = ui::Key::escape});
        a.frame(0);
        a.press(app::panel::dual_on);
        a.frame(0);
        CHECK_FALSE(a.dual_view());
    }
}

TEST_CASE("dual view: Classic keeps DS:0x0EA6 = 352 and moves it by 32 within 320..448", "[app][dual][classic]") {
    Fixture fx;
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp a(fx.resources(), fx.config(), classic);
    start_wide(a, {640, 480});
    a.press(app::panel::dual_on);
    REQUIRE(a.dual_view());
    CHECK(a.dual_split() == 352);
    a.press(app::panel::dual_on);  // window 0's split button while split: nothing (0x9A only when off)
    CHECK(a.dual_split() == 352);
    for (int i = 0; i < 5; ++i) {
        a.press(app::panel::split_right);  // window 1's lower button: the divider right, up to 448
    }
    CHECK(a.dual_split() == 448);
    CHECK(a.dual_view());  // at 448 the [] button of window 1 does nothing
    a.press(app::panel::split_left);
    CHECK(a.dual_split() == 416);
    a.press(app::panel::dual_off);  // window 0's lower button ends the dual view
    CHECK_FALSE(a.dual_view());
}

TEST_CASE("dual view (#127): dragging an empty part of window 1's panel column resizes both views (Modern only)",
          "[app][dual][drag]") {
    for (const bool classic : {false, true}) {
        INFO("classic " << classic);
        Fixture fx;
        add_panel_pictures(fx);
        app::Settings settings;
        settings.extras.classic_canvas = classic;
        app::GameApp a(fx.resources(), fx.config(), settings);
        start_wide(a, classic ? render::Size{640, 480} : render::Size{1920, 1080});
        a.press(app::panel::dual_on);
        a.frame(0);
        const std::int32_t before = a.dual_split();
        const std::int32_t bar = a.framebuffer().height() - 32;
        const render::Point grip{before - 10, bar - 4};  // below the panel's buttons and boxes
        a.input().mouse_move(grip);
        a.input().mouse_button(ui::Button::left, true);
        a.frame(0);
        a.input().mouse_move({grip.x + 200, grip.y});
        a.frame(0);
        a.input().mouse_button(ui::Button::left, false);
        a.frame(0);
        if (classic) {
            CHECK(a.dual_split() == before);
            continue;
        }
        CHECK(std::abs(a.dual_split() - (before + 200)) <= 1);
        const std::int32_t after = a.dual_split();
        a.input().mouse_move({grip.x + 400, grip.y});  // released: the column stays
        a.frame(0);
        CHECK(a.dual_split() == after);
        // A drag far to the right stops where window 0 keeps its minimum width.
        a.input().mouse_move({after - 10, bar - 4});
        a.input().mouse_button(ui::Button::left, true);
        a.frame(0);
        a.input().mouse_move({1900, bar - 4});
        a.frame(0);
        a.input().mouse_button(ui::Button::left, false);
        a.frame(0);
        const ui::MapScreenLayout l = ui::compute_map_screen_layout({1920, 1080}, a.map_window(0).stage);
        CHECK(l.satellite_x - a.dual_split() == app::kDualMinView);
    }
}

namespace {

// Paints the map like the renderer clips terrain (maps.md "Terrain" step 6): without the remake's per-pixel clip and
// without pixel scroll, whole 8-pixel columns, i.e. up to 7 pixels left of a redraw rectangle whose left edge is off
// the grid and up to 7 pixels short of its right edge. Map pixels are 100..199 (the panel pictures are 41 / 42).
class ColumnPainter final : public app::MapPainter {
public:
    void draw(render::Framebuffer8& fb, const world::MapData& /*map*/, const render::MapViewport& view) override {
        const render::Rect r = view.redraw;
        std::int32_t x0 = r.x;
        std::int32_t x1 = r.x + r.w;
        if (!view.pixel_clip && view.scroll.x == 0) {
            x0 = r.x & ~7;
            x1 = (r.x + r.w) & ~7;
        } else {
            ++pixel_draws;
        }
        if (view.scroll.x != 0) {
            ++scrolled_draws;
        }
        for (std::int32_t y = std::max(r.y, 0); y < std::min(r.y + r.h, fb.height()); ++y) {
            for (std::int32_t x = std::max(x0, 0); x < std::min(x1, fb.width()); ++x) {
                fb.put({x, y}, static_cast<std::uint8_t>(100 + (x + 3 * y) % 100));
            }
        }
    }
    static bool is_map(std::uint8_t v) { return v >= 100 && v < 200; }
    int pixel_draws = 0;
    int scrolled_draws = 0;
};

// Drags window 1's panel column by `dx` pixels from an empty part of it (#127), clamped by the layout.
void drag_column(app::GameApp& a, std::int32_t dx) {
    const render::Rect col = a.dual_column();
    const render::Point grip{col.x + col.w / 2, ui::kLowerPanelY + ui::kPanelHeight - 6};
    a.input().mouse_move(grip);
    a.input().mouse_button(ui::Button::left, true);
    a.frame(0);
    a.input().mouse_move({std::max(grip.x + dx, 0), grip.y});
    a.frame(0);
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
}

// Whether canvas pixel (x, y) of the bottom row lies under the bottom bar (picture, left gap or mirrored frame).
bool under_bar(const ui::MapScreenLayout& l, render::Point p) {
    const auto in = [p](const render::Rect& r) { return r.contains(p); };
    const render::Rect bar{l.bottom_bar.at.x, l.bottom_bar.at.y, ui::kBottomBarWidth + l.bottom_bar.extra.w,
                           ui::kBottomBarHeight};
    return in(bar) || in(l.bottom_left_gap) || in(l.bottom_left_frame);
}

}  // namespace

TEST_CASE("dual view (#185): window 1's panel column reaches the canvas bottom, under the bottom bar",
          "[app][dual][layout]") {
    constexpr std::array<render::Size, 6> kSizes{
        {{640, 480}, {1000, 1400}, {1080, 1920}, {1350, 1080}, {1920, 1080}, {3840, 1080}}};
    for (const render::Size size : kSizes) {
        Fixture fx;
        add_panel_pictures(fx);
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        start_wide(a, size);
        a.press(app::panel::dual_on);
        a.frame(0);
        REQUIRE(a.dual_view());
        const ui::MapScreenLayout l = ui::compute_map_screen_layout(size, a.map_window(0).stage);
        // Several divider positions: centred, 32-pixel steps to the left, at last far left (beside the bar on wide
        // canvases). Dragged: on wide canvases the split button opens a third view instead (#187).
        for (int step = 0; step < 6; ++step) {
            if (step == 5) {
                drag_column(a, -4000);
            }
            INFO(size.w << "x" << size.h << ", step " << step << ", split " << a.dual_split());
            const render::Rect col = a.dual_column();
            REQUIRE(col.w == ui::satellite_panel_width(a.map_window(1).stage));
            CHECK(col.y + col.h == size.h);
            int wrong = 0;
            for (std::int32_t y = ui::kLowerPanelY + ui::kPanelHeight; y < size.h; ++y) {
                for (std::int32_t x = col.x; x < col.x + col.w; ++x) {
                    const std::uint8_t want = l.bottom_row.contains({x, y}) && under_bar(l, {x, y}) ? 30 : 42;
                    wrong += a.framebuffer().at({x, y}) != want ? 1 : 0;
                }
            }
            CHECK(wrong == 0);
            if (step == 5 && size.w >= 1920) {
                CHECK_FALSE(under_bar(l, {col.x, size.h - 1}));  // the column runs down beside the bar
            }
            drag_column(a, -app::kSplitStep);
        }
    }
}

TEST_CASE("dual view (#185): scrolling in small steps never draws map pixels into the panel columns",
          "[app][dual][redraw]") {
    for (const bool smooth : {true, false}) {
        for (const render::Size size : {render::Size{1350, 1080}, render::Size{1001, 1400}}) {
            INFO(size.w << "x" << size.h << ", smooth " << smooth);
            Fixture fx;
            add_panel_pictures(fx);
            ColumnPainter painter;
            app::AppResources res = fx.resources();
            res.painter = &painter;
            app::Settings settings;
            settings.extras.smooth_scrolling = smooth;
            settings.extras.drag_scrolling = true;
            app::GameApp a(std::move(res), fx.config(), settings);
            start_wide(a, size);
            a.press(app::panel::dual_on);
            a.frame(0);
            REQUIRE(a.dual_view());
            const ui::MapScreenLayout l = ui::compute_map_screen_layout(size, a.map_window(0).stage);
            const render::Rect col = a.dual_column();
            const render::Rect right{l.satellite_x, ui::kTopBarHeight, size.w - l.satellite_x, size.h};
            const auto check = [&](int move) {
                INFO("move " << move);
                const render::Rect button = a.overlay_button_rect();
                int in_panels = 0;
                for (std::int32_t y = ui::kTopBarHeight; y < size.h; ++y) {
                    for (const render::Rect& r : {col, right}) {
                        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                            if (button.contains({x, y}) || (y >= 332 && y <= 340)) {
                                continue;  // the overlay button (#261) and the BMP label (#364) use the UI's own
                                           // indices, which look like map pixels here
                            }
                            in_panels += ColumnPainter::is_map(a.framebuffer().at({x, y})) ? 1 : 0;
                        }
                    }
                }
                CHECK(in_panels == 0);
                // Each view is filled up to its edges: no black strip left of a panel column.
                for (const auto& [x0, x1] : {std::pair{32, col.x}, std::pair{col.x + col.w, l.satellite_x}}) {
                    CHECK(ColumnPainter::is_map(a.framebuffer().at({x0, 56})));
                    CHECK(ColumnPainter::is_map(a.framebuffer().at({x1 - 1, 56})));
                }
            };
            check(0);
            // Drag the map (middle button) over window 0 in 3-pixel steps right, then back.
            render::Point p{a.dual_split() + 100, 300};
            a.drag_begin(p);
            for (int move = 1; move <= 40; ++move) {
                p.x += move <= 20 ? 3 : -3;
                p.y += move % 3 == 0 ? 1 : 0;
                a.drag_move(p);
                a.frame(0);
                check(move);
            }
            a.drag_end();
            if (smooth) {
                CHECK(painter.scrolled_draws > 0);  // the pixel scroll was exercised
            }
            CHECK(painter.pixel_draws > 0);  // Modern asks for the per-pixel clip
        }
    }
}

namespace {

// Opens the dual view and presses window 1's split button (a third view where three fit, #187).
void open_three(app::GameApp& a) {
    a.press(app::panel::dual_on);
    a.frame(0);
    a.press(app::panel::split_left);
    a.frame(0);
}

// The pad's "right" (6) of map window w.
std::uint16_t pad_right(int w) {
    return static_cast<std::uint16_t>(w == 0 ? 0x36 : (w == 1 ? app::panel::pad_first_1 + 5 : 0x736));
}

}  // namespace

TEST_CASE("three views (#187): equally wide views and panel columns where three fit, else the split button steps",
          "[app][dual][triple][layout]") {
    constexpr std::array<render::Size, 8> kSizes{
        {{640, 480}, {960, 540}, {1280, 720}, {1350, 1080}, {1720, 720}, {1920, 1080}, {2560, 720}, {3840, 1080}}};
    for (const render::Size size : kSizes) {
        INFO(size.w << "x" << size.h);
        Fixture fx;
        add_panel_pictures(fx);
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        start_wide(a, size);
        a.press(app::panel::dual_on);
        a.frame(0);
        const std::int32_t split = a.dual_split();
        const ui::MapScreenLayout l = ui::compute_map_screen_layout(size, a.map_window(0).stage);
        const std::optional<app::TripleSplit> t =
            app::triple_split(32, l.satellite_x, ui::satellite_panel_width(a.map_window(1).stage),
                              ui::satellite_panel_width(a.map_window(2).stage));
        a.press(app::panel::split_left);
        a.frame(0);
        if (!t) {
            // Below the minimum width: two views, the divider one step left (or at its limit).
            CHECK(a.map_views() == 2);
            CHECK(a.dual_split() <= split);
            continue;
        }
        REQUIRE(a.map_views() == 3);
        const render::Rect r2 = a.map_window_rect(2);
        const render::Rect r1 = a.map_window_rect(1);
        const render::Rect r0 = a.map_window_rect(0);
        CHECK(r2.x == 32);
        CHECK(r2.x + r2.w == t->panel2);
        CHECK(r1.x == t->split2);
        CHECK(r1.x + r1.w == t->panel1);
        CHECK(r0.x == t->split1);
        CHECK(a.dual_split() == t->split1);
        CHECK(r0.x + r0.w == l.satellite_x);
        for (const render::Rect& r : {r2, r1, r0}) {
            CHECK(r.w >= app::kTripleMinView);
        }
        CHECK(r2.w == r1.w);
        CHECK(r0.w - r1.w <= 2);
        // Both split panel columns are drawn with their full height, down to the canvas bottom.
        for (const int w : {1, 2}) {
            const render::Rect col = a.split_column(w);
            REQUIRE(col.w == ui::satellite_panel_width(a.map_window(w).stage));
            CHECK(col.y + col.h == size.h);
            CHECK(a.framebuffer().at({col.x + 1, 20}) == 41);
            CHECK(a.framebuffer().at({col.x + 1, ui::kLowerPanelY + ui::kPanelHeight - 1}) == 42);
        }
    }
}

TEST_CASE("three views (#187): the split buttons do nothing at three, [] closes its own view or the leftmost",
          "[app][dual][triple]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    open_three(a);
    REQUIRE(a.map_views() == 3);
    // Every view has its own position: each pad moves only its own view.
    for (int i = 0; i < 3; ++i) {
        a.press(pad_right(2));
    }
    a.press(pad_right(1));
    a.frame(0);
    const render::Camera cam0 = a.camera();
    const render::Camera cam1 = a.map_window(1).camera;
    const render::Camera cam2 = a.map_window(2).camera;
    CHECK(cam2.cell_x == cam1.cell_x + 2);
    // #321: TEILEN in a split panel removes the third view again (window 1's and window 2's alike); the square
    // buttons only open the overlay menu.
    const std::int32_t split = a.dual_split();
    const render::Rect r2 = a.map_window_rect(2);
    for (const std::uint16_t code : {app::panel::split_right, app::panel::split_right_2}) {
        a.press(code);
        a.frame(0);
        CHECK(a.window_name() == "overlay_menu");
        a.input().key({.key = ui::Key::escape});
        a.frame(0);
        CHECK(a.map_views() == 3);
        CHECK(a.dual_split() == split);
        CHECK(a.map_window_rect(2) == r2);
    }
    CHECK(a.camera() == cam0);
    CHECK(a.map_window(1).camera == cam1);
    CHECK(a.map_window(2).camera == cam2);
    a.press(app::panel::split_left);  // TEILEN in window 1: the third view goes, window 1 keeps its picture
    a.frame(0);
    CHECK(a.map_views() == 2);
    CHECK(a.map_window(1).camera == cam1);
    CHECK(a.camera() == cam0);
    a.press(app::panel::split_left);  // and again: a new third view starting with window 1's camera
    a.frame(0);
    REQUIRE(a.map_views() == 3);
    CHECK(a.map_window(2).camera == a.map_window(1).camera);
    a.press(app::panel::split_left_2);  // TEILEN in the third view's panel removes it as well
    a.frame(0);
    CHECK(a.map_views() == 2);
    // The main view's TEILEN removes every other view at once and forgets how many there were.
    a.press(app::panel::split_left);
    REQUIRE(a.map_views() == 3);
    a.press(app::panel::dual_on);
    a.frame(0);
    CHECK(a.map_views() == 1);
    CHECK(a.camera() == cam0);
    // Window 2's codes do nothing without the third view.
    a.press(app::panel::dual_on);
    a.frame(0);
    const render::Camera before = a.map_window(2).camera;
    a.press(pad_right(2));
    CHECK(a.map_window(2).camera == before);
    CHECK(a.map_views() == 2);
}

TEST_CASE("three views (#187): Classic keeps the original's two windows", "[app][dual][triple][classic]") {
    Fixture fx;
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp a(fx.resources(), fx.config(), classic);
    start_wide(a, {640, 480});
    open_three(a);
    CHECK(a.map_views() == 2);
    CHECK(a.dual_split() == 320);  // the split button stepped the divider (DS:0x0EA6 - 32)
    a.press(app::panel::split_left_2);
    CHECK(a.map_views() == 2);
    CHECK(a.dual_split() == 320);
}

TEST_CASE("three views (#187): each view clamps its own camera at the map edge", "[app][dual][triple][camera]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    open_three(a);
    REQUIRE(a.map_views() == 3);
    for (int i = 0; i < 160; ++i) {
        a.press(pad_right(1));
        a.press(pad_right(2));
    }
    a.frame(0);
    // Window 1 draws from x 32 and shows from its left edge (like window 0 in the dual view): its right edge stops at
    // the map's last column, as the original's limits put it (x max = 125 - visible columns).
    const render::Rect r1 = a.map_window_rect(1);
    CHECK(a.map_window(1).camera.cell_x + (r1.x - 32) / 32 + r1.w / 32 == 125);
    const render::Rect r2 = a.map_window_rect(2);
    CHECK(a.map_window(2).camera.cell_x + r2.w / 32 == 125);
}

TEST_CASE("three views (#187): a resize below the minimum keeps the two leftmost views, a wider canvas the three",
          "[app][dual][triple][resize]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    open_three(a);
    REQUIRE(a.map_views() == 3);
    a.press(pad_right(2));
    a.press(pad_right(2));
    a.press(pad_right(1));  // all three cameras differ
    a.frame(0);
    REQUIRE(a.map_window(1).camera != a.camera());
    const render::Camera cam1 = a.map_window(1).camera;
    const render::Camera cam2 = a.map_window(2).camera;
    // Wider: still three, laid out anew (equally wide).
    a.set_canvas({2560, 1080});
    a.frame(0);
    REQUIRE(a.map_views() == 3);
    CHECK(a.map_window_rect(1).w == a.map_window_rect(2).w);
    CHECK(a.map_window_rect(0).x + a.map_window_rect(0).w ==
          ui::compute_map_screen_layout({2560, 1080}, a.map_window(0).stage).satellite_x);
    CHECK(a.map_window(2).camera == cam2);
    // Narrower than three views need: the rightmost closes, window 1 moves into window 0, window 2 into window 1.
    a.set_canvas({1024, 768});
    a.frame(0);
    CHECK(a.map_views() == 2);
    CHECK(a.camera() == cam1);
    CHECK(a.map_window(1).camera == cam2);
    CHECK_FALSE(a.split_column(2).w > 0);
    // Back to a wide canvas: the views stay two until the split button opens the third again.
    a.set_canvas({1920, 1080});
    a.frame(0);
    CHECK(a.map_views() == 2);
}

TEST_CASE("three views (#187): scrolling in small steps never draws map pixels into the panel columns",
          "[app][dual][triple][redraw]") {
    for (const bool smooth : {true, false}) {
        for (const render::Size size : {render::Size{1720, 720}, render::Size{2560, 1080}}) {
            INFO(size.w << "x" << size.h << ", smooth " << smooth);
            Fixture fx;
            add_panel_pictures(fx);
            ColumnPainter painter;
            app::AppResources res = fx.resources();
            res.painter = &painter;
            app::Settings settings;
            settings.extras.smooth_scrolling = smooth;
            settings.extras.drag_scrolling = true;
            app::GameApp a(std::move(res), fx.config(), settings);
            start_wide(a, size);
            open_three(a);
            REQUIRE(a.map_views() == 3);
            const ui::MapScreenLayout l = ui::compute_map_screen_layout(size, a.map_window(0).stage);
            const render::Rect col1 = a.split_column(1);
            const render::Rect col2 = a.split_column(2);
            const render::Rect right{l.satellite_x, ui::kTopBarHeight, size.w - l.satellite_x, size.h};
            const auto check = [&](int move) {
                INFO("move " << move);
                const render::Rect button = a.overlay_button_rect();
                int in_panels = 0;
                for (std::int32_t y = ui::kTopBarHeight; y < size.h; ++y) {
                    for (const render::Rect& r : {col1, col2, right}) {
                        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                            if (button.contains({x, y}) || (y >= 332 && y <= 340)) {
                                continue;  // the overlay button (#261) and the BMP label (#364) use the UI's own
                                           // indices, which look like map pixels here
                            }
                            in_panels += ColumnPainter::is_map(a.framebuffer().at({x, y})) ? 1 : 0;
                        }
                    }
                }
                CHECK(in_panels == 0);
                // Each view is filled up to its edges: no black strip beside a panel column.
                for (const auto& [x0, x1] : {std::pair{32, col2.x}, std::pair{col2.x + col2.w, col1.x},
                                             std::pair{col1.x + col1.w, l.satellite_x}}) {
                    CHECK(ColumnPainter::is_map(a.framebuffer().at({x0, 56})));
                    CHECK(ColumnPainter::is_map(a.framebuffer().at({x1 - 1, 56})));
                }
            };
            check(0);
            // Drag the map (middle button) over window 0 in 3-pixel steps, then scroll windows 1 and 2 with their pads.
            render::Point p{a.dual_split() + 100, 300};
            a.drag_begin(p);
            for (int move = 1; move <= 30; ++move) {
                p.x += move <= 15 ? 3 : -3;
                p.y += move % 3 == 0 ? 1 : 0;
                a.drag_move(p);
                a.frame(0);
                check(move);
            }
            a.drag_end();
            for (int move = 31; move <= 36; ++move) {
                a.press(pad_right(move % 2 == 0 ? 1 : 2));
                a.frame(0);
                check(move);
            }
            CHECK(painter.pixel_draws > 0);
        }
    }
}

namespace {

// The canvas point the track tools pick map cell `cell` at (the plane at level 3 on the flat test map; the tool's
// screen cell is then (x, y - 6)) in map window w's view.
render::Point tool_point(const app::GameApp& a, int w, render::Point cell) {
    static const std::vector<std::uint8_t> mh(world::kMapCells, 0);
    const render::Diamond d = render::cell_diamond(a.map_window_viewport(w), mh, {cell.x, cell.y}, 3);
    return {d.corner[0].x, (d.corner[0].y + d.corner[3].y) / 2};
}

// The last track_drag of the game's journal.
std::optional<sim::cmd::TrackDrag> last_track_drag(app::GameApp& a) {
    std::optional<sim::cmd::TrackDrag> out;
    for (const sim::cmd::Issued& i : a.session()->simulation().journal()) {
        if (const auto* d = std::get_if<sim::cmd::TrackDrag>(&i.command)) {
            out = *d;
        }
    }
    return out;
}

// Three views on a 1920 x 1080 canvas with three different cameras (window 2 and window 1 scrolled apart).
void three_apart(app::GameApp& a) {
    start_wide(a, {1920, 1080});
    open_three(a);
    REQUIRE(a.map_views() == 3);
    for (int i = 0; i < 4; ++i) {
        a.press(pad_right(2));
    }
    a.press(pad_right(1));
    a.frame(0);
    REQUIRE(a.map_window(2).camera != a.map_window(1).camera);
    REQUIRE(a.map_window(1).camera != a.camera());
}

}  // namespace

TEST_CASE("three views (#187): the rail tool builds in the view under the mouse, window 2 included",
          "[app][dual][triple][tools]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    three_apart(a);
    a.press(app::code::tool_first);  // the rail tool (tool 0)
    a.frame(0);
    REQUIRE_FALSE(a.game_windows().empty());
    REQUIRE(a.game_windows().back() == "tool_rail");
    for (const int w : {2, 1, 0}) {
        INFO("window " << w);
        const render::Camera cam = w == 0 ? a.camera() : a.map_window(w).camera;
        const render::Rect r = a.map_window_rect(w);
        // Every view draws from x 32: its first visible column is (left - 32) / 32 columns right of its camera.
        const render::Point start{cam.cell_x + (r.x - 32) / 32 + 6, cam.cell_y + 30};
        const render::Point end{start.x + 3, start.y};
        const render::Point p = tool_point(a, w, start);
        const render::Point q = tool_point(a, w, end);
        REQUIRE(r.contains(p));
        REQUIRE(r.contains(q));
        REQUIRE(p.x >= 128);  // right of the tool window
        a.input().mouse_move(p);
        a.frame(0);
        CHECK(a.picked_view() == w);
        a.input().mouse_button(ui::Button::left, true);
        a.frame(0);
        a.input().mouse_move(q);
        a.frame(0);
        a.input().mouse_button(ui::Button::left, false);
        a.frame(0);
        const std::optional<sim::cmd::TrackDrag> drag = last_track_drag(a);
        REQUIRE(drag);
        CHECK(drag->x == start.x);
        CHECK(drag->ys == start.y - 6);
        CHECK(drag->steps > 0);
        while (a.message_open()) {  // a refusal of the bare test map
            click(a, {r.x + 300, 300});
        }
    }
}

TEST_CASE("three views (#187): a drag that starts in one view stays in it across the border",
          "[app][dual][triple][tools]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::Settings settings;
    settings.extras.drag_scrolling = true;
    app::GameApp a(fx.resources(), fx.config(), settings);
    three_apart(a);
    // The rail tool: pressed in window 2 near its right edge, dragged over window 2's panel into window 1.
    a.press(app::code::tool_first);
    a.frame(0);
    const render::Rect r2 = a.map_window_rect(2);
    const render::Camera cam2 = a.map_window(2).camera;
    const render::Point start{cam2.cell_x + 14, cam2.cell_y + 30};
    const render::Point p = tool_point(a, 2, start);
    REQUIRE(r2.contains(p));
    a.input().mouse_move(p);
    a.frame(0);
    a.input().mouse_button(ui::Button::left, true);
    a.frame(0);
    const render::Rect r1 = a.map_window_rect(1);
    a.input().mouse_move({r1.x + 100, p.y});
    a.frame(0);
    CHECK(a.picked_view() == 2);  // the drag keeps its view
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
    const std::optional<sim::cmd::TrackDrag> drag = last_track_drag(a);
    REQUIRE(drag);
    CHECK(drag->x == start.x);  // the start cell is window 2's, not the cell under the same pixel in another view
    CHECK(drag->ys == start.y - 6);
    while (a.message_open()) {
        click(a, {r1.x + 300, 300});
    }
    a.frame(0);
    CHECK(a.picked_view() == 1);              // released: the view under the mouse picks again
    click(a, {500, 300}, ui::Button::right);  // the tool ends
    a.frame(0);
    REQUIRE_FALSE(a.modal_open());

    // The middle-button map drag scrolls the view it starts in, also when the mouse crosses into the next one.
    const render::Camera cam0 = a.camera();
    const render::Camera cam1 = a.map_window(1).camera;
    const render::Camera before2 = a.map_window(2).camera;
    render::Point m{r1.x + r1.w - 40, 300};
    a.drag_begin(m);
    for (int i = 0; i < 10; ++i) {
        m.x += 20;  // over window 1's panel column into window 0
        a.drag_move(m);
        a.frame(0);
    }
    a.drag_end();
    CHECK(a.map_window(1).camera != cam1);
    CHECK(a.camera() == cam0);
    CHECK(a.map_window(2).camera == before2);
}

TEST_CASE("three views (#187): the wheel zooms or scrolls the view under the mouse, not over the panels",
          "[app][dual][triple][wheel]") {
    for (const app::WheelMode mode : {app::WheelMode::zoom, app::WheelMode::scroll}) {
        INFO("mode " << static_cast<int>(mode));
        Fixture fx;
        add_panel_pictures(fx);
        app::Settings settings;
        settings.extras.wheel = mode;
        app::GameApp a(fx.resources(), fx.config(), settings);
        three_apart(a);
        const render::Camera cam0 = a.camera();
        const render::Camera cam1 = a.map_window(1).camera;
        const render::Camera cam2 = a.map_window(2).camera;
        const render::Rect r2 = a.map_window_rect(2);
        // Over window 1's panel column and over the bottom bar: nothing.
        const render::Rect col = a.split_column(1);
        a.wheel(0, -1, false, {col.x + col.w / 2, 300});
        a.wheel(0, -1, false, {a.map_window_rect(1).x + 300, a.framebuffer().height() - 10});
        a.frame(0);
        CHECK(a.map_window(1).camera == cam1);
        CHECK(a.map_window(1).zoom == 1);
        // Over window 2 (Shift: the scroll mode moves the view sideways, rows stay even).
        a.wheel(0, -1, true, {r2.x + r2.w / 2, 300});
        a.frame(0);
        if (mode == app::WheelMode::zoom) {
            CHECK(a.map_window(2).zoom == 2);  // half size, the split views have no magnifier
            a.wheel(0, 1, false, {r2.x + r2.w / 2, 300});
            a.frame(0);
            CHECK(a.map_window(2).zoom == 1);
        } else {
            CHECK(a.map_window(2).camera != cam2);
            CHECK(a.map_window(2).zoom == 1);
        }
        CHECK(a.camera() == cam0);
        CHECK(a.map_window(1).camera == cam1);
        CHECK(a.map_window(0).zoom == 1);
        CHECK(a.map_window(1).zoom == 1);
        CHECK(a.map_magnify() == 1);
    }
}

TEST_CASE("three views (#187): Classic picks in window 1 wherever the mouse is", "[app][dual][classic]") {
    Fixture fx;
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp a(fx.resources(), fx.config(), classic);
    start_wide(a, {640, 480});
    a.press(app::panel::dual_on);
    a.frame(0);
    a.input().mouse_move({a.dual_split() + 50, 200});  // over window 0
    a.frame(0);
    CHECK(a.picked_view() == 1);
}

TEST_CASE("BMP button (#124): window 29 left of the panel column, the whole screen as A4.BMP; the window stays",
          "[app][bmp]") {
    for (const bool wide : {false, true}) {
        INFO("wide " << wide);
        Fixture fx;
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        const render::Size size = wide ? render::Size{960, 540} : render::Size{640, 480};
        start_wide(a, size);
        const std::uint8_t corner = a.framebuffer().at({0, 0});
        a.press(app::panel::bmp);
        a.frame(0);
        const auto export_open = [&a] {
            const std::vector<std::string_view> names = a.game_windows();
            return std::ranges::find(names, std::string_view{"bmp_export"}) != names.end();
        };
        REQUIRE(export_open());
        // 1177:0004: window 29 at (440, 232), i.e. 152 left of the panel's right column (592 at 640 wide).
        const std::int32_t x = (wide ? 960 - 48 : 592) - 152;
        click(a, {x + 8 + 3, 232 + 34 + 3});  // BESTAETIGEN
        const fs::path file = fx.root / "user" / "export" / "A4.BMP";
        REQUIRE(fs::exists(file));
        CHECK(fs::file_size(file) == 0x436 + static_cast<std::uintmax_t>(size.w) * static_cast<std::uintmax_t>(size.h));
        std::ifstream in(file, std::ios::binary);
        const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        // The last file row is the screen's top row: its first pixel is the screen's (0, 0).
        CHECK(static_cast<std::uint8_t>(
                  raw.at(0x436 + static_cast<std::size_t>(size.h - 1) * static_cast<std::size_t>(size.w))) == corner);
        CHECK(export_open());
        click(a, {x + 75 + 3, 232 + 34 + 3});  // ABBRECHEN
        CHECK_FALSE(export_open());
    }
}

TEST_CASE("BMP button (#125): the chosen picture format is written; Classic keeps the original's BMP", "[app][bmp]") {
    for (const bool classic : {false, true}) {
        for (const content::ImageFormat format : {content::ImageFormat::png, content::ImageFormat::jpg}) {
            INFO("classic " << classic << " format " << content::format_label(format));
            Fixture fx;
            app::Settings settings;
            settings.extras.picture_format = format;
            settings.extras.better_pictures = true;  // no renderer kit in the fixture; Classic ignores it anyway
            settings.extras.classic_canvas = classic;
            app::GameApp a(fx.resources(), fx.config(), settings);
            start_wide(a, {640, 480});
            a.press(app::panel::bmp);
            a.frame(0);
            const std::vector<std::string_view> names = a.game_windows();
            const bool export_open = std::ranges::find(names, std::string_view{"bmp_export"}) != names.end();
            const fs::path dir = fx.root / "user" / "export";
            if (!classic && settings.extras.better_pictures) {
                // BESSERE BILDER without a renderer: nothing is written, no name window.
                CHECK_FALSE(export_open);
                CHECK_FALSE(fs::exists(dir / "A4.PNG"));
                CHECK_FALSE(fs::exists(dir / "A4.JPG"));
                continue;
            }
            REQUIRE(export_open);
            click(a, {592 - 152 + 8 + 3, 232 + 34 + 3});  // BESTAETIGEN
            CHECK(fs::exists(dir / "A4.BMP") == classic);
            if (classic) {
                CHECK(fs::file_size(dir / "A4.BMP") == 0x436 + 640U * 480U);
            }
        }
    }
}

// The "c" pixels need the real ASC08L font; they are checked in the headless screenshots (local/tmp/i364b).
TEST_CASE("BMP button (#364): a right click steps the picture mode; Classic unchanged", "[app][bmp]") {
    for (const bool classic : {false, true}) {
        INFO("classic " << classic);
        Fixture fx;
        app::Settings settings;
        settings.extras.classic_canvas = classic;
        app::GameApp a(fx.resources(), fx.config(), settings);
        start_wide(a, {640, 480});
        a.frame(0);
        const std::int32_t x0 = 592 + 6;  // the BMP box of the right panel
        CHECK(app::picture_mode(a.settings().extras) == app::PictureMode::classic_bmp);
        const std::array<app::PictureMode, 4> order{app::PictureMode::bmp, app::PictureMode::png, app::PictureMode::jpg,
                                                    app::PictureMode::classic_bmp};
        for (const app::PictureMode next : order) {
            click(a, {x0 + 10, 336}, ui::Button::right);
            a.frame(0);
            CHECK(app::picture_mode(a.settings().extras) == (classic ? app::PictureMode::classic_bmp : next));
        }
        click(a, {x0 + 10, 300}, ui::Button::right);  // off the button: no step
        CHECK(app::picture_mode(a.settings().extras) == app::PictureMode::classic_bmp);
    }
}

TEST_CASE("BMP button (#125): the screen is written as PNG or JPG when BILDFORMAT says so", "[app][bmp]") {
    for (const content::ImageFormat format : {content::ImageFormat::png, content::ImageFormat::jpg}) {
        INFO("format " << content::format_label(format));
        Fixture fx;
        app::Settings settings;
        settings.extras.picture_format = format;
        app::GameApp a(fx.resources(), fx.config(), settings);
        start_wide(a, {640, 480});
        a.press(app::panel::bmp);
        a.frame(0);
        click(a, {592 - 152 + 8 + 3, 232 + 34 + 3});  // BESTAETIGEN
        const fs::path dir = fx.root / "user" / "export";
        const fs::path file = dir / (std::string("A4.") + std::string(content::format_label(format)));
        REQUIRE(fs::exists(file));
        CHECK_FALSE(fs::exists(dir / "A4.BMP"));
        std::ifstream in(file, std::ios::binary);
        const std::vector<std::uint8_t> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        REQUIRE(raw.size() > 24);
        if (format == content::ImageFormat::png) {
            const content::DecodedPng png = content::decode_png(raw, "A4.PNG", {.width = 640, .height = 480});
            CHECK(png.true_colour());
        } else {
            CHECK(raw[0] == 0xFF);
            CHECK(raw[1] == 0xD8);
        }
    }
}

namespace {

constexpr render::Point kHourglass640{625, 411};  // window 0's 0x9C box at column 592 (map_panel.cpp)

void start_turbo_game(app::GameApp& a) {
    start_wide(a, {640, 480});
    a.set_tick_time_budget(std::chrono::seconds(60));  // tests count ticks: nothing may be dropped
}

// Runs the session to exactly `n` ticks in frames that make at most 100 ticks due at `tenths`.
void run_to_ticks(app::GameApp& a, std::uint64_t n, int tenths) {
    for (int guard = 0; guard < 10'000 && a.session()->ticks() < n; ++guard) {
        const std::uint64_t left = std::min<std::uint64_t>(100, n - a.session()->ticks());
        a.frame(static_cast<std::int64_t>(left) * 2200 / tenths);
    }
    REQUIRE(a.session()->ticks() == n);
}

std::vector<std::pair<std::string, std::vector<std::uint8_t>>> saved_files(app::GameApp& a, const fs::path& dir) {
    REQUIRE(a.session()->save(dir).ok());
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> files;
    for (const fs::directory_entry& e : fs::directory_iterator(dir)) {
        if (e.path().extension() == ".DAT") {
            files.emplace_back(e.path().filename().string(), read_bytes(e.path()));
        }
    }
    std::ranges::sort(files);
    return files;
}

// Byte `value` at DGROUP offset `ds` of the transport tables' windows.
void set_transport_byte(world::GameTables& t, std::uint32_t ds, std::uint8_t value) {
    for (world::DgroupWindow& w : t.transport.windows) {
        if (w.ds <= ds && ds < w.ds + w.bytes.size()) {
            w.bytes[ds - w.ds] = value;
            return;
        }
    }
    FAIL("no transport window holds DS:" << ds);
}

// MAP01 of `folder` again, now on the construction tests' flat ground (open land, sprite 0, at level 3), and their land
// classes in the transport tables, so the land tool's ground pick and purchase work.
void flat_ground(const fs::path& folder, world::GameTables& t) {
    const sim::test::BuildWorld w;
    save::IoReport report;
    save::SaveSet set = save::SaveSet::read(folder, save::SetKind::map, report);
    REQUIRE_FALSE(save::store_map_layers(w.net.map, set));  // false: plain original files, no extension
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    for (std::uint32_t s = 0; s < 256; ++s) {
        set_transport_byte(t, 0x1C32 + s, w.net.tables.u8(0x1C32 + s));
    }
}

// A left click as the map tools need it: the button is down for one frame (they act while it is held, ui.md 16.1).
void held_click(app::GameApp& a, render::Point p) {
    a.input().mouse_move(p);
    a.frame(0);
    a.input().mouse_button(ui::Button::left, true);
    a.frame(0);
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
}

// The bottom rows of the canvas: the Umsatz bar (stage 1, 32 rows) over the bottom bar (32 rows).
std::vector<std::uint8_t> bottom_rows(app::GameApp& a) {
    const render::Framebuffer8& fb = a.framebuffer();
    const render::Size s = fb.size();
    std::vector<std::uint8_t> out;
    for (std::int32_t y = s.h - 64; y < s.h; ++y) {
        for (std::int32_t x = 0; x < s.w; ++x) {
            out.push_back(fb.at({x, y}));
        }
    }
    return out;
}

// A new game on the 800 x 600 map screen with the pointer hidden (pixel comparisons).
void start_map(app::GameApp& a) {
    a.set_canvas({640, 480});
    click(a, menu_item(0));
    REQUIRE(a.list_open());
    click(a, {240 + 70, 32 + 30});
    REQUIRE(a.screen() == app::Screen::map);
    a.set_canvas({800, 600});
    a.frame(0);
    REQUIRE_FALSE(a.modal_open());
    a.desktop()->hide_cursor();
}

std::vector<std::uint8_t> canvas_pixels(app::GameApp& a) {
    return {a.framebuffer().pixels().begin(), a.framebuffer().pixels().end()};
}

void press_key(app::GameApp& a, const ui::KeyInput& k) {
    a.key(k);
    a.frame(0);
}

}  // namespace

TEST_CASE("turbo (#204): each click on the running hourglass raises the multiplier up to x5", "[app][turbo]") {
    Fixture fx("turbo-steps");
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_turbo_game(a);
    const int speed = a.settings().speed;
    click(a, kHourglass640);
    REQUIRE(a.fast_forward());
    CHECK(a.turbo_step() == 0);
    CHECK(a.settings().speed == 80);
    for (int step = 1; step <= app::kTurboMaxStep + 2; ++step) {
        click(a, kHourglass640);
        CHECK(a.fast_forward());
        CHECK(a.turbo_step() == std::min(step, app::kTurboMaxStep));
    }
    click(a, {300, 200});  // a click elsewhere steps too (#337), but the cap holds
    CHECK(a.turbo_step() == app::kTurboMaxStep);
    CHECK(a.fast_forward());
    // x5 at speed 80: 44 us per tick.
    const std::uint64_t before = a.session()->ticks();
    a.frame(44 * 100);
    CHECK(a.session()->ticks() - before == 100);
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
    CHECK_FALSE(a.fast_forward());
    CHECK(a.turbo_step() == 0);
    CHECK(a.settings().speed == speed);
}

TEST_CASE("turbo (#337): a left click anywhere steps the multiplier and acts on nothing underneath", "[app][turbo]") {
    Fixture fx("turbo-anywhere");
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_turbo_game(a);
    click(a, kHourglass640);
    REQUIRE(a.fast_forward());
    const render::Point cam = a.camera().pixel();
    int step = 0;
    for (const render::Point p : {render::Point{300, 200}, {5, 5}, {620, 300}, {100, 440}, {320, 120}}) {
        click(a, p);
        step = std::min(step + 1, app::kTurboMaxStep);
        CHECK(a.turbo_step() == step);
        CHECK(a.fast_forward());
        CHECK_FALSE(a.modal_open());
        CHECK(a.camera().pixel().x == cam.x);
        CHECK(a.camera().pixel().y == cam.y);
    }
    click(a, {300, 200}, ui::Button::right);
    CHECK_FALSE(a.fast_forward());
}

TEST_CASE("turbo (#356): the game pointer stays hidden for the whole phase and returns at the end", "[app][turbo]") {
    Fixture fx("turbo-cursor");
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_turbo_game(a);
    REQUIRE(a.desktop()->cursor().visible());
    click(a, kHourglass640);
    REQUIRE(a.fast_forward());
    CHECK_FALSE(a.desktop()->cursor().visible());
    click(a, {300, 200});  // #337: raises the multiplier, the pointer stays hidden
    CHECK(a.turbo_step() == 1);
    CHECK_FALSE(a.desktop()->cursor().visible());
    a.frame(10'000);
    CHECK_FALSE(a.desktop()->cursor().visible());
    click(a, {300, 200}, ui::Button::right);
    REQUIRE_FALSE(a.fast_forward());
    CHECK(a.desktop()->cursor().visible());
}

TEST_CASE("turbo (#204): a right click or Esc ends fast-forward at once at every step", "[app][turbo]") {
    Fixture fx("turbo-stop");
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_turbo_game(a);
    const int speed = a.settings().speed;
    for (const bool right_click : {true, false}) {
        for (int step = 0; step <= app::kTurboMaxStep; ++step) {
            INFO((right_click ? "right click" : "Esc") << " at step " << step);
            click(a, kHourglass640);
            for (int i = 0; i < step; ++i) {
                click(a, kHourglass640);
            }
            REQUIRE(a.fast_forward());
            REQUIRE(a.turbo_step() == step);
            a.frame(10'000);  // ticks run meanwhile
            if (right_click) {
                click(a, {300, 200}, ui::Button::right);
            } else {
                a.input().key({.key = ui::Key::escape});
                a.frame(0);
            }
            // Stopped within that one frame, whatever the step.
            CHECK_FALSE(a.fast_forward());
            CHECK_FALSE(a.session()->state().fast_forward);
            CHECK(a.turbo_step() == 0);
            CHECK(a.settings().speed == speed);
        }
    }
}

TEST_CASE("turbo (#204): the game after N ticks is the same at x1, x1.5 and x5", "[app][turbo][determinism]") {
    constexpr std::uint64_t kTicks = 3 * 312 + 17;  // across hours, ends mid-hour
    std::vector<std::vector<std::pair<std::string, std::vector<std::uint8_t>>>> runs;
    for (const int clicks : {0, 1, 5}) {
        INFO("extra clicks " << clicks);
        Fixture fx(clicks == 0 ? "turbo-x1" : (clicks == 1 ? "turbo-x15" : "turbo-x5"));
        add_panel_pictures(fx);
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        start_turbo_game(a);
        click(a, kHourglass640);
        for (int i = 0; i < clicks; ++i) {
            click(a, kHourglass640);
        }
        REQUIRE(a.turbo_step() == clicks);
        REQUIRE(a.session()->ticks() == 0);
        run_to_ticks(a, kTicks, app::turbo_tenths(clicks));
        runs.push_back(saved_files(a, fx.root / "out"));
    }
    REQUIRE_FALSE(runs[0].empty());
    CHECK(runs[1] == runs[0]);
    CHECK(runs[2] == runs[0]);
}

TEST_CASE("turbo (#204): Modern caps the frame's tick work in real time, Classic keeps the tick count",
          "[app][turbo][classic]") {
    for (const bool classic : {false, true}) {
        INFO("classic " << classic);
        Fixture fx(classic ? "turbo-cap-classic" : "turbo-cap-modern");
        add_panel_pictures(fx);
        app::Settings settings;
        settings.extras.classic_canvas = classic;
        app::GameApp a(fx.resources(), fx.config(), settings);
        start_wide(a, {640, 480});
        a.set_tick_time_budget(std::chrono::nanoseconds(0));  // a PC far too slow for the pace
        a.press(app::panel::fast);
        REQUIRE(a.fast_forward());
        a.frame(220 * 100);  // 100 ticks due at x1
        // Modern drops what does not fit (one tick per frame here) and polls again; Classic runs all 100.
        CHECK(a.session()->ticks() == (classic ? 100U : 1U));
        a.frame(0);
        CHECK(a.session()->ticks() == (classic ? 100U : 1U));  // the dropped ticks do not come back later
    }
}

TEST_CASE("turbo (#204): Classic keeps the original single fast-forward", "[app][turbo][classic]") {
    Fixture fx("turbo-classic");
    add_panel_pictures(fx);
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp a(fx.resources(), fx.config(), classic);
    start_turbo_game(a);
    a.press(app::panel::fast);
    REQUIRE(a.fast_forward());
    for (int i = 0; i < 3; ++i) {
        click(a, kHourglass640);  // the original polls the empty table: further clicks do nothing
        click(a, {300, 200});     // #337 is Modern only
        a.press(app::panel::fast);
    }
    CHECK(a.fast_forward());
    CHECK(a.turbo_step() == 0);
    CHECK(a.settings().speed == 80);
    const std::uint64_t before = a.session()->ticks();
    a.frame(220 * 100);
    CHECK(a.session()->ticks() - before == 100);  // speed 80 at x1
    click(a, {300, 200}, ui::Button::right);
    CHECK_FALSE(a.fast_forward());
}

// Issue #188 (owner, build 9): BAULAND, two clicks on a lot, and the Umsatz bar at the bottom was gone on a widescreen
// canvas. The purchase redraws the map part right of the tool window; there the map view runs under the bar, and only
// the bottom bar was drawn again. The original (verified headless, Berlin, 2026-12-07) keeps the bar and the bottom
// bar on both clicks, on a free lot (7,500 booked) and on an owned one (nothing booked, "-").
TEST_CASE("land tool: two clicks on a free and on an owned lot keep the Umsatz bar and the bottom bar (#188)",
          "[app][windows][sales][tools]") {
    for (const bool classic : {true, false}) {
        INFO((classic ? "Classic 640 x 480" : "Modern 960 x 540"));
        Fixture fx;
        PositionPainter painter;
        world::GameTables tables = market_tables();
        flat_ground(fx.map_folder, tables);
        formats::A4Fmt fmt = make_fmt(
            100, {win(13, 192, 64, {rec('D', {8, 9, 175, 13}, ""), rec('B', {8, 26, 175, 18}, " <OK>")}),
                  win(24, 368, 112, {rec('D', {8, 9, 256, 13}, "")}),
                  win(49, 112, 180,
                      {rec('C', {6, 126, 50, 20}, "KAUF"), rec('C', {56, 126, 50, 20}, "VERK"),
                       rec('D', {6, 147, 99, 19}, ""), rec('D', {6, 9, 99, 20}, "BAULAND")}),
                  win(70, 560, 32, {rec('B', {80, 6, 20, 20}, "")}), win(71, 560, 96, {}), win(72, 560, 144, {})});
        app::AppResources res = fx.resources();
        res.ui.fmt = &fmt;
        res.tables = &tables;
        res.painter = &painter;
        app::Settings settings;
        settings.extras.classic_canvas = classic;
        app::GameApp a(std::move(res), fx.config(), settings);
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        if (!classic) {
            a.set_canvas({960, 540});
        }
        for (int i = 0; i < 20; ++i) {  // the first game's greeting and news: a right click each
            a.frame(0);
            if (a.message_open() || a.modal_open()) {
                click(a, {300, 200}, ui::Button::right);
            }
        }
        REQUIRE_FALSE(a.modal_open());
        a.press(app::code::sales);
        a.frame(0);
        REQUIRE(a.game_windows().back() == "sales_bar");  // over the right panel's vehicle grid (G13)
        a.press(static_cast<std::uint16_t>(app::code::tool_first + 19));
        a.frame(0);
        REQUIRE(a.game_windows().back() == "tool_land");
        const std::vector<std::uint8_t> before = bottom_rows(a);
        const render::Point lot{classic ? 300 : 500, 150};
        std::vector<std::int64_t> cash{a.session()->state().cash};
        for (const char* what : {"free lot", "owned lot"}) {
            INFO(what);
            held_click(a, lot);
            held_click(a, lot);
            cash.push_back(a.session()->state().cash);
            CHECK_FALSE(a.message_open());
            const std::vector<std::uint8_t> after = bottom_rows(a);
            REQUIRE(after.size() == before.size());
            std::size_t changed = 0;
            for (std::size_t i = 0; i < after.size(); ++i) {
                changed += after[i] != before[i] ? 1U : 0U;
            }
            CHECK(changed == 0);
        }
        // The first pair bought the lot, the second found it owned and booked nothing; both issued land_buy.
        CHECK(cash[1] < cash[0]);
        CHECK(cash[2] == cash[1]);
        const auto& journal = a.session()->simulation().journal();
        CHECK(std::ranges::count_if(journal, [](const sim::cmd::Issued& i) {
                  return std::holds_alternative<sim::cmd::LandBuy>(i.command);
              }) == 2);
        click(a, lot, ui::Button::right);  // Esc ends the tool
        CHECK(a.game_windows().back() == "sales_bar");
    }
}

TEST_CASE("help (#211): F1 and H open the key help over the map screen, it scrolls and closes as it came",
          "[app][help]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map(a);
    const std::vector<std::uint8_t> before = canvas_pixels(a);
    const std::uint64_t ticks = a.session()->ticks();

    press_key(a, {.key = ui::Key::f1});
    REQUIRE(a.help().is_open());
    CHECK(a.modal_open());
    const render::Rect r = a.help().rect();
    CHECK(r.w == app::HelpWindow::kWidth);
    CHECK(r.x == (800 - r.w) / 2);
    CHECK(r.y + r.h <= 600 - 16);
    CHECK(canvas_pixels(a) != before);
    a.frame(1'000'000);  // the game stands still while the help is open
    CHECK(a.session()->ticks() == ticks);

    // More lines than fit 600 rows: wheel, arrows, Page Down, End and Home scroll by line.
    REQUIRE(a.help().scrolls());
    press_key(a, {.key = ui::Key::down});
    CHECK(a.help().top() == 1);
    a.wheel(0, -2, false, {r.x + 100, r.y + 100});
    CHECK(a.help().top() == 3);
    press_key(a, {.key = ui::Key::up});
    CHECK(a.help().top() == 2);
    press_key(a, {.key = ui::Key::page_down});
    CHECK(a.help().top() == 2 + a.help().visible() - 1);
    press_key(a, {.key = ui::Key::end});
    CHECK(a.help().top() == a.help().line_count() - a.help().visible());
    press_key(a, {.key = ui::Key::home});
    CHECK(a.help().top() == 0);
    // Other keys do nothing, also the game's own (Alt-S opens no System menu under it).
    press_key(a, {.key = ui::Key::character, .ch = 's', .alt = true});
    CHECK(a.help().is_open());
    CHECK_FALSE(a.menu_open());

    // F1 closes it; the screen is as before.
    press_key(a, {.key = ui::Key::f1});
    CHECK_FALSE(a.help().is_open());
    CHECK(canvas_pixels(a) == before);
    CHECK_FALSE(a.modal_open());

    // H opens it, H, Esc, Delete, OK and a right click close it.
    press_key(a, {.key = ui::Key::character, .ch = 'h'});
    REQUIRE(a.help().is_open());
    press_key(a, {.key = ui::Key::character, .ch = 'h'});
    CHECK_FALSE(a.help().is_open());
    CHECK(canvas_pixels(a) == before);
    for (const ui::Key k : {ui::Key::escape, ui::Key::del}) {
        press_key(a, {.key = ui::Key::character, .ch = 'h'});
        REQUIRE(a.help().is_open());
        press_key(a, {.key = k});
        CHECK_FALSE(a.help().is_open());
        CHECK(canvas_pixels(a) == before);
    }
    press_key(a, {.key = ui::Key::f1});
    REQUIRE(a.help().is_open());
    click(a, {a.help().rect().x + a.help().rect().w - 40, a.help().rect().y + a.help().rect().h - 20});  // OK
    CHECK_FALSE(a.help().is_open());
    press_key(a, {.key = ui::Key::f1});
    REQUIRE(a.help().is_open());
    click(a, {a.help().rect().x + 200, a.help().rect().y + 100}, ui::Button::right);
    CHECK_FALSE(a.help().is_open());

    // Ctrl+H and Shift+H are no help keys; the game ticks on.
    press_key(a, {.key = ui::Key::character, .ch = 'h', .ctrl = true});
    press_key(a, {.key = ui::Key::character, .ch = 'h', .shift_left = true});
    CHECK_FALSE(a.help().is_open());
    a.frame(1'000'000);
    CHECK(a.session()->ticks() > ticks);
}

TEST_CASE("help (#211): opens over the title menu and over an open window, in the menu language", "[app][help]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.menu_open());
    press_key(a, {.key = ui::Key::character, .ch = 'h'});
    REQUIRE(a.help().is_open());
    CHECK(a.help().rect().h <= 480 - 32);
    press_key(a, {.key = ui::Key::escape});
    CHECK_FALSE(a.help().is_open());
    CHECK(a.menu_open());  // Esc went to the help, not to the menu under it
    // Over a game window (the Bericht) with F1; closing the help leaves the window open.
    start_map(a);
    REQUIRE(a.open_game_window("report"));
    a.frame(0);
    press_key(a, {.key = ui::Key::f1});
    REQUIRE(a.help().is_open());
    press_key(a, {.key = ui::Key::f1});
    CHECK_FALSE(a.help().is_open());
    CHECK(a.window_name() == "report");
}

TEST_CASE("help (#211): Classic ignores F1 and H", "[app][help]") {
    Fixture fx;
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp a(fx.resources(), fx.config(), classic);
    a.set_canvas({640, 480});
    click(a, menu_item(0));
    REQUIRE(a.list_open());
    click(a, {240 + 70, 32 + 30});
    REQUIRE(a.screen() == app::Screen::map);
    a.frame(0);
    press_key(a, {.key = ui::Key::f1});
    press_key(a, {.key = ui::Key::character, .ch = 'h'});
    CHECK_FALSE(a.help().is_open());
    CHECK_FALSE(a.modal_open());
    CHECK_FALSE(a.open_help());
}
namespace {

// Optionen > TASTENBELEGUNG (#212): the id of the button (the last one of the Modern layout).
constexpr std::uint16_t kOptKeybindings = app::kOptionsKeys;

// Opens Optionen and the keybindings window from the title menu (640 x 480).
void open_keybindings_from_options(app::GameApp& a) {
    a.set_canvas({640, 480});
    click(a, menu_item(2));
    REQUIRE(a.window_name() == "options");
    const render::Point o = opt_origin({640, 480});
    a.wheel(0, -30, false, {o.x + 300, o.y + 40});  // to the end: the button is the last row
    click(a, opt_at(o, kOptKeybindings, opt_end({640, 480})));
    REQUIRE(a.keybindings().is_open());
}

// Scrolls the keybindings window until the row of `action` is in sight; its centre on the canvas.
render::Point keybind_row(app::GameApp& a, app::KeyAction action) {
    for (int i = 0; i < 60 && a.keybindings().row_box(action).w == 0; ++i) {
        press_key(a, {.key = ui::Key::page_down});
    }
    const render::Rect b = a.keybindings().row_box(action);
    REQUIRE(b.w > 0);
    return {a.keybindings().rect().x + b.x + 40, a.keybindings().rect().y + b.y + 8};
}

// The row's RESET button.
render::Point keybind_reset(app::GameApp& a, app::KeyAction action) {
    const render::Point row = keybind_row(a, action);
    return {a.keybindings().rect().x + 550, row.y};
}

}  // namespace

TEST_CASE("keybindings (#212): Optionen opens the window, a row is rebound by its next key, help follows",
          "[app][keys][keybindings][options]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    open_keybindings_from_options(a);
    CHECK(a.modal_open());
    CHECK(a.keybindings().rect().h <= 480 - 32);
    CHECK(a.keybindings().scrolls());
    CHECK(a.keybindings().status() == app::KeybindStatus::none);

    // Wheel and arrows scroll like the help.
    a.wheel(0, -1, false, {320, 240});
    CHECK(a.keybindings().top() == 1);
    press_key(a, {.key = ui::Key::end});
    CHECK(a.keybindings().top() == a.keybindings().line_count() - a.keybindings().visible());
    press_key(a, {.key = ui::Key::home});
    CHECK(a.keybindings().top() == 0);

    // A row of the help: click, the window waits, F2 is taken (the help's second key H goes with it).
    click(a, keybind_row(a, app::KeyAction::help));
    CHECK(a.keybindings().capturing());
    CHECK(a.key_capture_active());
    press_key(a, {.key = ui::Key::function, .ch = 2});
    CHECK_FALSE(a.keybindings().capturing());
    CHECK(a.keybindings().status() == app::KeybindStatus::saved);
    CHECK(a.settings().key_overrides == app::KeyOverrideMap{{"help", "f2"}});
    CHECK(a.keybindings().is_open());
    press_key(a, {.key = ui::Key::escape});  // closes the window, Optionen stays
    CHECK_FALSE(a.keybindings().is_open());
    CHECK(a.window_name() == "options");

    // The router uses it: F2 opens the help, F1 and H do not.
    press_key(a, {.key = ui::Key::f1});
    CHECK_FALSE(a.help().is_open());
    press_key(a, {.key = ui::Key::character, .ch = 'h'});
    CHECK_FALSE(a.help().is_open());
    press_key(a, {.key = ui::Key::function, .ch = 2});
    REQUIRE(a.help().is_open());
    // The help shows the current key (its list) and names it in the hint.
    const std::vector<app::HelpLine> lines = app::help_lines(a.language());
    CHECK(std::ranges::find(lines, std::string{"F2"}, &app::HelpLine::keys) != lines.end());
    press_key(a, {.key = ui::Key::function, .ch = 2});
    CHECK_FALSE(a.help().is_open());
}

TEST_CASE("keybindings (#212): a taken key is refused and named, Esc cancels, fixed rows say so",
          "[app][keys][keybindings][options]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    open_keybindings_from_options(a);
    click(a, keybind_row(a, app::KeyAction::help));
    REQUIRE(a.keybindings().capturing());
    press_key(a, {.key = ui::Key::character, .ch = 'e'});  // E steps the level in the tools
    CHECK(a.keybindings().status() == app::KeybindStatus::conflict);
    CHECK(a.keybindings().capturing());  // still waiting for another key
    CHECK(a.settings().key_overrides.empty());
    press_key(a, {.key = ui::Key::escape});  // cancels the waiting, not the window
    CHECK_FALSE(a.keybindings().capturing());
    CHECK(a.keybindings().is_open());
    CHECK(a.settings().key_overrides.empty());
    // F11 and Ctrl+F1 are keys here, not the window's and diagnostics' (the executable checks key_capture_active).
    click(a, keybind_row(a, app::KeyAction::fullscreen));
    CHECK(a.key_capture_active());
    press_key(a, {.key = ui::Key::f11});
    CHECK(a.settings().key_overrides.empty());  // F11 is its own key: no change
    CHECK_FALSE(a.key_capture_active());
    // A row of the original's keys (the satellite, Ctrl+S) cannot be rebound.
    click(a, keybind_row(a, app::KeyAction::satellite));
    CHECK(a.keybindings().status() == app::KeybindStatus::fixed_row);
    CHECK_FALSE(a.keybindings().capturing());
    // A right click closes the window.
    click(a, {a.keybindings().rect().x + 300, a.keybindings().rect().y + 100}, ui::Button::right);
    CHECK_FALSE(a.keybindings().is_open());
}

TEST_CASE("keybindings (#212): RESET puts one key back, ALLE ZURUECK all of them",
          "[app][keys][keybindings][options]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    open_keybindings_from_options(a);
    for (const auto& [action, key] :
         {std::pair{app::KeyAction::help, ui::KeyInput{.key = ui::Key::function, .ch = 2}},
          std::pair{app::KeyAction::fullscreen, ui::KeyInput{.key = ui::Key::function, .ch = 6}}}) {
        click(a, keybind_row(a, action));
        press_key(a, key);
    }
    CHECK(a.settings().key_overrides.size() == 2);
    click(a, keybind_reset(a, app::KeyAction::help));  // the row's own button
    CHECK(a.settings().key_overrides == app::KeyOverrideMap{{"fullscreen", "f6"}});
    CHECK(app::key_matches(app::KeyAction::help, {.key = ui::Key::f1}));
    // RESET ALL: left of OK in the footer.
    const render::Rect r = a.keybindings().rect();
    const std::int32_t foot = 30 + static_cast<std::int32_t>(a.keybindings().visible()) * 16 + 3;
    click(a, {r.x + r.w - 16 - 64 - 8 - 64, r.y + foot + 9 + 11});
    CHECK(a.settings().key_overrides.empty());
    CHECK(app::key_matches(app::KeyAction::fullscreen, {.key = ui::Key::f11}));
    CHECK(a.keybindings().status() == app::KeybindStatus::saved);
    click(a, {r.x + r.w - 16 - 32, r.y + foot + 9 + 11});  // OK
    CHECK_FALSE(a.keybindings().is_open());
}

TEST_CASE("keybindings (#212): stored overrides apply at start, Classic keeps the original keys and offers no window",
          "[app][keys][keybindings][classic]") {
    Fixture fx;
    app::Settings modern;
    modern.key_overrides = {{"help", "f2"}};
    {
        app::GameApp a(fx.resources(), fx.config(), modern);
        a.set_canvas({640, 480});
        press_key(a, {.key = ui::Key::f1});
        CHECK_FALSE(a.help().is_open());
        press_key(a, {.key = ui::Key::function, .ch = 2});
        CHECK(a.help().is_open());
        CHECK(a.open_keybindings());
        CHECK(a.keybindings().is_open());
    }
    CHECK(app::key_matches(app::KeyAction::help, {.key = ui::Key::f1}));  // the app leaves no override behind
    app::Settings classic = modern;
    classic.extras.classic_canvas = true;
    app::GameApp c(fx.resources(), fx.config(), classic);
    c.set_canvas({640, 480});
    CHECK(app::key_matches(app::KeyAction::help, {.key = ui::Key::f1}));
    CHECK_FALSE(app::key_matches(app::KeyAction::help, {.key = ui::Key::function, .ch = 2}));
    CHECK_FALSE(app::key_overridden(app::KeyAction::help));
    CHECK_FALSE(c.open_keybindings());
    CHECK_FALSE(c.keybindings().is_open());
    CHECK(c.settings().key_overrides == modern.key_overrides);  // not lost: the next Modern run has them
}

// ---- #227: a fresh settings file and a vanilla new game keep every remake extra off ----

namespace {

// The explicit Classic default of every entry of the rule-option catalogue (switches 0 = off, parameters their
// number). A new option must be listed here on purpose: the test fails with its id otherwise, so a switch cannot
// slip into Classic as "on" unnoticed.
struct ClassicDefault {
    std::string_view id;
    std::int32_t value;
};
constexpr std::array kClassicDefaults{
    ClassicDefault{"fix.economy.saturating_cash", 0},
    ClassicDefault{"fix.economy.stop_upkeep_size", 0},
    ClassicDefault{"fix.economy.dividend_signed_change", 0},
    ClassicDefault{"fix.economy.leap_day_loans", 0},
    ClassicDefault{"fix.economy.keep_tax_on_load", 0},
    ClassicDefault{"fix.economy.no_milestone_marker", 0},
    ClassicDefault{"fix.economy.vehicle_value_sell_mode", 0},
    ClassicDefault{"fix.economy.report_after_load", 0},
    ClassicDefault{"fix.land.valuation_xy", 0},
    ClassicDefault{"fix.land.last_row", 0},
    ClassicDefault{"fix.transport.station_track_field", 0},
    ClassicDefault{"fix.transport.schedule_12_13", 0},
    ClassicDefault{"fix.transport.station_revenue_stat", 0},
    ClassicDefault{"fix.transport.boarding_cost_category", 0},
    ClassicDefault{"fix.transport.freight_income", 0},
    ClassicDefault{"fix.transport.no_self_block", 0},
    ClassicDefault{"fix.transport.bus_sale", 0},
    ClassicDefault{"fix.transport.removal_fee", 0},
    ClassicDefault{"fix.transport.bus_on_monorail", 0},
    ClassicDefault{"fix.transport.reversal_sprites", 0},
    ClassicDefault{"fix.transport.station_stat_cap", 0},
    ClassicDefault{"fix.transport.signed_demand", 0},
    ClassicDefault{"fix.transport.remove_on_slope", 0},
    ClassicDefault{"fix.construction.drag_price_overflow", 0},
    ClassicDefault{"fix.construction.slope_price", 0},
    ClassicDefault{"fix.construction.station_price", 0},
    ClassicDefault{"fix.construction.super_project_cost", 0},
    ClassicDefault{"fix.city.growth_period", 0},
    ClassicDefault{"fix.city.jitter_range_check", 0},
    ClassicDefault{"fix.city.all_building_types", 0},
    ClassicDefault{"fix.city.material_check", 0},
    ClassicDefault{"fix.city.growth_view_independent", 0},
    ClassicDefault{"fix.city.stats_start_at_zero", 0},
    ClassicDefault{"fix.market.stock_base_prices", 0},
    ClassicDefault{"fix.market.percent_overflow", 0},
    ClassicDefault{"fix.market.takeover_check", 0},
    ClassicDefault{"fix.market.takeover_warning", 0},
    ClassicDefault{"fix.market.sell_fee", 0},
    ClassicDefault{"fix.news.price_op_overflow", 0},
    ClassicDefault{"fix.news.keep_scenario", 0},
    ClassicDefault{"fix.news.group_counter_floor", 0},
    ClassicDefault{"fix.news.summer_mask", 0},
    ClassicDefault{"fix.news.pick_any_candidate", 0},
    ClassicDefault{"fix.news.cooldown_replace", 0},
    ClassicDefault{"fix.ui.boerse_refresh", 0},
    ClassicDefault{"fix.ui.message_overflow", 0},
    ClassicDefault{"tweak.bank_always_open", 0},
    ClassicDefault{"tweak.no_tax", 0},
    ClassicDefault{"tweak.monthly_payment", 0},
    ClassicDefault{"tweak.monthly_payment.amount", 5'000'000},
    ClassicDefault{"tweak.start_capital", 0},
    ClassicDefault{"tweak.start_capital.amount", 12'500'000},
    ClassicDefault{"tweak.higher_loan_limit", 0},
    ClassicDefault{"tweak.higher_loan_limit.percent", 100},
    ClassicDefault{"tweak.real_time_rng", 0},
    ClassicDefault{"tweak.full_share_volume", 0},
    ClassicDefault{"tweak.unlimited_catalogue", 0},
    ClassicDefault{"tweak.no_win", 0},
    ClassicDefault{"tweak.no_bankruptcy", 0},
    ClassicDefault{"tweak.no_takeover", 0},
    ClassicDefault{"tweak.no_year_limit", 0},
    ClassicDefault{"tweak.cash_64bit", 0},
    ClassicDefault{"tweak.player_portals", 0},
    ClassicDefault{"tweak.player_portals.amount", 500'000},
    ClassicDefault{"tweak.player_portals.class.amount", 250'000},
    ClassicDefault{"tweak.land_content_surcharge", 0},
    ClassicDefault{"tweak.land_content_surcharge.field.percent", 25},
    ClassicDefault{"tweak.land_content_surcharge.house.percent", 50},
    ClassicDefault{"tweak.demolish_town", 0},
    ClassicDefault{"tweak.monorail_any_platform", 0},
    ClassicDefault{"tweak.flexible_tunnels", 0},
    ClassicDefault{"tweak.free_building_placement", 0},
    ClassicDefault{"tweak.freight_stop_control", 0},
    ClassicDefault{"tweak.larger_country_station", 0},
    ClassicDefault{"tweak.green_without_material", 0},
    ClassicDefault{"tweak.more_ports", 0},
    ClassicDefault{"tweak.more_airports", 0},
    ClassicDefault{"tweak.more_buses", 0},
};

// SHA-256 over every file of a save folder except the sidecar (which names the run's options and extras).
std::string save_hash(app::GameSession& s, const fs::path& folder) {
    REQUIRE(s.save(folder).ok());
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(folder)) {
        if (e.path().filename() != "OPENA4.JSON") {
            files.push_back(e.path());
        }
    }
    std::sort(files.begin(), files.end());
    std::string all;
    for (const fs::path& f : files) {
        const std::vector<std::uint8_t> bytes = read_bytes(f);
        all += f.filename().string() + ":" + sha256_hex(bytes) + "\n";
    }
    return sha256_hex(all);
}

}  // namespace

TEST_CASE("rule catalogue: every option has an explicit Classic default and it is the vanilla one",
          "[app][classic][rules][i227]") {
    const sim::RuleOptions vanilla;
    for (const sim::OptionInfo& o : sim::option_catalogue()) {
        INFO("option without an explicit Classic default (add it to kClassicDefaults): " << o.id);
        const auto it = std::find_if(kClassicDefaults.begin(), kClassicDefaults.end(),
                                     [&](const ClassicDefault& d) { return d.id == o.id; });
        REQUIRE(it != kClassicDefaults.end());
        const std::int32_t have =
            o.is_switch() ? (sim::option_flag(vanilla, o) ? 1 : 0) : sim::option_number(vanilla, o);
        CHECK(have == it->value);
    }
    // No stale entries either.
    CHECK(kClassicDefaults.size() == sim::option_catalogue().size());
    CHECK(vanilla.vanilla());
    CHECK_FALSE(vanilla.modern_construction);
}

TEST_CASE("session: fresh settings and a vanilla new game keep every remake extra off and match the plain new game",
          "[app][classic][session][i227]") {
    for (const bool classic : {true, false}) {
        INFO(std::string{classic ? "Classic run" : "default Modern settings"});
        Fixture fx(classic ? "i227-classic" : "i227-modern");
        // A fresh, empty settings directory: no openA4.json.
        const app::UserDirs dirs = app::user_dirs_at(fx.root / "fresh");
        bool found = true;
        app::Settings settings = app::load_settings(dirs.config_file(), found);
        CHECK_FALSE(found);
        CHECK(settings == app::Settings{});
        CHECK(settings.rules.vanilla());
        CHECK(sim::active_options(settings.rules).empty());
        CHECK(settings.fixes_profile == app::FixesProfile::custom);
        CHECK_FALSE(settings.extras.build_over);
        CHECK_FALSE(settings.extras.sp_build_over);
        CHECK_FALSE(settings.extras.auto_connect);
        CHECK_FALSE(settings.extras.station_rails);
        CHECK_FALSE(settings.extras.project_map);
        CHECK_FALSE(settings.extras.reserve_buildings);
        CHECK_FALSE(settings.extras.better_pictures);
        CHECK(settings.extras.picture_format == content::ImageFormat::bmp);
        CHECK_FALSE(settings.mouse_confine);
        CHECK(settings.display_format == app::DisplayFormat::automatic);
        CHECK(settings.speed == app::kDefaultSpeed);
        if (classic) {
            app::apply_classic_run(settings);
            CHECK(settings.extras.classic_canvas);
            CHECK_FALSE(settings.extras.ghost_preview);
            CHECK_FALSE(settings.extras.one_click_messages);
            CHECK_FALSE(settings.extras.right_click_closes_menu);
            CHECK_FALSE(settings.extras.better_menus);
        }

        app::GameApp a(fx.resources(), fx.config(), settings);
        a.set_canvas({640, 480});
        click(a, menu_item(0));
        REQUIRE(a.list_open());
        click(a, {240 + 70, 32 + 30});
        REQUIRE(a.screen() == app::Screen::map);
        REQUIRE(a.session() != nullptr);
        CHECK(a.new_game_rules().vanilla());
        CHECK(a.session()->rules().vanilla());
        CHECK(sim::active_options(a.session()->rules()).empty());
        CHECK(a.session()->rules() == sim::RuleOptions{});

        // The same days with the plain library path `openA4-cli sim run` takes (no options, same seed and map).
        auto reference = app::GameSession::new_game(fx.map_folder, 1, nullptr, sim::RuleOptions{});
        REQUIRE(reference != nullptr);
        const std::uint64_t target = 2 * 312 + 40;  // two game days and a bit
        for (int i = 0; i < 64 && a.session()->ticks() < target; ++i) {
            a.frame(1'000'000);
        }
        const std::uint64_t ticks = a.session()->ticks();
        REQUIRE(ticks >= target);
        for (std::uint64_t i = 0; i < ticks; ++i) {
            REQUIRE(reference->tick() != sim::Outcome::invalid_state);
        }
        CHECK(a.session()->state().cash == reference->state().cash);
        CHECK(a.session()->rules_hash() == reference->rules_hash());
        CHECK(save_hash(*a.session(), fx.root / "app" / "SAV01") == save_hash(*reference, fx.root / "ref" / "SAV01"));
    }
}

namespace {

// A press held over two frames, as a person's click is (a map tool polls the held button, ui.md 16.1).
void tap(app::GameApp& a, render::Point p) {
    a.input().mouse_move(p);
    a.input().mouse_button(ui::Button::left, true);
    a.frame(0);
    a.frame(0);
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
}

// The centre of right-panel box `id` of window 0 at 640 x 480 (stage 3), from the panel's own hit table.
render::Point panel_box(int id) {
    const ui::MapScreenLayout l = ui::compute_map_screen_layout({640, 480}, 3);
    const app::PanelGeometry g{.x_sat = l.satellite_x, .column = l.satellite_x + ui::satellite_panel_width(3) - 48};
    for (const ui::HitEntry& e : app::panel_hit_table(0, g)) {
        if (e.kind != ui::kHitEnd && e.id == id) {
            return {(e.x1 + e.x2) / 2, (e.y1 + e.y2) / 2};
        }
    }
    FAIL("no right-panel box " << id);
    return {};
}

}  // namespace

TEST_CASE("right panel with and without a tool (#245): each control, Classic and Modern", "[app][panel][tools][245]") {
    for (const bool classic : {true, false}) {
        for (const bool tool : {false, true}) {
            CAPTURE(classic, tool);
            Fixture fx;
            world::GameTables tables = market_tables();
            tables.satellite.panel_width = {48, 96, 160};
            tables.satellite.thumb_step = {12, 4, 2};
            tables.satellite.thumb_left = {1, 7, 31};
            tables.satellite.thumb_right = {3, 7, 31};
            app::AppResources res = fx.resources();
            res.tables = &tables;
            app::Settings settings;
            settings.extras.classic_canvas = classic;
            app::GameApp a(res, fx.config(), settings);
            a.set_canvas({640, 480});
            REQUIRE(a.new_game(0));
            a.frame(0);
            for (int i = 0; i < 30 && a.modal_open(); ++i) {
                click(a, {300, 200});
            }
            REQUIRE_FALSE(a.modal_open());
            if (tool) {
                a.press(static_cast<std::uint16_t>(app::code::tool_first + 3));  // the station tool: a map tool
                a.frame(0);
                REQUIRE(a.modal_open());
            }
            const std::vector<std::string_view> windows = a.game_windows();
            const auto still_open = [&] {
                CHECK(a.modal_open() == tool);
                CHECK(a.game_windows() == windows);
            };

            // Pad: the view scrolls (also keyboard digits, which reach the panel handler too).
            const int row = a.camera().cell_y;
            REQUIRE(row < 50);
            tap(a, panel_box(0x32));
            CHECK(a.camera().cell_y > row);
            still_open();
            const int row2 = a.camera().cell_y;
            a.input().key({.key = ui::Key::character, .ch = '2'});
            a.frame(0);
            CHECK(a.camera().cell_y > row2);
            still_open();

            // Movement index x N.
            tap(a, panel_box(app::panel::step_plus));
            CHECK(a.map_window(0).step == 2);
            tap(a, panel_box(app::panel::step_minus));
            CHECK(a.map_window(0).step == 1);
            still_open();

            // Satellite bar and map: the rows scroll, the view jumps to the clicked place.
            const render::SatelliteGeometry sat = a.satellite_view(0).geometry();
            REQUIRE(a.satellite_view(0).drawn());
            tap(a, {sat.x2 - 2, sat.bar_y1 + 2});
            CHECK(a.map_window(0).sat_scroll > 0);
            const render::Camera cam = a.camera();
            tap(a, {sat.x1 + 4, sat.y1 + 10});
            CHECK((a.camera().cell_x != cam.cell_x || a.camera().cell_y != cam.cell_y));
            still_open();

            // Verified in the original (#246): the zoom, 180 degrees, level and codes windows open, the dual view and
            // the satellite stage run, the tool stays open. Only the hourglass does not run during a tool.
            tap(a, panel_box(app::panel::dual_on));
            CHECK(a.dual_view());
            still_open();
            tap(a, panel_box(app::panel::fast));
            CHECK(a.fast_forward() == !tool);
            if (!tool) {
                click(a, {300, 200}, ui::Button::right);  // ends the fast-forward
            }
            // (CODES needs the executable's texts, so it is not opened here.)
            for (const std::uint16_t b : {app::panel::display, app::panel::rotate, app::panel::level}) {
                CAPTURE(b);
                tap(a, panel_box(b));
                CHECK(a.modal_open());
                if (tool) {
                    CHECK(a.game_windows().size() == windows.size() + 1);  // the window opened over the tool
                }
                click(a, {300, 200}, ui::Button::right);  // closes that window only
                still_open();
            }
            const int stage = a.map_window(0).stage;
            tap(a, panel_box(app::panel::larger - 1));  // SATELLIT toggle
            CHECK(a.map_window(0).stage != stage);
            if (tool) {
                still_open();
                click(a, {300, 200}, ui::Button::right);  // Esc ends the tool
                CHECK_FALSE(a.modal_open());
            }
        }
    }
}

// --game-script (#252): scripted input through the game's real input handler (GameInput), as openA4 --headless runs it.
namespace {

// The program around the game in a test: a canvas shown 1:1 in a window of its size, the events through GameInput.
class ScriptTestHost final : public app::GameScriptHost {
public:
    ScriptTestHost(app::GameApp& a, render::Size canvas, std::int32_t scale = 1)
        : input_(a), where_{.logical = canvas, .dest = {0, 0, canvas.w * scale, canvas.h * scale}, .scale = scale} {}
    void inject(const platform::Event& e) override { input_.handle(e, mapping(), {}); }
    app::PointerMapping mapping() override {
        return {.where = where_, .focus_view = std::nullopt, .focus = {}, .dialog_zoom = std::nullopt};
    }
    std::string shot(const fs::path& file, bool window) override {
        shots.emplace_back(file, window);
        return {};
    }
    std::vector<std::pair<fs::path, bool>> shots;

private:
    app::GameInput input_;
    render::Presentation where_;
};

// Runs `text` like the main loop does: pump, frame, count down. Returns the error ("name:line: what"), empty when it
// ran through.
std::string run_game_script(app::GameApp& a, ScriptTestHost& host, const std::string& text,
                            const std::string& name = "test.jsonl") {
    std::string error;
    auto script = app::parse_game_script(text, name, error);
    if (!script) {
        return error;
    }
    app::GameScriptRunner runner(std::move(*script), a, host);
    for (int guard = 0; guard < 200'000; ++guard) {
        if (runner.pump() != app::GameScriptRunner::State::running) {
            return runner.error();
        }
        a.frame(16'667);
        runner.frame_done();
    }
    return "the script did not end";
}

formats::A4Fmt tool_game_fmt() {
    return make_fmt(100, {win(13, 192, 64, {rec('D', {8, 9, 175, 13}, ""), rec('B', {8, 26, 175, 18}, " <OK>")}),
                          win(24, 368, 112, {rec('D', {8, 9, 256, 13}, "")}),
                          win(30, 112, 372,
                              {rec('C', {6, 302, 99, 20}, "VERLEGEN"), rec('C', {6, 322, 99, 20}, "ENTFERNEN"),
                               rec('D', {6, 342, 99, 20}, ""), rec('D', {6, 9, 99, 20}, "GLEIS")})});
}

// A flat-ground game with the track tool window and every transport table: rail drags build.
struct ToolGame {
    ToolGame() : fx("game-script-tools"), fmt(tool_game_fmt()) {
        tables = market_tables();
        flat_ground(fx.map_folder, tables);
        const sim::test::BuildWorld w;
        for (world::DgroupWindow& win : tables.transport.windows) {
            for (std::size_t i = 0; i < win.bytes.size(); ++i) {
                win.bytes[i] = w.net.tables.u8(win.ds + static_cast<std::uint32_t>(i));
            }
        }
        app::AppResources res = fx.resources();
        res.ui.fmt = &fmt;
        res.tables = &tables;
        a = std::make_unique<app::GameApp>(std::move(res), fx.config(), app::Settings{});
        a->set_canvas({640, 480});
        REQUIRE(a->new_game(0));
        for (int i = 0; i < 20; ++i) {  // the first game's greeting and news: a right click each
            a->frame(0);
            if (a->message_open() || a->modal_open()) {
                click(*a, {300, 200}, ui::Button::right);
            }
        }
        REQUIRE_FALSE(a->modal_open());
    }
    Fixture fx;
    world::GameTables tables;
    formats::A4Fmt fmt;
    std::unique_ptr<app::GameApp> a;
};

}  // namespace

TEST_CASE("game script (#252): a rail tool drag builds a track, Ctrl+drag removes it", "[app][script][tools]") {
    ToolGame g;
    ScriptTestHost host(*g.a, {640, 480});
    const std::string drag = R"({"do":"drag","cell_x":6,"cell_y":30,"to_cell_x":9,"to_cell_y":30,"level":3,"steps":3})";
    REQUIRE(run_game_script(*g.a, host, R"({"do":"press","code":256}
{"do":"expect","window":"tool_rail"}
{"do":"mark"}
)" + drag + "\n") == "");
    // The command the drag issued says where the track is (its ys is the tool's screen row, 6 above the cell).
    const std::optional<sim::cmd::TrackDrag> built = last_track_drag(*g.a);
    REQUIRE(built);
    CHECK(built->remove == 0);
    const std::string cell = std::format(R"("x":{},"y":{},"level":3)", built->x, built->ys + 6);
    CHECK(run_game_script(*g.a, host, R"({"do":"expect",)" + cell + R"(,"piece_not":255})") == "");
    // Ctrl + the same drag is the remove mode of the Modern build tools (#120).
    const std::string ctrl_drag =
        R"({"do":"drag","cell_x":6,"cell_y":30,"to_cell_x":9,"to_cell_y":30,"level":3,"steps":3,"mods":["ctrl"]})";
    CHECK(run_game_script(*g.a, host, ctrl_drag + "\n{\"do\":\"expect\"," + cell + R"(,"piece":255}
)") == "");
    const std::optional<sim::cmd::TrackDrag> removed = last_track_drag(*g.a);
    REQUIRE(removed);
    CHECK(removed->remove == 1);
}

TEST_CASE("game script (#255): camera, cell pixel and cell data queries, ranged cash deltas, cell steps",
          "[app][script][tools]") {
    ToolGame g;
    ScriptTestHost host(*g.a, {640, 480});
    const render::MapViewport vp = g.a->map_window_viewport(0);
    // The camera and zoom the game reports.
    CHECK(run_game_script(*g.a, host,
                          std::format(R"({{"do":"query","of":"camera"}}
{{"do":"expect","camera_x":{},"camera_y":{},"zoom":{},"magnify":{},"picked_view":0,"views":1}})",
                                      vp.cell_x, vp.cell_y, g.a->map_zoom(), g.a->map_magnify())) == "");
    CHECK(run_game_script(*g.a, host, std::format(R"({{"do":"expect","camera_x":{}}})", vp.cell_x + 1)) ==
          std::format("test.jsonl:1: expected camera_x {}, it is {}", vp.cell_x + 1, vp.cell_x));
    CHECK(run_game_script(*g.a, host, R"({"do":"expect","views":1,"view":2})").find("view 2: only 1") !=
          std::string::npos);
    // Cell -> pixel: the same point the cell steps aim at.
    const render::Diamond d = render::cell_diamond(vp, g.a->session()->map_data().files().mh, {6, 30}, 3);
    const render::Point p{d.corner[0].x, (d.corner[0].y + d.corner[3].y) / 2};
    CHECK(run_game_script(*g.a, host,
                          std::format(R"({{"do":"query","of":"cell","cell_x":6,"cell_y":30,"level":3}}
{{"do":"expect","cell_x":6,"cell_y":30,"level":3,"pixel_x":{},"pixel_y":{},"visible":true}})",
                                      p.x, p.y)) == "");
    CHECK(run_game_script(*g.a, host,
                          std::format(R"({{"do":"expect","cell_x":6,"cell_y":30,"level":3,"pixel_x":{}}})", p.x + 1))
              .find("pixel_x") != std::string::npos);
    CHECK(run_game_script(*g.a, host, R"({"do":"expect","cell_x":127,"cell_y":127,"visible":true})").find("visible") !=
          std::string::npos);
    // Cell data: flat ground without water.
    const sim::transport::MapLayers& map = g.a->session()->network()->map;
    CHECK(run_game_script(*g.a, host,
                          std::format(R"({{"do":"expect","x":6,"y":30,"water":false,"height":{},"ground_level":{}}})",
                                      map.max_corner(6, 30), map.ground_level(6, 30))) == "");
    CHECK(run_game_script(*g.a, host, R"({"do":"expect","x":6,"y":30,"water":true})").find("expected water true") !=
          std::string::npos);
    // The cell steps take cells only; a build costs money, exactly and within a range.
    CHECK(run_game_script(*g.a, host, R"({"do":"click_cell","x":3,"y":3})").find("takes map cells") !=
          std::string::npos);
    const std::int64_t before = g.a->session()->state().cash;
    CHECK(run_game_script(*g.a, host, R"({"do":"press","code":256}
{"do":"mark"}
{"do":"drag_cells","cell_x":6,"cell_y":30,"to_cell_x":9,"to_cell_y":30,"level":3,"steps":3}
{"do":"frames","n":2}
{"do":"expect","cash_delta":{"max":-1}}
{"do":"expect","cash_delta":{"min":-1000000000,"max":-1}}
)") == "");
    CHECK(g.a->session()->state().cash < before);
    // Exact and ranged deltas since the mark (a runner remembers its own mark, so each check follows a mark).
    CHECK(run_game_script(*g.a, host, R"({"do":"mark"}
{"do":"expect","cash_delta":0}
{"do":"expect","cash_delta":{"min":-5,"max":5}}
{"do":"expect","cash_delta":{"max":0}}
)") == "");
    CHECK(run_game_script(*g.a, host, R"({"do":"mark"}
{"do":"expect","cash_delta":1})")
              .find("expected a cash change of 1..1, it was 0") != std::string::npos);
    CHECK(run_game_script(*g.a, host, R"({"do":"mark"}
{"do":"expect","cash_delta":{"min":1}})")
              .find("expected a cash change of 1..-") != std::string::npos);
    CHECK(run_game_script(*g.a, host, R"({"do":"mark"}
{"do":"expect","cash_delta":{"mn":1}})")
              .find("unknown field") != std::string::npos);
}

TEST_CASE("game script (#278): vehicle and piece queries, drag end outside the view", "[app][script][tools]") {
    ToolGame g;
    ScriptTestHost host(*g.a, {640, 480});
    auto* net = const_cast<sim::transport::Network*>(g.a->session()->network());  // NOLINT: a test sets up a vehicle
    namespace tr = sim::transport;
    // An empty slot, then a train on the map at (10, 20, level 3) and one waiting outside the map.
    CHECK(run_game_script(*g.a, host, R"({"do":"query","of":"vehicle","slot":0}
{"do":"expect","vehicle":0,"model":0})") == "");
    tr::Vehicle& v = net->vehicles[0];
    v.model = 7;
    v.flags = tr::kFlagOnMap;
    v.cars_n = 2;
    v.cars[0] = {10, 20, 3};
    v.load = 12;
    v.countdown = 5;
    v.last_x = 8;
    v.last_y = 9;
    v.state = 2;
    CHECK(run_game_script(*g.a, host, R"({"do":"query","of":"vehicle","slot":0}
{"do":"expect","vehicle":0,"model":7,"on_map":true,"outside":false,"head_x":10,"head_y":20,"head_level":3,"cars":2,"load":12,"countdown":5,"last_x":8,"last_y":9,"vehicle_state":2}
)") == "");
    v.flags = tr::kFlagOutside;
    CHECK(run_game_script(*g.a, host, R"({"do":"expect","vehicle":0,"on_map":false,"outside":true})") == "");
    const std::string wrong = run_game_script(*g.a, host, R"({"do":"expect","vehicle":0,"head_x":11})");
    CHECK(wrong.find("expected vehicle 0 head_x 11, it is 10") != std::string::npos);
    CHECK(wrong.find("vehicle 0: model 7") != std::string::npos);  // the failure carries the whole record
    CHECK(run_game_script(*g.a, host, R"({"do":"expect","head_x":1})").find("needs \"vehicle\"") != std::string::npos);
    CHECK(run_game_script(*g.a, host, R"({"do":"query","of":"vehicle","slot":62})").find("slot") != std::string::npos);
    CHECK(run_game_script(*g.a, host, R"({"do":"expect","vehicle":0,"stops":[3]})").find("stops differ") !=
          std::string::npos);

    // Pieces: count and list the track pieces of an area, over every level or one.
    CHECK(run_game_script(*g.a, host, R"({"do":"expect","x":5,"y":28,"w":6,"h":4,"pieces":0}
{"do":"query","of":"pieces","cell_x":5,"cell_y":28,"w":6,"h":4})") == "");
    CHECK(run_game_script(*g.a, host, R"({"do":"press","code":256}
{"do":"drag_cells","cell_x":6,"cell_y":30,"to_cell_x":9,"to_cell_y":30,"level":3,"steps":3}
{"do":"frames","n":2}
{"do":"expect","x":5,"y":28,"w":6,"h":4,"pieces_min":2}
{"do":"expect","x":5,"y":28,"w":6,"h":4,"level":3,"pieces_min":2}
{"do":"expect","x":5,"y":28,"w":6,"h":4,"level":4,"pieces":0}
)") == "");
    const std::string few = run_game_script(*g.a, host, R"({"do":"expect","x":5,"y":28,"w":6,"h":4,"pieces":1})");
    CHECK(few.find("expected pieces in 6x4 cells from (5, 28) 1, there are") != std::string::npos);
    CHECK(few.find("level 3 piece") != std::string::npos);  // lists them, so a script finds where a piece sits
    CHECK(run_game_script(*g.a, host, R"({"do":"expect","pieces":1})").find("needs \"x\" and \"y\"") !=
          std::string::npos);

    // A drag may end on a cell outside the view (only the canvas has to hold its pixel); a click may not.
    const render::MapViewport vp = g.a->map_window_viewport(0);
    CHECK(run_game_script(*g.a, host, R"({"do":"click_cell","cell_x":127,"cell_y":127})").find("is not in view") !=
          std::string::npos);
    const render::Diamond far_end = render::cell_diamond(vp, g.a->session()->map_data().files().mh, {127, 127});
    const bool far_in_canvas =
        far_end.corner[0].x >= 0 && far_end.corner[0].x < 640 && far_end.corner[0].y >= 0 && far_end.corner[0].y < 480;
    const std::string far = run_game_script(
        *g.a, host, R"({"do":"drag_cells","cell_x":6,"cell_y":30,"to_cell_x":127,"to_cell_y":127,"steps":2})");
    if (far_in_canvas) {
        CHECK(far == "");
    } else {
        CHECK(far.find("outside the 640x480 canvas") != std::string::npos);  // not "not in view"
    }
}

TEST_CASE("game script (#252): the hourglass clicks raise the turbo, Esc ends it", "[app][script][turbo]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_turbo_game(a);
    ScriptTestHost host(a, {640, 480});
    CHECK(run_game_script(a, host, R"(# the hourglass of window 0 at 640 x 480
{"do":"click","x":625,"y":411}
{"do":"expect","fast_forward":true,"turbo":0,"speed":80}
{"do":"click","x":625,"y":411}
{"do":"click","x":625,"y":411}
{"do":"expect","fast_forward":true,"turbo":2}
{"do":"frames","n":5}
{"do":"key","name":"escape"}
{"do":"expect","fast_forward":false,"turbo":0}
)") == "");
}

TEST_CASE("game script (#252): the first failing step names file:line and later steps do not run", "[app][script]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    ScriptTestHost host(a, {640, 480});
    const std::string error = run_game_script(a, host, R"({"do":"frames","n":2}

# a comment
{"do":"expect","views":2}
{"do":"expect","views":1}
)",
                                              "play.jsonl");
    CHECK(error == "play.jsonl:4: expected views 2, it is 1");
    // Typos and wrong values are failures too, not silent no-ops.
    CHECK(
        run_game_script(a, host, R"({"do":"click","x":1,"y":1,"buton":"left"})").find("test.jsonl:1: unknown field") ==
        0);
    CHECK(run_game_script(a, host, R"({"do":"key","name":"nokey"})") == "test.jsonl:1: unknown key \"nokey\"");
    CHECK(run_game_script(a, host, R"({"do":"expect","cash_change":"decrease"})") ==
          "test.jsonl:1: \"cash_change\" needs a {\"do\":\"mark\"} step before");
    CHECK(run_game_script(a, host, R"({"do":"click","x":9999,"y":1})").find("outside the 640x480 canvas") !=
          std::string::npos);
    CHECK(run_game_script(a, host, "{\"do\":\"frames\",\"n\":1}\nnot json\n").find("test.jsonl:2:") == 0);
    CHECK(run_game_script(a, host, R"({"nodo":1})").find("test.jsonl:1: an object with a \"do\" string") == 0);
}

TEST_CASE("game script (#252): keys with modifiers, wheel, rules, shots, wait_days and save / load", "[app][script]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.set_tick_time_budget(std::chrono::seconds(60));
    ScriptTestHost host(a, {640, 480}, 2);  // a window twice the canvas: positions must map back
    const std::uint16_t day = a.session()->state().day;
    CHECK(run_game_script(a, host, R"({"do":"expect","screen":"map","views":1,"year":1,"month":4,"day":1}
{"do":"expect","rule":"fix.economy.saturating_cash","value":false}
{"do":"key","name":"ctrl","action":"down"}
{"do":"key","name":"s","mods":["ctrl"]}
{"do":"key","name":"ctrl","action":"up"}
{"do":"key","name":"escape"}
{"do":"wheel","dy":-1,"x":300,"y":200,"mods":["shift"]}
{"do":"move","x":320,"y":240}
{"do":"speed","value":80}
{"do":"wait_days","n":2}
{"do":"shot","file":"a.png"}
{"do":"shot","file":"b.png","window":true}
{"do":"save","slot":1}
{"do":"load","slot":1}
{"do":"expect","speed":80}
)") == "");
    CHECK(a.session()->state().day != day);
    REQUIRE(host.shots.size() == 2);
    CHECK_FALSE(host.shots[0].second);
    CHECK(host.shots[1].second);
    CHECK(run_game_script(a, host, R"({"do":"expect","rule":"fix.economy.saturating_cash","value":true})") ==
          "test.jsonl:1: expected rule fix.economy.saturating_cash = 1, it is 0");
}

TEST_CASE("Pause Prog.: the date text starts on the window row 92, like the original capture (#257)",
          "[app][pause][ui][257]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map_game(a);
    alt_key(a, 's');
    click(a, menu_item(9, kMenuX800));  // Pause Prog.
    REQUIRE(a.window_name() == "pause_program");
    const render::Point at = ui::system_menu_slot_position(9, kMenuX800);
    a.input().mouse_move({620, 470});
    a.frame(0);
    const render::Framebuffer8& fb = a.framebuffer();
    // Topmost row holding text pixels (0x90) inside the date field's columns; the yellow mark above is another colour.
    int top = -1;
    for (int y = 80; y < 120 && top < 0; ++y) {
        for (int x = 24; x < 24 + 96; ++x) {
            if (fb.at({at.x + x, at.y + y}) == 0x90) {
                top = y;
                break;
            }
        }
    }
    CHECK(top == 92);
}

// --- Modern save slots: autosave, quick save / load, the paged list (#260, #263) ---------------------------------

namespace {
constexpr ui::KeyInput kF5{.key = ui::Key::function, .ch = 5};
constexpr ui::KeyInput kF9{.key = ui::Key::function, .ch = 9};
}  // namespace

TEST_CASE("quick save writes its own slot and F9 loads it back, asking first when the game is unsaved",
          "[app][saves]") {
    Fixture fx("quick");
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    a.key(kF9);  // no quick save yet: a grey note (#331), no message box, nothing is replaced
    a.frame(0);
    CHECK_FALSE(a.message_open());
    CHECK_FALSE(a.quick_note().empty());
    const std::uint64_t original = a.session()->id();
    CHECK(a.session()->id() == original);
    const fs::path saves = fx.root / "user" / "saves";
    const std::int64_t cash = a.session()->state().cash;
    a.key(kF5);
    CHECK(fs::exists(saves / "QUICK" / "AV.DAT"));
    CHECK(fs::exists(saves / "QUICK" / "SLOT.JSON"));
    CHECK_FALSE(fs::exists(saves / "SAV01"));  // a player's slot is never touched

    // Nothing changed since the save: F9 loads at once.
    const std::uint64_t first = a.session()->id();
    a.key(kF9);
    a.frame(0);
    CHECK(a.session()->id() != first);

    // A changed game asks first; NO keeps it, YES loads the quick save.
    a.session()->state().cash = cash + 5000;
    a.session()->tick();
    REQUIRE(a.session()->ticks() > 0);
    const std::uint64_t second = a.session()->id();
    a.key(kF9);
    REQUIRE(a.window_name() == "question");
    a.key({.key = ui::Key::character, .ch = 'n'});
    a.frame(0);
    a.frame(0);
    CHECK(a.session()->id() == second);
    CHECK(a.session()->state().cash == cash + 5000);
    a.key(kF9);
    REQUIRE(a.window_name() == "question");
    a.key({.key = ui::Key::character, .ch = 'y'});
    a.frame(0);
    a.frame(0);
    CHECK(a.session()->id() != second);
    CHECK(a.session()->state().cash == cash);
}

TEST_CASE("quick save / load show a grey note under the System menu for 1.5 s, then the map is back (#331)",
          "[app][saves][note]") {
    Fixture fx("quick-note");
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    CHECK(app::text(app::Text::quick_saved_note, app::Language::de) == "SCHNELL GESPEICHERT");
    CHECK(app::text(app::Text::quick_saved_note, app::Language::en) == "QUICK SAVED");
    CHECK(app::text(app::Text::quick_loaded_note, app::Language::de) == "SCHNELL GELADEN");
    CHECK(app::text(app::Text::no_quicksave_note, app::Language::en) == "NO QUICK SAVE");
    const auto snapshot = [&a](render::Rect r) {
        std::vector<std::uint8_t> out;
        for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                out.push_back(a.framebuffer().at({x, y}));
            }
        }
        return out;
    };
    const render::Rect probe{240, 16, 170, 56};  // wider than any note, right under the System button
    const std::vector<std::uint8_t> before = snapshot(probe);

    a.key(kF5);
    REQUIRE_FALSE(a.quick_note().empty());
    CHECK(a.quick_note() == app::to_small_text(app::text(app::Text::quick_saved_note, a.language())));
    const render::Rect box = a.quick_note_rect();
    CHECK(box.y >= 16 + 6);  // #366: a clear gap below the 16-pixel System menu bar, not docked
    CHECK(box.y <= 16 + 10);
    CHECK(box.h == 40);  // the turbo message box (#204)
    CHECK(box.x + box.w / 2 >= 240);
    CHECK(box.x + box.w / 2 <= 410);
    CHECK(snapshot(probe) != before);
    // A map redraw while it shows keeps it on top.
    a.frame(1'000'000, true);
    CHECK_FALSE(a.quick_note().empty());
    a.frame(600'000, true);  // wall-clock time, 1.6 s in all
    CHECK(a.quick_note().empty());
    a.frame(0, true);  // the map picture is drawn again: no remnant of the note
    CHECK(snapshot(probe) == before);

    a.key(kF5);  // the game ran meanwhile: save again, so that F9 loads at once
    a.key(kF9);
    a.frame(0, true);
    CHECK(a.quick_note() == app::to_small_text(app::text(app::Text::quick_loaded_note, a.language())));
    a.frame(2'000'000, true);
    a.frame(0, true);
    CHECK(a.quick_note().empty());
}

TEST_CASE("quick save and autosave do nothing in Classic", "[app][saves]") {
    Fixture fx("quick-classic");
    app::Settings s;
    s.extras.classic_canvas = true;
    s.autosave = app::AutosaveMode::monthly;
    app::GameApp a(fx.resources(), fx.config(), s);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    a.key(kF5);
    CHECK(a.quick_note().empty());
    CHECK_FALSE(a.autosave());
    CHECK_FALSE(fs::exists(fx.root / "user" / "saves" / "QUICK"));
    CHECK_FALSE(fs::exists(fx.root / "user" / "saves" / "AUTO01"));
    // Classic saves in place, with the original's files only and its ten slots.
    CHECK_FALSE(a.save_slot(app::kSaveSlots + 1));
    REQUIRE(a.save_slot(1));
    const fs::path slot = fx.root / "user" / "saves" / "SAV01";
    CHECK(fs::exists(slot / "AV.DAT"));
    CHECK_FALSE(fs::exists(slot / "SLOT.JSON"));
    CHECK_FALSE(fs::exists(slot / "THUMB.PNG"));
    const auto rows = a.list_rows(ui::system_menu::load_game);
    CHECK(rows.size() == 10);
    CHECK(rows[0] == "PL\t1\t01 APR J 001\t00:00");
}

TEST_CASE("autosaves rotate through AUTO01..03 and never touch a player's slot", "[app][saves]") {
    Fixture fx("autosave");
    app::Settings s;
    s.autosave = app::AutosaveMode::monthly;
    app::GameApp a(fx.resources(), fx.config(), s);
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    REQUIRE(a.save_slot(1, "KEEP"));
    const fs::path saves = fx.root / "user" / "saves";
    const auto slot_bytes = [&] {
        std::ifstream in(saves / "SAV01" / "AV.DAT", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    const std::string before = slot_bytes();
    for (int i = 0; i < 4; ++i) {
        a.session()->state().cash += 1000;
        REQUIRE(a.autosave());
    }
    for (const char* name : {"AUTO01", "AUTO02", "AUTO03"}) {
        CHECK(fs::exists(saves / name / "AV.DAT"));
        CHECK(fs::exists(saves / name / "SLOT.JSON"));
    }
    CHECK(app::read_slot_meta(saves / "AUTO01")->sequence == 4);  // the fourth replaced the first
    CHECK(app::read_slot_meta(saves / "AUTO02")->sequence == 2);
    CHECK(slot_bytes() == before);
    CHECK(app::read_slot_meta(saves / "SAV01")->label == "KEEP");
    // The load list shows one kind at a time, switched by the drive box (#372): C: the players' saves, A: the
    // autosaves (newest first), Q / S: the quick save. No headings. The save list ignores the view.
    const auto is_stamp = [](const std::string& row, std::size_t from) {  // "YYYY-MM-DD hh:mm:ss" after the separator
        const std::size_t at = row.find(ui::kModernRowSep);
        return at != std::string::npos && row.size() == at + 1 + 19 && at >= from && row[at + 5] == '-' &&
               row[at + 8] == '-' && row[at + 11] == ' ' && row[at + 14] == ':' && row[at + 17] == ':';
    };
    auto load = a.list_rows(ui::system_menu::load_game);
    REQUIRE(load.size() == 1);  // C: only the player's slot
    CHECK(load[0].starts_with("KEEP\v"));
    CHECK(is_stamp(load[0], 4));
    CHECK(a.list_rows(ui::system_menu::save_game).size() == 10);  // ten shown, one used (#367)
    const std::uint64_t before_id = a.session()->id();
    const auto pos = ui::system_menu_slot_position(1);
    const auto click_drive = [&] { click(a, {pos.x + 30, pos.y + 45}); };
    alt_key(a, 's');
    click(a, menu_item(1));
    REQUIRE(a.list_open());
    click_drive();  // A:
    load = a.list_rows(ui::system_menu::load_game);
    REQUIRE(load.size() == 3);  // the three autosaves, no headings and no name
    CHECK(is_stamp(load[0], 0));
    CHECK(load[0].starts_with(ui::kModernRowSep));
    const int x = pos.x + 70;
    click(a, {x, pos.y + 30});
    CHECK(a.session()->id() != before_id);  // an autosave loads like a player slot
    // The quick save: the third drive position.
    a.key(kF5);
    alt_key(a, 's');
    click(a, menu_item(1));
    REQUIRE(a.list_open());
    click_drive();
    click_drive();  // Q: / S:
    load = a.list_rows(ui::system_menu::load_game);
    REQUIRE(load.size() == 1);
    CHECK(is_stamp(load[0], 0));
    click_drive();  // back to C:
    CHECK(a.list_rows(ui::system_menu::load_game).size() == 1);
    CHECK(a.list_rows(ui::system_menu::load_game)[0].starts_with("KEEP"));
}

TEST_CASE("the Modern load list shows only used slots and scrolls only when they do not fit (#334)", "[app][saves]") {
    Fixture fx("load-used");
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    REQUIRE(a.save_slot(5));
    REQUIRE(a.save_slot(30));
    auto load = a.list_rows(ui::system_menu::load_game);
    CHECK(load.size() == 2);  // few saves: just them (the window shrinks to them), no scroll column
    CHECK(load[0].find("TESTSTADT") != std::string::npos);
    CHECK(load[1].find("TESTSTADT") != std::string::npos);
    CHECK(a.list_rows(ui::system_menu::save_game).size() == 30);  // a used SAV30 forces 30 shown (#367)
    for (unsigned n = 1; n <= 14; ++n) {
        REQUIRE(a.save_slot(n));
    }
    load = a.list_rows(ui::system_menu::load_game);
    CHECK(load.size() == 15);  // 14 + slot 30: more than ten, the window grows or scrolls
    // Classic keeps the original's ten slots, empty ones included.
    app::Settings classic;
    classic.extras.classic_canvas = true;
    Fixture fc("load-used-classic");
    app::GameApp c(fc.resources(), fc.config(), classic);
    c.set_canvas({640, 480});
    CHECK(c.list_rows(ui::system_menu::load_game).size() == 10);
}

TEST_CASE("the Modern save list starts with ten slots and grows while fewer than five are free (#367)",
          "[app][saves]") {
    Fixture fx("save-grow");
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    const auto shown = [&] { return a.list_rows(ui::system_menu::save_game).size(); };
    CHECK(shown() == 10);  // 0 used
    for (unsigned n = 1; n <= 5; ++n) {
        REQUIRE(a.save_slot(n));
    }
    CHECK(shown() == 10);  // 5 used, 5 free: still enough
    REQUIRE(a.save_slot(6));
    CHECK(shown() == 15);  // 6 used, only 4 free of ten: grows by five
    for (unsigned n = 7; n <= 12; ++n) {
        REQUIRE(a.save_slot(n));
    }
    CHECK(shown() == 20);      // 12 used: 15 shown would leave 3 free
    REQUIRE(a.save_slot(23));  // a used high slot is never hidden
    CHECK(shown() == 25);      // SAV23 needs 25 shown; 12 are free
    // Classic keeps exactly ten.
    app::Settings classic;
    classic.extras.classic_canvas = true;
    Fixture fc("save-grow-classic");
    app::GameApp c(fc.resources(), fc.config(), classic);
    c.set_canvas({640, 480});
    CHECK(c.list_rows(ui::system_menu::save_game).size() == 10);
}

TEST_CASE("Modern load and save windows share one row layout and widen with the canvas (#372)", "[app][saves]") {
    Fixture fx("share-layout");
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    REQUIRE(a.save_slot(3, "A VERY LONG COMPANY NAME"));
    const auto load = a.list_rows(ui::system_menu::load_game);
    const auto save = a.list_rows(ui::system_menu::save_game);
    REQUIRE(load.size() == 1);
    CHECK(load[0] == save[2]);  // the same text for the same slot: name, separator, timestamp, nothing else
    for (const std::size_t i : {std::size_t{0}, std::size_t{1}, std::size_t{3}}) {
        CHECK(save[i] == "--\v\v");  // an empty slot, in the used rows' layout (separator-split, thumbnail room)
    }
    CHECK(std::ranges::count(load[0], ui::kModernRowSep) == 1);
    // Both windows widen alike; at 640x480 they still fit, a wider canvas leaves at least as much room.
    std::array<std::array<std::int32_t, 2>, 2> widths{};  // [canvas][load, save]
    for (const int c : {0, 1}) {
        const int menu_x = c == 0 ? 248 : kMenuX800;
        a.set_canvas(c == 0 ? render::Size{640, 480} : render::Size{800, 600});
        for (const int item : {1, 2}) {
            alt_key(a, 's');
            click(a, menu_item(item, menu_x));
            REQUIRE(a.list_open());
            widths[static_cast<std::size_t>(c)][static_cast<std::size_t>(item - 1)] = a.list_extra_width();
            if (c == 0) {
                CHECK(ui::system_menu_slot_position(item - 1, menu_x).x + 272 + a.list_extra_width() <= 640);
            }
            alt_key(a, 's');  // closes the list again
        }
    }
    CHECK(widths[0][0] == widths[0][1]);
    CHECK(widths[1][0] == widths[1][1]);
    CHECK(widths[1][0] >= widths[0][0]);
    CHECK(widths[1][0] > 0);
    // Classic keeps the original's window.
    app::Settings classic;
    classic.extras.classic_canvas = true;
    Fixture fc("share-layout-classic");
    app::GameApp c(fc.resources(), fc.config(), classic);
    c.set_canvas({1920, 1080});
    CHECK(c.list_extra_width() == 0);
}

TEST_CASE("a new game month starts the autosave the setting asks for", "[app][saves]") {
    for (const app::AutosaveMode mode : {app::AutosaveMode::off, app::AutosaveMode::monthly}) {
        Fixture fx(mode == app::AutosaveMode::off ? "autosave-off" : "autosave-month");
        app::Settings s;
        s.autosave = mode;
        app::GameApp a(fx.resources(), fx.config(), s);
        a.set_canvas({640, 480});
        REQUIRE(a.new_game(0));
        a.frame(0);
        a.set_speed(80);
        const unsigned month = a.session()->state().month;
        a.session()->state().day = 28;  // close to the month's end (the map starts in April: 30 days)
        for (int i = 0; i < 400 && a.session()->state().month == month; ++i) {
            if (a.modal_open()) {
                click(a, {300, 200});
            }
            a.frame(2'000'000);
        }
        REQUIRE(a.session()->state().month != month);
        CHECK(fs::exists(fx.root / "user" / "saves" / "AUTO01" / "AV.DAT") == (mode == app::AutosaveMode::monthly));
        CHECK_FALSE(fs::exists(fx.root / "user" / "saves" / "SAV01"));
    }
}

TEST_CASE("the Modern save list shows name, date and value per slot, pages beyond ten and takes names",
          "[app][saves]") {
    Fixture fx("slot-list");
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    REQUIRE(a.save_slot(2, "MY SAVE"));
    REQUIRE(a.save_slot(app::kModernSaveSlots));  // far beyond the original's ten
    CHECK_FALSE(a.save_slot(app::kModernSaveSlots + 1));
    CHECK(fs::exists(fx.root / "user" / "saves" / std::format("SAV{}", app::kModernSaveSlots) / "AV.DAT"));
    const auto rows = a.list_rows(ui::system_menu::save_game);
    REQUIRE(rows.size() == app::kModernSaveSlots);                    // SAV40 is used: all 40 shown (#367)
    CHECK(rows[0] == "--\v\v");                                       // an empty slot: the same layout as a used row
    CHECK(rows[1].find("MY SAVE") != std::string::npos);              // the player's name
    CHECK(rows[1].size() == std::string("MY SAVE").size() + 1 + 19);  // name, separator, "YYYY-MM-DD hh:mm:ss"
    CHECK(rows[1].find("TESTSTADT") == std::string::npos);            // the name replaces the map's
    CHECK(rows[app::kModernSaveSlots - 1].find("TESTSTADT") != std::string::npos);  // unnamed: the map name
    CHECK(rows[1].find('\t') == std::string::npos);               // one text field, the thumbnail has room
    CHECK(rows[1].find(ui::kModernRowSep) != std::string::npos);  // name | date | value, laid out by the list
    // The slot's metadata: a name, the map and the equity.
    const auto meta = app::read_slot_meta(fx.root / "user" / "saves" / "SAV02");
    REQUIRE(meta.has_value());
    CHECK(meta->label == "MY SAVE");
    CHECK(meta->map_name == "TESTSTADT");
    CHECK(meta->company_value == a.session()->state().capital[sim::fiscal_column(a.session()->state().month)]);
    CHECK_FALSE(meta->saved_at.empty());
    // A save of the original's format has no metadata and still lists (and loads): the original's file set only.
    fs::remove(fx.root / "user" / "saves" / "SAV02" / "SLOT.JSON");
    CHECK(a.list_rows(ui::system_menu::save_game)[1].find("TESTSTADT") != std::string::npos);
    CHECK(a.load_slot(2));

    // Clicking a slot in the list asks for a name first; Esc leaves it unsaved.
    alt_key(a, 's');
    click(a, menu_item(2));
    REQUIRE(a.list_open());
    const fs::path slot3 = fx.root / "user" / "saves" / "SAV03";
    click(a, {ui::system_menu_slot_position(2).x + 70, 80 + 30 + 40});
    CHECK(a.window_name() == "text_input");
    CHECK_FALSE(fs::exists(slot3));
    click(a, {300, 200}, ui::Button::right);
    CHECK_FALSE(fs::exists(slot3));
}

// ---- The message log (#262)
// ------------------------------------------------------------------------------------------
namespace {

// A new game with the intro and the newspaper dismissed; `a` is on the map screen with nothing modal open.
void start_log_game(app::GameApp& a) {
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    for (int i = 0; i < 20 && a.modal_open(); ++i) {
        click(a, {300, 200});
    }
    REQUIRE(a.session() != nullptr);
    REQUIRE_FALSE(a.modal_open());
}

// news 1 (a message of the secretary), news 6 (a picture only), the loan reminder, a broker's message.
const sim::Events kLogEvents{{sim::EventKind::news, 1, 0},
                             {sim::EventKind::news, 6, 0},
                             {sim::EventKind::loan_reminder, 0, 0},
                             {sim::EventKind::market_message, 0x0B, 0x1F}};

// The filter button k of the open log window and list row `row` (canvas pixels).
render::Point log_filter_point(const app::LogWindow& w, int k) {
    return {w.rect().x + 16 + 116 * k + 50, w.rect().y + 28 + 10};
}
render::Point log_row_point(const app::LogWindow& w, int row) {
    return {w.rect().x + 40, w.rect().y + 58 + 16 * row + 8};
}

}  // namespace

TEST_CASE("message log (#262): news and messages are recorded with date, speaker and text", "[app][log][i262]") {
    for (const bool messages : {true, false}) {
        CAPTURE(messages);
        Fixture fx;
        secretary_texts(fx);
        app::Settings settings;
        settings.messages = messages;
        app::GameApp a(fx.resources(), fx.config(), settings);
        start_log_game(a);
        const app::MessageLog& log = a.session()->message_log();
        const std::size_t base = log.size();
        const std::size_t boxes = a.pending_messages();
        a.handle_events(kLogEvents);
        REQUIRE(log.size() == base + 4);
        CHECK(a.pending_messages() == boxes + (messages ? 3 : 0));  // the log never changes the boxes
        const sim::GameState& now = a.session()->state();
        const app::LogEntry& news = log.entries()[base];
        CHECK(news.kind == app::LogKind::news);
        CHECK(news.speaker == "SEKRETAER:");
        CHECK(news.text == "TEXT");
        CHECK(news.year == now.year);
        CHECK(news.month == now.month);
        CHECK(news.day == now.day);
        CHECK(news.hour == now.hour);
        CHECK_FALSE(news.site.has_value());
        const app::LogEntry& picture = log.entries()[base + 1];
        CHECK(picture.kind == app::LogKind::news);  // a picture-only event is named by the log
        CHECK(picture.news == 6);                   // the event id stays as the detail
        CHECK(picture.text == app::news_title(6, true));
        CHECK(picture.text.find("ZEITUNGSBILD") == std::string::npos);
        CHECK(log.entries()[base + 2].kind == app::LogKind::bank);
        CHECK(log.entries()[base + 3].kind == app::LogKind::stock);
    }
}

TEST_CASE("message log (#262): L opens the window, the filters and the scroll column work", "[app][log][i262]") {
    Fixture fx;
    secretary_texts(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_log_game(a);
    for (int i = 0; i < 12; ++i) {
        a.handle_events(kLogEvents);
    }
    const std::size_t entries = a.session()->message_log().size();
    press_key(a, {.key = ui::Key::character, .ch = 'l'});
    const app::LogWindow& w = a.message_log_window();
    REQUIRE(w.is_open());
    CHECK(a.modal_open());
    CHECK(w.line_count() >= entries);
    CHECK(w.scrolls());
    CHECK(w.top() == 0);
    a.wheel(0, -1, false, {300, 200});
    CHECK(w.top() == 1);
    press_key(a, {.key = ui::Key::end});
    CHECK(w.top() == w.line_count() - w.visible());
    press_key(a, {.key = ui::Key::home});
    CHECK(w.top() == 0);
    // Filters: news off removes the news entries, all off leaves nothing, bank only the 12 loan reminders.
    const std::size_t all = w.line_count();
    click(a, log_filter_point(w, 0));
    CHECK(w.filter() == (app::kLogAll & ~app::log_bit(app::LogKind::news)));
    CHECK(w.line_count() < all);
    for (const int k : {1, 2, 3, 4}) {
        click(a, log_filter_point(w, k));
    }
    CHECK(w.filter() == 0);
    CHECK(w.line_count() == 0);
    click(a, log_filter_point(w, 2));
    CHECK(w.filter() == app::log_bit(app::LogKind::bank));
    CHECK(w.line_count() == 12);
    // L closes it again, so does Esc.
    press_key(a, {.key = ui::Key::character, .ch = 'l'});
    CHECK_FALSE(w.is_open());
    press_key(a, {.key = ui::Key::character, .ch = 'l'});
    REQUIRE(w.is_open());
    press_key(a, {.key = ui::Key::escape});
    CHECK_FALSE(w.is_open());
}

TEST_CASE("message log (#345): the scroll thumb drags, the track pages, the wheel still scrolls",
          "[app][log][i345][scroll]") {
    Fixture fx;
    secretary_texts(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_log_game(a);
    for (int i = 0; i < 12; ++i) {
        a.handle_events(kLogEvents);
    }
    press_key(a, {.key = ui::Key::character, .ch = 'l'});
    const app::LogWindow& w = a.message_log_window();
    REQUIRE(w.is_open());
    REQUIRE(w.scrolls());
    const render::Rect r = w.rect();
    // The column (log_window.cpp): x 616 - 16 - 13, first row 58, the track between the two 21 px arrows.
    const std::int32_t x = r.x + app::LogWindow::kWidth - 16 - 13 + 6;
    const std::int32_t track_y = r.y + 58 + 21;
    const std::int32_t track_h = static_cast<std::int32_t>(w.visible()) * 16 - 42;
    const auto held = [&](render::Point p) {
        a.input().mouse_move(p);
        a.frame(0);
    };
    const std::size_t max_top = w.line_count() - w.visible();
    // A click on the track below the thumb pages down by one screen less a line; above it pages back up.
    a.input().mouse_move({x, track_y + track_h - 2});
    a.input().mouse_button(ui::Button::left, true);
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
    CHECK(w.top() == std::min(w.visible() - 1, max_top));
    a.input().mouse_move({x, track_y + 1});
    a.input().mouse_button(ui::Button::left, true);
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
    CHECK(w.top() == 0);
    // Grab the thumb (at the top) and pull it down: the content follows in proportion, also outside the window.
    a.input().mouse_move({x, track_y + 1});
    a.input().mouse_button(ui::Button::left, true);
    a.frame(0);
    held({x, track_y + track_h / 2});
    const std::size_t half = w.top();
    CHECK(half > 0);
    CHECK(half < max_top);
    const std::int32_t thumb_h = std::max<std::int32_t>(
        3, track_h * static_cast<std::int32_t>(w.visible()) / static_cast<std::int32_t>(w.line_count()));
    const std::int64_t range = track_h - thumb_h;
    CHECK(half ==
          static_cast<std::size_t>(((track_h / 2 - 1) * static_cast<std::int64_t>(max_top) + range / 2) / range));
    held({x + 400, track_y + track_h + 300});  // far outside: the end
    CHECK(w.top() == max_top);
    held({x, track_y - 200});  // above: back to the start
    CHECK(w.top() == 0);
    a.input().mouse_button(ui::Button::left, false);
    a.frame(0);
    held({x, track_y + track_h});  // released: the pointer no longer drags
    CHECK(w.top() == 0);
    a.wheel(0, -1, false, {300, 200});
    CHECK(w.top() == 1);
}

TEST_CASE("message log (#262): a click on an entry with a place jumps the map there", "[app][log][i262]") {
    Fixture fx;
    secretary_texts(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_log_game(a);
    a.handle_events(kLogEvents);  // the entries without a place are older
    a.session()->message_log().add({.year = 1,
                                    .month = 4,
                                    .day = 2,
                                    .hour = 9,
                                    .kind = app::LogKind::construction,
                                    .speaker = "BAUAMT:",
                                    .text = "NICHT GENUG MATERIAL",
                                    .site = app::LogSite{.x = 100, .y = 100, .level = 0}});
    const render::Camera before = a.camera();
    REQUIRE(a.open_message_log());
    const app::LogWindow& w = a.message_log_window();
    REQUIRE(w.line_at(0) != nullptr);
    CHECK(w.line_at(0)->first);
    click(a, log_row_point(w, 0));
    CHECK_FALSE(w.is_open());  // the jump closes the log
    a.frame(0);
    CHECK(a.camera().cell_x > before.cell_x);
    CHECK(a.camera().cell_y > before.cell_y);
}

TEST_CASE("message log (#262): an entry without a place stays put when clicked", "[app][log][i262]") {
    Fixture fx;
    secretary_texts(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_log_game(a);
    a.handle_events(kLogEvents);
    const render::Camera before = a.camera();
    REQUIRE(a.open_message_log());
    click(a, log_row_point(a.message_log_window(), 0));
    CHECK(a.message_log_window().is_open());
    CHECK(a.camera() == before);
}

TEST_CASE("message log (#262): it survives saving and loading, an old save loads with an empty log",
          "[app][log][i262]") {
    Fixture fx;
    secretary_texts(fx);
    {
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        start_log_game(a);
        a.handle_events(kLogEvents);
        a.session()->message_log().add({.year = 1,
                                        .month = 5,
                                        .day = 6,
                                        .hour = 7,
                                        .kind = app::LogKind::construction,
                                        .speaker = "BAUAMT:",
                                        .text = "ANLAGE ERRICHTET",
                                        .site = app::LogSite{.x = 40, .y = 50, .level = 3}});
        REQUIRE(a.save_slot(1));
        const std::deque<app::LogEntry> saved = a.session()->message_log().entries();
        app::GameApp b(fx.resources(), fx.config(), app::Settings{});
        b.set_canvas({640, 480});
        REQUIRE(b.load_slot(1));
        REQUIRE(b.session() != nullptr);
        CHECK(b.session()->message_log().entries() == saved);
        REQUIRE(b.session()->message_log().entries().back().site.has_value());
        CHECK(b.session()->message_log().entries().back().site->level == 3);
    }
    // A save without the key (made before the log existed, or in Classic): an empty log.
    {
        app::Settings classic;
        classic.extras.classic_canvas = true;
        app::GameApp c(fx.resources(), fx.config(), classic);
        start_log_game(c);
        c.handle_events(kLogEvents);
        REQUIRE(c.save_slot(2));
        app::GameApp d(fx.resources(), fx.config(), app::Settings{});
        d.set_canvas({640, 480});
        REQUIRE(d.load_slot(2));
        CHECK(d.session()->message_log().empty());
    }
}

TEST_CASE("message log (#262): Classic records nothing, saves no key and has no window", "[app][log][classic][i262]") {
    Fixture fx;
    secretary_texts(fx);
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp a(fx.resources(), fx.config(), classic);
    start_log_game(a);
    const std::size_t boxes = a.pending_messages();
    a.handle_events(kLogEvents);
    CHECK(a.session()->message_log().empty());
    CHECK(a.pending_messages() == boxes + 3);  // the boxes are the original's
    press_key(a, {.key = ui::Key::character, .ch = 'l'});
    CHECK_FALSE(a.message_log_window().is_open());
    CHECK_FALSE(a.open_message_log());
    REQUIRE(a.save_slot(1));
    const fs::path sidecar = fx.config().dirs.saves / "SAV01" / "OPENA4.JSON";
    REQUIRE(fs::exists(sidecar));
    const std::vector<std::uint8_t> bytes = read_bytes(sidecar);
    CHECK(std::string(bytes.begin(), bytes.end()).find("message_log") == std::string::npos);
}

TEST_CASE("message log (#262): recording changes neither the saved state nor the message buffer", "[app][log][i262]") {
    Fixture fx;
    secretary_texts(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_log_game(a);
    const fs::path root = fx.root / "log-hash";
    fs::create_directories(root);
    const std::string before = save_hash(*a.session(), root / "SAV01");
    a.handle_events(kLogEvents);
    REQUIRE_FALSE(a.session()->message_log().empty());
    const std::string after = save_hash(*a.session(), root / "SAV02");
    CHECK(after == before);  // AV.DAT and the other files: the sidecar alone holds the log
    // The same events in a game without a log (Classic) leave the same files.
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp c(fx.resources(), fx.config(), classic);
    start_log_game(c);
    c.handle_events(kLogEvents);
    CHECK(save_hash(*c.session(), root / "SAV03") == after);
}

// ---- Map overlays (#261) ----------------------------------------------------------------------------------------

TEST_CASE("map overlays (#261): O and the panel button cycle them in Modern", "[app][overlay]") {
    using render::OverlayKind;
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {960, 540});
    const auto press_o = [&] {
        a.key({.key = ui::Key::character, .ch = 'o'});
        a.frame(0);
    };
    CHECK(a.map_overlay().kind() == OverlayKind::none);
    const std::array expected{OverlayKind::land_value, OverlayKind::population, OverlayKind::demand,
                              OverlayKind::catchment,  OverlayKind::material,   OverlayKind::none};
    for (const OverlayKind k : expected) {
        press_o();
        CHECK(a.map_overlay().kind() == k);
    }
    // The panel button's event (--press overlay) steps the same cycle.
    a.press(app::code::overlay);
    CHECK(a.map_overlay().kind() == OverlayKind::land_value);
    a.press(app::code::overlay);
    CHECK(a.map_overlay().kind() == OverlayKind::population);
    CHECK(app::key_binding(app::KeyAction::map_overlay).modern_only);
    CHECK(app::key_rebindable(app::KeyAction::map_overlay));
}

// The panel's pixels inside `r`, to compare the square button between states.
std::vector<std::uint8_t> pixels_of(app::GameApp& a, render::Rect r) {
    std::vector<std::uint8_t> out;
    for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
            out.push_back(a.framebuffer().at({x, y}));
        }
    }
    return out;
}

namespace {

// O in every shown view (the key acts on the view under the pointer, #354).
void o_in_every_view(app::GameApp& a) {
    for (int w = 0; w < a.map_views(); ++w) {
        const render::Rect v = a.map_window_rect(w);
        a.input().mouse_move({v.x + v.w / 2, v.y + v.h / 2});
        a.frame(0);
        a.key({.key = ui::Key::character, .ch = 'o'});
        a.frame(0);
    }
}

}  // namespace

TEST_CASE("map overlays (#320): the square button shows an icon per overlay and is the original when off",
          "[app][overlay][button]") {
    using render::OverlayKind;
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1280, 720});
    a.frame(0);
    const render::Rect r = a.overlay_button_rect();
    const std::vector<std::uint8_t> vanilla = pixels_of(a, r);
    std::vector<std::vector<std::uint8_t>> seen;
    for (const OverlayKind k : {OverlayKind::land_value, OverlayKind::population, OverlayKind::demand,
                                OverlayKind::catchment, OverlayKind::material}) {
        a.key({.key = ui::Key::character, .ch = 'o'});
        a.frame(0);
        REQUIRE(a.map_overlay().kind() == k);
        const std::vector<std::uint8_t> icon = pixels_of(a, r);
        CHECK(icon != vanilla);
        for (const auto& other : seen) {
            CHECK(icon != other);  // every overlay has its own icon
        }
        seen.push_back(icon);
    }
    a.key({.key = ui::Key::character, .ch = 'o'});  // off: the original's pixels again
    a.frame(0);
    REQUIRE(a.map_overlay().kind() == OverlayKind::none);
    CHECK(pixels_of(a, r) == vanilla);
}

TEST_CASE("map overlays (#320): every state draws the v1 icon block (10 x 9 frame, 8 x 7 inside) at the right place",
          "[app][overlay][button]") {
    using render::OverlayKind;
    // '#' black, '.' the button's ground, 'x' a colour mark (any colour but the ground), the frame is black.
    struct Expect {
        OverlayKind kind;
        std::array<std::string_view, 7> rows;
    };
    const std::array<Expect, 5> expects{{
        {OverlayKind::land_value, {"........", ".##..#.#", ".#.#.###", ".#.#.#.#", ".#.#.#.#", ".##..#.#", "xxxxxxxx"}},
        {OverlayKind::population, {"........", ".....###", ".....#x#", "####.###", "#xx#.#x#", "####.###", "xxxxxxxx"}},
        {OverlayKind::demand, {"........", ".#...#..", "###.###.", ".#...#..", "#.#.#.#.", "########", "xxxxxxxx"}},
        {OverlayKind::catchment, {"........", "...###..", "..#...#.", "..#.xx#.", "..#...#.", "...###..", "xxxxxxxx"}},
        {OverlayKind::material, {"........", "........", "...##...", "..#xx#..", ".#xxxx#.", "########", "xxxxxxxx"}},
    }};
    for (const int views : {1, 3}) {
        INFO("views " << views);
        Fixture fx;
        add_panel_pictures(fx);
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        start_wide(a, views == 3 ? render::Size{1920, 1080} : render::Size{1280, 720});
        if (views == 3) {
            open_three(a);
        }
        a.frame(0);
        for (const Expect& e : expects) {
            o_in_every_view(a);
            REQUIRE(a.map_overlay().kind() == e.kind);
            for (int w = 0; w < views; ++w) {
                const render::Rect r = a.overlay_button_rect(w);
                const std::vector<std::uint8_t> px = pixels_of(a, r);
                const auto at = [&](int x, int y) { return px[static_cast<std::size_t>(y * r.w + x)]; };
                const std::uint8_t ground = at(3, 5);  // glyph pixel 0,0 is blank in every icon
                for (int y = 0; y < app::kOverlayFrameH; ++y) {
                    for (int x = 0; x < app::kOverlayFrameW; ++x) {
                        const bool border =
                            x == 0 || y == 0 || x == app::kOverlayFrameW - 1 || y == app::kOverlayFrameH - 1;
                        const std::uint8_t got = at(app::kOverlayFrameX + x, app::kOverlayFrameY + y);
                        if (border) {
                            CHECK(got == ui::colour::black);
                            continue;
                        }
                        const char want = e.rows[static_cast<std::size_t>(y - 1)][static_cast<std::size_t>(x - 1)];
                        INFO("pixel " << x << "," << y << " want " << want);
                        if (want == '#') {
                            CHECK(got == ui::colour::black);
                        } else if (want == '.') {
                            CHECK(got == ground);
                        } else {
                            CHECK(got != ground);
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("map overlays (#327): the square buttons of views 2 and 3 show the icon too, off is the original",
          "[app][overlay][button][triple]") {
    using render::OverlayKind;
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    open_three(a);
    REQUIRE(a.map_views() == 3);
    a.frame(0);
    std::vector<std::vector<std::uint8_t>> vanilla;
    for (int w = 0; w < 3; ++w) {
        vanilla.push_back(pixels_of(a, a.overlay_button_rect(w)));
    }
    std::vector<std::vector<std::uint8_t>> seen;
    for (const OverlayKind k : {OverlayKind::land_value, OverlayKind::population, OverlayKind::demand,
                                OverlayKind::catchment, OverlayKind::material}) {
        o_in_every_view(a);
        REQUIRE(a.map_overlay().kind() == k);
        const std::vector<std::uint8_t> first = pixels_of(a, a.overlay_button_rect(0));
        for (int w = 1; w < 3; ++w) {
            const std::vector<std::uint8_t> icon = pixels_of(a, a.overlay_button_rect(w));
            CHECK(icon != vanilla[static_cast<std::size_t>(w)]);
            CHECK(icon == first);  // one overlay for all views: the same icon
        }
        for (const auto& other : seen) {
            CHECK(first != other);
        }
        seen.push_back(first);
    }
    o_in_every_view(a);
    REQUIRE(a.map_overlay().kind() == OverlayKind::none);
    for (int w = 0; w < 3; ++w) {
        CHECK(pixels_of(a, a.overlay_button_rect(w)) == vanilla[static_cast<std::size_t>(w)]);
    }
}

TEST_CASE("map overlays (#392): the hover highlight keeps the icon as drawn", "[app][overlay][button][hover]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1280, 720});
    a.frame(0);
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.frame(0);
    REQUIRE(a.map_overlay().kind() != render::OverlayKind::none);
    const render::Rect r = a.overlay_button_rect();
    a.input().mouse_move({200, 300});
    a.frame(0);
    const std::vector<std::uint8_t> off = pixels_of(a, r);
    a.input().mouse_move({r.x + r.w / 2, r.y + r.h / 2});
    a.frame(0);
    const std::vector<std::uint8_t> on = pixels_of(a, r);
    CHECK(on != off);  // the face is highlighted
    // The icon pixels (inside the frame) are the same hovered and not.
    std::size_t same = 0;
    for (std::size_t i = 0; i < on.size(); ++i) {
        const std::int32_t x = static_cast<std::int32_t>(i) % r.w;
        const std::int32_t y = static_cast<std::int32_t>(i) / r.w;
        if (x >= 4 && x < r.w - 4 && y >= 4 && y < r.h - 4 && on[i] == off[i]) {
            ++same;
        }
    }
    CHECK(same > 20);
    a.input().mouse_move({200, 300});
    a.frame(0);
    CHECK(pixels_of(a, r) == off);
}

TEST_CASE("map overlays (#320): the square button opens a menu; a row switches and closes it",
          "[app][overlay][button]") {
    using render::OverlayKind;
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1280, 720});
    a.frame(0);
    const render::Rect r = a.overlay_button_rect();
    const std::vector<std::uint8_t> vanilla = pixels_of(a, r);
    click(a, {r.x + r.w / 2, r.y + r.h / 2});
    REQUIRE(a.window_open());
    CHECK(a.window_name() == "overlay_menu");
    CHECK(a.map_views() == 1);  // the button no longer splits or unsplits
    // A right click (Esc) closes it unchanged.
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
    CHECK_FALSE(a.window_open());
    CHECK(a.map_overlay().kind() == OverlayKind::none);
    a.input().mouse_move({200, 300});  // off the button: no hover mark
    a.frame(0);
    CHECK(pixels_of(a, r) == vanilla);
    // The key still cycles without the menu, and the icon follows.
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.frame(0);
    CHECK_FALSE(a.window_open());
    CHECK(a.map_overlay().kind() == OverlayKind::land_value);
    const std::vector<std::uint8_t> land = pixels_of(a, r);
    CHECK(land != vanilla);
    // Open again: the rows are 18 high from the menu's top; the demand row is the fourth (index 3).
    click(a, {r.x + r.w / 2, r.y + r.h / 2});
    REQUIRE(a.window_name() == "overlay_menu");
    const render::Point menu{1280 - 48 - 198, 282};  // left of the panel column, ending at the button
    click(a, {menu.x + 80, menu.y + 6 + 3 * 18 + 8});
    CHECK_FALSE(a.window_open());
    CHECK(a.map_overlay().kind() == OverlayKind::demand);
    CHECK(pixels_of(a, r) != land);
    CHECK(pixels_of(a, r) != vanilla);
    // OFF is the first row.
    click(a, {r.x + r.w / 2, r.y + r.h / 2});
    REQUIRE(a.window_name() == "overlay_menu");
    const render::Point menu2 = menu;
    click(a, {menu2.x + 80, menu2.y + 6 + 8});
    CHECK(a.map_overlay().kind() == OverlayKind::none);
    CHECK(pixels_of(a, r) == vanilla);
}

TEST_CASE("map overlays (#320): Classic keeps the original's square button", "[app][overlay][button][classic]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp a(fx.resources(), fx.config(), classic);
    start_wide(a, {640, 480});
    a.press(app::panel::dual_on);
    REQUIRE(a.dual_view());
    a.press(app::panel::dual_on);  // the original: only when off
    CHECK(a.dual_view());
    a.press(app::panel::dual_off);  // the square button still ends the dual view
    CHECK_FALSE(a.dual_view());
    CHECK_FALSE(a.window_open());
}

TEST_CASE("split views (#321): TEILEN toggles per view, the main view removes all", "[app][dual][triple][split]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    CHECK(a.map_views() == 1);
    a.press(app::panel::dual_on);  // main view: adds the second view
    a.frame(0);
    REQUIRE(a.map_views() == 2);
    a.press(app::panel::dual_on);  // main view again: removes it
    a.frame(0);
    CHECK(a.map_views() == 1);
    a.press(app::panel::dual_on);
    a.press(app::panel::split_left);  // TEILEN in the second view: a third
    a.frame(0);
    REQUIRE(a.map_views() == 3);
    a.press(app::panel::split_left);  // TEILEN in the second view again: removes the third
    a.frame(0);
    CHECK(a.map_views() == 2);
    a.press(app::panel::split_left);
    REQUIRE(a.map_views() == 3);
    a.press(app::panel::dual_on);  // the main view's TEILEN removes all others at once
    a.frame(0);
    CHECK(a.map_views() == 1);
    a.press(app::panel::dual_on);  // no memory of three: the next press adds a second view
    a.frame(0);
    CHECK(a.map_views() == 2);
    // The square buttons never split.
    a.press(app::panel::dual_off);
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
    CHECK(a.map_views() == 2);
}

namespace {

// Right edge of map window w's panel (window 0's panel ends at the canvas edge).
std::int32_t panel_right(app::GameApp& a, int w) {
    if (w == 0) {
        return a.framebuffer().width();
    }
    const render::Rect c = a.split_column(w);
    return c.x + c.w;
}

// A click at (dx, y) from the left edge of window w's right column (the 48 pixels with the pad and the buttons).
void click_column(app::GameApp& a, int w, std::int32_t dx, std::int32_t y) {
    click(a, {panel_right(a, w) - 48 + dx, y});
}

}  // namespace

TEST_CASE("split views (#336): the overlay button and its menu work in every view, menus stay on the screen",
          "[app][split][overlay]") {
    using render::OverlayKind;
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    open_three(a);
    REQUIRE(a.map_views() == 3);
    a.frame(0);
    for (const int w : {2, 1, 0}) {
        INFO("window " << w);
        const render::Rect r = a.overlay_button_rect(w);
        click(a, {r.x + r.w / 2, r.y + r.h / 2});
        REQUIRE(a.window_name() == "overlay_menu");
        CHECK(a.map_views() == 3);
        // The menu ends at the button, left of the panel column; its fourth row is the demand overlay.
        const std::int32_t x = panel_right(a, w) - 48 - 198;
        REQUIRE(x >= 0);
        click(a, {x + 80, 282 + 6 + 3 * 18 + 8});
        CHECK_FALSE(a.window_open());
        CHECK(a.map_overlay(w).kind() == OverlayKind::demand);
        click(a, {r.x + r.w / 2, r.y + r.h / 2});
        REQUIRE(a.window_name() == "overlay_menu");
        click(a, {x + 80, 282 + 6 + 8});  // OFF
        CHECK(a.map_overlay(w).kind() == OverlayKind::none);
    }
}

TEST_CASE("split views (#354): every view keeps its own overlay, tint and icon; O acts on the view under the pointer",
          "[app][split][overlay]") {
    using render::OverlayKind;
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    open_three(a);
    REQUIRE(a.map_views() == 3);
    a.frame(0);
    const std::array<render::Rect, 3> btn{a.overlay_button_rect(0), a.overlay_button_rect(1), a.overlay_button_rect(2)};
    const std::vector<std::uint8_t> vanilla1 = pixels_of(a, btn[1]);
    const std::array<OverlayKind, 3> kinds{OverlayKind::land_value, OverlayKind::demand, OverlayKind::none};
    // O acts on the view under the pointer (demand = four presses in view 1, land value = one in window 0).
    const auto centre = [&](int w) {
        const render::Rect v = a.map_window_rect(w);
        return render::Point{v.x + v.w / 2, v.y + v.h / 2};
    };
    a.input().mouse_move(centre(1));
    a.frame(0);
    for (int i = 0; i < 3; ++i) {
        a.key({.key = ui::Key::character, .ch = 'o'});
    }
    a.frame(0);
    CHECK(a.map_overlay(1).kind() == OverlayKind::demand);
    CHECK(a.map_overlay(0).kind() == OverlayKind::none);  // only view 2 changed
    CHECK(a.map_overlay(2).kind() == OverlayKind::none);
    a.input().mouse_move(centre(0));
    a.frame(0);
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.frame(0);
    CHECK(a.map_overlay(0).kind() == kinds[0]);
    CHECK(a.map_overlay(1).kind() == kinds[1]);
    CHECK(a.map_overlay(2).kind() == kinds[2]);
    // Each button shows its own icon.
    CHECK(pixels_of(a, btn[0]) != pixels_of(a, btn[1]));
    CHECK(pixels_of(a, btn[1]) != vanilla1);
    // The pointer outside every view (on the panel): the key acts on view 1 (window 0).
    a.input().mouse_move({btn[0].x + 2, btn[0].y - 60});
    a.frame(0);
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.frame(0);
    CHECK(a.map_overlay(0).kind() == OverlayKind::population);
    CHECK(a.map_overlay(1).kind() == OverlayKind::demand);
}

TEST_CASE(
    "split views (#354): the menu of a view changes only that view; closing the split keeps the main view's overlay",
    "[app][split][overlay]") {
    using render::OverlayKind;
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    a.frame(0);
    a.input().mouse_move({600, 300});
    a.frame(0);
    a.key({.key = ui::Key::character, .ch = 'o'});  // main view: land value
    a.frame(0);
    a.press(app::panel::dual_on);
    a.frame(0);
    REQUIRE(a.map_views() == 2);
    CHECK(a.map_overlay(1).kind() == OverlayKind::land_value);  // the new view starts with the main view's overlay
    const render::Rect r = a.overlay_button_rect(1);
    click(a, {r.x + r.w / 2, r.y + r.h / 2});
    REQUIRE(a.window_name() == "overlay_menu");
    const std::int32_t x = panel_right(a, 1) - 48 - 198;
    click(a, {x + 80, 282 + 6 + 3 * 18 + 8});  // demand
    CHECK(a.map_overlay(1).kind() == OverlayKind::demand);
    CHECK(a.map_overlay(0).kind() == OverlayKind::land_value);
    a.press(app::panel::dual_on);  // TEILEN in the main view removes the others
    a.frame(0);
    REQUIRE(a.map_views() == 1);
    CHECK(a.map_overlay(0).kind() == OverlayKind::land_value);
}

TEST_CASE("map overlays (#355): the legend shows only while the pointer is on the button of a view with an overlay",
          "[app][split][overlay][legend]") {
    using render::OverlayKind;
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    a.frame(0);
    const auto over = [&](int w) {
        const render::Rect r = a.overlay_button_rect(w);
        a.input().mouse_move({r.x + r.w / 2, r.y + r.h / 2});
        a.frame(0);
        a.frame(0);
    };
    a.input().mouse_move({600, 300});
    a.frame(0);
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.frame(0);
    CHECK(a.overlay_legend_view() == -1);  // overlay on, pointer elsewhere: no legend
    over(0);
    CHECK(a.overlay_legend_view() == 0);
    const render::Rect box = a.overlay_legend_rect();
    CHECK_FALSE(box.empty());
    CHECK(render::intersect(box, a.overlay_button_rect(0)).empty());
    a.input().mouse_move({600, 300});
    a.frame(0);
    a.frame(0);
    CHECK(a.overlay_legend_view() == -1);
    // Off: no legend on the button.
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.frame(0);
    REQUIRE(a.map_overlay(0).kind() == OverlayKind::none);
    over(0);
    CHECK(a.overlay_legend_view() == -1);
    // Per view: view 2 has an overlay, view 1 has none.
    a.input().mouse_move({600, 300});
    a.press(app::panel::dual_on);
    a.frame(0);
    REQUIRE(a.map_views() == 2);
    a.input().mouse_move({a.map_window_rect(1).x + 50, 300});
    a.frame(0);
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.frame(0);
    REQUIRE(a.map_overlay(1).active());
    REQUIRE_FALSE(a.map_overlay(0).active());
    over(0);
    CHECK(a.overlay_legend_view() == -1);
    over(1);
    CHECK(a.overlay_legend_view() == 1);
    CHECK(a.map_window_rect(1).contains({a.overlay_legend_rect().x, a.overlay_legend_rect().y}));
}

TEST_CASE("map overlays (#388): every view of a dual and a triple split shows its legend on its own button",
          "[app][split][overlay][legend]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    a.frame(0);
    a.press(app::panel::dual_on);
    a.frame(0);
    REQUIRE(a.map_views() == 2);
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1) {
            a.press(app::panel::split_left);
            a.frame(0);
            REQUIRE(a.map_views() == 3);
        }
        for (int w = 0; w < a.map_views(); ++w) {  // an overlay per view, set with the pointer in the view
            const render::Rect r = a.map_window_rect(w);
            a.input().mouse_move({r.x + 20, 200});
            a.frame(0);
            if (!a.map_overlay(w).active()) {
                a.key({.key = ui::Key::character, .ch = 'o'});
                a.frame(0);
            }
            REQUIRE(a.map_overlay(w).active());
        }
        for (int w = 0; w < a.map_views(); ++w) {
            const render::Rect b = a.overlay_button_rect(w);
            a.input().mouse_move({b.x + b.w / 2, b.y + b.h / 2});
            a.frame(0);
            a.frame(0);
            INFO("pass " << pass << " view " << w);
            CHECK(a.overlay_legend_view() == w);
            const render::Rect box = a.overlay_legend_rect();
            const render::Rect win = a.map_window_rect(w);
            CHECK_FALSE(box.empty());
            CHECK(render::intersect(box, win) == box);  // inside its own view
        }
    }
}

TEST_CASE("map overlays (#384): the legend is gone when the overlay menu opens and does not come back behind it",
          "[app][overlay][legend]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1280, 720});
    a.frame(0);
    a.input().mouse_move({300, 200});
    a.frame(0);
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.frame(0);
    const render::Rect r = a.overlay_button_rect();
    a.input().mouse_move({r.x + r.w / 2, r.y + r.h / 2});
    a.frame(0);
    a.frame(0);
    REQUIRE(a.overlay_legend_view() == 0);
    const render::Rect box = a.overlay_legend_rect();
    REQUIRE_FALSE(box.empty());
    click(a, {r.x + r.w / 2, r.y + r.h / 2});
    REQUIRE(a.window_name() == "overlay_menu");
    CHECK(a.overlay_legend_view() == -1);
    a.frame(0);
    CHECK(a.overlay_legend_view() == -1);
    // Closed again (pointer away): no legend; hovering the button shows it again (the pixels are checked headless).
    a.input().key({.key = ui::Key::escape});
    a.frame(0);
    a.input().mouse_move({300, 200});
    a.frame(0);
    a.frame(0);
    REQUIRE_FALSE(a.window_open());
    CHECK(a.overlay_legend_view() == -1);
    a.input().mouse_move({r.x + r.w / 2, r.y + r.h / 2});
    a.frame(0);
    a.frame(0);
    CHECK(a.overlay_legend_view() == 0);  // hovering the button again shows it
}

TEST_CASE("map overlays (#355): the legend keeps clear of an open sales bar and a tool window",
          "[app][overlay][legend]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1280, 720});
    a.frame(0);
    a.input().mouse_move({300, 200});
    a.frame(0);
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.frame(0);
    alt_key(a, '4');  // Umsatz
    a.frame(0);
    a.open_game_window("tool_port");
    a.frame(0);
    const render::Rect r = a.overlay_button_rect(0);
    a.input().mouse_move({r.x + r.w / 2, r.y + r.h / 2});
    a.frame(0);
    a.frame(0);
    REQUIRE(a.overlay_legend_view() == 0);
    const render::Rect box = a.overlay_legend_rect();
    REQUIRE_FALSE(box.empty());
    CHECK(render::intersect(box, a.map_window_rect(0)) == box);  // inside the view
    for (const render::Rect& w : a.open_window_rects()) {
        INFO("window " << w.x << "," << w.y << " " << w.w << "x" << w.h);
        CHECK(render::intersect(box, w).empty());
    }
}

TEST_CASE("split views (#336): Alt + wheel steps the level of the view under the mouse, the level button is per view",
          "[app][split][level]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    open_three(a);
    REQUIRE(a.map_views() == 3);
    a.frame(0);
    a.set_alt_held(true);
    for (const int w : {2, 1, 0}) {
        INFO("window " << w);
        const render::Rect r = a.map_window_rect(w);
        a.wheel(0, -1, false, {r.x + r.w / 2, 300});
        CHECK(a.map_window(w).level == 14);
        CHECK(a.level_peek_shown());
        for (int other = 0; other < 3; ++other) {
            if (other != w) {
                const bool done = other > w;  // views before this one in the loop (2, 1, 0 order) stay stepped
                CHECK(a.map_window(other).level == (done ? 14 : 15));
            }
        }
        a.set_alt_held(false);
        CHECK_FALSE(a.level_peek_shown());
        a.set_alt_held(true);
    }
    a.set_alt_held(false);
    // The EBENE button of each panel opens the level window beside that panel, inside the screen.
    for (const int w : {2, 1, 0}) {
        INFO("window " << w);
        click_column(a, w, 14, 402);
        CHECK(a.window_name() == "view_level");
        a.input().key({.key = ui::Key::escape});
        a.frame(0);
        CHECK_FALSE(a.window_open());
    }
}

TEST_CASE("split views (#347, #346): the level window follows the view under the mouse and leaves no remnant",
          "[app][split][level]") {
    Fixture fx;
    add_panel_pictures(fx);
    const std::vector<std::vector<int>> runs{{1}, {2, 1}, {1, 2}, {1, 1}, {0, 2, 1, 2}};
    for (const auto& seq : runs) {
        std::string name;
        for (const int w : seq) {
            name += std::to_string(w);
        }
        INFO("sequence " << name);
        app::GameApp a(fx.resources(), fx.config(), app::Settings{});
        app::GameApp ref(fx.resources(), fx.config(), app::Settings{});
        for (app::GameApp* g : {&a, &ref}) {
            start_wide(*g, {1920, 1080});
            open_three(*g);
            g->frame(0);
        }
        REQUIRE(a.map_views() == 3);
        a.set_alt_held(true);
        std::vector<int> at;
        for (const int w : seq) {
            const render::Rect r = a.map_window_rect(w);
            a.wheel(0, -1, false, {r.x + r.w / 2, 300});
            a.frame(0);
            REQUIRE(a.level_peek_shown());
            at.push_back(a.level_peek_at().x);
        }
        for (std::size_t i = 0; i < seq.size(); ++i) {
            for (std::size_t j = 0; j < i; ++j) {
                CHECK((seq[i] == seq[j]) == (at[i] == at[j]));  // #347: one window place per view
            }
        }
        a.set_alt_held(false);
        a.frame(0);
        CHECK_FALSE(a.level_peek_shown());
        // The same level steps without Alt held between them: no part of the window may stay (#346).
        for (const int w : seq) {
            ref.set_alt_held(true);
            const render::Rect r = ref.map_window_rect(w);
            ref.wheel(0, -1, false, {r.x + r.w / 2, 300});
            ref.set_alt_held(false);
            ref.frame(0);
        }
        const auto pa = frame_pixels(a);
        const auto pr = frame_pixels(ref);
        int x0 = 99999;
        int y0 = 99999;
        int x1 = -1;
        int y1 = -1;
        int n = 0;
        const int w = a.framebuffer().width();
        for (std::size_t i = 0; i < pa.size(); ++i) {
            if (pa[i] != pr[i]) {
                const int x = static_cast<int>(i) % w;
                const int y = static_cast<int>(i) / w;
                ++n;
                x0 = std::min(x0, x);
                x1 = std::max(x1, x);
                y0 = std::min(y0, y);
                y1 = std::max(y1, y);
            }
        }
        INFO("pixels differing " << n << ", box " << x0 << ',' << y0 << ' ' << x1 << ',' << y1);
        CHECK(n == 0);
    }
}

TEST_CASE("split views (#336): the BMP button, movement index, stage and satellite boxes work in every view",
          "[app][split][panel]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_wide(a, {1920, 1080});
    open_three(a);
    REQUIRE(a.map_views() == 3);
    a.frame(0);
    for (const int w : {2, 1, 0}) {
        INFO("window " << w);
        // BMP (x 6..40, y 329..343): the export window opens left of this panel's column.
        click_column(a, w, 23, 336);
        REQUIRE(has_window(a, "bmp_export"));
        const std::int32_t x = panel_right(a, w) - 48 - 152;
        click(a, {x + 75 + 3, 232 + 34 + 3});  // ABBRECHEN
        CHECK_FALSE(has_window(a, "bmp_export"));
        // Movement index + (x 6..21, y 280..294).
        const int before = a.map_window(w).step;
        click_column(a, w, 13, 287);
        CHECK(a.map_window(w).step == before + 1);
        for (int other = 0; other < 3; ++other) {
            if (other != w) {
                CHECK(a.map_window(other).step == (other > w ? 2 : 1));
            }
        }
        // The SATELLIT toggle (x_sat + 2..16, y 45..130) of this panel only.
        const std::array<int, 3> stages{a.map_window(0).stage, a.map_window(1).stage, a.map_window(2).stage};
        const std::int32_t x_sat = panel_right(a, w) - ui::satellite_panel_width(stages[static_cast<std::size_t>(w)]);
        click(a, {x_sat + 8, 80});
        CHECK(a.map_window(w).stage != stages[static_cast<std::size_t>(w)]);
        for (int other = 0; other < 3; ++other) {
            if (other != w) {
                CHECK(a.map_window(other).stage == stages[static_cast<std::size_t>(other)]);
            }
        }
        // The panel changed its width: the next view's columns moved, so re-read nothing and stop after one toggle.
        click(a, {panel_right(a, w) - ui::satellite_panel_width(a.map_window(w).stage) + 8, 80});
        CHECK(a.map_window(w).stage == stages[static_cast<std::size_t>(w)]);
        REQUIRE(a.map_views() == 3);
    }
}

TEST_CASE("split views (#336): Classic has no BMP box in the second view", "[app][split][classic]") {
    Fixture fx;
    add_panel_pictures(fx);
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp a(fx.resources(), fx.config(), classic);
    start_wide(a, {640, 480});
    a.press(app::panel::dual_on);
    REQUIRE(a.dual_view());
    a.frame(0);
    const render::Rect c = a.split_column(1);
    click(a, {c.x + c.w - 48 + 23, 336});
    CHECK_FALSE(has_window(a, "bmp_export"));
    CHECK(a.map_window(1).step == 1);
}

TEST_CASE("map overlays (#261): the key is rebindable", "[app][overlay][keys]") {
    app::Settings settings;
    settings.key_overrides = {{"map_overlay", "p"}};
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), settings);
    start_wide(a, {960, 540});
    a.key({.key = ui::Key::character, .ch = 'o'});
    a.frame(0);
    CHECK(a.map_overlay().kind() == render::OverlayKind::none);  // the default key is free now
    a.key({.key = ui::Key::character, .ch = 'p'});
    a.frame(0);
    CHECK(a.map_overlay().kind() == render::OverlayKind::land_value);
    CHECK(app::key_label(app::KeyAction::map_overlay, app::Language::en) == "P");
}

TEST_CASE("map overlays (#261): Classic is unchanged", "[app][overlay][classic]") {
    app::Settings settings;
    settings.extras.classic_canvas = true;
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), settings);
    start_wide(a, {640, 480});
    a.frame(0);
    const render::Framebuffer8 before = a.framebuffer();
    for (int i = 0; i < 3; ++i) {
        a.key({.key = ui::Key::character, .ch = 'o'});
        a.press(app::code::overlay);
        a.frame(0);
    }
    CHECK(a.map_overlay().kind() == render::OverlayKind::none);
    CHECK(std::ranges::equal(a.framebuffer().pixels(), before.pixels()));  // not a pixel differs
    CHECK_FALSE(a.map_overlay().active());
    CHECK(a.map_overlay().computations() == 0);
}

TEST_CASE("map overlays (#261): the levels are recomputed once per game hour, not per frame", "[app][overlay]") {
    const fs::path root = temp_dir("overlay_hour");
    const fs::path map = write_map(root);
    auto s = app::GameSession::new_game(map, 1, nullptr);
    REQUIRE(s != nullptr);
    app::MapOverlay overlay;
    CHECK_FALSE(overlay.refresh(*s, std::nullopt));  // off: nothing to compute
    overlay.set_kind(render::OverlayKind::demand);
    CHECK(overlay.refresh(*s, std::nullopt));
    for (int i = 0; i < 50; ++i) {
        CHECK_FALSE(overlay.refresh(*s, std::nullopt));
    }
    CHECK(overlay.computations() == 1);
    s->state().hour = static_cast<std::uint16_t>((s->state().hour + 1) % 24);
    CHECK(overlay.refresh(*s, std::nullopt));  // a new hour
    CHECK(overlay.computations() == 2);
    // The chosen station matters to the catchment overlay only.
    overlay.set_kind(render::OverlayKind::catchment);
    CHECK(overlay.refresh(*s, std::nullopt));
    CHECK_FALSE(overlay.refresh(*s, std::nullopt));
    CHECK(overlay.refresh(*s, app::StationRef{.bus = false, .index = 3}));
    CHECK(overlay.station_picked());
    CHECK_FALSE(overlay.refresh(*s, app::StationRef{.bus = false, .index = 3}));
    // Another overlay keeps its levels when only the (unused) station differs.
    overlay.set_kind(render::OverlayKind::land_value);
    CHECK(overlay.refresh(*s, app::StationRef{.bus = false, .index = 1}));
    CHECK_FALSE(overlay.refresh(*s, app::StationRef{.bus = true, .index = 2}));
}

TEST_CASE("insight windows (#385): the hints name the edition's money, not always DM", "[app][insights]") {
    using app::InsightKind;
    using sim::Currency;
    const auto joined = [](InsightKind k, app::Language l, Currency c) {
        std::string all;
        for (const std::string& line : app::insight_hint_lines(k, l, c)) {
            all += line + '\n';
        }
        return all;
    };
    for (const InsightKind k : {InsightKind::vehicles, InsightKind::history}) {
        CHECK(joined(k, app::Language::de, Currency::dm).find("IN DM") != std::string::npos);
        CHECK(joined(k, app::Language::en, Currency::dm).find("IN DM") != std::string::npos);
        const std::string gbp = joined(k, app::Language::en, Currency::gbp);
        CHECK(gbp.find("DM") == std::string::npos);
        CHECK(gbp.find("IN POUNDS") != std::string::npos);
        const std::string usd = joined(k, app::Language::en, Currency::usd);
        CHECK(usd.find("DM") == std::string::npos);
        CHECK(usd.find("IN DOLLARS") != std::string::npos);
        CHECK(joined(k, app::Language::de, Currency::gbp).find("IN PFUND") != std::string::npos);
    }
}

TEST_CASE("insight windows (#264): V, T and G open the lists and the graph; digits sort or choose, Esc closes",
          "[app][insights]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map(a);
    REQUIRE(a.session()->rules().modern_construction);
    a.frame(1'000'000);  // a few ticks: the first monthly sample

    press_key(a, {.key = ui::Key::character, .ch = 'v'});
    REQUIRE(a.insight().is_open());
    CHECK(a.insight().kind() == app::InsightKind::vehicles);
    CHECK(a.modal_open());
    CHECK(a.insight().rect().h <= 600 - 32);
    CHECK(a.insight().sort_column() == 0);
    press_key(a, {.key = ui::Key::character, .ch = '4'});  // profit: first press ascending
    CHECK(a.insight().sort_column() == 3);
    CHECK_FALSE(a.insight().sort_descending());
    press_key(a, {.key = ui::Key::character, .ch = '4'});
    CHECK(a.insight().sort_descending());
    press_key(a, {.key = ui::Key::character, .ch = 'v'});  // the opening key closes again
    CHECK_FALSE(a.insight().is_open());
    CHECK_FALSE(a.modal_open());

    press_key(a, {.key = ui::Key::character, .ch = 't'});
    REQUIRE(a.insight().is_open());
    CHECK(a.insight().kind() == app::InsightKind::stations);
    press_key(a, {.key = ui::Key::character, .ch = '7'});  // only 6 columns: ignored
    CHECK(a.insight().sort_column() == 0);
    press_key(a, {.key = ui::Key::escape});
    CHECK_FALSE(a.insight().is_open());

    press_key(a, {.key = ui::Key::character, .ch = 'g'});
    REQUIRE(a.insight().is_open());
    CHECK(a.insight().kind() == app::InsightKind::history);
    CHECK(a.insight().series() == app::HistorySeries::cash);
    press_key(a, {.key = ui::Key::character, .ch = '3'});
    CHECK(a.insight().series() == app::HistorySeries::population);
    press_key(a, {.key = ui::Key::character, .ch = '6'});
    CHECK(a.insight().range() == app::HistoryRange::years_5);
    click(a,
          {a.insight().rect().x + a.insight().rect().w - 40, a.insight().rect().y + a.insight().rect().h - 20});  // OK
    CHECK_FALSE(a.insight().is_open());

    // The System menu's rows (--press codes) and a right click.
    a.press(ui::system_menu::station_list);
    REQUIRE(a.insight().is_open());
    CHECK(a.insight().kind() == app::InsightKind::stations);
    click(a, {a.insight().rect().x + 200, a.insight().rect().y + 100}, ui::Button::right);
    CHECK_FALSE(a.insight().is_open());
    a.press(app::code::history_graph);
    CHECK(a.insight().is_open());
    a.press(app::code::vehicle_list);  // another window replaces it
    CHECK(a.insight().kind() == app::InsightKind::vehicles);
    press_key(a, {.key = ui::Key::del});
    CHECK_FALSE(a.insight().is_open());
}

TEST_CASE(
    "INFORMATION menu (#314, #315): the log and the lists are its buttons, the key I opens it, Classic keeps three",
    "[app][info][i314][i315]") {
    namespace sm = ui::system_menu;
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    a.set_canvas({640, 480});
    REQUIRE(a.new_game(0));
    a.frame(0);
    const auto button = [&](int row) {
        const render::Point at = ui::system_menu_slot_position(kMapInfoRow, 248);
        return render::Point{at.x + 20, at.y + 28 + 19 * row + 5};
    };
    // The key I opens the menu, and I again closes it (#315).
    press_key(a, {.key = ui::Key::character, .ch = 'i'});
    REQUIRE(a.window_name() == "info");
    press_key(a, {.key = ui::Key::character, .ch = 'i'});
    CHECK_FALSE(a.window_open());
    // Each further button opens its window and closes the menu (#314).
    struct Entry {
        int row;
        bool log;
        app::InsightKind kind;
    };
    for (const Entry e : {Entry{3, true, app::InsightKind::vehicles}, Entry{4, false, app::InsightKind::vehicles},
                          Entry{5, false, app::InsightKind::stations}, Entry{6, false, app::InsightKind::history}}) {
        a.press(sm::info);
        REQUIRE(a.window_name() == "info");
        click(a, button(e.row));
        for (int i = 0; i < 3; ++i) {
            a.frame(0);
        }
        CHECK_FALSE(a.window_open());
        if (e.log) {
            CHECK(a.message_log_window().is_open());
            press_key(a, {.key = ui::Key::escape});
            CHECK_FALSE(a.message_log_window().is_open());
        } else {
            REQUIRE(a.insight().is_open());
            CHECK(a.insight().kind() == e.kind);
            press_key(a, {.key = ui::Key::escape});
            CHECK_FALSE(a.insight().is_open());
        }
    }
    // The System menu no longer carries the lists, and Optionen no longer the log.
    a.press(sm::info);
    REQUIRE(a.window_name() == "info");
    click(a, button(0));  // GESAMTPLAN still opens its page
    CHECK(a.window_name() == "info");

    // Classic: the original's three buttons, no key.
    Fixture fc("info-classic");
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp c(fc.resources(), fc.config(), classic);
    c.set_canvas({640, 480});
    REQUIRE(c.new_game(0));
    c.frame(0);
    press_key(c, {.key = ui::Key::character, .ch = 'i'});
    CHECK_FALSE(c.window_open());
    c.press(sm::info);
    REQUIRE(c.window_name() == "info");
    const render::Point at = ui::system_menu_slot_position(kMapInfoRow, 248);
    click(c, {at.x + 20, at.y + 28 + 19 * 3 + 5});  // where the log would be
    CHECK(c.window_name() == "info");
    CHECK_FALSE(c.message_log_window().is_open());
}

TEST_CASE("insight windows (#264): the keys are rebindable, Classic has none", "[app][insights][keys]") {
    Fixture fx;
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map(a);
    app::KeyOverrideMap keys;
    REQUIRE(app::rebind_key(keys, app::KeyAction::vehicle_list, {.key = ui::Key::character, .ch = 'x'}).result ==
            app::RebindResult::ok);
    press_key(a, {.key = ui::Key::character, .ch = 'v'});
    CHECK_FALSE(a.insight().is_open());
    press_key(a, {.key = ui::Key::character, .ch = 'x'});
    CHECK(a.insight().is_open());
    press_key(a, {.key = ui::Key::escape});
    app::reset_all_keys(keys);

    Fixture fc("insight-classic");
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp c(fc.resources(), fc.config(), classic);
    c.set_canvas({640, 480});
    click(c, menu_item(0));
    click(c, {240 + 70, 32 + 30});
    REQUIRE(c.screen() == app::Screen::map);
    c.frame(0);
    for (const char ch : {'v', 't', 'g'}) {
        press_key(c, {.key = ui::Key::character, .ch = ch});
        CHECK_FALSE(c.insight().is_open());
    }
    CHECK_FALSE(c.open_insight(app::InsightKind::vehicles));
    c.press(ui::system_menu::vehicle_list);
    CHECK_FALSE(c.insight().is_open());
    CHECK(c.session()->insights().empty());
}

TEST_CASE("Optionen: AUTO-PAUSE, COLOUR-BLIND MODE and LANGUAGE PACK buttons (#267, #269)",
          "[app][options][i267][i269]") {
    Fixture fx;
    app::AppConfig config = fx.config();
    REQUIRE(app::ensure_user_dirs(config.dirs, nullptr));
    std::ofstream(config.dirs.languages / "fr.txt")
        << "pack.language = fr\npack.name = Francais\noptions = OPTIONS FR\n\n";
    std::ofstream(config.dirs.languages / "pl.txt")
        << "pack.language = pl\npack.name = Polski\noptions = OPTIONS PL\n\n";
    app::GameApp a(fx.resources(), config, app::Settings{});
    a.set_canvas(kTitle);
    open_options_at_end(a);
    const render::Point o = opt_origin(kTitle);
    const std::int32_t end = opt_end(kTitle);
    CHECK_FALSE(a.settings().extras.auto_pause_messages);
    click(a, opt_at(o, app::kOptionsAutoPause, end));
    CHECK(a.settings().extras.auto_pause_messages);
    click(a, opt_at(o, app::kOptionsAutoPause, end));
    CHECK_FALSE(a.settings().extras.auto_pause_messages);
    CHECK_FALSE(render::overlay_colour_blind());
    click(a, opt_at(o, app::kOptionsColourBlind, end));
    CHECK(a.settings().extras.colour_blind);
    CHECK(render::overlay_colour_blind());
    CHECK_FALSE(a.settings().extras.larger_text);
    click(a, opt_at(o, app::kOptionsLargerText, end));
    CHECK(a.settings().extras.larger_text);
    click(a, opt_at(o, app::kOptionsLargerText, end));
    CHECK_FALSE(a.settings().extras.larger_text);
    // The pack steps through the files found: none -> fr -> pl -> none; the texts follow, the rest stays built in.
    CHECK(app::text(app::Text::options, app::Language::en) == "OPTIONS");
    click(a, opt_at(o, app::kOptionsLanguagePack, end));
    CHECK(a.settings().language_pack == "fr");
    CHECK(app::text(app::Text::options, app::Language::en) == "OPTIONS FR");
    CHECK(app::text(app::Text::close, app::Language::en) == "CLOSE");
    click(a, opt_at(o, app::kOptionsLanguagePack, end));
    CHECK(a.settings().language_pack == "pl");
    CHECK(app::text(app::Text::options, app::Language::en) == "OPTIONS PL");
    click(a, opt_at(o, app::kOptionsLanguagePack, end));
    CHECK(a.settings().language_pack.empty());
    CHECK(app::text(app::Text::options, app::Language::en) == "OPTIONS");
}

TEST_CASE("larger text (#286): a dialog that fits is enlarged by two, Classic and the option off never",
          "[app][i286]") {
    const auto run = [](bool on, bool classic, render::Size canvas) {
        Fixture fx;
        app::Settings s;
        s.extras.larger_text = on;
        s.extras.classic_canvas = classic;
        app::GameApp a(fx.resources(), fx.config(), s);
        start_map(a);
        a.set_canvas(canvas);
        a.frame(0);
        CHECK_FALSE(a.dialog_zoom());  // no dialog: nothing to enlarge
        REQUIRE(a.open_game_window("report"));
        a.frame(0);
        return a.dialog_zoom();
    };
    const auto zoom = run(true, false, {1920, 1080});
    REQUIRE(zoom);
    CHECK(zoom->k == 2);
    CHECK(zoom->dest.w == 2 * zoom->source.w);
    CHECK(zoom->dest.h == 2 * zoom->source.h);
    CHECK(zoom->dest.x >= 0);
    CHECK(zoom->dest.y >= 0);
    CHECK(zoom->dest.x + zoom->dest.w <= 1920);
    CHECK(zoom->dest.y + zoom->dest.h <= 1080);
    CHECK_FALSE(run(false, false, {1920, 1080}));  // off by default
    CHECK_FALSE(run(true, true, {1920, 1080}));    // Classic: pixel-identical, never enlarged
    CHECK_FALSE(run(true, false, {800, 600}));     // too large enlarged for this canvas: it stays as it is
}

TEST_CASE("larger text (#286): the canvas is the same with the option on until a dialog is enlarged",
          "[app][i286][classic]") {
    // Classic is untouched: the same frames with the option stored on and off.
    std::vector<std::vector<std::uint8_t>> frames;
    for (const bool on : {false, true}) {
        Fixture fx;
        app::Settings s;
        s.extras.classic_canvas = true;
        s.extras.larger_text = on;
        app::GameApp a(fx.resources(), fx.config(), s);
        a.set_canvas({640, 480});
        a.frame(0);
        frames.push_back(snapshot(a));
        click(a, menu_item(0));
        a.frame(0);
        frames.push_back(snapshot(a));
        CHECK_FALSE(a.dialog_zoom());
    }
    CHECK(frames[0] == frames[2]);
    CHECK(frames[1] == frames[3]);
}

TEST_CASE("accessibility (#267, #269): Classic ignores the pack and the colours", "[app][classic][i267][i269]") {
    Fixture fx;
    app::AppConfig config = fx.config();
    REQUIRE(app::ensure_user_dirs(config.dirs, nullptr));
    std::ofstream(config.dirs.languages / "fr.txt") << "pack.language = fr\noptions = OPTIONS FR\n\n";
    secretary_texts(fx);
    app::Settings classic;
    classic.extras.classic_canvas = true;
    classic.extras.colour_blind = true;
    classic.extras.auto_pause_messages = true;
    classic.language_pack = "fr";
    {
        app::GameApp a(fx.resources(), config, classic);
        CHECK(app::text(app::Text::options, app::Language::en) == "OPTIONS");
        CHECK_FALSE(render::overlay_colour_blind());
        // The same events as the log test: the original's boxes, and no pause banner once they are closed.
        start_log_game(a);
        a.handle_events(kLogEvents);
        for (int i = 0; i < 30 && a.modal_open(); ++i) {
            click(a, {300, 200});
        }
        a.frame(100'000);
        CHECK(a.window_name().empty());
    }
    // The same settings in the remake do apply.
    classic.extras.classic_canvas = false;
    app::GameApp b(fx.resources(), config, classic);
    CHECK(app::text(app::Text::options, app::Language::en) == "OPTIONS FR");
    CHECK(render::overlay_colour_blind());
}

TEST_CASE("auto-pause (#267): after a message the game stays paused until a click, only when switched on",
          "[app][i267]") {
    for (const bool on : {false, true}) {
        Fixture fx(on ? "autopause-on" : "autopause-off");
        secretary_texts(fx);
        app::Settings s;
        s.extras.auto_pause_messages = on;
        app::GameApp a(fx.resources(), fx.config(), s);
        start_log_game(a);
        a.handle_events(kLogEvents);
        REQUIRE(a.modal_open());  // the message boxes stop the game as before
        for (int i = 0; i < 30 && a.modal_open(); ++i) {
            click(a, {300, 200});
        }
        a.frame(100'000);
        if (!on) {
            CHECK(a.window_name().empty());
            continue;
        }
        REQUIRE(a.window_name() == "pause_banner");
        const std::uint64_t ticks = a.session()->ticks();
        a.frame(1'000'000);
        CHECK(a.session()->ticks() == ticks);  // still
        click(a, {300, 300});
        CHECK_FALSE(a.window_open());
        a.frame(100'000);
        CHECK(a.session()->ticks() > ticks);
        CHECK(a.window_name().empty());  // one banner per message, not one per tick
    }
}

TEST_CASE("replay viewer (#266): a recorded game plays with the input locked and the keys steer it", "[app][replay]") {
    Fixture fx("replay-viewer");
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map(a);
    a.set_speed(80);
    for (int i = 0; i < 12; ++i) {
        a.frame(1'000'000);  // 2,000 ticks a frame
    }
    CHECK(a.session()->simulation().execute_now(sim::cmd::SetSpeed{.speed = 60}).ok());
    a.frame(1'000'000);
    const std::uint64_t recorded_ticks = a.session()->ticks();
    const std::string recorded_hash = a.session()->state_hash();
    REQUIRE(a.record_replay());
    const auto replays = app::list_replays(fx.root / "user" / "replays");
    REQUIRE(replays.size() == 1);
    CHECK(replays[0].ticks == recorded_ticks);
    CHECK(app::has_replays(fx.root / "user" / "replays"));

    REQUIRE(a.open_replay(replays[0].folder));
    REQUIRE(a.replaying());
    CHECK(a.screen() == app::Screen::map);
    CHECK(a.session()->ticks() == 0);
    CHECK(a.session()->simulation().input_locked());
    a.frame(1'000'000);
    CHECK(a.session()->ticks() == a.replay()->tick());
    CHECK(a.replay()->tick() > 0);

    // Input: a command through the game's own path is refused, nothing changes.
    const std::size_t journal = a.session()->simulation().journal().size();
    CHECK(a.session()->simulation().execute_now(sim::cmd::SetSpeed{.speed = 10}).reason ==
          sim::cmd::Reason::replay_locked);
    CHECK(a.session()->simulation().journal().size() == journal);
    CHECK_FALSE(a.record_replay());  // a shown replay is never recorded again

    // Space pauses, + / - step the speed, a full day with '.'.
    press_key(a, {.key = ui::Key::character, .ch = ' '});
    CHECK(a.replay_paused());
    const std::uint64_t paused_at = a.replay()->tick();
    a.frame(1'000'000);
    CHECK(a.replay()->tick() == paused_at);
    const int level = a.replay_level();
    press_key(a, {.key = ui::Key::character, .ch = '+'});
    CHECK(a.replay_level() == level + 1);
    press_key(a, {.key = ui::Key::character, .ch = '-'});
    press_key(a, {.key = ui::Key::character, .ch = '-'});
    CHECK(a.replay_level() == level - 1);
    const std::uint16_t day = a.session()->state().day;
    press_key(a, {.key = ui::Key::character, .ch = '.'});
    CHECK(a.session()->state().day != day);
    CHECK(a.replay_paused());

    // End runs to the end of the recording (over several frames) and the hash of the recording matches.
    press_key(a, {.key = ui::Key::end});
    for (int i = 0; i < 40 && !a.replay()->finished(); ++i) {
        a.frame(16'000);
    }
    CHECK(a.replay()->finished());
    CHECK_FALSE(a.replay()->desync().has_value());
    CHECK(a.session()->ticks() == recorded_ticks);
    CHECK(a.session()->state_hash() == recorded_hash);

    // Home starts again, Esc leaves for the title screen.
    press_key(a, {.key = ui::Key::home});
    CHECK(a.session()->ticks() == 0);
    press_key(a, {.key = ui::Key::escape});
    a.frame(0);
    CHECK(a.screen() == app::Screen::title);
    CHECK_FALSE(a.replaying());
}

TEST_CASE("replay list (#353): the map name keeps its umlaut glyph and ENDE closes the window", "[app][replay]") {
    Fixture fx("replay-list-353");
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map(a);
    a.set_speed(80);
    a.frame(1'000'000);
    REQUIRE(a.record_replay());
    const fs::path folder = app::list_replays(fx.root / "user" / "replays").at(0).folder;
    // The recorded name is UTF-8 (the session's own name is in the game encoding).
    CHECK(app::read_replay(folder).map_name == formats::game_text_to_utf8(a.session()->name()));

    // A file with the UTF-8 name and one written by an older release (game-encoded, lower case g) both show the glyph.
    for (const std::string& stored : {std::string("G\xC3\x96TEBORG"), std::string("GgTEBORG")}) {
        std::string text;
        {
            std::ifstream in(folder / "REPLAY.JSON", std::ios::binary);
            text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        const auto at = text.find("\"map\":\"");
        REQUIRE(at != std::string::npos);
        const auto end = text.find('"', at + 7);
        text.replace(at + 7, end - at - 7, stored);
        std::ofstream(folder / "REPLAY.JSON", std::ios::binary | std::ios::trunc) << text;
        const auto list = app::list_replays(fx.root / "user" / "replays");
        REQUIRE(list.size() == 1);
        CHECK(list[0].map_name == "G\xC3\x96TEBORG");
        const std::string label = app::replay_row_label(list[0], "JAN");
        CHECK(label.starts_with("GgTEBORG"));  // 'g' is the game font's O-umlaut glyph
    }

    // ENDE: the real click path closes the list.
    a.press(app::code::replay_list);
    REQUIRE(a.window_name() == "replays");
    const render::Rect win = a.window_rect();
    click(a, {win.x + win.w / 2, win.y + win.h - 23});
    CHECK_FALSE(a.window_open());
}

TEST_CASE("replay viewer (#266): a replay that does not match is reported, Classic has no viewer", "[app][replay]") {
    Fixture fx("replay-desync");
    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
    start_map(a);
    a.set_speed(80);
    for (int i = 0; i < 6; ++i) {
        a.frame(1'000'000);
    }
    REQUIRE(a.record_replay());
    const fs::path folder = app::list_replays(fx.root / "user" / "replays").at(0).folder;
    // Damage the recorded end state: the playback must stop with a desync, not end quietly.
    std::string text;
    {
        std::ifstream in(folder / "REPLAY.JSON", std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const auto at = text.find("\"final_hash\":\"");
    REQUIRE(at != std::string::npos);
    text.replace(at + 14, 8, "deadbeef");
    {
        std::ofstream out(folder / "REPLAY.JSON", std::ios::binary | std::ios::trunc);
        out << text;
    }
    REQUIRE(a.open_replay(folder));
    press_key(a, {.key = ui::Key::end});
    for (int i = 0; i < 40 && !a.replay()->finished(); ++i) {
        a.frame(16'000);
    }
    REQUIRE(a.replay()->desync().has_value());
    CHECK(a.replay()->desync()->at_end);
    CHECK(a.replay()->desync()->expected.starts_with("deadbeef"));

    Fixture fc("replay-classic");
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp c(fc.resources(), fc.config(), classic);
    c.set_canvas({640, 480});
    CHECK_FALSE(c.open_replay(folder));
    CHECK_FALSE(c.replaying());
    click(c, menu_item(0));
    click(c, {240 + 70, 32 + 30});
    REQUIRE(c.screen() == app::Screen::map);
    c.frame(1'000'000);
    CHECK_FALSE(c.record_replay());  // Classic records nothing
    CHECK_FALSE(app::has_replays(fc.root / "user" / "replays"));
}

TEST_CASE("replays (#288): the Optionen switch stops the recording and its folder", "[app][replay][options]") {
    // Off: nothing is written, no replay row in the title menu; the button in Optionen toggles it.
    Fixture fx("replay-off");
    app::Settings off;
    off.record_replays = false;
    app::GameApp a(fx.resources(), fx.config(), off);
    start_map(a);
    a.set_speed(80);
    for (int i = 0; i < 6; ++i) {
        a.frame(1'000'000);
    }
    CHECK_FALSE(a.record_replay());
    CHECK_FALSE(fs::exists(fx.root / "user" / "replays"));
    CHECK_FALSE(app::has_replays(fx.root / "user" / "replays"));

    // On: the same game is recorded; switching off later stops further writes but keeps the folder.
    Fixture fo("replay-on");
    app::GameApp b(fo.resources(), fo.config(), app::Settings{});
    start_map(b);
    b.set_speed(80);
    for (int i = 0; i < 6; ++i) {
        b.frame(1'000'000);
    }
    REQUIRE(b.record_replay());
    CHECK(app::has_replays(fo.root / "user" / "replays"));

    // The Optionen button flips the stored value.
    Fixture fb("replay-button");
    app::GameApp c(fb.resources(), fb.config(), app::Settings{});
    c.set_canvas(kTitle);
    open_options_at_end(c);
    const render::Point o = opt_origin(kTitle);
    const std::int32_t end = opt_end(kTitle);
    CHECK(c.settings().record_replays);
    click(c, opt_at(o, app::kOptionsReplays, end));
    CHECK_FALSE(c.settings().record_replays);
    click(c, opt_at(o, app::kOptionsReplays, end));
    CHECK(c.settings().record_replays);
}

TEST_CASE(
    "satellite panel (#358, #359): the Modern stage 3 panel has the credit strip and the wide map, Classic neither",
    "[app][satellite][layout]") {
    const auto font = make_font(8, "OPENA4BYKEJ.", "", formats::FontVariant::small);  // solid glyphs
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Fixture fx;
        add_panel_pictures(fx);
        app::AppResources res = fx.resources();
        res.ui.fonts.asc08s = &font;
        world::GameTables tables = market_tables();
        tables.satellite.panel_width = {48, 96, 160};
        tables.satellite.thumb_step = {12, 4, 2};
        tables.satellite.thumb_left = {1, 7, 31};
        tables.satellite.thumb_right = {3, 7, 31};
        res.tables = &tables;
        app::Settings settings;
        settings.extras.classic_canvas = classic;
        app::GameApp a(res, fx.config(), settings);
        const render::Size size = classic ? render::Size{640, 480} : render::Size{1280, 720};
        start_wide(a, size);
        REQUIRE(a.map_window(0).stage == 3);
        const std::int32_t x_sat = ui::compute_map_screen_layout(size, 3).satellite_x;
        const auto credit_pixels = [&](std::int32_t x_sat_panel) {
            int n = 0;
            for (std::int32_t y = 16; y < 16 + 140; ++y) {
                for (std::int32_t x = x_sat_panel + 147; x < x_sat_panel + 160; ++x) {
                    n += a.framebuffer().at({x, y}) == 0xF2 ? 1 : 0;
                }
            }
            return n;
        };
        if (classic) {
            CHECK(credit_pixels(x_sat) == 0);
            continue;
        }
        // Reads in the strip x_sat + 150..157 (the text's 8 glyph rows), within the copyright's rows 7..136 + 16.
        CHECK(credit_pixels(x_sat) > 0);
        // #394: flat like the Artdink strip's lettering (5 glyph rows x_sat + 150..154, no emboss or shadow beside it).
        for (std::int32_t y = 16; y < 16 + 140; ++y) {
            for (std::int32_t x = x_sat + 155; x < x_sat + 160; ++x) {
                CHECK(a.framebuffer().at({x, y}) != 0xF2);
            }
        }
        for (std::int32_t y = 0; y < 16 + 7; ++y) {
            CHECK(a.framebuffer().at({x_sat + 152, y}) != 0xF2);
        }
        for (std::int32_t y = 16 + 137; y < 16 + 140; ++y) {
            CHECK(a.framebuffer().at({x_sat + 152, y}) != 0xF2);
        }
        for (std::int32_t x = x_sat; x < x_sat + 147; ++x) {  // no lettering over the map or its frame
            CHECK(a.framebuffer().at({x, 16 + 70}) != 0xF2);
        }
        // The map box ends at x_sat + 144 and the hit box too.
        CHECK(a.satellite_view(0).geometry().x2 == x_sat + 144);
        a.press(app::panel::dual_on);
        a.frame(0);
        REQUIRE(a.dual_view());
        for (int i = 0; i < 2 && a.map_window(1).stage < 3; ++i) {  // window 1 starts at stage 1: enlarge it
            a.press(app::panel::larger + app::panel::kWindow1Offset);
            a.frame(0);
        }
        REQUIRE(a.map_window(1).stage == 3);
        const std::int32_t x1_sat = a.satellite_view(1).geometry().x1 - 18;
        CHECK(a.satellite_view(1).geometry().x2 == x1_sat + 144);
        CHECK(credit_pixels(x1_sat) > 0);
    }
}

TEST_CASE("map screen (#396, #399): the UI rectangles over the map views are exactly the UI drawn there",
          "[app][windows][ghost][layout]") {
    // Every split, 640x480 and 1280x720, the Umsatz bar at every stage and a sub-menu open or not. The rectangles
    // are what the ghost, the outline and the tool's pick leave out (WindowContext::ui_overlay_rects): every pixel a
    // window drew on a map view lies in one of them, and each window's rectangle is the tight box of its pixels (no
    // full-width band beside the Umsatz bar, no full-height band beside a menu).
    for (const render::Size size : {render::Size{640, 480}, render::Size{1280, 720}}) {
        for (int views = 1; views <= 3; ++views) {
            for (int stage = 0; stage <= 3; ++stage) {
                for (const bool menu : {false, true}) {
                    CAPTURE(size.w, size.h, views, stage, menu);
                    Fixture fx;
                    std::vector<formats::FmtWindow> windows = fx.fmt.windows();
                    windows.at(70) = win(70, 560, 32, {rec('B', {80, 6, 20, 20}, "")});
                    windows.at(71) = win(71, 560, 96, {rec('B', {80, 30, 20, 7}, "")});
                    windows.at(72) = win(72, 560, 144, {rec('B', {80, 112, 20, 20}, "")});
                    fx.fmt = formats::A4Fmt(std::move(windows));
                    add_panel_pictures(fx);
                    fx.pics.add("MENUC1A.256", 32, 200, 54);
                    fx.pics.add("MENUC1B.256", 130, 200, 55);  // the open ZUEGE sub-menu: wider than the strip
                    app::GameApp a(fx.resources(), fx.config(), app::Settings{});
                    start_wide(a, size);
                    if (views >= 2) {
                        a.press(app::panel::dual_on);
                        a.frame(0);
                    }
                    if (views == 3) {
                        a.press(app::panel::split_left);
                        a.frame(0);
                    }
                    if (a.map_views() != views) {
                        continue;  // too narrow for three views
                    }
                    const std::vector<render::Rect> frame = a.map_ui_overlay_rects();
                    for (int i = 0; i < stage; ++i) {
                        a.press(app::code::sales);
                        a.frame(0);
                    }
                    const std::vector<std::uint8_t> before(a.framebuffer().pixels().begin(),
                                                           a.framebuffer().pixels().end());
                    if (menu) {
                        a.press(app::code::trains);
                        a.frame(0);
                    }
                    // The snapshot holds the Umsatz bar: the pixel check is the sub-menu's (the bar's own pixels are
                    // checked in sales_bar_test.cpp); the width check below is the bar's.
                    const std::vector<render::Rect> rects = a.map_ui_overlay_rects();
                    std::vector<render::Rect> opened;
                    for (const render::Rect& r : rects) {
                        if (std::ranges::find(frame, r) == frame.end()) {
                            opened.push_back(r);
                        }
                    }
                    CHECK(opened.size() == static_cast<std::size_t>((stage > 0 ? 1 : 0) + (menu ? 1 : 0)));
                    const render::Framebuffer8& fb = a.framebuffer();
                    const auto in_any = [](const std::vector<render::Rect>& rs, render::Point p) {
                        return std::ranges::any_of(rs, [p](const render::Rect& r) { return r.contains(p); });
                    };
                    int uncovered = 0;
                    for (int w = 0; w < views; ++w) {
                        const render::Rect v = a.map_window_rect(w);
                        for (std::int32_t y = v.y; y < v.y + v.h; ++y) {
                            for (std::int32_t x = v.x; x < v.x + v.w; ++x) {
                                const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) +
                                                      static_cast<std::size_t>(x);
                                uncovered += fb.pixels()[i] != before[i] && !in_any(rects, {x, y}) ? 1 : 0;
                            }
                        }
                    }
                    CHECK(uncovered == 0);  // a menu pixel outside every rectangle would carry the ghost
                    // Boxes, never bands: no wider than the bar window (560) and never the whole view height.
                    for (const render::Rect& r : opened) {
                        CHECK(r.w <= 560);
                        CHECK(r.h < size.h - 64);
                    }
                }
            }
        }
    }
}
