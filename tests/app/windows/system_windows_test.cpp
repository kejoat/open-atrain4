// The System-menu windows (G10, docs/spec/ui.md 17): quit, speed, options, the on-screen text input and the BMP export
// window on synthetic A4.FMT data, driven through the window manager like the game does. The programmed pause (window
// 11 and banner 15) runs in app_test.cpp, which has a running game.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../ui/ui_test_support.hpp"
#include "oa4/app/windows/bmp_export.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/app/windows/text_input.hpp"
#include "oa4/app/windows/window_manager.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;

class FakeServices final : public app::SystemServices {
public:
    app::Settings& settings() override { return settings_; }
    void settings_changed() override { ++changed; }
    void set_speed(int speed) override { settings_.speed = std::clamp(speed, 0, app::kSpeedMax); }
    app::SystemUiState& ui_state() override { return state; }
    [[nodiscard]] render::Point menu_window_position(std::uint16_t item, render::Size size) const override {
        if (item == 0xA3) {
            return {136, 96};  // Optionen: the original's place in the 640 x 480 screen
        }
        return item == 0 ? render::Point{(640 - size.w) / 2, (480 - size.h) / 2} : render::Point{240, 100};
    }
    void cover_system_menu() override { ++menu_closed; }
    void request_quit() override { ++quit; }

    app::Settings settings_{};
    app::SystemUiState state{};
    int changed = 0;
    int menu_closed = 0;
    int quit = 0;
};

