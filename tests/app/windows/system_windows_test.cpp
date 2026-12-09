// The System-menu windows (G10, docs/spec/ui.md 17): quit, speed, options, the on-screen text input and the BMP export
// window on synthetic A4.FMT data, driven through the window manager like the game does. The programmed pause (window
// 11 and banner 15) runs in app_test.cpp, which has a running game.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../../src/app/src/windows/system_widgets.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/windows/bmp_export.hpp"
#include "oa4/app/windows/options_layout.hpp"
#include "oa4/app/windows/question.hpp"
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
        return item == 0 ? render::Point{(screen.w - size.w) / 2, (screen.h - size.h) / 2} : render::Point{240, 100};
    }
    render::Size screen{640, 480};  // item 0 (and Modern Optionen) is centred on it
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
    explicit FakeContext(render::Size screen = {640, 480})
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
          fb(screen, 0x33) {
        ui::UiResources res{.fmt = &fmt, .fonts = {&font, &font, &font, &font}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
        desk->input().set_range({0, 0, screen.w - 1, screen.h - 1});  // the mouse reaches the whole screen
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
    [[nodiscard]] bool modern_ui() override { return modern; }
    void enter() {
        desk->input().key({.key = ui::Key::enter});
        manager->update(*this);
    }
    bool modern = false;

    formats::BitmapFont font;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    app::WindowManager* manager = nullptr;
    FakeServices services;
    std::vector<std::string> messages;
    int map_redraws = 0;
};

// Optionen outside Classic (windows/options.cpp, ui.md 17, #147): centred, buttons found by their hit id in the Modern
// layout; section k of the remake has the ids 1019 + 2 k (left) and + 1 (right).
render::Rect opt_box(std::uint16_t id) {
    return app::options_button_box(app::options_modern_records(app::options_builtin_records(), app::Language::de), id);
}
render::Point opt_at(render::Point o, std::uint16_t id, std::int32_t offset = 0) {
    const render::Rect b = opt_box(id);
    return {o.x + b.x + std::min(20, b.w / 2), o.y + b.y + 5 - offset};
}
constexpr std::uint16_t section_id(int k, bool left) {
    return static_cast<std::uint16_t>(1019 + 2 * k + (left ? 0 : 1));
}
// A screen tall enough for the whole content with 16 rows above and below (on 480 rows Optionen scrolls), and the
// window centred on it: 408 x kOptionsContentHeight, everything fits.
constexpr render::Size kOptScreen{640, app::kOptionsContentHeight + 2 * ui::kBottomBarHeight};
constexpr render::Point kOpt{(kOptScreen.w - app::kOptionsWidth) / 2, (kOptScreen.h - app::kOptionsContentHeight) / 2};

struct Rig {
    FakeContext ctx;
    app::WindowManager wm;
    explicit Rig(render::Size screen = {640, 480}) : ctx(screen) {
        ctx.manager = &wm;
        ctx.services.screen = screen;
    }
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
    r.ctx.services.settings_.extras.classic_canvas = true;  // the original's pixels, no hover yellow (#319)
    REQUIRE(r.ctx.open("speed"));
    const auto cell = [](int c) { return render::Point{240 + 38 + 4 * c + 1, 100 + 36}; };
    // The slider is drawn by code: 41 grey cells with light gaps, the chosen one black (default speed 80 = cell 40).
    CHECK(r.ctx.fb.at(cell(3)) == 0x0B);
    CHECK(r.ctx.fb.at({240 + 38 + 4 * 3 + 3, 100 + 36}) != 0x0B);  // the gap
    CHECK(r.ctx.fb.at(cell(40)) == 0xBB);
    r.ctx.click(cell(5));
    CHECK(r.ctx.services.settings_.speed == 10);
    CHECK(r.ctx.fb.at(cell(5)) == 0xBB);
    CHECK(r.ctx.fb.at(cell(40)) == 0x0B);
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

namespace {

// Press, move with the button held, release (one window poll after each step).
void press_at(Rig& r, render::Point p) {
    r.ctx.desk->input().mouse_move(p);
    r.ctx.desk->input().mouse_button(ui::Button::left, true);
    r.wm.update(r.ctx);
}
void move_to(Rig& r, render::Point p) {
    r.ctx.desk->input().mouse_move(p);
    r.wm.update(r.ctx);
}
void release(Rig& r) {
    r.ctx.desk->input().mouse_button(ui::Button::left, false);
    r.wm.update(r.ctx);
}

}  // namespace

TEST_CASE("dot slider: the nearest cell of a column, the grid in both modes (#216)", "[app][windows][system][216]") {
    const app::sysui::DotSlider s{.x = 38, .y = 28, .cells = 41, .cell_w = 3, .pitch = 4, .cell_h = 17};
    CHECK(s.cell_at(0) == 0);
    CHECK(s.cell_at(38) == 0);
    CHECK(s.cell_at(40) == 0);
    CHECK(s.cell_at(41) == 1);  // the 1-px gap goes to the right cell
    CHECK(s.cell_at(42) == 1);
    CHECK(s.cell_at(38 + 4 * 40 + 2) == 40);
    CHECK(s.cell_at(1000) == 40);
    const std::vector<ui::HitTable> grids{{s.grid(ui::kHitGridMin, false), ui::HitEntry{}},
                                          {s.grid(ui::kHitGridMin, true), ui::HitEntry{}}};
    for (std::int32_t x = 30; x < 210; ++x) {
        INFO("x " << x);
        const std::array<const ui::HitTable*, 1> original{&grids[0]};
        const std::array<const ui::HitTable*, 1> nearest{&grids[1]};
        const auto o = ui::hit_test(original, {x, 30}, {});
        const auto n = ui::hit_test(nearest, {x, 30}, {});
        if (o) {
            CHECK(o->id == 0x100 + s.cell_at(x));  // a cell keeps its id
        }
        CHECK(n.has_value() == (x >= 37 && x <= 38 + 4 * 40 + 2));
        if (n) {
            CHECK(n->id == 0x100 + s.cell_at(x));  // the grid and the drag agree
        }
    }
}

TEST_CASE("speed window: Modern takes the nearest cell of a gap and drags while the button is held (#216)",
          "[app][windows][system][216]") {
    Rig r;
    REQUIRE(r.ctx.open("speed"));
    const auto cell = [](int c) { return render::Point{240 + 38 + 4 * c + 1, 100 + 36}; };
    r.ctx.click({240 + 38 + 4 * 5 + 3, 100 + 36});  // the gap between cells 5 and 6
    CHECK(r.ctx.services.settings_.speed == 12);
    r.ctx.click({240 + 37, 100 + 36});  // just left of cell 0
    CHECK(r.ctx.services.settings_.speed == 0);
    // Held: the value follows the column, also off the slider, until the release.
    press_at(r, cell(10));
    CHECK(r.ctx.services.settings_.speed == 20);
    move_to(r, cell(30));
    CHECK(r.ctx.services.settings_.speed == 60);
    CHECK(r.ctx.fb.at(cell(30)) == 0xBB);  // dragged: the chosen cell under the pointer stays black (#405)
    CHECK(r.ctx.fb.at(cell(10)) == 0x0B);
    move_to(r, {630, 20});  // far right, above the window
    CHECK(r.ctx.services.settings_.speed == 80);
    move_to(r, {5, 300});
    CHECK(r.ctx.services.settings_.speed == 0);
    move_to(r, cell(12));
    release(r);
    CHECK(r.ctx.services.settings_.speed == 24);
    move_to(r, cell(33));  // released: no more drag
    CHECK(r.ctx.services.settings_.speed == 24);
    CHECK(r.wm.size() == 1);
}

TEST_CASE("speed window: Classic keeps the original's slider, a gap misses and holding does not drag (#216)",
          "[app][windows][system][216]") {
    Rig r;
    r.ctx.services.settings_.extras.classic_canvas = true;
    REQUIRE(r.ctx.open("speed"));
    const auto cell = [](int c) { return render::Point{240 + 38 + 4 * c + 1, 100 + 36}; };
    r.ctx.click({240 + 38 + 4 * 5 + 3, 100 + 36});  // a gap
    CHECK(r.ctx.services.settings_.speed == app::kDefaultSpeed);
    press_at(r, cell(10));
    CHECK(r.ctx.services.settings_.speed == 20);
    move_to(r, cell(30));
    CHECK(r.ctx.services.settings_.speed == 20);
    release(r);
}

TEST_CASE("options window: the volume sliders take the nearest cell of a gap and drag (#216)",
          "[app][windows][system][216]") {
    Rig r(kOptScreen);
    REQUIRE(r.ctx.open("options"));
    const render::Point o = kOpt;
    app::Settings& s = r.ctx.services.settings_;
    const std::int32_t music = o.y + app::kOptionsVolumeY + 15 + 8;
    r.ctx.click({o.x + 35 + 4 * 10 + 3, music});  // the gap between cells 10 and 11
    CHECK(s.music_volume == 22);
    press_at(r, {o.x + 35 + 4 * 20 + 1, music});
    CHECK(s.music_volume == 40);
    move_to(r, {o.x + 35 + 4 * 30 + 1, music + 60});  // below the slider, still held
    CHECK(s.music_volume == 60);
    move_to(r, {o.x + 400, music});
    CHECK(s.music_volume == 100);
    release(r);
    move_to(r, {o.x + 35 + 1, music});
    CHECK(s.music_volume == 100);
}

TEST_CASE("options window: centred, the original's buttons keep their ids at their new places, chosen = green",
          "[app][windows][system]") {
    Rig r(kOptScreen);
    REQUIRE(r.ctx.open("options"));
    // Without window 93 in the file the built-in copy is used. Modern (#147): centred on the screen, the whole content
    // without a scroll column when the screen has room for it.
    const render::Point o = kOpt;
    constexpr std::int32_t h = app::kOptionsContentHeight;
    CHECK(r.ctx.fb.at(o) == ui::colour::black);
    CHECK(r.ctx.fb.at({o.x + 407, o.y + h - 1}) == ui::colour::black);
    CHECK(r.ctx.fb.at({o.x + 408, o.y + 100}) == 0x33);
    CHECK(r.ctx.fb.at({o.x - 1, o.y + 100}) == 0x33);
    CHECK(r.ctx.fb.at({o.x + 100, o.y + h}) == 0x33);
    r.ctx.click(opt_at(o, 1000));  // 12 ST.
    CHECK(r.ctx.services.settings_.hour12);
    r.ctx.click(opt_at(o, 1001));  // 24 ST.
    CHECK_FALSE(r.ctx.services.settings_.hour12);
    r.ctx.click(opt_at(o, 1006));  // MUSIK: WINTER = 4
    CHECK(r.ctx.services.state.music_mode == 4);
    r.ctx.click(opt_at(o, 1008));  // RASTER EIN
    CHECK(r.ctx.services.state.grid);
    r.ctx.click(opt_at(o, 1007));  // RASTER AUS
    CHECK_FALSE(r.ctx.services.state.grid);
    r.ctx.click(opt_at(o, 1010));  // SYMBOLLEISTE EIN
    CHECK(r.ctx.services.settings_.quick_menu);
    r.ctx.click(opt_at(o, 1011));  // NACHRICHT AUS
    CHECK_FALSE(r.ctx.services.settings_.messages);
    r.ctx.click(opt_at(o, 1013));  // TAG/NACHT AUS
    CHECK_FALSE(r.ctx.services.settings_.day_night);
    // SPRACHE in the right column: the second name = English.
    r.ctx.click(opt_at(o, section_id(0, false)));
    REQUIRE(r.ctx.services.settings_.language.has_value());
    CHECK(*r.ctx.services.settings_.language == app::Language::en);
    r.ctx.click(opt_at(o, section_id(4, true)));  // drag scrolling, left button = ON
    CHECK(r.ctx.services.settings_.extras.drag_scrolling);
    r.ctx.click(opt_at(o, section_id(4, false)));  // right button = OFF
    CHECK_FALSE(r.ctx.services.settings_.extras.drag_scrolling);
    r.ctx.click(opt_at(o, section_id(5, false)));  // BAUVORSCHAU AUS / EIN
    CHECK_FALSE(r.ctx.services.settings_.extras.ghost_preview);
    r.ctx.click(opt_at(o, section_id(5, true)));
    CHECK(r.ctx.services.settings_.extras.ghost_preview);
    CHECK(r.ctx.fb.at({o.x + opt_box(section_id(5, true)).x + 2, o.y + opt_box(section_id(5, true)).y + 2}) == 0xCB);
    r.ctx.click(opt_at(o, section_id(0, true)));  // language: the first name = Deutsch
    CHECK(*r.ctx.services.settings_.language == app::Language::de);
    CHECK(r.ctx.services.changed == 14);
    r.ctx.click({o.x + 100, o.y + 5}, ui::Button::left);    // the frame above the first bar: nothing
    r.ctx.click({o.x + 300, o.y + 244}, ui::Button::left);  // between the top block and the rows of two: nothing
    CHECK(r.ctx.services.changed == 14);
    r.ctx.click({10, 10}, ui::Button::right);
    CHECK(r.wm.empty());
    CHECK(r.ctx.fb.at(o) == 0x33);
    CHECK(r.ctx.fb.at({o.x + 407, o.y + h - 1}) == 0x33);
}

TEST_CASE("options window: on a screen too low for the content it scrolls as a whole; every option and the volumes",
          "[app][windows][system]") {
    // 400 rows: room for 352 (the 16-row top bar above, the 32-row bottom bar below, #158), the content is taller: the
    // scroll column, 428 wide, centred across, right under the top bar.
    Rig r({640, 400});
    REQUIRE(r.ctx.open("options"));
    constexpr std::int32_t h = 352;
    const render::Point o{(640 - 428) / 2, 16};
    app::Settings& s = r.ctx.services.settings_;
    CHECK(r.ctx.fb.at(o) == ui::colour::black);
    CHECK(r.ctx.fb.at({o.x + 427, o.y + h - 1}) == ui::colour::black);
    // Thumb at the top of the track (y 30..h - 31), not at its bottom.
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + 30 + 5}) == ui::colour::white);
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + h - 31 - 2}) != ui::colour::white);
    // The wheel anywhere over the window scrolls it (here over the right column, away from the volume sliders).
    r.wm.wheel(r.ctx, -1, {o.x + 300, o.y + 50});  // one stop: not at the end yet
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + h - 31 - 2}) != ui::colour::white);
    r.wm.wheel(r.ctx, -10, {o.x + 300, o.y + 50});  // kept at the end
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + h - 31 - 2}) == ui::colour::white);
    // A wheel outside the window does nothing.
    r.wm.wheel(r.ctx, 5, {5, 5});
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + h - 31 - 2}) == ui::colour::white);

    // At the end (content row kOptionsContentHeight - h at the top) the sections are in view: the right button
    // turns it off, the left one on (language: English / Deutsch, wheel: SCROLLEN / ZOOM).
    const std::int32_t end = app::kOptionsContentHeight - h;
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
        [&s] { return s.extras.better_menus; },
        [&s] { return s.mouse_confine; },
    };
    // Sections above the end's view (SPRACHE since the graphics rows, #180) are tried scrolled back to the top.
    for (std::size_t k = 0; k < sections.size(); ++k) {
        CAPTURE(k);
        const auto on = sections[k];
        const int section = static_cast<int>(k);
        const render::Rect b = opt_box(section_id(section, true));
        const bool top = b.y < end;
        if (top) {
            r.wm.wheel(r.ctx, 30, {o.x + 300, o.y + 50});
        }
        const std::int32_t offset = top ? 0 : end;
        r.ctx.click(opt_at(o, section_id(section, false), offset));
        CHECK_FALSE(on());
        r.ctx.click(opt_at(o, section_id(section, true), offset));
        CHECK(on());
        CHECK(r.ctx.fb.at({o.x + b.x + 2, o.y + b.y + 2 - offset}) == 0xCB);  // the left button chosen
        if (top) {
            r.wm.wheel(r.ctx, -30, {o.x + 300, o.y + 50});
        }
    }
    // BILDER (#181), the last section: one row of four buttons, 13 characters "BMP (CLASSIC)" fit the first; a click
    // on button m sets the mode m (BMP (CLASSIC) = better pictures off, the others on with their format).
    const int pictures = static_cast<int>(sections.size());
    const auto picture_button = [&](int m) { return static_cast<std::uint16_t>(section_id(pictures, true) + m); };
    CHECK(opt_box(picture_button(0)).w >= 13 * 8 + 2);
    CHECK(opt_box(picture_button(0)).w > opt_box(picture_button(1)).w);  // unequal widths
    CHECK(opt_box(picture_button(1)).y == opt_box(picture_button(3)).y);
    CHECK(opt_box(picture_button(2)).x > opt_box(picture_button(1)).x);
    // The ids after the four BILDER buttons are GRAFIK's VOLLBILD and FENSTER (#180), in a row of their own.
    CHECK(picture_button(3) + 1 == app::kOptionsFullscreen);
    CHECK(opt_box(app::kOptionsFullscreen).y > opt_box(picture_button(0)).y);
    // TASTENBELEGUNG (#212): the right cell of the GRAFIK row, a column wide, the last id.
    CHECK(opt_box(app::kOptionsKeys).y == opt_box(app::kOptionsFullscreen).y);
    CHECK(opt_box(app::kOptionsKeys).x > opt_box(app::kOptionsWindowed).x);
    CHECK(opt_box(app::kOptionsKeys).w == 194);
    CHECK(s.extras.picture_format == content::ImageFormat::bmp);
    CHECK_FALSE(s.extras.better_pictures);
    const std::array<content::ImageFormat, 4> formats{content::ImageFormat::bmp, content::ImageFormat::bmp,
                                                      content::ImageFormat::png, content::ImageFormat::jpg};
    // The pictures row sits just above the end's view since the page grew (#288): one wheel stop up shows it, its bar
    // 9 rows below the window's top (the stop before the end).
    const std::int32_t pictures_at = opt_box(picture_button(0)).y - 15 - 9;
    REQUIRE(pictures_at < end);
    r.wm.wheel(r.ctx, 1, {o.x + 300, o.y + 50});
    for (const int m : {2, 3, 1, 0}) {
        CAPTURE(m);
        r.ctx.click(opt_at(o, picture_button(m), pictures_at));
        CHECK(s.extras.better_pictures == (m != 0));
        CHECK(s.extras.picture_format == formats[static_cast<std::size_t>(m)]);
    }
    // Back at the top: the volume sliders under MUSIK (#97), music cells at y 168, effects cells at y 216; cell c at
    // x 35 + 4 c sets 2 c, the arrows step one cell, the wheel over a slider scrolls the page (#182).
    r.wm.wheel(r.ctx, 10, {o.x + 300, o.y + 50});
    const std::int32_t music = app::kOptionsVolumeY + 15;
    const std::int32_t effects = music + app::kOptionsVolumePitch;
    r.ctx.click({o.x + 35 + 4 * 10 + 1, o.y + music + 8});
    CHECK(s.music_volume == 20);
    CHECK(r.ctx.fb.at({o.x + 35 + 4 * 10 + 1, o.y + music + 8}) == 0xBB);  // the chosen cell stays black (#408)
    CHECK(r.ctx.fb.at({o.x + 35 + 4 * 11 + 1, o.y + music + 8}) == 0x0B);
    r.ctx.click({o.x + 8 + 10, o.y + music + 8});  // music -
    CHECK(s.music_volume == 18);
    r.ctx.click({o.x + 240 + 10, o.y + music + 8});  // music +
    CHECK(s.music_volume == 20);
    r.ctx.click({o.x + 35 + 1, o.y + effects + 8});  // effects cell 0 = off
    CHECK(s.effects_volume == 0);
    CHECK(r.ctx.fb.at({o.x + 35 + 1, o.y + effects + 8}) == 0xCC);  // off, stays (#408)
    r.wm.wheel(r.ctx, -3, {o.x + 100, o.y + effects + 4});  // the wheel over the effects slider scrolls the page (#182)
    CHECK(s.effects_volume == 0);                           // and does not change the volume
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + 30 + 5}) != ui::colour::white);  // the thumb moved
    r.wm.wheel(r.ctx, 10, {o.x + 300, o.y + 50});                            // back to the top
    CHECK(r.ctx.fb.at({o.x + 407 + 6, o.y + 30 + 5}) == ui::colour::white);
    r.ctx.click(opt_at(o, 1000));  // 12 ST. at its place
    CHECK(s.hour12);
    r.ctx.click({5, 5}, ui::Button::right);
    CHECK(r.wm.empty());
}

