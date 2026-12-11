// Package G2a: the tool session and the track tools (ui.md 16.1-16.3, transport.md 3.8.2-3.8.3) on synthetic data.
// Pixel tests of the tool windows at Classic 640 x 480 (positions and colours of the capture of window 30: the
// selected mode button and variant icon green, the others grey, the price field at x 108), and the behaviour: a drag on
// the map issues the same track_drag command the sim's own tests use and builds the same layers as that command run
// directly; refusals show the original's message; Esc / right click end the session.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "../../../src/app/src/tools/tool_session.hpp"
#include "../../sim/build_test_util.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/rule_page.hpp"
#include "oa4/app/rule_window.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/window_memory.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/render/camera.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/portal.hpp"
#include "oa4/ui/message.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/world/map_data.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;
namespace cmd = sim::cmd;

constexpr std::uint8_t kMapFill = 0x33;
constexpr std::uint8_t kGrey = 0x0B;
constexpr std::uint8_t kGreen = 0xCB;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kInk = ui::kNumberBoxForeground;  // the price digits (shared number printer)
const render::Rect kView{32, 16, 448, 432};              // the Classic map view

// The records of the track tool windows (layout of the German A4.FMT; the I pictures' tile lists left out).
std::vector<formats::FmtRecord> track_window(std::int32_t buttons_y, const std::string& title,
                                             const std::vector<std::vector<std::int32_t>>& icons) {
    std::vector<formats::FmtRecord> r{rec('C', {6, buttons_y, 99, 20}, "VERLEGEN"),
                                      rec('C', {6, buttons_y + 20, 99, 20}, "ENTFERNEN"),
                                      rec('D', {6, buttons_y + 40, 99, 20}, ""), rec('D', {6, 9, 99, 20}, title)};
    for (const auto& i : icons) {
        r.push_back(rec('I', i));
    }
    return r;
}

formats::A4Fmt tool_fmt() {
    return make_fmt(
        100, {win(30, 112, 372,
                  track_window(302, "GLEIS",
                               {{6, 32, 99, 48, 532, 112, 4},
                                {6, 82, 99, 60, 533, 8, 4},
                                {6, 144, 99, 44, 534, 108, 104},
                                {6, 190, 99, 44, 535, 8, 0},
                                {6, 236, 99, 60, 536, 108, 4}})),
              win(35, 112, 372, track_window(302, "FAHRBAHN", {{6, 32, 99, 48, 537, 112, 4}})),
              win(50, 112, 228,
                  track_window(158, "TUNNEL", {{6, 32, 99, 56, 557, 120, 106}, {6, 90, 99, 56, 558, 120, 106}})),
              win(51, 112, 228, track_window(158, "BRUECKE", {{6, 32, 99, 56, 542, 0, 4}, {6, 90, 99, 56, 543, 0, 4}})),
              win(54, 112, 180, track_window(110, "S-BAHN", {{6, 32, 99, 64, 544, 4, 12}}))});
}

class ToolContext final : public app::WindowContext {
public:
    ToolContext()
        : l16(make_font(16, "", "0123456789,-")), f8(make_font(8, "")), fmt(tool_fmt()), fb({640, 480}, kMapFill) {
        ui::UiResources res{.fmt = &fmt, .fonts = {&l16, &l16, &f8, &f8}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
        world.state.cash = 100'000'000;
    }

    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return nullptr; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    cmd::Result issue(const cmd::Command& c) override {
        issued.push_back(c);
        return cmd::apply(c, target());
    }
    cmd::Result check(const cmd::Command& c) override {
        ++checks;
        checked.push_back(c);
        return cmd::validate(c, target());
    }
    void message(int speaker, int dialog) override {
        messages.push_back(std::to_string(speaker) + "/" + std::to_string(dialog));
    }
    void own_message(const std::string& text) override { messages.push_back(text); }
    void own_message_as(int speaker, const std::string& text) override {
        speakers.push_back(speaker);
        own_message(text);
    }
    std::vector<int> speakers;
    [[nodiscard]] bool modern_rules() override { return modern; }
    bool modern = false;  // a Modern run (#134)
    [[nodiscard]] bool modern_ui() override { return modern_canvas || modern_ui_on; }
    bool modern_canvas = false;  // the Modern canvas (#232: the nearest-cell drag line)
    [[nodiscard]] bool hover_removal() override { return hover; }
    [[nodiscard]] bool build_over_enabled() override { return over_extra; }
    bool hover = false;       // Modern: Ctrl + right click removes (#117)
    bool over_extra = false;  // the Optionen extra "build over" is on (#250)
    bool open_window(std::string_view name) override {
        const app::WindowEntry* e = child_windows ? app::find_window(name) : nullptr;
        return e != nullptr && manager.open(*this, *e);
    }
    bool child_windows = false;  // open_window opens registered windows (the question of #133)
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override { ++map_redraws; }
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    std::optional<render::MapViewport> map_viewport() override {
        const render::Magnifier m = map_magnifier();
        return render::make_viewport(camera, m.scale() > 1 ? m.source_rect() : kView, deepest);
    }
    const sim::transport::Network* network() override { return &world.net; }
    const sim::GameState* game_state() override { return &world.state; }
    [[nodiscard]] const sim::city::City* city_model() override { return &world.c; }
    std::int32_t deepest = 15;  // the view's deepest level D (2: the tunnel view of level 2)
    bool modern_ui_on = false;  // a Modern run's comfort keys (#198)
    [[nodiscard]] bool ghost_preview() override { return ghost; }
    bool ghost = false;  // the hover ghost (#360 records its commands)
    std::optional<app::MapPreview> preview_map(const cmd::Command& c, bool /*free*/, render::Rect /*clip*/) override {
        ghosts.push_back(c);
        app::MapPreview p;
        p.result = cmd::validate(c, target());
        return p;
    }
    std::vector<cmd::Command> ghosts;
    std::optional<MapViewSettings> map_view_settings(int /*window*/) override {
        return MapViewSettings{.level = deepest};
    }
    void set_map_view_settings(int /*window*/, const MapViewSettings& s) override {
        deepest = s.level;
        ++level_redraws;
    }
    int level_redraws = 0;
    render::Camera camera{.cell_x = 30, .cell_y = 20};
    render::Magnifier map_magnifier() override { return {kView, magnify}; }
    std::int32_t magnify = 1;  // 2: the map view magnified 2x (render/magnify.hpp)
    void paint_map(render::Rect clip) override { paints.push_back(clip); }

    cmd::Target target() {
        return {
            .state = &world.state, .rules = &world.rules, .net = &world.net, .city = &world.c, .controls = &controls};
    }

    void run() {
        for (int i = 0; i < 3; ++i) {
            manager.update(*this);
        }
    }
    void move(render::Point p) {
        desk->input().mouse_move(p);
        run();
    }
    void press(render::Point p, ui::Button b = ui::Button::left) {
        desk->input().mouse_move(p);
        desk->input().mouse_button(b, true);
        run();
    }
    void release(ui::Button b = ui::Button::left) {
        desk->input().mouse_button(b, false);
        run();
    }
    void click(render::Point p, ui::Button b = ui::Button::left) {
        press(p, b);
        release(b);
    }
    bool open(std::string_view name) {
        const app::WindowEntry* e = app::find_window(name);
        REQUIRE(e != nullptr);
        return manager.open(*this, *e);
    }
    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const { return fb.at({x, y}); }

    formats::BitmapFont l16;
    formats::BitmapFont f8;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    sim::test::BuildWorld world;
    cmd::Controls controls;
    app::WindowManager manager;
    std::vector<cmd::Command> issued;
    std::vector<std::string> messages;
    std::vector<render::Rect> paints;
    int checks = 0;
    std::vector<cmd::Command> checked;
    int map_redraws = 0;
};

}  // namespace

namespace {

// The screen point of map cell `cell` at the ground level (the middle of its diamond).
render::Point cell_point(sim::transport::Cell cell, render::Camera camera = {.cell_x = 30, .cell_y = 20}) {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    const render::MapViewport view = render::make_viewport(camera, kView);
    const render::Diamond d = render::cell_diamond(view, mh, {cell.x, cell.y}, 3);
    const render::Point p{d.corner[0].x, (d.corner[0].y + d.corner[3].y) / 2};
    REQUIRE(p.x >= 128);  // right of the tool window, inside the view
    REQUIRE(p.x < kView.x + kView.w);
    REQUIRE(p.y >= kView.y);
    REQUIRE(p.y < kView.y + kView.h);
    return p;
}

// The canvas point of a cell on the map magnified 2x: the cell is picked in the source picture (render/magnify.hpp).
render::Point cell_point_2x(sim::transport::Cell cell) {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    const render::Magnifier m{kView, 2};
    const render::MapViewport view = render::make_viewport(render::Camera{.cell_x = 30, .cell_y = 20}, m.source_rect());
    const render::Diamond d = render::cell_diamond(view, mh, {cell.x, cell.y}, 3);
    const render::Point p = m.to_canvas(render::Point{d.corner[0].x, (d.corner[0].y + d.corner[3].y) / 2});
    REQUIRE(p.x >= 128);
    REQUIRE(p.x < kView.x + kView.w);
    REQUIRE(p.y >= kView.y);
    REQUIRE(p.y < kView.y + kView.h);
    return p;
}

// Window 30 at (16, 16): the boxes of the capture (VERLEGEN 22..120 x 318..337, ENTFERNEN below, icons from y 48).
const render::Point kBuild{16 + 6 + 50, 16 + 302 + 10};
const render::Point kRemove{16 + 6 + 50, 16 + 322 + 10};
// The tunnel tool's window 50 is shorter (228 rows): its VERLEGEN box is at y 174..193. kBuild lies below it, on the
// map in Modern, where the map is picked below the tool window too (#222).
const render::Point kTunnelBuild{16 + 6 + 50, 16 + 158 + 10};
render::Point icon(int i) {
    constexpr std::array<std::int32_t, 5> kY{32, 82, 144, 190, 236};
    return {16 + 6 + 50, 16 + kY[static_cast<std::size_t>(i)] + 20};
}

// Every pixel of the map part right of the tool window still has the map's colour (no outline left behind).
bool map_clean(const ToolContext& ctx) {
    for (std::int32_t y = kView.y; y < kView.y + kView.h; ++y) {
        for (std::int32_t x = 128; x < kView.x + kView.w; ++x) {
            if (ctx.at(x, y) != kMapFill) {
                return false;
            }
        }
    }
    return true;
}

// The dash cell of the price field (454e:22f8 without a preview): x 104, glyph rows from the box top + 4 (the box of
// window 30 starts at window y 342); a set pixel of the test font's left column.
constexpr std::int32_t kDashX = 104;
constexpr std::int32_t kDashY = 16 + 342 + 4;

bool dash_inked(const ToolContext& ctx) {
    for (std::int32_t y = kDashY; y < kDashY + 14; ++y) {
        if (ctx.at(kDashX, y) == kInk) {
            return true;
        }
    }
    return false;
}

int map_changed(const ToolContext& ctx) {
    int n = 0;
    for (std::int32_t y = kView.y; y < kView.y + kView.h; ++y) {
        for (std::int32_t x = 128; x < kView.x + kView.w; ++x) {
            n += ctx.at(x, y) != kMapFill ? 1 : 0;
        }
    }
    return n;
}

// A fresh session of `name` in build mode with the first variant (mode and variants live for the run, like the
// original's DGROUP bytes).
void open_fresh(ToolContext& ctx, std::string_view name) {
    REQUIRE(ctx.open(name));
    ctx.click(kBuild);
    ctx.click(icon(0));
    ctx.move({300, 40});
}

}  // namespace

