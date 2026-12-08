// The game-UI window framework (docs/roadmap/game-ui.md G0b): registry contents, every entry opens and closes, and the
// modal semantics of the original (own event loop, Esc / right click only, reverse closing, map redraw, non-modal
// routing and refresh) on synthetic A4.FMT data.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../../ui/ui_test_support.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;
using app::Step;

// Records what the windows ask of the game.
class FakeContext final : public app::WindowContext {
public:
    FakeContext()
        : font(make_font(16, "ABC")),
          fmt(make_fmt(100, {win(40, 120, 80, {rec('D', {8, 9, 100, 13}, ""), rec('B', {10, 30, 40, 20}, "A")}),
                             win(41, 60, 40, {rec('B', {4, 4, 30, 20}, "B")})})),
          fb({640, 480}, 0x33) {
        ui::UiResources res{.fmt = &fmt, .fonts = {&font, &font, &font, &font}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
    }

    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return nullptr; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    sim::cmd::Result issue(const sim::cmd::Command& c) override {
        issued.emplace_back(sim::cmd::name(c));
        return {};
    }
    void message(int speaker, int dialog) override {
        messages.push_back(std::to_string(speaker) + "/" + std::to_string(dialog));
    }
    void own_message(const std::string& text) override { messages.push_back(text); }
    void tool_chosen(int tool) override { tools.push_back(tool); }
    bool open_window(std::string_view name) override {
        const app::WindowEntry* e = app::find_window(name);
        return e != nullptr && manager != nullptr && manager->open(*this, *e);
    }
    void open_legacy(app::LegacyWindow w) override { legacy.push_back(w); }
    void redraw_map() override { ++map_redraws; }
    void view_bounds_changed() override { ++bounds_changes; }
    void play_sound(std::string_view clip) override { sounds.emplace_back(clip); }
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}

    void click(render::Point p, ui::Button b = ui::Button::left) {
        desk->input().mouse_move(p);
        desk->input().mouse_button(b, true);
        desk->input().mouse_button(b, false);
    }

    formats::BitmapFont font;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    app::WindowManager* manager = nullptr;
    std::vector<std::string> issued;
    std::vector<std::string> messages;
    std::vector<int> tools;
    std::vector<app::LegacyWindow> legacy;
    std::vector<std::string> sounds;
    int map_redraws = 0;
    int bounds_changes = 0;
};

// A window drawn from A4.FMT window `id` at `at`, logging its events and refreshes.
struct Log {
    std::vector<std::string> lines;
};

class TestWindow final : public app::GameWindow {
public:
    TestWindow(Log& log, std::uint32_t id, render::Point at, bool is_modal = true,
               app::CloseRule close_on = app::CloseRule::escape_only)
        : log_(&log), id_(id), at_(at), modal_(is_modal), rule_(close_on) {}
    Step open(app::WindowContext& ctx) override {
        if (modal_) {
            set_hit_offset(at_);  // window-relative boxes, the original's usual call
        }
        draw_fmt(ctx, id_, at_);
        log_->lines.push_back("open " + std::to_string(id_));
        return Step::keep;
    }
    Step on_event(app::WindowContext& /*ctx*/, std::uint16_t code) override {
        log_->lines.push_back("event " + std::to_string(id_) + " " + std::to_string(code));
        return id_ == 41 ? Step::close : Step::keep;
    }
    void on_day(app::WindowContext& /*ctx*/) override { log_->lines.push_back("day " + std::to_string(id_)); }
    void close(app::WindowContext& ctx) override {
        log_->lines.push_back("close " + std::to_string(id_));
        GameWindow::close(ctx);
    }
    [[nodiscard]] bool modal() const noexcept override { return modal_; }
    [[nodiscard]] app::CloseRule close_rule() const noexcept override { return rule_; }
    [[nodiscard]] bool shrinks_map_view() const noexcept override { return id_ == 40; }
    [[nodiscard]] bool report_on_press() const noexcept override;

private:
    Log* log_;
    std::uint32_t id_;
    render::Point at_;
    bool modal_;
    app::CloseRule rule_;
};

Log g_log;  // the factories below are plain function pointers
bool g_modal = true;
bool g_held = false;  // poll in held mode, like the map tools

bool TestWindow::report_on_press() const noexcept {
    return !g_held;
}
app::CloseRule g_rule = app::CloseRule::escape_only;

std::unique_ptr<app::GameWindow> make_parent(const app::WindowEntry& /*e*/) {
    return std::make_unique<TestWindow>(g_log, 40, render::Point{100, 100}, g_modal, g_rule);
}
std::unique_ptr<app::GameWindow> make_child(const app::WindowEntry& /*e*/) {
    return std::make_unique<TestWindow>(g_log, 41, render::Point{150, 120});
}