class FakeContext final : public app::WindowContext {
public:
    FakeContext()
        : font(make_font(16, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")),
          fmt(make_fmt(
              94, {win(10, 240, 64,
                       {rec('D', {8, 9, 223, 13}, ""), rec('B', {8, 28, 27, 17}, ""), rec('B', {204, 28, 27, 17}, "")}),
                   win(13, 192, 64, {rec('D', {8, 9, 175, 13}, ""), rec('B', {8, 26, 175, 18}, " <OK>")}),
                   win(15, 448, 40, {rec('D', {24, 10, 400, 20}, " PAUSE")}),
                   win(19, 240, 136,
                       {rec('D', {10, 10, 51, 20}, "EDIT"), rec('C', {188, 40, 38, 20}, ""),
                        rec('C', {188, 68, 38, 20}, ""), rec('C', {188, 96, 38, 20}, "")}),
                   win(29, 153, 80,
                       {rec('D', {8, 10, 51, 20}, "NAME"), rec('C', {60, 10, 84, 20}, ""),
                        rec('B', {8, 34, 67, 20}, "OK"), rec('B', {75, 34, 68, 20}, "NO")}),
                   win(92, 432, 40, {rec('D', {24, 10, 384, 20}, "ERROR")})})),
          fb({640, 480}, 0x33) {
        ui::UiResources res{.fmt = &fmt, .fonts = {&font, &font, &font, &font}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
    }

    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return nullptr; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    sim::cmd::Result issue(const sim::cmd::Command& /*c*/) override { return {}; }
    void message(int /*speaker*/, int /*dialog*/) override {}
    void own_message(const std::string& text) override { messages.push_back(text); }
    bool open_window(std::string_view name) override {
        const app::WindowEntry* e = app::find_window(name);
        return e != nullptr && manager != nullptr && manager->open(*this, *e);
    }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override { ++map_redraws; }
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    app::SystemServices* system() override { return &services; }

    void click(render::Point p, ui::Button b = ui::Button::left) {
        desk->input().mouse_move(p);
        desk->input().mouse_button(b, true);
        desk->input().mouse_button(b, false);
        manager->update(*this);
    }
    void type(char c) {
        desk->input().key({.key = ui::Key::character, .ch = c});
        manager->update(*this);
    }
    [[nodiscard]] bool open(std::string_view name) { return open_window(name); }

    formats::BitmapFont font;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    app::WindowManager* manager = nullptr;
    FakeServices services;
    std::vector<std::string> messages;
    int map_redraws = 0;
};

// The remake part of Optionen (windows/options.cpp, ui.md 17): the sections from content row kExtrasY (below the
// volumes under MUSIK, #97), 37 apart, the right column at kColumn2, each button kHalf wide.
constexpr std::int32_t kExtrasY = 288;
constexpr std::int32_t kColumn2 = 206;  // the columns end at the original block's right edge, x 399 (#96)
constexpr std::int32_t kHalf = 97;

struct Rig {
    FakeContext ctx;
    app::WindowManager wm;
    Rig() { ctx.manager = &wm; }
};

}  // namespace

TEST_CASE("programmed pause: due from the programmed date on, only when on", "[app][windows][system]") {
    app::PauseProgram p;
    p.year = 2;
    p.month = 5;
    p.day = 10;
    CHECK_FALSE(p.due(9, 9, 9));  // off
    p.on = true;
    CHECK_FALSE(p.due(2, 5, 9));
    CHECK(p.due(2, 5, 10));
    CHECK(p.due(2, 6, 1));
    CHECK(p.due(3, 1, 1));
    CHECK_FALSE(p.due(1, 12, 31));
    p.year = 4;
    p.month = 2;
    p.day = 30;
    p.clamp_day();  // year 4 is a leap year: 29 days
    CHECK(p.day == 29);
    p.year = 5;
    p.clamp_day();
    CHECK(p.day == 28);
}

TEST_CASE("text input grid: ids 0x100..0x140, space is 0x11A, typed letters find their cell",
          "[app][windows][system]") {
    CHECK(app::text_input_char(0) == 'A');
    CHECK(app::text_input_char(25) == 'Z');
    CHECK(app::text_input_char(0x11A - 0x100) == ' ');
    CHECK(app::text_input_char(27) == '0');
    CHECK(app::text_input_char(app::kTextInputCells) == 0);
    CHECK(app::text_input_char(-1) == 0);
    int used = 0;
    for (int cell = 0; cell < app::kTextInputCells; ++cell) {
        const char c = app::text_input_char(cell);
        if (c == 0) {
            continue;  // the last cells of the 65 have no character (hypothesis)
        }
        ++used;
        CHECK(app::text_input_cell(c) == cell);  // every character is in exactly one cell
    }
    CHECK(used == 62);
    CHECK(app::text_input_cell('a') == -1);  // lower case only as umlaut letters f g h
    CHECK(app::text_input_cell('#') >= 0);
}

TEST_CASE("quit window: OK quits, Esc and a right click do not", "[app][windows][system]") {
    Rig r;
    REQUIRE(r.ctx.open("quit"));
    CHECK(r.ctx.services.menu_closed == 1);
    CHECK(r.wm.modal_open());
    // At (240, 100): the frame, then the button (8, 26, 175 x 18).
    CHECK(r.ctx.fb.at({240, 100}) == ui::colour::black);
    r.ctx.click({300, 100 + 5});  // the title bar: nothing
    CHECK(r.wm.size() == 1);
    r.ctx.click({300, 100 + 30}, ui::Button::right);
    CHECK(r.wm.empty());
    CHECK(r.ctx.services.quit == 0);

    REQUIRE(r.ctx.open("quit"));
    r.ctx.click({300, 100 + 30});
    CHECK(r.ctx.services.quit == 1);
    CHECK(r.wm.empty());
}

TEST_CASE("speed window: cells set 2 c, arrows step one cell, both clamp", "[app][windows][system]") {
    Rig r;
    REQUIRE(r.ctx.open("speed"));
    const auto cell = [](int c) { return render::Point{240 + 38 + 4 * c + 1, 100 + 36}; };
    // The slider is drawn by code: 41 grey cells with light gaps, the chosen one black (default speed 40 = cell 20).
    CHECK(r.ctx.fb.at(cell(3)) == 0x0B);
    CHECK(r.ctx.fb.at({240 + 38 + 4 * 3 + 3, 100 + 36}) != 0x0B);  // the gap
    CHECK(r.ctx.fb.at(cell(20)) == 0xBB);
    r.ctx.click(cell(5));
    CHECK(r.ctx.services.settings_.speed == 10);
    CHECK(r.ctx.fb.at(cell(5)) == 0xBB);
    CHECK(r.ctx.fb.at(cell(20)) == 0x0B);
    r.ctx.click(cell(40));
    CHECK(r.ctx.services.settings_.speed == 80);
    r.ctx.click({240 + 215, 100 + 36});  // faster than the maximum
    CHECK(r.ctx.services.settings_.speed == 80);
    r.ctx.click({240 + 20, 100 + 36});  // slower
    CHECK(r.ctx.services.settings_.speed == 78);
    r.ctx.click(cell(0));
    CHECK(r.ctx.services.settings_.speed == 0);
    CHECK(r.ctx.fb.at(cell(0)) == 0xCC);  // stopped: the capture shows the cell in 0xCC
    CHECK(r.ctx.services.changed == 5);
    CHECK(r.wm.size() == 1);
    r.ctx.click({400, 300}, ui::Button::right);
    CHECK(r.wm.empty());
    CHECK(r.ctx.fb.at({240, 100}) == 0x33);  // background restored
}

TEST_CASE("options window: original buttons keep their ids, extras follow, chosen = green", "[app][windows][system]") {
    Rig r;
    REQUIRE(r.ctx.open("options"));
    // Without window 93 in the file the built-in copy is used; window at the original's (136, 96). The content does not
    // fit above the bottom bar (448), so the window is 364 rows with the scroll column: 428 wide.
    const render::Point o{136, 96};
    CHECK(r.ctx.fb.at(o) == ui::colour::black);
    CHECK(r.ctx.fb.at({o.x + 427, o.y + 363}) == ui::colour::black);
    CHECK(r.ctx.fb.at({o.x + 428, o.y + 100}) == 0x33);
    CHECK(r.ctx.fb.at({o.x + 100, o.y + 364}) == 0x33);
    r.ctx.click({o.x + 136 + 20, o.y + 27 + 5});  // 12 ST.
    CHECK(r.ctx.services.settings_.hour12);
    r.ctx.click({o.x + 8 + 20, o.y + 27 + 5});  // 24 ST.
    CHECK_FALSE(r.ctx.services.settings_.hour12);
    r.ctx.click({o.x + 136 + 20, o.y + 114 + 5});  // MUSIK: WINTER (136, 114) = 4
    CHECK(r.ctx.services.state.music_mode == 4);
    r.ctx.click({o.x + 272 + 10, o.y + 27 + 5});  // RASTER EIN
    CHECK(r.ctx.services.state.grid);
    r.ctx.click({o.x + 336 + 10, o.y + 27 + 5});  // RASTER AUS
    CHECK_FALSE(r.ctx.services.state.grid);
    r.ctx.click({o.x + 272 + 10, o.y + 75 + 5});  // SYMBOLLEISTE EIN
    CHECK(r.ctx.services.settings_.quick_menu);
    r.ctx.click({o.x + 336 + 10, o.y + 123 + 5});  // NACHRICHT AUS
    CHECK_FALSE(r.ctx.services.settings_.messages);
    r.ctx.click({o.x + 336 + 10, o.y + 171 + 5});  // TAG/NACHT AUS
    CHECK_FALSE(r.ctx.services.settings_.day_night);
    // The first remake row (bar at kExtrasY) is in view at the top: language, the second name = English.
    r.ctx.click({o.x + 8 + kHalf + 20, o.y + kExtrasY + 15 + 5});
    REQUIRE(r.ctx.services.settings_.language.has_value());
    CHECK(*r.ctx.services.settings_.language == app::Language::en);
    // The scroll column along the full height (x 407, y 9..354): one stop down = content row 48, so the original's
    // NACHRICHT row (y 123, AUS chosen) is 48 higher, and the third remake row is in view.
    r.ctx.click({o.x + 407 + 5, o.y + 334 + 10});
    CHECK(r.ctx.fb.at({o.x + 336 + 2, o.y + 123 - 48 + 2}) == 0xCB);
    const std::int32_t third = o.y + kExtrasY + 2 * 37 - 48 + 15 + 5;
    r.ctx.click({o.x + 8 + 20, third});  // drag scrolling, left button = ON
    CHECK(r.ctx.services.settings_.extras.drag_scrolling);
    r.ctx.click({o.x + 8 + kHalf + 20, third});  // right button = OFF
    CHECK_FALSE(r.ctx.services.settings_.extras.drag_scrolling);
    r.ctx.click({o.x + kColumn2 + kHalf + 20, third});  // its right column: BAUVORSCHAU AUS / EIN
    CHECK_FALSE(r.ctx.services.settings_.extras.ghost_preview);
    r.ctx.click({o.x + kColumn2 + 20, third});
    CHECK(r.ctx.services.settings_.extras.ghost_preview);
    r.ctx.click({o.x + 407 + 5, o.y + 9 + 10});            // up again: the language row is back
    r.ctx.click({o.x + 8 + 20, o.y + kExtrasY + 15 + 5});  // language: the first name = Deutsch
    CHECK(*r.ctx.services.settings_.language == app::Language::de);
    CHECK(r.ctx.services.changed == 14);
    r.ctx.click({o.x + 100, o.y + 5}, ui::Button::left);  // a bar: nothing
    CHECK(r.ctx.services.changed == 14);
    r.ctx.click({10, 10}, ui::Button::right);
    CHECK(r.wm.empty());
    CHECK(r.ctx.fb.at(o) == 0x33);
    CHECK(r.ctx.fb.at({o.x + 427, o.y + 363}) == 0x33);
}

TEST_CASE("options window: the whole content scrolls; every remake option and the volumes at the end",
          "[app][windows][system]") {
    Rig r;
    REQUIRE(r.ctx.open("options"));
    const render::Point o{136, 96};
    app::Settings& s = r.ctx.services.settings_;
    // Thumb at the top of the track (y 30..333), not at its bottom.
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + 30 + 5}) == ui::colour::white);
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + 333 - 2}) != ui::colour::white);
    // The wheel anywhere over the window scrolls it (here over the original's part, away from the volume sliders).
    r.wm.wheel(r.ctx, -1, {o.x + 300, o.y + 50});  // one stop: not at the end yet
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + 333 - 2}) != ui::colour::white);
    r.wm.wheel(r.ctx, -10, {o.x + 300, o.y + 50});  // kept at the end
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + 333 - 2}) == ui::colour::white);
    // A wheel outside the window does nothing.
    r.wm.wheel(r.ctx, 5, {10, 10});
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + 333 - 2}) == ui::colour::white);

    // At the end the content's last row is at the window's bottom: remake row r's bar at content row kExtrasY + 37 r.
    // Each section: the right button turns it off, the left one on (language: English /
    // Deutsch, wheel: SCROLLEN / ZOOM). The rule-changing extras are on the SPIELREGELN page (#101).
    const std::vector<std::function<bool()>> sections{
        [&s] { return s.language == app::Language::de; },
        [&s] { return s.extras.smooth_scrolling; },
        [&s] { return s.extras.edge_scrolling; },
        [&s] { return s.extras.wheel == app::WheelMode::zoom; },
        [&s] { return s.extras.drag_scrolling; },
        [&s] { return s.extras.ghost_preview; },
        [&s] { return s.extras.one_click_messages; },
        [&s] { return s.extras.right_click_closes_menu; },
        [&s] { return s.mux_videos; },
        [&s] { return s.news_videos; },
    };
    const auto rows = static_cast<std::int32_t>((sections.size() + 1) / 2);
    const std::int32_t end = kExtrasY + 37 * (rows - 1) + 33 + 11 - 364;  // the last scroll stop
    for (std::size_t k = 0; k < sections.size(); ++k) {
        CAPTURE(k);
        const auto on = sections[k];
        const std::int32_t x = o.x + (k % 2 == 0 ? 8 : kColumn2);
        const std::int32_t bar = kExtrasY + 37 * static_cast<std::int32_t>(k / 2) - end;
        const bool top = bar < 9;  // above the window at the end
        if (top) {
            r.wm.wheel(r.ctx, 10, {o.x + 300, o.y + 50});
        }
        const std::int32_t y = (top ? o.y + bar + end : o.y + bar) + 15 + 5;
        r.ctx.click({x + kHalf + 20, y});
        CHECK_FALSE(on());
        r.ctx.click({x + 20, y});
        CHECK(on());
        CHECK(r.ctx.fb.at({x + 2, y - 3}) == 0xCB);  // the left button chosen
        if (top) {
            r.wm.wheel(r.ctx, -10, {o.x + 300, o.y + 50});
        }
    }
    // Back at the top: the volume sliders under MUSIK (#97), music cells at y 208, effects cells at y 249; cell c at
    // x 35 + 4 c sets 2 c, the arrows step one cell, the wheel over a slider one cell per notch.
    r.wm.wheel(r.ctx, 10, {o.x + 300, o.y + 50});
    r.ctx.click({o.x + 35 + 4 * 10 + 1, o.y + 208 + 8});
    CHECK(s.music_volume == 20);
    CHECK(r.ctx.fb.at({o.x + 35 + 4 * 10 + 1, o.y + 208 + 8}) == 0xBB);  // the chosen cell black
    CHECK(r.ctx.fb.at({o.x + 35 + 4 * 11 + 1, o.y + 208 + 8}) == 0x0B);
    r.ctx.click({o.x + 8 + 10, o.y + 208 + 8});  // music -
    CHECK(s.music_volume == 18);
    r.ctx.click({o.x + 240 + 10, o.y + 208 + 8});  // music +
    CHECK(s.music_volume == 20);
    r.ctx.click({o.x + 35 + 1, o.y + 249 + 8});  // effects cell 0 = off
    CHECK(s.effects_volume == 0);
    CHECK(r.ctx.fb.at({o.x + 35 + 1, o.y + 249 + 8}) == 0xCC);
    r.wm.wheel(r.ctx, 3, {o.x + 100, o.y + 249 + 4});  // the wheel over the effects slider: three cells up
    CHECK(s.effects_volume == 6);
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + 30 + 5}) ==
          ui::colour::white);  // and the window did not scroll    // The original's buttons at their places.
    r.ctx.click({o.x + 136 + 20, o.y + 27 + 5});  // 12 ST.
    CHECK(s.hour12);
    r.ctx.click({10, 10}, ui::Button::right);
    CHECK(r.wm.empty());
}