TEST_CASE("options window: Modern centres the original's section captions in their new bars, Classic keeps them",
          "[app][windows][system]") {
    // Ink in the caption rows of the bar at (x1..x2, bar_y) of the window at `o`.
    const auto ink = [](Rig& r, render::Point o, std::int32_t bar_y, std::int32_t x1, std::int32_t x2) {
        int n = 0;
        for (std::int32_t y = o.y + bar_y + 2; y <= o.y + bar_y + 11; ++y) {
            for (std::int32_t x = o.x + x1; x <= o.x + x2; ++x) {
                n += r.ctx.fb.at({x, y}) != ui::colour::white ? 1 : 0;
            }
        }
        return n;
    };
    {
        // Classic: ZEITANZEIGE in its bar (8, 9, 256 x 13) at the original's x 24.
        Rig r;
        r.ctx.services.settings_.extras.classic_canvas = true;
        REQUIRE(r.ctx.open("options"));
        const render::Point o{136, 96};
        CHECK(ink(r, o, 9, 24, 40) > 0);
        CHECK(ink(r, o, 9, 130, 180) == 0);
    }
    {
        // Modern: ZEITANZEIGE tops the right column (272, 9, 128): centred at 272 + (128 - 99) / 2 = 286; MUSIK has the
        // bar at (8, 9, 256): centred at 8 + (256 - 45) / 2 = 113.
        Rig r(kOptScreen);
        REQUIRE(r.ctx.open("options"));
        CHECK(ink(r, kOpt, 9, 276, 283) == 0);
        CHECK(ink(r, kOpt, 9, 286, 300) > 0);
        CHECK(ink(r, kOpt, 9, 24, 40) == 0);
        CHECK(ink(r, kOpt, 9, 113, 150) > 0);
    }
}