TEST_CASE("tool session: window 30 at (16, 16) with the marks of the capture", "[app][tools][g2a]") {
    ToolContext ctx;
    open_fresh(ctx, "tool_rail");
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_rail"});
    // Frame and title box of the window (16..127 x 16..387).
    CHECK(ctx.at(16 + 6 + 2, 16 + 9 + 2) == kWhite);
    // VERLEGEN green, ENTFERNEN grey; the first icon (flat track) green, the others grey (capture tools/01).
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGreen);
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGrey);
    CHECK(ctx.at(icon(0).x, icon(0).y) == kGreen);
    for (int i = 1; i < 5; ++i) {
        CHECK(ctx.at(icon(i).x, icon(i).y) == kGrey);
    }
    // No price before the first preview and no cursor on the map (straight variant).
    CHECK(ctx.at(110, 16 + 342 + 8) == kWhite);
    CHECK(map_clean(ctx));

    ctx.click(kRemove);
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGrey);
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGreen);
    CHECK(app::tools::tool_mode(0) == 1);
    ctx.click(kBuild);
    CHECK(app::tools::tool_mode(0) == 0);
    CHECK(ctx.issued.empty());
}

TEST_CASE("tool session: Esc and the right click end it", "[app][tools][g2a]") {
    ToolContext ctx;
    open_fresh(ctx, "tool_rail");
    ctx.click(cell_point({40, 40}), ui::Button::right);
    CHECK(ctx.manager.empty());
    CHECK(ctx.map_redraws == 1);
    CHECK(ctx.at(20, 20) == kMapFill);  // the window's background is back
    CHECK(ctx.issued.empty());
}

// The ink columns of the price field's glyph rows (window 30: box at window y 342; bridge window 51: 198), x 24..119.
std::vector<std::int32_t> field_ink(const ToolContext& ctx, std::int32_t box_y) {
    std::vector<std::int32_t> columns;
    for (std::int32_t x = 24; x < 120; ++x) {
        for (std::int32_t y = 16 + box_y + 4; y < 16 + box_y + 4 + 14; ++y) {
            if (ctx.at(x, y) == kInk) {
                columns.push_back(x);
                break;
            }
        }
    }
    return columns;
}