TEST_CASE("options window: Modern centres the original's section captions, Classic keeps them (#96)",
          "[app][windows][system]") {
    // ZEITANZEIGE: bar (8, 9, 256 x 13), the original's caption at x 24; centred: 8 + (256 - 11 x 9) / 2 = 86.
    const auto ink = [](Rig& r, std::int32_t x1, std::int32_t x2) {
        int n = 0;
        for (std::int32_t y = 96 + 11; y <= 96 + 20; ++y) {
            for (std::int32_t x = 136 + x1; x <= 136 + x2; ++x) {
                n += r.ctx.fb.at({x, y}) != ui::colour::white ? 1 : 0;
            }
        }
        return n;
    };
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Rig r;
        r.ctx.services.settings_.extras.classic_canvas = classic;
        REQUIRE(r.ctx.open("options"));
        CHECK((ink(r, 24, 40) > 0) == classic);
        CHECK((ink(r, 130, 180) > 0) == !classic);  // right of the original's caption (24..122), inside the centred one
        r.ctx.click({10, 10}, ui::Button::right);
    }
}
TEST_CASE("options window has no Classic row: Classic is per launch (KLASSISCH / --classic, #92)",
          "[app][windows][system]") {
    Rig r;
    REQUIRE(r.ctx.open("options"));
    const render::Point o{136, 96};
    // The old Classic row sat first in the right column of the first remake row (x 8 + 190, y 209 + 20; now empty).
    r.ctx.click({o.x + 8 + 190 + 20, o.y + 209 + 20});
    CHECK_FALSE(r.ctx.services.settings_.extras.classic_canvas);
    CHECK(r.ctx.services.settings_.extras.ghost_preview);
    r.ctx.click({10, 10}, ui::Button::right);
}