const app::WindowEntry kToolEntry{
    .name = "test_tool", .trigger = app::Trigger::tool, .event = 0x10A, .fmt_id = 40, .make = &make_parent};

const app::WindowEntry kParent{
    .name = "test_parent", .fmt_id = 40, .open_command = sim::cmd::ReportOpen{}, .make = &make_parent};

}  // namespace

TEST_CASE("window registry: one entry per window of ui.md 8.1, unique keys, the opening commands", "[app][windows]") {
    const auto all = app::window_registry();
    std::set<std::string_view> names;
    std::set<std::pair<app::Trigger, std::uint16_t>> events;
    for (const app::WindowEntry& e : all) {
        INFO(e.name);
        CHECK(names.insert(e.name).second);
        CHECK(e.make != nullptr);
        CHECK_FALSE(e.title.empty());
        CHECK_FALSE(e.package.empty());
        if (e.event != 0) {
            CHECK(events.insert({e.trigger, e.event}).second);
        }
    }
    // Bottom bar 0x89..0x8E, left panel 0x80 / 0x82 / 0x83, System menu 0xA3..0xA7.
    for (std::uint16_t c = 0x89; c <= 0x8E; ++c) {
        CHECK(app::find_window(app::Trigger::bottom_bar, c) != nullptr);
    }
    for (const std::uint16_t c : {std::uint16_t{0x80}, std::uint16_t{0x82}, std::uint16_t{0x83}}) {
        CHECK(app::find_window(app::Trigger::left_panel, c) != nullptr);
    }
    for (std::uint16_t c = 0xA3; c <= 0xA7; ++c) {
        CHECK(app::find_window(app::Trigger::system_menu, c) != nullptr);
    }
    // Tool k: event 0x100 + k, window k + 30 (ui.md 16.1).
    for (std::uint16_t k = 0; k <= 26; ++k) {
        const app::WindowEntry* e = app::find_window(app::Trigger::tool, static_cast<std::uint16_t>(0x100 + k));
        REQUIRE(e != nullptr);
        CHECK(e->fmt_id == k + 30);
    }
    const app::WindowEntry* station = app::find_window(app::Trigger::map_click, 0xA0);
    REQUIRE(station != nullptr);
    CHECK(station->name == "station_window");
    const app::WindowEntry* input = app::find_window_by_fmt(19);
    REQUIRE(input != nullptr);
    CHECK(input->name == "text_input");
    CHECK(app::find_window_by_fmt(-1) == nullptr);
    CHECK(app::find_window("nope") == nullptr);
    // ui.md 8.4: the three windows that change the game state when opened.
    const auto command = [](std::string_view name) {
        const app::WindowEntry* e = app::find_window(name);
        return e != nullptr && e->open_command ? std::string(sim::cmd::name(*e->open_command)) : std::string{};
    };
    CHECK(command("report") == "report_open");
    CHECK(command("subsidiaries") == "subsidiary_market_open");
    CHECK(command("growth") == "growth_open");
    CHECK(command("bank").empty());  // bank_open is issued by the bank window itself (refusals)
}