TEST_CASE("options window has no Classic row: Classic is per launch (KLASSISCH / --classic, #92)",
          "[app][windows][system]") {
    Rig r(kOptScreen);
    REQUIRE(r.ctx.open("options"));
    // No section switches the Classic canvas: every remake button of the window leaves it off (the last section,
    // BILDFORMAT, has one button).
    for (int k = 0; k < 13; ++k) {
        r.ctx.click(opt_at(kOpt, section_id(k, true)));
        r.ctx.click(opt_at(kOpt, section_id(k, false)));
        CHECK_FALSE(r.ctx.services.settings_.extras.classic_canvas);
    }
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

TEST_CASE("Enter: Modern confirms the text input and the question, Classic only clicks at the mouse (ptk2)",
          "[app][windows][system]") {
    for (const bool modern : {true, false}) {
        Rig r;
        r.ctx.modern = modern;
        std::vector<std::string> accepted;
        std::vector<bool> answers;
        const render::Point at{200, 140};
        const auto edit = [&] {
            app::request_text_input({.at = at, .text = "AB", .max_length = 5, .on_accept = [&](const std::string& s) {
                                         accepted.push_back(s);
                                     }});
            return r.ctx.open("text_input");
        };
        const auto ask = [&] {
            app::request_question({.lines = {"OK?"}, .on_answer = [&](bool yes) { answers.push_back(yes); }});
            return r.ctx.open("question");
        };
        r.ctx.desk->input().mouse_move({5, 5});  // over no box
        REQUIRE(edit());
        r.ctx.enter();
        CHECK(accepted.size() == (modern ? 1U : 0U));
        CHECK(r.wm.empty() == modern);
        if (!modern) {
            r.ctx.click({10, 10}, ui::Button::right);  // Esc cancels in both
            CHECK(r.wm.empty());
        }
        REQUIRE(ask());
        r.ctx.enter();
        CHECK(answers == (modern ? std::vector<bool>{true} : std::vector<bool>{}));
        CHECK(r.wm.empty() == modern);
        if (!modern) {
            r.ctx.click({10, 10}, ui::Button::right);
            CHECK(answers.empty());
            CHECK(r.wm.empty());
        }
    }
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

TEST_CASE("sliders: the hovered cell is yellow, the chosen one stays black (#319, #405)",
          "[app][windows][system][319]") {
    // #405 (original, headless capture): only the cell under the pointer is yellow (0xB7), the chosen one stays black.
    SECTION("Spieltakt Modern") {
        Rig r;
        REQUIRE(r.ctx.open("speed"));
        const auto cell = [](int c) { return render::Point{240 + 38 + 4 * c + 1, 100 + 36}; };
        move_to(r, {10, 10});
        CHECK(r.ctx.fb.at(cell(40)) == 0xBB);
        move_to(r, cell(3));  // over a cell that is not the chosen one
        CHECK(r.ctx.fb.at(cell(3)) == 0xB7);
        CHECK(r.ctx.fb.at(cell(4)) == 0x0B);
        CHECK(r.ctx.fb.at(cell(40)) == 0xBB);
        move_to(r, cell(40));  // over the chosen cell: stays black
        CHECK(r.ctx.fb.at(cell(40)) == 0xBB);
        CHECK(r.ctx.fb.at(cell(3)) == 0x0B);
        move_to(r, {10, 10});
        CHECK(r.ctx.fb.at(cell(40)) == 0xBB);
    }
    SECTION("Spieltakt Classic") {
        Rig r;
        r.ctx.services.settings_.extras.classic_canvas = true;
        REQUIRE(r.ctx.open("speed"));
        const auto cell = [](int c) { return render::Point{240 + 38 + 4 * c + 1, 100 + 36}; };
        move_to(r, cell(3));
        CHECK(r.ctx.fb.at(cell(3)) == 0xB7);
        CHECK(r.ctx.fb.at(cell(40)) == 0xBB);
        move_to(r, {240 + 38 + 4 * 5 + 3, 100 + 36});  // the gap: nothing yellow in Classic
        CHECK(r.ctx.fb.at(cell(3)) == 0x0B);
        CHECK(r.ctx.fb.at(cell(5)) == 0x0B);
        move_to(r, cell(40));
        CHECK(r.ctx.fb.at(cell(40)) == 0xBB);
    }
    SECTION("Optionen volume") {
        Rig r(kOptScreen);
        REQUIRE(r.ctx.open("options"));
        const std::int32_t y = kOpt.y + app::kOptionsVolumeY + 15 + 8;
        const auto cell = [&](int c) { return render::Point{kOpt.x + 35 + 4 * c + 1, y}; };
        const int chosen = r.ctx.services.settings_.music_volume / 2;
        REQUIRE(chosen > 3);
        move_to(r, cell(3));
        CHECK(r.ctx.fb.at(cell(3)) == 0xB7);
        CHECK(r.ctx.fb.at(cell(4)) == 0x0B);
        CHECK(r.ctx.fb.at(cell(chosen)) == 0xBB);
        move_to(r, cell(chosen));  // the chosen cell stays black
        CHECK(r.ctx.fb.at(cell(chosen)) == 0xBB);
        CHECK(r.ctx.fb.at(cell(3)) == 0x0B);
    }
    SECTION("Optionen volume Classic") {
        // The original's Optionen window has no volume sliders: Classic draws none, so nothing turns yellow.
        Rig r(kOptScreen);
        r.ctx.services.settings_.extras.classic_canvas = true;
        REQUIRE(r.ctx.open("options"));
        const std::int32_t y = kOpt.y + app::kOptionsVolumeY + 15 + 8;
        for (int c : {3, 20}) {
            move_to(r, {kOpt.x + 35 + 4 * c + 1, y});
            CHECK(r.ctx.fb.at({kOpt.x + 35 + 4 * c + 1, y}) != 0xB7);
        }
    }
}