TEST_CASE("options window in Classic: the original's window only; no key leaves Classic", "[app][windows][system]") {
    Rig r;
    r.ctx.services.settings_.extras.classic_canvas = true;
    REQUIRE(r.ctx.open("options"));
    const render::Point o{136, 96};
    CHECK(r.ctx.fb.at(o) == ui::colour::black);
    CHECK(r.ctx.fb.at({o.x + 407, o.y + 199}) == ui::colour::black);
    CHECK(r.ctx.fb.at({o.x + 408, o.y + 100}) == 0x33);
    CHECK(r.ctx.fb.at({o.x + 100, o.y + 200}) == 0x33);
    r.ctx.click({o.x + 336 + 10, o.y + 171 + 5});  // TAG/NACHT AUS: the original's ids work as before
    CHECK_FALSE(r.ctx.services.settings_.day_night);
    r.ctx.click({o.x + 100, o.y + 250});  // below the window: nothing
    CHECK(r.ctx.services.changed == 1);
    // No key leads back to the remake's window (owner decision, issue #36: only a restart leaves Classic).
    for (const char ch : {'x', 'k', 'K', 'c', 'C'}) {
        r.ctx.type(ch);
        CHECK(r.ctx.services.settings_.extras.classic_canvas);
        CHECK(r.ctx.services.changed == 1);
    }
    CHECK(r.ctx.fb.at({o.x + 408, o.y + 100}) == 0x33);  // still the original's window alone
    r.ctx.click({10, 10}, ui::Button::right);
    CHECK(r.wm.empty());
    CHECK(r.ctx.fb.at({o.x + 407, o.y + 199}) == 0x33);
}