TEST_CASE("window registry: every entry opens and closes (stub message, legacy window or silent)", "[app][windows]") {
    const app::WindowEntry* station = app::find_window("station_window");
    REQUIRE(station != nullptr);
    const app::WindowEntry* left_panel = app::find_window("submenu_trains");
    REQUIRE(left_panel != nullptr);
    const app::WindowEntry* report = app::find_window("report");  // G5: without a game it closes silently
    REQUIRE(report != nullptr);
    // Windows a package implemented: they need the app's services (settings, System menu) or draw banners that stay
    // until a click; their own tests are in system_windows_test.cpp.
    const auto implemented = [](std::string_view name) {
        return name == "options" || name == "speed" || name == "pause_program" || name == "quit" ||
               name == "pause_banner" || name == "disk_error" || name == "bmp_write_error" || name == "text_input" ||
               name == "bmp_export" || name == "question" || name == "display_mode" || name == "view_rotate" ||
               name == "view_level" || name == "fast_forward_banner" || name == "overlay_menu" ||
               name == "online_codes" ||                               // map_window_options_test.cpp
               (name.starts_with("info") && name != "info_name_bar");  // info*: G11, tests in game_info_test.cpp
    };
    const app::WindowEntry* track_tools = app::find_window("tool_rail");
    REQUIRE(track_tools != nullptr);
    const app::WindowEntry* building_tools = app::find_window("tool_factory");
    REQUIRE(building_tools != nullptr);
    const app::WindowEntry* vehicle_tools = app::find_window("tool_train_purchase");
    REQUIRE(vehicle_tools != nullptr);
    const app::WindowEntry* schedule_tools = app::find_window("tool_train_schedule");
    REQUIRE(schedule_tools != nullptr);
    for (const app::WindowEntry& e : app::window_registry()) {
        INFO(e.name);
        if (e.make == left_panel->make) {
            continue;  // G1: a real non-modal window (tests/app/windows/left_panel_test.cpp)
        }
        if (e.name == "bank") {
            continue;  // implemented (G9): needs a game; tests/app/windows/bank_test.cpp
        }
        if (e.make == track_tools->make) {
            continue;  // G2a: real tool sessions (tests/app/tools/track_tools_test.cpp)
        }
        if (e.make == building_tools->make) {
            continue;  // G2c: building, land, airport and port tools (tests/app/tools/building_tools_test.cpp)
        }
        if (e.name == "tool_station" || e.name == "tool_bus_stop") {
            continue;  // G2b: real tool sessions (tests/app/tools/station_tools_test.cpp)
        }
        if (e.make == vehicle_tools->make || e.make == schedule_tools->make) {
            continue;  // G3: real windows (tests/app/tools/vehicle_tools_test.cpp, schedule_tools_test.cpp)
        }
        FakeContext ctx;
        app::WindowManager wm;
        ctx.manager = &wm;
        const std::vector<std::uint8_t> before(ctx.fb.pixels().begin(), ctx.fb.pixels().end());
        if (implemented(e.name)) {
            static_cast<void>(wm.open(ctx, e));  // closes at once without services, or stays as a banner
            wm.close_all(ctx);
            CHECK(wm.empty());
            CHECK(ctx.messages.empty());
            continue;
        }
        // Stubs close at once: nothing stays open, the screen is unchanged.
        CHECK_FALSE(wm.open(ctx, e));
        CHECK(wm.empty());
        CHECK_FALSE(wm.modal_open());
        CHECK(std::vector<std::uint8_t>(ctx.fb.pixels().begin(), ctx.fb.pixels().end()) == before);
        CHECK(ctx.issued.size() == (e.open_command ? 1U : 0U));
        const std::size_t effects = ctx.messages.size() + ctx.legacy.size();
        if (e.make == station->make || e.name == "sales_bar" || e.make == report->make || e.name == "growth" ||
            e.name == "vehicle_panel" || e.name == "stock_market" || e.name == "subsidiaries" || e.name == "tool_hgv" ||
            e.name == "tool_maglev") {
            CHECK(effects == 0);  // silent: no message on every map click; these windows need a game
        } else {
            CHECK(effects == 1);
        }
        if (!ctx.messages.empty()) {
            CHECK(ctx.messages[0].find("NOCH NICHT UMGESETZT") != std::string::npos);
        }
    }
}

TEST_CASE("modal window: own event loop, only Esc or right click closes, children close in reverse order",
          "[app][windows]") {
    FakeContext ctx;
    app::WindowManager wm;
    ctx.manager = &wm;
    g_log = {};
    g_modal = true;
    g_rule = app::CloseRule::escape_only;
    const app::WindowEntry child{.name = "test_child", .fmt_id = 41, .make = &make_child};
    const std::vector<std::uint8_t> before(ctx.fb.pixels().begin(), ctx.fb.pixels().end());

    REQUIRE(wm.open(ctx, kParent));
    CHECK(ctx.issued == std::vector<std::string>{"report_open"});
    CHECK(wm.modal_open());
    CHECK(ctx.bounds_changes == 1);
    CHECK(ctx.fb.at({100, 100}) == ui::colour::black);  // frame drawn

    // A click outside the button or a key does nothing but is reported / ignored; the window stays.
    ctx.click({105, 170});
    wm.update(ctx);
    CHECK(wm.size() == 1);
    // The button (B at 10,30 40x20, id 1000).
    ctx.click({100 + 15, 100 + 35});
    wm.update(ctx);
    CHECK(g_log.lines.back() == "event 40 1000");
    CHECK(wm.size() == 1);

    // A child on top gets the events; its button closes it, then the parent has them again.
    REQUIRE(wm.open(ctx, child));
    CHECK(wm.names() == std::vector<std::string_view>{"test_parent", "test_child"});
    ctx.click({100 + 15, 100 + 35});  // the parent's button: not in the child's table
    wm.update(ctx);
    CHECK(g_log.lines.back() == "open 41");  // the parent got nothing
    ctx.click({150 + 5, 120 + 5});
    wm.update(ctx);
    CHECK(g_log.lines.back() == "close 41");
    CHECK(wm.names() == std::vector<std::string_view>{"test_parent"});
    CHECK(ctx.map_redraws == 1);

    // Two windows again; Esc (right click) closes only the top one; close_all closes the rest in reverse order.
    REQUIRE(wm.open(ctx, child));
    ctx.click({300, 300}, ui::Button::right);
    wm.update(ctx);
    CHECK(wm.names() == std::vector<std::string_view>{"test_parent"});
    REQUIRE(wm.open(ctx, child));
    g_log.lines.clear();
    wm.close_all(ctx);
    CHECK(g_log.lines == std::vector<std::string>{"close 41", "close 40"});
    CHECK(wm.empty());
    CHECK(ctx.bounds_changes == 2);
    // Every background restored: the screen is as before.
    CHECK(std::vector<std::uint8_t>(ctx.fb.pixels().begin(), ctx.fb.pixels().end()) == before);
}