TEST_CASE("track tools: the straight variant's price field - empty, the line's price, then the dash (#89, #194)",
          "[app][tools][g2a]") {
    ToolContext ctx;
    open_fresh(ctx, "tool_rail");
    // DOSBox (BERLIN, GLEIS, #194): hovering prints nothing, the field stays empty until the first click.
    ctx.move(cell_point({40, 40}));
    CHECK(field_ink(ctx, 342).empty());
    // A click starts the line: the price of the one cell (start = end), then of the line as the mouse moves.
    ctx.click(cell_point({40, 40}));
    CHECK_FALSE(field_ink(ctx, 342).empty());
    CHECK(field_ink(ctx, 342).back() == 108);  // the units cell '0' (test font: its left column)
    ctx.move(cell_point(ctx.world.step({40, 40}, 5, 3)));
    CHECK(field_ink(ctx, 342).size() >= 3);
    // The line ends on its start cell (nothing built): 22f8(0, ...) prints the dash in the price's last cell, x 108.
    ctx.move(cell_point({40, 40}));
    ctx.click(cell_point({40, 40}));
    CHECK(ctx.issued.empty());
    CHECK(field_ink(ctx, 342) == std::vector<std::int32_t>{108});
    // Hovering keeps it.
    ctx.move(cell_point({38, 50}));
    ctx.move({300, 40});
    CHECK(field_ink(ctx, 342) == std::vector<std::int32_t>{108});
    ctx.click(cell_point({40, 40}), ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("track tools: a drag issues track_drag and builds what the command builds", "[app][tools][g2a]") {
    ToolContext ctx;
    open_fresh(ctx, "tool_rail");
    const sim::transport::Cell start{40, 40};
    const sim::transport::Cell end = ctx.world.step(start, 5, 4);
    ctx.press(cell_point(start));
    ctx.move(cell_point(ctx.world.step(start, 5, 2)));
    // A drag in progress: the outline of the line on the map and the price of the preview.
    CHECK(map_changed(ctx) > 0);
    CHECK(ctx.checks > 0);
    ctx.move(cell_point(end));
    ctx.release();
    REQUIRE(ctx.issued.size() == 1);
    const auto* drag = std::get_if<cmd::TrackDrag>(&ctx.issued.front());
    REQUIRE(drag != nullptr);
    CHECK(cmd::to_string(*drag) ==
          cmd::to_string(cmd::TrackDrag{
              .tool = 0, .remove = 0, .x = 40, .ys = 34, .view_level = 15, .tunnel_level = 11, .dir = 5, .steps = 4}));
    // The same command on an identical world gives the same layers and booking.
    sim::test::BuildWorld direct;
    direct.state.cash = 100'000'000;
    cmd::Controls controls;
    const cmd::Result r = cmd::apply(
        *drag,
        {.state = &direct.state, .rules = &direct.rules, .net = &direct.net, .city = &direct.c, .controls = &controls});
    REQUIRE(r.ok());
    CHECK(r.code == 5);
    CHECK(ctx.world.snapshot() == direct.snapshot());
    CHECK(ctx.world.piece(40, 40) == direct.piece(40, 40));
    CHECK(ctx.world.piece(40, 40) != 0xFF);
    // The map is repainted right of the window; the outline is gone, the price gave way to the dash (#194).
    REQUIRE(ctx.paints.size() == 1);
    CHECK(ctx.paints.front().x == 128);
    CHECK(map_clean(ctx));
    CHECK(field_ink(ctx, 342) == std::vector<std::int32_t>{108});
    CHECK(ctx.messages.empty());
}

TEST_CASE("track tools: the drag shows as XOR 0x0F lines like 454e:184a, not as cell outlines", "[app][tools][g2a]") {
    ToolContext ctx;
    open_fresh(ctx, "tool_rail");
    const sim::transport::Cell start{40, 40};
    // Direction 6 (screen right): one line through the cells' centres (DOSBox, COMO: a horizontal drag).
    const sim::transport::Cell right = ctx.world.step(start, 6, 2);
    const render::Point a = cell_point(start);
    const render::Point b = cell_point(right);
    REQUIRE(a.y == b.y);
    ctx.click(a);
    ctx.move(b);
    for (std::int32_t x = a.x; x <= b.x; ++x) {
        INFO("x " << x);
        CHECK(ctx.at(x, a.y) == (kMapFill ^ 0x0F));
        CHECK(ctx.at(x, a.y - 1) == kMapFill);
        CHECK(ctx.at(x, a.y + 1) == kMapFill);
    }
    CHECK(map_changed(ctx) == b.x - a.x + 1);
    // Direction 5 (down-right along the cells' edges): two lines, (-1, +1) and (+1, -1) beside the centres (DOSBox:
    // two parallel lines six pixels apart).
    const render::Point c = cell_point(ctx.world.step(start, 5, 2));
    REQUIRE(c.x > a.x);
    ctx.move(c);
    CHECK(ctx.at(a.x - 1, a.y + 1) == (kMapFill ^ 0x0F));
    CHECK(ctx.at(a.x + 1, a.y - 1) == (kMapFill ^ 0x0F));
    CHECK(ctx.at(a.x, a.y) == kMapFill);
    CHECK(map_changed(ctx) >= 2 * (c.x - a.x));
    ctx.click(c, ui::Button::right);
    CHECK(ctx.manager.empty());
}

// The screen point of a cell's diamond middle without the "right of the window" requirement of cell_point().
render::Point cell_point_any(sim::transport::Cell cell) {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    const render::MapViewport view = render::make_viewport(render::Camera{.cell_x = 30, .cell_y = 20}, kView);
    const render::Diamond d = render::cell_diamond(view, mh, {cell.x, cell.y}, 3);
    return {d.corner[0].x, (d.corner[0].y + d.corner[3].y) / 2};
}

TEST_CASE("track tools: the drag line reaches under the tool window and the left panel (#61, capture 2026-12-06)",
          "[app][tools][g2a][i61]") {
    ToolContext ctx;
    open_fresh(ctx, "tool_rail");
    const sim::transport::Cell start{40, 40};
    const render::Point a = cell_point(start);
    ctx.press(a);
    std::vector<std::uint8_t> before;  // the row before any line (the start cell alone draws none)
    for (std::int32_t x = 0; x < 128; ++x) {
        before.push_back(ctx.at(x, a.y));
    }
    // DOSBox, BERLIN, tool 0: the cursor at x 100 (over the tool window, edge 128) drew the line to the end cell's
    // centre at x 112, 16 pixels inside the window; a cursor over the left panel drew it up to the view's edge (x 32).
    for (const int steps : {8, 11}) {
        const sim::transport::Cell end = ctx.world.step(start, 2, steps);
        const render::Point b = cell_point_any(end);
        REQUIRE(b.y == a.y);
        REQUIRE(b.x < 128);
        ctx.move(b);
        INFO("steps " << steps << " end centre x " << b.x << " start x " << a.x);
        const std::int32_t first = std::max(b.x, kView.x);
        for (std::int32_t x = first; x < 128; ++x) {
            CHECK(ctx.at(x, a.y) == (before[static_cast<std::size_t>(x)] ^ 0x0F));
        }
        if (first > 0) {
            CHECK(ctx.at(first - 1, a.y) == before[static_cast<std::size_t>(first - 1)]);
        }
    }
    ctx.click(a, ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("track tools: a click starts the line, the next click ends it", "[app][tools][g2a]") {
    ToolContext ctx;
    open_fresh(ctx, "tool_road");
    const sim::transport::Cell start{38, 50};
    ctx.click(cell_point(start));
    CHECK(ctx.issued.empty());
    ctx.move(cell_point(ctx.world.step(start, 3, 3)));
    ctx.click(cell_point(ctx.world.step(start, 3, 3)));
    REQUIRE(ctx.issued.size() == 1);
    const auto* drag = std::get_if<cmd::TrackDrag>(&ctx.issued.front());
    REQUIRE(drag != nullptr);
    CHECK(drag->tool == 1);  // road
    CHECK(drag->dir == 3);
    CHECK(drag->steps == 3);
    CHECK(drag->x == 38);
    CHECK(drag->ys == 44);
}

TEST_CASE("track tools: a refusal shows the original's message and changes nothing", "[app][tools][g2a]") {
    ToolContext ctx;
    open_fresh(ctx, "tool_rail");
    ctx.click(kRemove);
    const auto before = ctx.world.snapshot();
    // Remove mode on a cell without track: start check (0x14, 0x28).
    ctx.click(cell_point({38, 60}));
    ctx.click(cell_point({38, 60}));
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::get<cmd::TrackDrag>(ctx.issued.front()).remove == 1);
    CHECK(std::get<cmd::TrackDrag>(ctx.issued.front()).dir == -1);
    CHECK(ctx.messages == std::vector<std::string>{"20/40"});
    CHECK(ctx.world.snapshot() == before);
    CHECK(ctx.paints.empty());
    ctx.click(kBuild);
}

TEST_CASE("track tools: the slope variant builds one slope per click", "[app][tools][g2a]") {
    ToolContext ctx;
    open_fresh(ctx, "tool_rail");
    ctx.click(icon(2));  // variant 2: rising in direction 3
    CHECK(ctx.at(icon(2).x, icon(2).y) == kGreen);
    CHECK(ctx.at(icon(0).x, icon(0).y) == kGrey);
    // No slope price before a valid preview: the dash of captures catalog/track 01..10 (#89), last cell at x 104
    // (22f8's slope branch, 10 cells, not the straight drags' 11 cells at 108).
    CHECK(dash_inked(ctx));
    CHECK(ctx.at(kDashX - 8, kDashY + 2) == kWhite);
    CHECK(field_ink(ctx, 342) == std::vector<std::int32_t>{104});
    ctx.move(cell_point({38, 60}));
    CHECK(map_changed(ctx) > 0);  // the 1 x 4 footprint
    ctx.click(cell_point({38, 60}));
    REQUIRE(ctx.issued.size() == 1);
    const auto* slope = std::get_if<cmd::TrackSlope>(&ctx.issued.front());
    REQUIRE(slope != nullptr);
    CHECK(cmd::to_string(*slope) ==
          cmd::to_string(cmd::TrackSlope{.road = 0, .variant = 2, .remove = 0, .x = 38, .ys = 54, .view_level = 15}));
    ctx.click(icon(0));
}

TEST_CASE("track tools: the tunnel above ground is refused with (0x14, 0x39)", "[app][tools][g2a]") {
    ToolContext ctx;
    REQUIRE(ctx.open("tool_tunnel"));
    ctx.click(kBuild);
    const render::Point a = cell_point({40, 40});
    const render::Point b = cell_point(ctx.world.step({40, 40}, 5, 3));
    ctx.press(a);
    ctx.move(b);
    ctx.release();
    CHECK(ctx.issued.empty());
    CHECK(ctx.messages == std::vector<std::string>{"20/57"});
}

TEST_CASE("track tools: flexible tunnels build above ground from the foot of the hill (#202)",
          "[app][tools][g2a][tunnel]") {
    namespace tr = sim::transport;
    // The owner's ground: a plateau at level 4 (corners 16) with a hill (corners 32) over rows 45..56.
    const auto setup = [](ToolContext& ctx, bool on) {
        tr::MapLayers& map = ctx.world.net.map;
        for (std::size_t lv = 0; lv < 4; ++lv) {
            map.db[32 + lv] = 0x36;
        }
        map.db[32 + 4] = 0x00;
        for (int y = 0; y < 128; ++y) {
            for (int x = 0; x < 128; ++x) {
                const std::size_t i = tr::MapLayers::index(x, y);
                map.mh[i] = (x >= 20 && x <= 60 && y >= 45 && y <= 56) ? 32 : 16;
                map.mb[i] = 2;
            }
        }
        map.recount();
        ctx.world.state.cash = 1'500'000'000;
        ctx.world.net.rules.modern_construction = true;
        ctx.world.net.rules.tweak.flexible_tunnels = on;
        REQUIRE(ctx.open("tool_tunnel"));
        ctx.click(kBuild);
    };
    const tr::Cell foot{42, 62};
    // The screen point of map cell `c` on level 4 (the pick plane is level 3: one level = two rows).
    const auto at_level4 = [](tr::Cell c) { return cell_point({c.x, c.y - 2}); };
    ToolContext probe;
    const tr::Cell end = probe.world.step(foot, 1, 8);  // into the hill (it starts 5 rows up)

    ToolContext off;
    setup(off, false);
    off.press(at_level4(foot));
    off.move(at_level4(end));
    off.release();
    CHECK(off.issued.empty());
    CHECK(off.messages == std::vector<std::string>{"20/57"});  // the original: no tunnel above ground

    ToolContext on;
    setup(on, true);
    on.press(at_level4(foot));
    on.move(at_level4(end));
    on.release();
    REQUIRE(on.issued.size() == 1);
    CHECK(on.messages.empty());
    tr::Cell mouth = foot;
    while (on.world.net.map.max_corner(on.world.step(mouth, 1).x, on.world.step(mouth, 1).y) <= 16) {
        mouth = on.world.step(mouth, 1);
    }
    CHECK(on.world.piece(mouth.x, mouth.y, 4) == 0x45);  // the near mouth, on level 4
    CHECK(on.world.piece(foot.x, foot.y, 4) == tr::kNoSprite);
    CHECK(on.world.state.cash < 1'500'000'000);
}

TEST_CASE("track tools: the tunnel line runs between the tunnel's extent ends, not the drag's (454e:184a)",
          "[app][tools][g2a][tunnel]") {
    namespace tr = sim::transport;
    // A ridge (columns 37..39) between two valleys (corners 4), the tunnel view of level 2 (corners 12 > 4 L).
    const tr::Cell start{38, 40};
    struct Drawn {
        std::vector<std::uint8_t> map;
        std::optional<tr::TunnelPreview> line;
    };
    const auto drawn = [&start](tr::Cell end_cell, bool valleys) {
        ToolContext ctx;
        ctx.deepest = 2;
        if (valleys) {
            ctx.world.valley(20, 36, 10, 90);
            ctx.world.valley(40, 80, 10, 90);
        }
        REQUIRE(ctx.open("tool_tunnel"));
        ctx.click(kBuild);
        ctx.click(cell_point(start));
        ctx.move(cell_point(end_cell));
        Drawn out;
        for (std::int32_t y = kView.y; y < kView.y + kView.h; ++y) {
            for (std::int32_t x = 128; x < kView.x + kView.w; ++x) {
                out.map.push_back(ctx.at(x, y));
            }
        }
        // The extent of the drag the tool checked last (the sim's walk; construction_build_test tests it).
        REQUIRE_FALSE(ctx.checked.empty());
        const auto* d = std::get_if<cmd::TrackDrag>(&ctx.checked.back());
        REQUIRE(d != nullptr);
        CHECK(d->tunnel_level == 2);
        out.line = tr::tunnel_preview(ctx.world.net, {.tool = tr::TrackTool::tunnel_rail,
                                                      .x = d->x,
                                                      .ys = d->ys,
                                                      .view_level = d->view_level,
                                                      .tunnel_level = d->tunnel_level,
                                                      .dir = d->dir,
                                                      .steps = d->steps});
        CHECK(ctx.issued.empty());  // the line follows the mouse until the next click
        return out;
    };
    const auto changed = [](const std::vector<std::uint8_t>& m) {
        return std::count_if(m.begin(), m.end(), [](std::uint8_t v) { return v != kMapFill; });
    };
    ToolContext probe;
    const Drawn a = drawn(probe.world.step(start, 5, 2), true);
    REQUIRE(a.line);
    CHECK(a.line->valid);
    CHECK(a.line->level == 2);
    // Another end on the same side gives the same line: it does not follow the drag's end.
    const Drawn b = drawn(probe.world.step(start, 5, 3), true);
    CHECK(a.map == b.map);
    // Direction 5 draws two lines from end to end of the extent, 16 pixels to the right per cell.
    int cells = 0;
    for (tr::Cell c = a.line->back; c != a.line->ahead; c = probe.world.step(c, 5)) {
        REQUIRE(++cells < 64);
    }
    CHECK(cells > 3);  // longer than the drag of two cells
    CHECK(changed(a.map) >= 2 * 16 * cells);
    for (const std::uint8_t v : a.map) {
        CHECK((v == kMapFill || v == (kMapFill ^ 0x0F)));  // XOR 0x0F only
    }
    // Without valleys the walks find no end: the line is drawn where they gave up (the drag is refused when it ends).
    const Drawn c = drawn(probe.world.step(start, 5, 2), false);
    REQUIRE(c.line);
    CHECK_FALSE(c.line->valid);
    CHECK(changed(c.map) > changed(a.map));
}

TEST_CASE("track tools: tunnel drag directions - both axes, no vertical drag in Classic (#232)",
          "[app][tools][g2a][tunnel]") {
    namespace tr = sim::transport;
    // The ridge of the test above (columns 37..39), the tunnel view of level 2. The original (Unicorn, Goeteborg):
    // drags left/right and along the four axis directions build; a vertical drag picks direction 5 or 7 but its end
    // stays on the start cell, and that as well as a click without a drag is refused with (0x14, 0x28).
    const tr::Cell start{38, 40};
    struct Outcome {
        std::vector<std::string> messages;
        int dir = -2;  // of the issued drag; -2: nothing issued
        bool built = false;
    };
    const auto drag = [&start](tr::Cell end_cell, bool modern) {
        ToolContext ctx;
        ctx.deepest = 2;
        ctx.modern_canvas = modern;
        ctx.world.state.cash = 1'500'000'000;
        ctx.world.valley(20, 36, 10, 90);
        ctx.world.valley(40, 80, 10, 90);
        REQUIRE(ctx.open("tool_tunnel"));
        ctx.click(kTunnelBuild);
        ctx.click(cell_point(start));
        ctx.move(cell_point(end_cell));
        ctx.click(cell_point(end_cell));
        Outcome out;
        out.messages = ctx.messages;
        if (!ctx.issued.empty()) {
            const auto* d = std::get_if<cmd::TrackDrag>(&ctx.issued.back());
            REQUIRE(d != nullptr);
            out.dir = d->dir;
            out.built = ctx.world.piece(d->x, d->ys + 2 * 2, 2) != tr::kNoSprite;
        }
        return out;
    };
    ToolContext probe;
    for (const int d : {1, 3, 5, 7}) {  // along each axis direction
        CAPTURE(d);
        const Outcome o = drag(probe.world.step(start, d, 2), false);
        CHECK(o.messages.empty());
        CHECK(o.dir == d);
        CHECK(o.built);
    }
    for (const int d : {2, 6}) {  // screen left / right: 1 / 5
        CAPTURE(d);
        const Outcome o = drag(probe.world.step(start, d, 3), false);
        CHECK(o.dir == (d == 2 ? 1 : 5));
        CHECK(o.built);
    }
    for (const int d : {0, 4}) {  // screen up / down
        CAPTURE(d);
        const Outcome classic = drag(probe.world.step(start, d, 3), false);
        CHECK(classic.dir == -1);
        CHECK_FALSE(classic.built);
        CHECK(classic.messages == std::vector<std::string>{"20/40"});
        const Outcome modern = drag(probe.world.step(start, d, 3), true);  // the nearest axis cell
        CHECK(modern.messages == std::vector<std::string>{});
        CHECK(modern.dir % 2 == 1);
        CHECK(modern.built);
    }
    const Outcome no_drag = drag(start, false);  // a click on the start cell
    CHECK(no_drag.dir == -1);
    CHECK(no_drag.messages == std::vector<std::string>{"20/40"});
}

TEST_CASE(
    "track tools: a hill with an exit on one axis only - the other axis shows line and price, then refuses (#322)",
    "[app][tools][g2a][tunnel]") {
    namespace tr = sim::transport;
    // The original (Goeteborg, oracle and DOSBox) builds along an axis only when both ends are within 31 cells of the
    // clicked cell: here valley A is close on the left, valley B only at the top right, so the axis up-right /
    // down-left (3 / 7) has two exits and the axis up-left / down-right (1 / 5) has none on its down-right side.
    const tr::Cell start{38, 40};
    struct Outcome {
        std::vector<std::string> messages;
        bool built = false;
        bool priced = false;  // the price field shows digits while the line follows the mouse
        std::int64_t cash_change = 0;
    };
    const auto drag = [&start](int d, bool modern) {
        ToolContext ctx;
        ctx.deepest = 2;
        ctx.modern_canvas = modern;
        ctx.world.state.cash = 1'500'000'000;
        ctx.world.valley(20, 34, 10, 70);
        ctx.world.valley(42, 70, 10, 24);
        REQUIRE(ctx.open("tool_tunnel"));
        ctx.click(kTunnelBuild);
        const tr::Cell end_cell = ctx.world.step(ctx.world.step(start, d), d);
        ctx.click(cell_point(start));
        ctx.move(cell_point(end_cell));
        Outcome out;
        out.priced = !field_ink(ctx, 198).empty();
        const std::int64_t cash = ctx.world.state.cash;
        ctx.click(cell_point(end_cell));
        out.messages = ctx.messages;
        if (!ctx.issued.empty()) {
            const auto* issued = std::get_if<cmd::TrackDrag>(&ctx.issued.back());
            REQUIRE(issued != nullptr);
            out.built = ctx.world.piece(issued->x, issued->ys + 2 * 2, 2) != tr::kNoSprite;
        }
        out.cash_change = ctx.world.state.cash - cash;
        return out;
    };
    for (const bool modern : {false, true}) {
        CAPTURE(modern);
        for (const int d : {3, 7}) {  // both ends found: built and paid
            CAPTURE(d);
            const Outcome o = drag(d, modern);
            CHECK(o.priced);
            CHECK(o.messages.empty());
            CHECK(o.built);
            CHECK(o.cash_change < 0);
        }
        for (const int d : {1, 5}) {  // no exit within 31 cells on one side: price and line, then (0x14, 0x28)
            CAPTURE(d);
            const Outcome o = drag(d, modern);
            CHECK(o.priced);
            CHECK(o.messages == std::vector<std::string>{"20/40"});
            CHECK_FALSE(o.built);
            CHECK(o.cash_change == 0);
        }
    }
}

TEST_CASE("track tools: windows of the bridge and monorail tools and their commands", "[app][tools][g2a]") {
    ToolContext ctx;
    REQUIRE(ctx.open("tool_bridge"));
    ctx.click({16 + 6 + 50, 16 + 158 + 10});  // BAUEN
    ctx.click({16 + 6 + 50, 16 + 90 + 28});   // road bridge
    CHECK(ctx.at(16 + 6 + 50, 16 + 90 + 28) == kGreen);
    CHECK(ctx.at(16 + 6 + 50, 16 + 32 + 28) == kGrey);
    ctx.press(cell_point({40, 40}));
    ctx.move(cell_point(ctx.world.step({40, 40}, 7, 2)));
    ctx.release();
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::get<cmd::TrackDrag>(ctx.issued.front()).tool == 5);
    ctx.click({16 + 6 + 50, 16 + 32 + 28});  // back to the rail bridge
    ctx.click(cell_point({40, 40}), ui::Button::right);
    CHECK(ctx.manager.empty());

    REQUIRE(ctx.open("tool_monorail"));
    ctx.click({16 + 6 + 50, 16 + 110 + 10});
    CHECK(ctx.at(16 + 6 + 20, 16 + 110 + 10) == kGreen);
    ctx.press(cell_point({40, 40}));
    ctx.move(cell_point(ctx.world.step({40, 40}, 6, 2)));
    ctx.release();
    REQUIRE(ctx.issued.size() == 2);
    CHECK(std::get<cmd::TrackDrag>(ctx.issued.back()).tool == 6);
    CHECK(std::get<cmd::TrackDrag>(ctx.issued.back()).dir == 6);  // the monorail drags diagonally too
}

TEST_CASE("track tools: a monorail start on open land - the original's message, Modern explains (#134)",
          "[app][tools][g2a]") {
    for (const bool modern : {false, true}) {
        ToolContext ctx;
        ctx.modern = modern;
        REQUIRE(ctx.open("tool_monorail"));
        ctx.click({16 + 6 + 50, 16 + 110 + 10});  // BAUEN
        const auto before = ctx.world.snapshot();
        ctx.press(cell_point({40, 40}));
        ctx.move(cell_point(ctx.world.step({40, 40}, 5, 3)));
        ctx.release();
        CHECK(ctx.world.snapshot() == before);
        if (!modern) {
            // 454e:0006: no monorail and no station track at the start -> (0x14, 0x4F) (oracle 2026-12-07).
            REQUIRE(ctx.issued.size() == 1);
            CHECK(ctx.messages == std::vector<std::string>{"20/79"});
        } else {
            CHECK(ctx.issued.empty());
            CHECK(ctx.messages == std::vector<std::string>{app::text(app::Text::monorail_start, app::Language::de)});
            CHECK(ctx.speakers == std::vector<int>{0x14});  // BAULEITER
        }
    }
}

// #194: an elevated rail piece (level 4) on the shore cell, water in direction 5 from the second cell on.
constexpr sim::transport::Cell kShore{40, 44};
void bridge_world(sim::test::BuildWorld& w) {
    for (int k = 2; k <= 7; ++k) {
        const sim::transport::Cell c = w.step(kShore, 5, k);
        w.valley(c.x, c.x, c.y, c.y);
    }
    REQUIRE(w.net.map.set_track_sprite(kShore.x, kShore.y, 4, 0x41));
}
// Where a map cell's level-4 track is drawn: the ground point of the cell two rows up (one level = 16 pixels higher).
render::Point deck_point(sim::transport::Cell c) {
    return cell_point({c.x, c.y - 2});
}
void open_bridge(ToolContext& ctx) {
    REQUIRE(ctx.open("tool_bridge"));
    ctx.click({16 + 6 + 50, 16 + 158 + 10});  // BAUEN
    ctx.click({16 + 6 + 50, 16 + 32 + 28});   // the rail bridge
    ctx.move({300, 40});
}

TEST_CASE("track tools: a bridge starts on the end of the elevated line, not on the ground below it (#194)",
          "[app][tools][g2a][i194]") {
    for (const bool modern : {false, true}) {
        INFO("modern " << modern);
        ToolContext ctx;
        ctx.modern = modern;
        bridge_world(ctx.world);
        open_bridge(ctx);
        const auto before = ctx.world.snapshot();
        // The owner's drag: pressed on the ground under the last pillar and out over the water. The start check reads
        // the ground (level 3, no free air): (0x14, 0x4E) "the bridge must be elevated and over water".
        ctx.press(cell_point(kShore));
        ctx.move(cell_point(ctx.world.step(kShore, 5, 4)));
        ctx.release();
        CHECK(ctx.world.snapshot() == before);
        if (!modern) {
            REQUIRE(ctx.issued.size() == 1);
            CHECK(ctx.messages == std::vector<std::string>{"20/78"});
        } else {
            CHECK(ctx.issued.empty());
            CHECK(ctx.messages == std::vector<std::string>{app::text(app::Text::bridge_start, app::Language::de)});
        }
        CHECK(field_ink(ctx, 198) == std::vector<std::int32_t>{108});  // the dash after the drag
        // Pressed on the track end (drawn one level higher) and out over the water: the bridge.
        ctx.messages.clear();
        ctx.press(deck_point(kShore));
        ctx.move(deck_point(ctx.world.step(kShore, 5, 4)));
        ctx.release();
        REQUIRE_FALSE(ctx.issued.empty());
        const auto* drag = std::get_if<cmd::TrackDrag>(&ctx.issued.back());
        REQUIRE(drag != nullptr);
        CHECK(drag->tool == static_cast<std::int32_t>(sim::transport::TrackTool::bridge_rail));
        CHECK(drag->dir == 5);
        CHECK(drag->steps == 4);
        CHECK(ctx.messages.empty());
        for (int k = 2; k <= 4; ++k) {
            const sim::transport::Cell c = ctx.world.step(kShore, 5, k);
            CHECK(ctx.world.piece(c.x, c.y, 4) == 0x7D);
        }
        ctx.click(cell_point({38, 60}), ui::Button::right);
        CHECK(ctx.manager.empty());
    }
}

TEST_CASE("track tools: the bridge window's price field - empty while idle, no '-)' after a line (#194)",
          "[app][tools][g2a][i194]") {
    for (const bool modern : {false, true}) {
        INFO("modern " << modern);
        ToolContext ctx;
        ctx.modern = modern;
        // A '0' with ink in all eight columns of its cell, so a leftover of the price's units cell would show.
        ctx.l16 = make_font(16, "0", "123456789,-");
        bridge_world(ctx.world);
        open_bridge(ctx);
        // DOSBox (BERLIN, BRUECKE, #194): no price and no dash while hovering before the first click.
        ctx.move(deck_point(kShore));
        CHECK(field_ink(ctx, 198).empty());
        ctx.move(cell_point({38, 60}));
        CHECK(field_ink(ctx, 198).empty());
        // A line from the track end out over the water: its price, the units cell '0' last (x 108..115).
        ctx.click(deck_point(kShore));
        ctx.move(deck_point(ctx.world.step(kShore, 5, 3)));
        const std::vector<std::int32_t> price = field_ink(ctx, 198);
        REQUIRE_FALSE(price.empty());
        CHECK(price.back() == 115);
        CHECK(price.size() > 8);
        // Back to the start cell and clicked: nothing is built; the dash in the price's own 11 cells, nothing of the
        // price left beside it (the remake drew the dash 4 pixels left, leaving "-)").
        ctx.move(deck_point(kShore));
        ctx.click(deck_point(kShore));
        CHECK(ctx.issued.empty());
        CHECK(field_ink(ctx, 198) == std::vector<std::int32_t>{108});
        ctx.move(cell_point({38, 60}));
        CHECK(field_ink(ctx, 198) == std::vector<std::int32_t>{108});
        ctx.click(cell_point({38, 60}), ui::Button::right);
        CHECK(ctx.manager.empty());
    }
}

TEST_CASE("track tools: with S-Bahn any platform on, Modern names any platform of an elevated station (#199)",
          "[app][tools][g2a]") {
    ToolContext ctx;
    ctx.modern = true;
    ctx.world.net.rules.modern_construction = true;
    ctx.world.net.rules.tweak.monorail_any_platform = true;
    REQUIRE(ctx.open("tool_monorail"));
    ctx.click({16 + 6 + 50, 16 + 110 + 10});  // BAUEN
    const auto before = ctx.world.snapshot();
    ctx.press(cell_point({40, 40}));
    ctx.move(cell_point(ctx.world.step({40, 40}, 5, 3)));
    ctx.release();
    CHECK(ctx.world.snapshot() == before);
    CHECK(ctx.issued.empty());
    CHECK(ctx.messages == std::vector<std::string>{app::text(app::Text::monorail_start_any, app::Language::de)});
    // The message box holds the new text in both languages; the rule's title fits the large label font.
    for (const app::Language lang : {app::Language::de, app::Language::en}) {
        CAPTURE(app::language_code(lang));
        CHECK(ui::message_text_fits(app::text(app::Text::monorail_start_any, lang)));
        const std::string caption = app::to_small_text(app::rule_option_label("tweak.monorail_any_platform", lang));
        const app::RuleHeading h = app::rule_heading(caption, "");  // fits the large font (#176)
        CHECK(h.width <= h.room);
    }
}

TEST_CASE("track tools: drag line and neighbours", "[app][tools][g2a]") {
    using app::tools::ScreenCell;
    const ScreenCell s{40, 34};
    CHECK(app::tools::step(s, 5) == ScreenCell{40, 35});
    CHECK(app::tools::step(ScreenCell{40, 35}, 5) == ScreenCell{41, 36});
    CHECK(app::tools::step(s, 0, 2) == ScreenCell{40, 30});
    const app::tools::DragLine l = app::tools::drag_line(s, app::tools::step(s, 7, 6), false);
    CHECK(l.dir == 7);
    CHECK(l.steps == 6);
    CHECK(app::tools::drag_line(s, s, false).dir == -1);
    // Road: only the axis directions; a target due east (direction 6) snaps to 5 or 7.
    const app::tools::DragLine r = app::tools::drag_line(s, app::tools::step(s, 6, 4), true);
    CHECK(r.dir % 2 == 1);
}

TEST_CASE("track tools: drag direction and end cell as the original's 454e:2120 (#232)", "[app][tools][g2a]") {
    using app::tools::ScreenCell;
    struct Case {
        ScreenCell start;
        ScreenCell target;
        bool axis_only;
        int dir;
        int steps;
    };
    // 454e:2120 run in Unicorn on random drags (screen cells; dir and the walk to the end cell it returned).
    constexpr std::array kCases{
        Case{{51, 23}, {17, -39}, false, 1, 66},
        Case{{115, 72}, {115, 68}, true, 7, 0},
        Case{{74, 31}, {72, 33}, false, 2, 2},
        Case{{63, 12}, {59, 19}, true, 3, 7},
        Case{{64, 11}, {63, 7}, false, 1, 2},
        Case{{83, 78}, {49, 54}, true, 1, 54},
        Case{{15, 75}, {14, 78}, false, 3, 3},
        Case{{28, 73}, {30, 73}, true, 5, 3},
        Case{{81, 108}, {77, 116}, false, 3, 8},
        Case{{83, 85}, {83, 78}, true, 1, 1},
        Case{{80, 95}, {82, 91}, false, 7, 4},
        Case{{89, 30}, {117, 59}, true, 5, 48},
        Case{{109, 44}, {143, 80}, false, 5, 58},
        Case{{56, 42}, {53, 39}, true, 1, 5},
        Case{{20, 77}, {24, 84}, false, 5, 7},
        Case{{53, 97}, {49, 172}, true, 3, 9},
        Case{{19, 19}, {0, 26}, false, 2, 19},
        Case{{29, 66}, {-6, 5}, true, 1, 67},
        Case{{107, 75}, {105, 95}, false, 4, 10},
        Case{{54, 80}, {88, 116}, true, 5, 58},
        Case{{18, 111}, {18, 114}, false, 3, 1},
        Case{{99, 89}, {97, 89}, true, 1, 3},
        Case{{92, 77}, {88, 95}, false, 3, 8},
        Case{{95, 48}, {96, 49}, true, 5, 3},
        // Vertical drags: the axis-only tools pick 5 (down) or 7 (up) and never leave the start cell; the rail tool
        // goes along 4 / 0 until the 16-bit ratio wraps (82 rows: 5, the start cell; 84 rows: 4 again).
        Case{{60, 60}, {60, 62}, true, 5, 0},
        Case{{60, 60}, {60, 62}, false, 4, 1},
        Case{{60, 60}, {60, 142}, false, 5, 0},
        Case{{60, 60}, {60, 144}, false, 4, 42},
        Case{{60, 60}, {60, -22}, true, 7, 0},
        // Horizontal drags of the axis-only tools: left 1, right 5.
        Case{{60, 60}, {57, 60}, true, 1, 4},
        Case{{60, 60}, {63, 60}, true, 5, 4},
    };
    for (const Case& c : kCases) {
        CAPTURE(c.start.x, c.start.ys, c.target.x, c.target.ys, c.axis_only);
        const app::tools::DragLine l = app::tools::drag_line(c.start, c.target, c.axis_only);
        CHECK(l.dir == c.dir);
        CHECK(l.steps == c.steps);
        CHECK(app::tools::drag_sector(c.start, c.target, c.axis_only) == c.dir);
    }
    // Modern: the nearest cell of an allowed direction, at least one step, so a vertical road or tunnel drag works.
    const app::tools::DragLine down = app::tools::drag_line({60, 60}, {60, 62}, true, true);
    CHECK(down.dir % 2 == 1);
    CHECK(down.steps == 1);
    const app::tools::DragLine up = app::tools::drag_line({60, 60}, {60, 50}, true, true);
    CHECK((up.dir == 1 || up.dir == 7));
    CHECK(up.steps >= 1);
}

TEST_CASE("track tools: on a map magnified 2x a click hits the cell under the mouse", "[app][tools][g2a][magnify]") {
    ToolContext ctx;
    ctx.magnify = 2;
    open_fresh(ctx, "tool_road");
    const sim::transport::Cell start{36, 30};
    const sim::transport::Cell end = ctx.world.step(start, 3, 3);
    ctx.click(cell_point_2x(start));
    ctx.move(cell_point_2x(end));
    ctx.click(cell_point_2x(end));
    REQUIRE(ctx.issued.size() == 1);
    const auto* drag = std::get_if<cmd::TrackDrag>(&ctx.issued.front());
    REQUIRE(drag != nullptr);
    CHECK(drag->x == start.x);
    CHECK(drag->ys == start.y - 6);
    CHECK(drag->dir == 3);
    CHECK(drag->steps == 3);
}

TEST_CASE("track tools: a rail drag to the map edge asks for a portal, yes builds it, remove mode takes it (#133)",
          "[app][tools][portal]") {
    for (const bool on : {false, true}) {
        INFO("switch " << on);
        ToolContext ctx;
        ctx.child_windows = true;
        ctx.camera = {.cell_x = 33, .cell_y = 73};  // the bottom edge in view
        ctx.world.net.rules.modern_construction = true;
        ctx.world.net.rules.tweak.player_portals = on;
        open_fresh(ctx, "tool_rail");
        // Row 126 (row 127 is never drawn or picked, maps.md): the band's inner row at the bottom edge.
        const sim::transport::Cell start{44, 114};
        const sim::transport::Cell end = ctx.world.step(start, 3, 12);
        REQUIRE(end.y == 126);
        ctx.press(cell_point(start, ctx.camera));
        ctx.move(cell_point(end, ctx.camera));
        ctx.release();
        REQUIRE(ctx.issued.size() == 1);
        REQUIRE(ctx.world.piece(end.x, end.y) == 0x43);
        if (!on) {
            CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_rail"});  // no question
            continue;
        }
        REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_rail", "question"});
        // NEIN: nothing is built.
        const render::Point no{168 + 152 + 8 + 50, 199 + 54 + 9};
        const render::Point yes{168 + 152 - 8 - 112 + 50, 199 + 54 + 9};
        ctx.click(no);
        CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_rail"});
        CHECK(ctx.issued.size() == 1);
        CHECK(ctx.world.piece(end.x, end.y) == 0x43);
        // The same drag again, JA: portal_build with the fee of the size class.
        const std::int64_t cash = ctx.world.state.cash;
        ctx.press(cell_point(start, ctx.camera));
        ctx.move(cell_point(end, ctx.camera));
        ctx.release();
        REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_rail", "question"});
        const std::int64_t drag_cost = cash - ctx.world.state.cash;
        ctx.click(yes);
        CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_rail"});
        REQUIRE(ctx.issued.size() == 3);
        const auto* portal = std::get_if<cmd::PortalBuild>(&ctx.issued.back());
        REQUIRE(portal != nullptr);
        CHECK(cmd::to_string(*portal) == cmd::to_string(cmd::PortalBuild{.x = end.x, .y = end.y, .level = 3}));
        CHECK(ctx.world.piece(end.x, end.y) == sim::transport::kPortalPiece);
        CHECK(ctx.world.state.cash == cash - drag_cost - 500'000);
        CHECK(ctx.world.net.player_portals_used);
        CHECK(ctx.messages.empty());
        // Remove mode: a click on the portal (press and release on it, then the click that ends the line).
        ctx.click(kRemove);
        ctx.move(cell_point(end, ctx.camera));
        ctx.click(cell_point(end, ctx.camera));
        ctx.click(cell_point(end, ctx.camera));
        REQUIRE(ctx.issued.size() == 4);
        const auto* removal = std::get_if<cmd::PortalBuild>(&ctx.issued.back());
        REQUIRE(removal != nullptr);
        CHECK(removal->remove == 1);
        CHECK(ctx.world.piece(end.x, end.y) == 0x43);
        ctx.click(kBuild);
    }
}

TEST_CASE("track tools: at the camera limits a rail drag to the top or bottom screen rows asks for a portal (#133)",
          "[app][tools][portal]") {
    // The camera at its top (y 0) and its bottom limit for the 432-pixel view (115 - 54, even: 60). At the ground
    // level 3 the outermost screen rows show map rows 6, 7 and 119, 120; rows 0, 1 and 126, 127 never show.
    struct Edge {
        render::Camera camera;
        sim::transport::Cell start;
        int dir = 0;
        int steps = 0;
        int row = 0;
        std::uint8_t piece = 0;
    };
    for (const Edge e : {Edge{{.cell_x = 30, .cell_y = 0}, {42, 20}, 1, 13, 7, 0x41},
                         Edge{{.cell_x = 30, .cell_y = 60}, {42, 105}, 3, 14, 119, 0x43}}) {
        INFO("row " << e.row);
        ToolContext ctx;
        ctx.child_windows = true;
        ctx.camera = e.camera;
        ctx.world.net.rules.modern_construction = true;
        ctx.world.net.rules.tweak.player_portals = true;
        open_fresh(ctx, "tool_rail");
        const sim::transport::Cell end = ctx.world.step(e.start, e.dir, e.steps);
        REQUIRE(end.y == e.row);
        ctx.press(cell_point(e.start, ctx.camera));
        ctx.move(cell_point(end, ctx.camera));
        ctx.release();
        REQUIRE(ctx.issued.size() == 1);
        REQUIRE(ctx.world.piece(end.x, end.y) == e.piece);
        REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_rail", "question"});
        ctx.click({168 + 152 - 8 - 112 + 50, 199 + 54 + 9});  // JA
        REQUIRE(ctx.issued.size() == 2);
        const auto* portal = std::get_if<cmd::PortalBuild>(&ctx.issued.back());
        REQUIRE(portal != nullptr);
        CHECK(cmd::to_string(*portal) == cmd::to_string(cmd::PortalBuild{.x = end.x, .y = end.y, .level = 3}));
        CHECK(ctx.world.piece(end.x, end.y) == sim::transport::kPortalPiece);
        // One row further inland is no longer in the band: no question.
        const sim::transport::Cell inland = ctx.world.step(e.start, e.dir, e.steps - 1);
        const std::size_t issued = ctx.issued.size();
        ctx.press(cell_point(e.start, ctx.camera));
        ctx.move(cell_point(inland, ctx.camera));
        ctx.release();
        CHECK(ctx.issued.size() == issued + 1);
        CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_rail"});
    }
}

namespace {

void press_key(ToolContext& ctx, char c, int times = 1) {
    for (int i = 0; i < times; ++i) {
        ctx.desk->input().key(ui::KeyInput{.key = ui::Key::character, .ch = c});
        ctx.run();
    }
}

// The canvas point of map cell `cell` at the ground level, pulled into the view when the cell shows only partly (the
// half diamonds at the view's edges): any point of the view picks the cell under it.
render::Point edge_point(sim::transport::Cell cell, render::Camera camera) {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    const render::MapViewport view = render::make_viewport(camera, kView);
    const render::Diamond d = render::cell_diamond(view, mh, {cell.x, cell.y}, 3);
    return {std::clamp(d.corner[0].x, kView.x, kView.x + kView.w - 1),
            std::clamp((d.corner[0].y + d.corner[3].y) / 2, kView.y, kView.y + kView.h - 1)};
}

}  // namespace

TEST_CASE("level keys: Q / E set the level the track drag starts from (#198)", "[app][tools][g2a][level]") {
    ToolContext ctx;
    ctx.modern_ui_on = true;
    open_fresh(ctx, "tool_rail");
    press_key(ctx, 'q', 4);
    CHECK(ctx.deepest == 11);
    CHECK(ctx.level_redraws == 4);
    const sim::transport::Cell start{40, 40};
    ctx.press(cell_point(start));
    press_key(ctx, 'e');  // the button is down: no level change in the middle of a drag
    CHECK(ctx.deepest == 11);
    ctx.move(cell_point(ctx.world.step(start, 5, 4)));
    ctx.release();
    REQUIRE(ctx.issued.size() == 1);
    const auto& drag = std::get<cmd::TrackDrag>(ctx.issued.front());
    CHECK(drag.view_level == 11);
    CHECK(drag.tunnel_level == 11);
    press_key(ctx, 'e', 9);
    CHECK(ctx.deepest == 15);
    CHECK(ctx.level_redraws == 8);
}

TEST_CASE("level keys: a line started by a click is dropped by a level key (#198)", "[app][tools][g2a][level]") {
    ToolContext ctx;
    ctx.modern_ui_on = true;
    open_fresh(ctx, "tool_road");
    const sim::transport::Cell start{38, 50};
    const sim::transport::Cell end = ctx.world.step(start, 3, 3);
    ctx.click(cell_point(start));
    ctx.move(cell_point(end));
    press_key(ctx, 'q');
    CHECK(ctx.deepest == 14);
    ctx.click(cell_point(end));  // starts a new line instead of ending the old one
    CHECK(ctx.issued.empty());
}

TEST_CASE("level keys: the tunnel tool works on the level the keys choose (#198)", "[app][tools][g2a][level]") {
    ToolContext ctx;
    ctx.modern_ui_on = true;
    REQUIRE(ctx.open("tool_tunnel"));
    ctx.click(kTunnelBuild);
    press_key(ctx, 'q', 13);
    CHECK(ctx.deepest == 2);
    const render::Point a = cell_point({40, 40});
    const render::Point b = cell_point(ctx.world.step({40, 40}, 5, 3));
    ctx.press(a);
    ctx.move(b);
    ctx.release();
    // Not the above-ground refusal (0x14, 0x39) of view level 15: the command carries the tunnel view's level.
    CHECK(ctx.messages != std::vector<std::string>{"20/57"});
    REQUIRE(!ctx.checked.empty());
    const auto* drag = std::get_if<cmd::TrackDrag>(&ctx.checked.back());
    REQUIRE(drag != nullptr);
    CHECK(drag->view_level == 2);
    CHECK(drag->tunnel_level == 2);
}

TEST_CASE("level keys: Classic ignores Q and E in the track tools (#198)", "[app][tools][g2a][level]") {
    ToolContext ctx;
    open_fresh(ctx, "tool_rail");
    press_key(ctx, 'q', 2);
    press_key(ctx, 'e');
    CHECK(ctx.deepest == 15);
    CHECK(ctx.level_redraws == 0);
}

TEST_CASE("track tools: straight and diagonal rail drags to every edge ask for a portal at the last cell (#218)",
          "[app][tools][portal]") {
    namespace tr = sim::transport;
    struct Edge {
        const char* name;
        render::Camera camera;  // at the camera limit of that edge (448 x 432: x 1..111, y 0..60)
        tr::Cell start;
        int dir = 0;
    };
    // Starts right of the tool window; every line stays in the view (camera x 30: screen columns 66 .. 87).
    for (const Edge& e :
         {Edge{"top", {.cell_x = 30, .cell_y = 0}, {34, 22}, 7}, Edge{"top", {.cell_x = 30, .cell_y = 0}, {40, 22}, 0},
          Edge{"bottom", {.cell_x = 30, .cell_y = 60}, {34, 106}, 5},
          Edge{"bottom", {.cell_x = 30, .cell_y = 60}, {40, 106}, 4},
          // Left: the camera as far left as the open left menus allow (x 1 - 3, maps.md "Camera
          // limits"), so the edge lies right of the tool window, where a release ends the line.
          Edge{"left", {.cell_x = -2, .cell_y = 40}, {10, 60}, 3},
          Edge{"left", {.cell_x = -2, .cell_y = 40}, {10, 62}, 2},
          Edge{"right", {.cell_x = 111, .cell_y = 40}, {116, 60}, 5},
          Edge{"right", {.cell_x = 111, .cell_y = 40}, {116, 62}, 6}}) {
        INFO(e.name << " edge, direction " << e.dir);
        ToolContext ctx;
        ctx.child_windows = true;
        ctx.camera = e.camera;
        ctx.world.net.rules.modern_construction = true;
        ctx.world.net.rules.tweak.player_portals = true;
        open_fresh(ctx, "tool_rail");
        // The line's cells up to the last one the view can show.
        std::vector<tr::Cell> cells{e.start};
        while (true) {
            const tr::Cell next = ctx.world.step(cells.back(), e.dir);
            if (!tr::MapLayers::inside(next.x, next.y) || !tr::screen_visible(next.x, next.y, 3)) {
                break;
            }
            cells.push_back(next);
        }
        const tr::Cell end = cells.back();
        // One cell short of the edge (two along an axis): no question.
        const tr::Cell inland = cells[cells.size() - ((e.dir & 1) != 0 ? 3 : 2)];
        ctx.press(cell_point(e.start, ctx.camera));
        ctx.move(edge_point(inland, ctx.camera));
        ctx.release();
        REQUIRE(ctx.issued.size() == 1);
        CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_rail"});
        // To the last cell: the question, JA builds the portal there.
        ctx.press(cell_point(e.start, ctx.camera));
        ctx.move(edge_point(end, ctx.camera));
        ctx.release();
        REQUIRE(ctx.issued.size() == 2);
        REQUIRE(ctx.world.piece(end.x, end.y) == 0x40 + (e.dir & 3));
        REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_rail", "question"});
        ctx.click({168 + 152 - 8 - 112 + 50, 199 + 54 + 9});  // JA
        REQUIRE(ctx.issued.size() == 3);
        const auto* portal = std::get_if<cmd::PortalBuild>(&ctx.issued.back());
        REQUIRE(portal != nullptr);
        CHECK(cmd::to_string(*portal) == cmd::to_string(cmd::PortalBuild{.x = end.x, .y = end.y, .level = 3}));
        CHECK(ctx.world.piece(end.x, end.y) == sim::transport::kPortalPiece);
    }
}

namespace {

// Lowest row of ink in column 18 (the window's left part): a hint strip would extend it (none since #316).
std::int32_t lowest_ink_row(const ToolContext& ctx) {
    for (std::int32_t y = 479; y >= 0; --y) {
        if (ctx.at(18, y) != kMapFill) {
            return y;
        }
    }
    return -1;
}

std::int32_t hint_height(std::string_view tool, bool hover, bool extra) {
    ToolContext plain;
    REQUIRE(plain.open(tool));
    ToolContext ctx;
    ctx.hover = hover;
    ctx.over_extra = extra;
    REQUIRE(ctx.open(tool));
    return lowest_ink_row(ctx) - lowest_ink_row(plain);
}

}  // namespace

TEST_CASE("track tools: no hint box under the window, whatever the extras (#316)", "[app][tools][g2a][hint]") {
    for (const std::string_view tool : {"tool_rail", "tool_road", "tool_tunnel", "tool_bridge", "tool_monorail"}) {
        CAPTURE(tool);
        CHECK(hint_height(tool, true, true) == 0);
        CHECK(hint_height(tool, true, false) == 0);
        CHECK(hint_height(tool, false, true) == 0);
    }
}

// #328: Modern's remove mode takes the player's ramp, bridge and tunnel whichever variant of the tool is selected.
namespace {

// The cells of level 3 that hold a slope piece (track kind 4 or 8).
std::vector<sim::transport::Cell> slope_cells(const ToolContext& ctx) {
    std::vector<sim::transport::Cell> out;
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 128; ++x) {
            const std::uint8_t p = ctx.world.piece(x, y);
            if (p != sim::transport::kNoSprite) {
                const int k = ctx.world.net.tables.track_kind(p);
                if (k == 4 || k == 8) {
                    out.push_back({x, y});
                }
            }
        }
    }
    return out;
}

}  // namespace

TEST_CASE("track tools: Modern's remove mode takes a ramp of another slope variant, Classic does not (#328)",
          "[app][tools][g2a][i328]") {
    for (const bool modern : {true, false}) {
        INFO("modern " << modern);
        ToolContext ctx;
        ctx.hover = modern;
        ctx.deepest = 3;  // the ground level of the synthetic map: the slope's four cells at level 3
        const sim::transport::Cell low = {38, 60};  // a slope starts at the end of a line: a rail ending here
        const sim::transport::Cell from = ctx.world.step(low, 5, 3);
        REQUIRE(sim::transport::track_drag(ctx.world.net, ctx.world.state,
                                           {.tool = sim::transport::TrackTool::rail,
                                            .x = from.x,
                                            .ys = from.y - 6,
                                            .view_level = 3,
                                            .dir = 1,
                                            .steps = 3},
                                           false, true)
                    .ok());
        open_fresh(ctx, "tool_rail");
        ctx.click(icon(1));  // variant 1 rises in direction 1 (cursor on the fourth cell)
        ctx.click(cell_point(ctx.world.step(low, 1, 4)));
        const std::vector<sim::transport::Cell> slope = slope_cells(ctx);
        REQUIRE_FALSE(slope.empty());
        ctx.click(icon(3));  // another slope variant
        ctx.click(kRemove);
        ctx.click(cell_point(slope.front()));
        REQUIRE(ctx.issued.size() == 2);
        const auto* last = std::get_if<cmd::TrackSlope>(&ctx.issued.back());
        REQUIRE(last != nullptr);
        CHECK(last->remove == 1);
        CHECK(last->variant == (modern ? 1 : 3));  // Modern: the ramp's own variant, Classic: the selected one
        if (modern) {
            CHECK(slope_cells(ctx).empty());
        }
    }
}

TEST_CASE("track tools: Modern's remove mode takes a rail bridge with the road bridge selected (#328)",
          "[app][tools][g2a][i328]") {
    for (const bool modern : {true, false}) {
        INFO("modern " << modern);
        ToolContext ctx;
        ctx.hover = modern;
        ctx.modern = modern;
        bridge_world(ctx.world);
        open_bridge(ctx);
        ctx.press(deck_point(kShore));
        ctx.move(deck_point(ctx.world.step(kShore, 5, 4)));
        ctx.release();
        REQUIRE(ctx.issued.size() == 1);
        const sim::transport::Cell mid = ctx.world.step(kShore, 5, 3);
        REQUIRE(ctx.world.piece(mid.x, mid.y, 4) == 0x7D);
        ctx.click({16 + 6 + 50, 16 + 90 + 28});   // the road bridge
        ctx.click({16 + 6 + 50, 16 + 158 + 30});  // ENTFERNEN
        ctx.click(deck_point(mid));
        if (modern) {
            REQUIRE(ctx.issued.size() == 2);
            const auto* drag = std::get_if<cmd::TrackDrag>(&ctx.issued.back());
            REQUIRE(drag != nullptr);
            CHECK(drag->tool == static_cast<std::int32_t>(sim::transport::TrackTool::bridge_rail));
            CHECK(drag->remove == 1);
            CHECK(ctx.world.piece(mid.x, mid.y, 4) != 0x7D);
        } else {
            CHECK(ctx.world.piece(mid.x, mid.y, 4) == 0x7D);
        }
    }
}

TEST_CASE("track tools: Modern's remove mode takes a rail tunnel with the road tunnel selected (#328)",
          "[app][tools][g2a][tunnel][i328]") {
    namespace tr = sim::transport;
    const tr::Cell start{38, 40};
    for (const bool modern : {true, false}) {
        INFO("modern " << modern);
        ToolContext ctx;
        ctx.deepest = 2;
        ctx.hover = modern;
        ctx.world.state.cash = 1'500'000'000;
        ctx.world.valley(20, 36, 10, 90);
        ctx.world.valley(40, 80, 10, 90);
        REQUIRE(ctx.open("tool_tunnel"));
        ctx.click(kTunnelBuild);
        ctx.click(cell_point(start));
        ctx.move(cell_point(ctx.world.step(start, 5, 2)));
        ctx.click(cell_point(ctx.world.step(start, 5, 2)));
        REQUIRE(ctx.issued.size() == 1);
        REQUIRE(ctx.world.piece(start.x, start.y - 2, 2) != tr::kNoSprite);
        ctx.click({16 + 6 + 50, 16 + 90 + 28});   // the road tunnel
        ctx.click({16 + 6 + 50, 16 + 158 + 30});  // ENTFERNEN
        ctx.click(cell_point(start));             // one click: no line to draw in Modern
        if (modern) {
            REQUIRE(ctx.issued.size() == 2);
            const auto* drag = std::get_if<cmd::TrackDrag>(&ctx.issued.back());
            REQUIRE(drag != nullptr);
            CHECK(drag->tool == static_cast<std::int32_t>(tr::TrackTool::tunnel_rail));
            CHECK(drag->remove == 1);
            CHECK(ctx.world.piece(start.x, start.y - 2, 2) == tr::kNoSprite);
        } else {
            CHECK(ctx.world.piece(start.x, start.y - 2, 2) !=
                  tr::kNoSprite);  // Classic: the road tunnel tool finds none
        }
    }
}

TEST_CASE("track tools: the tunnel hover preview picks the axis that works; R turns it (#360)",
          "[app][tools][g2a][tunnel]") {
    namespace tr = sim::transport;
    // The hill of #322: the axis up-right / down-left (3 / 7) has two exits, the axis 1 / 5 only one.
    const tr::Cell start{38, 40};
    struct Run {
        ToolContext ctx;
        explicit Run(bool modern) {
            app::reset_window_memory();  // the last drag's axis of an earlier run
            ctx.deepest = 2;
            ctx.modern_canvas = modern;
            ctx.ghost = true;
            ctx.world.state.cash = 1'500'000'000;
            ctx.world.valley(20, 34, 10, 70);
            ctx.world.valley(42, 70, 10, 24);
            REQUIRE(ctx.open("tool_tunnel"));
            ctx.click(kTunnelBuild);
        }
        [[nodiscard]] const cmd::TrackDrag& ghost() const {
            REQUIRE_FALSE(ctx.ghosts.empty());
            const auto* d = std::get_if<cmd::TrackDrag>(&ctx.ghosts.back());
            REQUIRE(d != nullptr);
            return *d;
        }
    };
    {
        Run run(true);
        run.ctx.move(cell_point(start));
        CHECK(run.ghost().dir % 4 == 3);  // the default axis 1 refuses; the preview shows the working one
        CHECK(cmd::validate(run.ghost(), run.ctx.target()).ok());
        press_key(run.ctx, 'r');  // R turns the preview to the other axis
        CHECK(run.ghost().dir % 4 == 1);
        CHECK_FALSE(cmd::validate(run.ghost(), run.ctx.target()).ok());
        press_key(run.ctx, 'r');
        CHECK(run.ghost().dir % 4 == 3);
        press_key(run.ctx, 'r');
        run.ctx.move(cell_point({38, 41}));  // another cell: the manual choice is gone, auto again
        run.ctx.move(cell_point(start));
        CHECK(run.ghost().dir % 4 == 3);
        // R chooses axis 1; the drag then starts in that axis although the pointer goes along axis 3.
        press_key(run.ctx, 'r');
        CHECK(run.ghost().dir % 4 == 1);
        run.ctx.press(cell_point(start));
        run.ctx.move(cell_point(run.ctx.world.step(start, 3, 2)));
        run.ctx.release();
        REQUIRE_FALSE(run.ctx.issued.empty());
        CHECK(std::get<cmd::TrackDrag>(run.ctx.issued.back()).dir % 4 == 1);
    }
    {
        Run run(false);  // Classic: the last drag's axis, R does nothing
        run.ctx.move(cell_point(start));
        CHECK(run.ghost().dir == 1);
        const std::size_t n = run.ctx.ghosts.size();
        press_key(run.ctx, 'r');
        CHECK(run.ctx.ghosts.size() == n);
        CHECK(run.ghost().dir == 1);
    }
}

TEST_CASE("track tools: the tunnel window's picture is mirrored while the preview axis is the other one (#360)",
          "[app][tools][g2a][tunnel]") {
    namespace tr = sim::transport;
    const tr::Cell start{38, 40};  // as above: the auto pick is axis 3, R turns it to axis 1
    // The picture box of the first tunnel icon: x 22..120, y 48..103 (window 50 at (16, 16)).
    constexpr std::int32_t kLeft = 24;
    constexpr std::int32_t kMirror = 22 + 120 - kLeft;
    constexpr std::int32_t kRow = 60;
    constexpr std::uint8_t kMark = 0x55;
    const auto run = [&](bool modern, auto&& body) {
        app::reset_window_memory();
        ToolContext ctx;
        ctx.deepest = 2;
        ctx.modern_canvas = modern;
        ctx.ghost = true;
        ctx.world.state.cash = 1'500'000'000;
        ctx.world.valley(20, 34, 10, 70);
        ctx.world.valley(42, 70, 10, 24);
        REQUIRE(ctx.open("tool_tunnel"));
        ctx.click(kTunnelBuild);
        ctx.fb.put({kLeft, kRow}, kMark);  // an asymmetric spot in the (flat) test picture
        body(ctx);
    };
    run(true, [&](ToolContext& ctx) {
        CHECK(ctx.at(kLeft, kRow) == kMark);
        ctx.move(cell_point(start));  // auto pick: axis 3 -> mirrored
        CHECK(ctx.at(kMirror, kRow) == kMark);
        CHECK(ctx.at(kLeft, kRow) != kMark);
        press_key(ctx, 'r');  // axis 1: the picture's own
        CHECK(ctx.at(kLeft, kRow) == kMark);
        CHECK(ctx.at(kMirror, kRow) != kMark);
        press_key(ctx, 'r');  // axis 3 again
        CHECK(ctx.at(kMirror, kRow) == kMark);
        ctx.click(icon(1));  // the other variant: its own picture, this one back to normal
        CHECK(ctx.at(kMirror, kRow) != kMark);
    });
    run(false, [&](ToolContext& ctx) {  // Classic: never mirrored
        ctx.move(cell_point(start));
        press_key(ctx, 'r');
        CHECK(ctx.at(kLeft, kRow) == kMark);
        CHECK(ctx.at(kMirror, kRow) != kMark);
    });
}

TEST_CASE("build level (#400): Shift + wheel gives the rail drag a level; the ghost and the click carry it",
          "[app][tools][g2a][i400]") {
    ToolContext ctx;
    ctx.modern_ui_on = true;
    ctx.world.net.rules.modern_construction = true;  // a Modern run's sim
    ctx.ghost = true;
    open_fresh(ctx, "tool_rail");
    REQUIRE(ctx.manager.build_height(ctx, 0) == 0);
    CHECK(ctx.manager.build_height(ctx, 1) == 1);
    CHECK(ctx.manager.build_height(ctx, 1) == 2);
    CHECK(ctx.deepest == 15);  // above ground the view stays
    const sim::transport::Cell start{40, 40};
    ctx.move(cell_point(start));
    REQUIRE(!ctx.ghosts.empty());
    CHECK(std::get<cmd::TrackDrag>(ctx.ghosts.back()).height == 5);
    ctx.press(cell_point(start));
    CHECK(ctx.manager.build_height(ctx, 1) == 2);  // the button is down: the drag keeps its level
    ctx.move(cell_point(ctx.world.step(start, 5, 4)));
    ctx.release();
    REQUIRE(ctx.issued.size() == 1);
    const auto& drag = std::get<cmd::TrackDrag>(ctx.issued.front());
    CHECK(drag.height == 5);
    // The screen cell under the mouse is the map cell (x, ys + 2L) at level 5.
    CHECK(ctx.world.piece(drag.x, drag.ys + 10, 5) == 0x41);
    CHECK(ctx.world.piece(drag.x, drag.ys + 10, 4) == 0x3F);  // the pillar under it
    // Up to L08, no further; down to L-3, no further.
    for (int i = 0; i < 10; ++i) {
        static_cast<void>(ctx.manager.build_height(ctx, 1));
    }
    CHECK(ctx.manager.build_height(ctx, 0) == 8);
}

TEST_CASE("build level (#400): below L00 the view is cut there, back at L00 and when the tool closes",
          "[app][tools][g2a][i400]") {
    ToolContext ctx;
    ctx.modern_ui_on = true;
    open_fresh(ctx, "tool_road");
    CHECK(ctx.manager.build_height(ctx, -1) == -1);
    CHECK(ctx.deepest == 2);
    CHECK(ctx.manager.build_height(ctx, -1) == -2);
    CHECK(ctx.deepest == 1);
    for (int i = 0; i < 4; ++i) {
        static_cast<void>(ctx.manager.build_height(ctx, -1));
    }
    CHECK(ctx.manager.build_height(ctx, 0) == -3);
    CHECK(ctx.deepest == 0);
    CHECK(ctx.manager.build_height(ctx, 1) == -2);
    CHECK(ctx.manager.build_height(ctx, 1) == -1);
    CHECK(ctx.manager.build_height(ctx, 1) == 0);
    CHECK(ctx.deepest == 15);
    // Underground drags are the original's (no height in the command): the view's own start level.
    static_cast<void>(ctx.manager.build_height(ctx, -1));
    const sim::transport::Cell start{40, 40};
    ctx.press(cell_point(start));
    ctx.move(cell_point(ctx.world.step(start, 5, 3)));
    ctx.release();
    REQUIRE(!ctx.issued.empty());
    CHECK(std::get<cmd::TrackDrag>(ctx.issued.back()).height == -1);
    CHECK(std::get<cmd::TrackDrag>(ctx.issued.back()).view_level == 2);
    // Closing the tool at L-1 puts the view back.
    static_cast<void>(ctx.manager.build_height(ctx, -1));
    CHECK(ctx.deepest == 1);
    ctx.click({300, 40}, ui::Button::right);
    CHECK(ctx.manager.empty());
    CHECK(ctx.deepest == 15);
    // A new session starts at L00.
    open_fresh(ctx, "tool_road");
    CHECK(ctx.manager.build_height(ctx, 0) == 0);
}

TEST_CASE("build level (#400): the strip's arrows and value box; Q / E end an underground level; Classic has none",
          "[app][tools][g2a][i400]") {
    ToolContext ctx;
    ctx.modern_ui_on = true;
    open_fresh(ctx, "tool_rail");
    // The strip under window 30 (372 rows): at y 16 + 372 + 2, its buttons in the row 27 below its top.
    const std::int32_t row = 16 + 372 + 2 + 27 + 10;
    ctx.click({16 + 6 + 12, row});  // lower
    CHECK(ctx.manager.build_height(ctx, 0) == -1);
    ctx.click({16 + 112 - 30 + 12, row});  // higher
    ctx.click({16 + 112 - 30 + 12, row});
    CHECK(ctx.manager.build_height(ctx, 0) == 1);
    CHECK(ctx.at(16 + 56, row) == kGreen);  // a chosen level shows green
    ctx.click({16 + 56, row});              // the value box: back to L00
    CHECK(ctx.manager.build_height(ctx, 0) == 0);
    CHECK(ctx.at(16 + 50, row) == kWhite);
    static_cast<void>(ctx.manager.build_height(ctx, -1));
    CHECK(ctx.deepest == 2);
    press_key(ctx, 'e');  // the player's own level key: the build level follows the view (L00 above ground)
    CHECK(ctx.deepest == 3);
    CHECK(ctx.manager.build_height(ctx, 0) == 0);

    ToolContext classic;
    open_fresh(classic, "tool_rail");
    CHECK_FALSE(classic.manager.build_height(classic, 1).has_value());
    CHECK(classic.at(16 + 56, 16 + 372 + 2 + 27 + 10) == kMapFill);  // no strip
}

TEST_CASE("build level (#400): the bridge tool has L00..L08, its drag carries the level; monorail has none",
          "[app][tools][g2a][i400]") {
    ToolContext ctx;
    ctx.modern_ui_on = true;
    REQUIRE(ctx.open("tool_bridge"));
    CHECK(ctx.manager.build_height(ctx, -1) == 0);  // a bridge is never underground
    CHECK(ctx.deepest == 15);
    CHECK(ctx.manager.build_height(ctx, 1) == 1);
    const sim::transport::Cell start{40, 40};
    ctx.press(cell_point(start));
    ctx.move(cell_point(ctx.world.step(start, 5, 3)));
    ctx.release();
    REQUIRE(!ctx.checked.empty());
    const auto* drag = std::get_if<cmd::TrackDrag>(&ctx.checked.back());
    REQUIRE(drag != nullptr);
    CHECK(drag->height == 4);
    ctx.click({300, 40}, ui::Button::right);
    REQUIRE(ctx.open("tool_monorail"));
    CHECK_FALSE(ctx.manager.build_height(ctx, 1).has_value());
}

TEST_CASE("build level (#401): the ramp click carries the build level, ghost included; Classic and L00 send none",
          "[app][tools][g2a][i401]") {
    ToolContext ctx;
    ctx.modern_ui_on = true;
    ctx.world.net.rules.modern_construction = true;
    ctx.ghost = true;
    open_fresh(ctx, "tool_rail");
    ctx.click(icon(1));  // ramp variant 1
    CHECK(ctx.manager.build_height(ctx, 1) == 1);
    CHECK(ctx.manager.build_height(ctx, 1) == 2);
    const sim::transport::Cell cursor{40, 60};
    ctx.move(cell_point(cursor));
    REQUIRE(!ctx.ghosts.empty());
    const auto* ghost = std::get_if<cmd::TrackSlope>(&ctx.ghosts.back());
    REQUIRE(ghost != nullptr);
    CHECK(ghost->height == 5);
    ctx.click(cell_point(cursor));
    REQUIRE(!ctx.issued.empty());
    const auto* slope = std::get_if<cmd::TrackSlope>(&ctx.issued.back());
    REQUIRE(slope != nullptr);
    CHECK(slope->height == 5);
    // Back at L00 the original's click.
    CHECK(ctx.manager.build_height(ctx, -2) == 0);
    ctx.click(cell_point(cursor));
    CHECK(std::get<cmd::TrackSlope>(ctx.issued.back()).height == -1);
    // Remove mode sends none.
    CHECK(ctx.manager.build_height(ctx, 1) == 1);
    ctx.click(kRemove);
    ctx.click(cell_point(cursor));
    CHECK(std::get<cmd::TrackSlope>(ctx.issued.back()).height == -1);

    ToolContext classic;
    open_fresh(classic, "tool_rail");
    classic.click(icon(1));
    classic.click(cell_point(cursor));
    REQUIRE(!classic.issued.empty());
    CHECK(std::get<cmd::TrackSlope>(classic.issued.back()).height == -1);
}

TEST_CASE("build level (#401): the ramp tool's box tops out at L07; rail keeps L08, and L08 drops to L07 on a ramp",
          "[app][tools][g2a][i401]") {
    ToolContext ctx;
    ctx.modern_ui_on = true;
    ctx.world.net.rules.modern_construction = true;
    open_fresh(ctx, "tool_rail");
    for (int i = 0; i < 12; ++i) {
        static_cast<void>(ctx.manager.build_height(ctx, 1));
    }
    CHECK(ctx.manager.build_height(ctx, 0) == 8);  // rail: L08
    ctx.click(icon(1));                            // a ramp variant: L08 is always refused
    CHECK(ctx.manager.build_height(ctx, 0) == 7);
    CHECK(ctx.manager.build_height(ctx, 1) == 7);
    ctx.click(icon(0));  // back to the plain rail: L08 is allowed again
    CHECK(ctx.manager.build_height(ctx, 1) == 8);
}