TEST_CASE("text input: grid and typed characters, BS, DEL, length limit, OK accepts, Esc keeps the old text",
          "[app][windows][system]") {
    Rig r;
    std::vector<std::string> accepted;
    const render::Point at{200, 140};
    const auto request = [&](std::string old, std::size_t max) {
        app::request_text_input(
            {.at = at, .text = std::move(old), .max_length = max, .on_accept = [&accepted](const std::string& s) {
                 accepted.push_back(s);
             }});
        return r.ctx.open("text_input");
    };
    const auto cell = [&](int c) {
        return render::Point{at.x + 10 + 13 * (c % 13) + 6, at.y + 40 + 18 * (c / 13) + 9};
    };
    REQUIRE(request("AB", 5));
    CHECK(r.ctx.fb.at(at) == ui::colour::black);
    r.ctx.click(cell(2));                           // C
    r.ctx.type('d');                                // typed lower case = D
    r.ctx.type('e');                                // length limit 5: ABCDE
    r.ctx.type('z');                                // refused
    r.ctx.click(cell(26));                          // space cell: refused too (full)
    r.ctx.click({at.x + 188 + 10, at.y + 68 + 5});  // BS
    r.ctx.click({at.x + 188 + 10, at.y + 68 + 5});  // BS
    r.ctx.click(cell(0x11A - 0x100));               // space
    r.ctx.click({at.x + 188 + 10, at.y + 40 + 5});  // OK
    REQUIRE(accepted.size() == 1);
    CHECK(accepted[0] == "ABC ");
    CHECK(r.wm.empty());
    CHECK(r.ctx.fb.at(at) == 0x33);

    // Esc: the callback is not called.
    REQUIRE(request("X", 17));
    r.ctx.type('y');
    r.ctx.click({10, 10}, ui::Button::right);
    CHECK(accepted.size() == 1);
    CHECK(r.wm.empty());

    // The cursor: a click in the field moves it; DEL removes the character at the cursor, BS the one before.
    REQUIRE(request("ABCD", 17));
    r.ctx.click({at.x + 62 + 4 + 8 * 1 + 1, at.y + 20});  // between A and B
    r.ctx.click({at.x + 188 + 10, at.y + 96 + 5});        // DEL removes B
    r.ctx.click({at.x + 188 + 10, at.y + 68 + 5});        // BS removes A
    r.ctx.click({at.x + 188 + 10, at.y + 40 + 5});
    REQUIRE(accepted.size() == 2);
    CHECK(accepted[1] == "CD");

    // Longer old text than the maximum is cut (the original clamps to 20).
    REQUIRE(request(std::string(30, 'Q'), 40));
    r.ctx.click({at.x + 188 + 10, at.y + 40 + 5});
    REQUIRE(accepted.size() == 3);
    CHECK(accepted[2] == std::string(20, 'Q'));
}