TEST_CASE("a window opened while the button is held does not get that click (several frames, held mode)",
          "[app][windows]") {
    FakeContext ctx;
    app::WindowManager wm;
    g_log = {};
    g_modal = true;
    g_held = true;
    g_rule = app::CloseRule::escape_only;
    // The opener's poll took the press; the button stays down over the new window's button (B at 10,30, id 1000).
    ctx.desk->input().mouse_move({100 + 15, 100 + 35});
    ctx.desk->input().mouse_button(ui::Button::left, true);
    static_cast<void>(ctx.desk->poll({}));
    REQUIRE(wm.open(ctx, kParent));
    for (int frame = 0; frame < 4; ++frame) {
        wm.update(ctx);
    }
    CHECK(g_log.lines == std::vector<std::string>{"open 40"});
    // The release ends the opening click; it reports nothing either.
    ctx.desk->input().mouse_button(ui::Button::left, false);
    wm.update(ctx);
    wm.update(ctx);
    CHECK(g_log.lines == std::vector<std::string>{"open 40"});
    // The next press is the window's: held mode reports it every poll while the button is down.
    ctx.desk->input().mouse_button(ui::Button::left, true);
    wm.update(ctx);
    CHECK(g_log.lines.back() == "event 40 1000");
    ctx.desk->input().mouse_button(ui::Button::left, false);
    // A release and a new press between two polls also end the wait.
    g_log = {};
    wm.close_all(ctx);
    ctx.desk->input().mouse_button(ui::Button::left, true);
    static_cast<void>(ctx.desk->poll({}));
    REQUIRE(wm.open(ctx, kParent));
    wm.update(ctx);
    ctx.desk->input().mouse_button(ui::Button::left, false);
    ctx.desk->input().mouse_button(ui::Button::left, true);
    wm.update(ctx);
    CHECK(g_log.lines.back() == "event 40 1000");
    ctx.desk->input().mouse_button(ui::Button::left, false);
    wm.close_all(ctx);
    g_held = false;
}

TEST_CASE("modal window with CloseRule::any_event closes on any key or click", "[app][windows]") {
    FakeContext ctx;
    app::WindowManager wm;
    g_log = {};
    g_modal = true;
    g_rule = app::CloseRule::any_event;
    REQUIRE(wm.open(ctx, kParent));
    ctx.desk->input().key({.key = ui::Key::character, .ch = 'x'});
    wm.update(ctx);
    CHECK(wm.empty());
    CHECK(ctx.map_redraws == 1);
    g_rule = app::CloseRule::escape_only;
}

TEST_CASE("non-modal window: polled with the map tables, gets its ids and the daily refresh", "[app][windows]") {
    FakeContext ctx;
    app::WindowManager wm;
    g_log = {};
    g_modal = false;
    REQUIRE(wm.open(ctx, kParent));
    CHECK_FALSE(wm.modal_open());
    std::vector<const ui::HitTable*> tables;
    wm.collect_tables(tables);
    REQUIRE(tables.size() == 1);
    CHECK(app::table_reports(*tables[0], 1000));
    CHECK_FALSE(app::table_reports(*tables[0], 0x89));
    // Absolute boxes (offset 0): the button at (110, 130).
    const std::array<const ui::HitTable*, 1> poll_tables{tables[0]};
    ctx.click({112, 135});
    const ui::PollResult r = ctx.desk->poll({.tables = poll_tables});
    CHECK(r.code == 1000);
    CHECK(wm.offer(ctx, r.code));
    CHECK(g_log.lines.back() == "event 40 1000");
    CHECK_FALSE(wm.offer(ctx, 0x89));  // a map-screen code is not the window's
    wm.day(ctx);
    CHECK(g_log.lines.back() == "day 40");
    wm.close_top(ctx);
    CHECK(wm.empty());
    g_modal = true;
}

TEST_CASE("table_reports: boxes, grids, disabled entries and the end entry", "[app][windows]") {
    ui::HitEntry grid{.kind = 10, .columns = 1, .rows = 10};
    const ui::HitTable t{ui::make_box(ui::kHitAbsolute, 1000, 0, 0, 1, 1), ui::HitEntry{.kind = -2, .id = 1001}, grid,
                         ui::HitEntry{}, ui::make_box(ui::kHitAbsolute, 1002, 0, 0, 1, 1)};
    CHECK(app::table_reports(t, 1000));
    CHECK_FALSE(app::table_reports(t, 1001));  // disabled
    CHECK(app::table_reports(t, 0x100));       // grid kind 10: ids 256..265
    CHECK(app::table_reports(t, 0x109));
    CHECK_FALSE(app::table_reports(t, 0x10A));
    CHECK_FALSE(app::table_reports(t, 1002));  // after the end entry
}

namespace {

// A window with scroll arrows (hit ids 1001 up, 1002 down), like a list window.
class ListWindow final : public app::GameWindow {
public:
    explicit ListWindow(std::vector<std::uint16_t>& events, bool arrows) : events_(&events), arrows_(arrows) {}
    Step open(app::WindowContext& ctx) override {
        draw_fmt(ctx, 40, {100, 100});
        if (arrows_) {
            set_wheel_codes(1001, 1002);
        }
        return Step::keep;
    }
    Step on_event(app::WindowContext& /*ctx*/, std::uint16_t code) override {
        events_->push_back(code);
        return code == 1002 && events_->size() > 3 ? Step::close : Step::keep;
    }

private:
    std::vector<std::uint16_t>* events_;
    bool arrows_;
};

std::vector<std::uint16_t> g_list_events;
bool g_list_arrows = true;
std::unique_ptr<app::GameWindow> make_list(const app::WindowEntry& /*e*/) {
    return std::make_unique<ListWindow>(g_list_events, g_list_arrows);
}

}  // namespace

TEST_CASE("window framework: the mouse wheel clicks the scroll arrows of the top modal window",
          "[app][windows][wheel]") {
    FakeContext ctx;
    app::WindowManager wm;
    ctx.manager = &wm;
    const app::WindowEntry list{.name = "test_list", .fmt_id = 40, .make = &make_list};
    g_list_events.clear();

    CHECK_FALSE(wm.wheel(ctx, 1, {120, 120}));  // nothing open
    g_list_arrows = true;
    REQUIRE(wm.open(ctx, list));
    CHECK(wm.wheel(ctx, 2, {120, 120}));  // two notches up
    CHECK(g_list_events == std::vector<std::uint16_t>{1001, 1001});
    g_list_events.clear();
    CHECK(wm.wheel(ctx, -1, {120, 120}));  // one down
    CHECK(g_list_events == std::vector<std::uint16_t>{1002});
    // The window closing itself (Step::close from the handler) is closed by the manager.
    CHECK(wm.wheel(ctx, -3, {120, 120}));
    CHECK(wm.empty());

    g_list_arrows = false;  // a modal window without arrows ignores the wheel
    g_list_events.clear();
    REQUIRE(wm.open(ctx, list));
    CHECK(wm.wheel(ctx, 1, {120, 120}));
    CHECK(g_list_events.empty());
    CHECK(wm.size() == 1);
}

TEST_CASE("a tool window reports its tool for the low-cash check, on open and on the repeated event (#282)",
          "[app][windows][lowcash]") {
    FakeContext ctx;
    app::WindowManager wm;
    g_log = {};
    g_modal = false;
    REQUIRE(wm.open(ctx, kToolEntry));
    REQUIRE(ctx.tools.size() == 1);
    CHECK(ctx.tools[0] == 10);          // event 0x10A = tool 10
    REQUIRE(wm.open(ctx, kToolEntry));  // the same event again: the window stays, the price check runs again
    CHECK(ctx.tools == std::vector<int>{10, 10});
    wm.close_all(ctx);
    // Other windows (a bottom-bar window, a left sub-menu) never report a tool.
    REQUIRE(wm.open(ctx, kParent));
    CHECK(ctx.tools.size() == 2);
    wm.close_all(ctx);
    g_modal = true;
}