TEST_CASE("text input without a request does nothing", "[app][windows][system]") {
    Rig r;
    CHECK_FALSE(r.ctx.open("text_input"));
    CHECK(r.wm.empty());
}

TEST_CASE("BMP export: the name button edits, confirm writes and stays, a failure shows banner 92",
          "[app][windows][system]") {
    Rig r;
    std::vector<std::string> written;
    bool ok = true;
    const auto request = [&] {
        app::request_bmp_export({.name = "A4", .write = [&](const std::string& name) {
                                     written.push_back(name);
                                     return ok;
                                 }});
        return r.ctx.open("bmp_export");
    };
    const render::Point at{(640 - 153) / 2, (480 - 80) / 2};
    REQUIRE(request());
    // NAME field -> text input on top; accept a new name; the export window shows it and stays.
    r.ctx.click({at.x + 60 + 10, at.y + 10 + 5});
    REQUIRE(r.wm.size() == 2);
    const render::Point input{(640 - 240) / 2, (480 - 136) / 2};
    r.ctx.type('b');
    r.ctx.click({input.x + 188 + 10, input.y + 40 + 5});  // OK
    REQUIRE(r.wm.size() == 1);
    // Confirm: the file is written and window 29 stays for another name (4ccc:0324 loops until ABBRECHEN / Esc).
    r.ctx.click({at.x + 8 + 10, at.y + 34 + 5});
    REQUIRE(written.size() == 1);
    CHECK(written[0] == "A4B");
    CHECK(r.wm.size() == 1);
    r.ctx.click({at.x + 75 + 10, at.y + 34 + 5});  // ABBRECHEN
    CHECK(r.wm.empty());

    // Cancel writes nothing.
    REQUIRE(request());
    r.ctx.click({at.x + 75 + 10, at.y + 34 + 5});
    CHECK(written.size() == 1);
    CHECK(r.wm.empty());

    // A failed write: banner 92; a click closes the banner and the export window.
    ok = false;
    REQUIRE(request());
    r.ctx.click({at.x + 8 + 10, at.y + 34 + 5});
    CHECK(written.size() == 2);
    REQUIRE(r.wm.size() == 2);
    r.ctx.click({100, 100});
    CHECK(r.wm.empty());
}

TEST_CASE("banner 15 closes on any click", "[app][windows][system]") {
    Rig r;
    REQUIRE(r.ctx.open("pause_banner"));
    CHECK(r.ctx.fb.at({(640 - 448) / 2, (480 - 40) / 2}) == ui::colour::black);
    r.ctx.click({5, 5});
    CHECK(r.wm.empty());
}
