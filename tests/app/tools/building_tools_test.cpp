// Package G2c: the building tools 10-18, 22, 23 and the land tool 19 (ui.md 16.2, transport.md 3.8.5) on synthetic
// data. Pixel tests of the tool windows at Classic 640 x 480 (the selected mode button and variant icon green, the
// price box with its "-" and its number at x 111, the office tool's storey rows, the land legend), and the behaviour: a
// click issues the same building_place / building_remove / land_buy / land_sell command the sim's own tests use and
// leaves the same world as that command run directly; refusals show the original's message. Remake extras (#78): the
// ghost of the building (red on an occupied site), the build-over total under Shift, and the original's hover without.
#include "../../../src/app/src/tools/building_tools.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "../../../src/app/src/tools/ghost.hpp"
#include "../../../src/app/src/tools/tool_session.hpp"
#include "../../sim/build_test_util.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/map_preview.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/render/camera.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/ui/input.hpp"
#include "oa4/ui/map_frame.hpp"
#include "oa4/ui/map_layout.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/world/map_data.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;
namespace cmd = sim::cmd;
namespace ct = sim::city;
namespace tr = sim::transport;

constexpr std::uint8_t kMapFill = 0x33;
constexpr std::uint8_t kGrey = 0x0B;
constexpr std::uint8_t kGreen = 0xCB;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kInk = ui::kNumberBoxForeground;        // digits of the shared number printer
constexpr std::uint8_t kCountInk = ui::kNumberGreyForeground;  // the legend counts (grey fields)
const render::Rect kView{32, 16, 448, 432};                    // the Classic map view
constexpr std::int16_t kPrice = 100;

// The construction fixture plus the building tables of the sim's own tests (price words, a tower record, a 2 x 2
// airport).
struct BuildingWorld : sim::test::BuildWorld {
    BuildingWorld() {
        static constexpr std::array<int, 14> kCounts{2, 4, 9, 6, 5, 8, 3, 9, 15, 0, 1, 1, 1, 1};
        for (int tool = 10; tool <= 23; ++tool) {
            net.tables.set_u16(tr::kDsToolPriceCounts + 2 * static_cast<std::uint32_t>(tool),
                               static_cast<std::uint16_t>(kCounts[static_cast<std::size_t>(tool - 10)]));
        }
        for (int index = 16; index < 82; ++index) {
            c.tables.set_u16(ct::kDsBuildingPrices + 2 * static_cast<std::uint32_t>(index), kPrice);
            net.tables.set_u16(tr::kDsToolPrices + 2 * static_cast<std::uint32_t>(index), kPrice);
        }
        c.tables.set_u8(ct::kDsFootprints + (0xBA - 0xA8), 0x22);  // airport: 2 x 2 here (the cursor shows 4 cells)
        c.tables.set_u16(ct::kDsPieces, 0xBA);
        // The amusement park 0xAA (tool 11 / 0): 2 x 2, every cell the id; the cursor size table moves its cursor in
        // steps of 2 (ui.md 16.3): tool 10 has 2 pairs, tool 11's first pair is (2, 2).
        c.tables.set_u8(ct::kDsFootprints + (0xAA - 0xA8), 0x22);
        c.tables.set_u16(ct::kDsPieces + 2 * 4, 0xBA);  // the airport's piece list now starts after 0xAA's four
        c.tables.set_u16(ct::kDsToolSizeCounts, 2);
        c.tables.set_u16(ct::kDsToolSizeCounts + 2, 4);
        c.tables.set_u16(ct::kDsToolSizes + 8, 2);
        c.tables.set_u16(ct::kDsToolSizes + 10, 2);
        c.tables.set_u8(ct::kDsTowers + 9 * 2, 6);  // tower 0x98: height limit 6
        c.tables.set_u16(0x0EB2 + 2 * 0x98, 4);     // its storeys word
        c.tables.set_u16(0x3E68 + 2 * 7, 0xFFFF);
        net.tables.set_u8(0x1C32 + 0xF0, 0x80 + 12);
        net.tables.set_u8(0x1C32 + 0x98, 0xFD);
        c.init_from_tables();
        state.cash = 100'000'000;
    }
    // One pile of 4 units at (x, y) on own land at the ground level.
    void pile(int x, int y) {
        REQUIRE(net.map.set_cell_sprite(x, y, 3, 1));
        REQUIRE(net.map.set_track_sprite(x, y, 3, 0xFE));
    }
};

// The records of the building tool windows (layout of the German A4.FMT; the I pictures' tile lists left out).
formats::FmtWindow hotel_window() {  // 42: three rows of three small icons
    std::vector<formats::FmtRecord> r{rec('C', {6, 206, 99, 20}, "BAUEN"), rec('C', {6, 226, 99, 20}, "ENTFERNEN"),
                                      rec('D', {6, 246, 99, 20}, ""), rec('D', {6, 9, 99, 20}, "HOTEL")};
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            r.push_back(rec('I', {6 + 33 * col, 32 + 61 * row, 32, 34, 240 + row * 3 + col, 0, 1}));
        }
    }
    return win(42, 112, 276, std::move(r));
}

formats::FmtWindow office_window() {  // 48
    std::vector<formats::FmtRecord> r{rec('C', {6, 342, 99, 20}, "BAUEN"), rec('C', {6, 362, 99, 20}, "ENTFERNEN"),
                                      rec('D', {6, 382, 99, 20}, "")};
    for (int i = 0; i < 5; ++i) {
        r.push_back(rec('M', {6, 95 + 47 * i, 69, 46}));
    }
    for (int i = 0; i < 5; ++i) {
        r.push_back(rec('b', {76, 95 + 47 * i, 30, 46}));
    }
    for (int i = 0; i < 5; ++i) {
        r.push_back(rec('L', {79, 118 + 47 * i, 102, 118 + 47 * i, 5, 0}));
    }
    r.push_back(rec('D', {6, 9, 99, 20}, "BUEROHAUS"));
    r.push_back(rec('C', {6, 33, 99, 20}, "MITTEL"));
    r.push_back(rec('C', {6, 53, 99, 20}, "HOCH"));
    r.push_back(rec('C', {6, 73, 99, 20}, "GROSS"));
    return win(48, 112, 412, std::move(r));
}

formats::FmtWindow land_window() {  // 49
    return win(49, 112, 180,
               {rec('C', {6, 126, 50, 20}, "KAUF"), rec('C', {56, 126, 50, 20}, "VERK"), rec('D', {6, 147, 99, 19}, ""),
                rec('D', {6, 9, 99, 20}, "BAULAND")});
}

formats::FmtWindow airport_window() {  // 52
    return win(
        52, 112, 180,
        {rec('C', {6, 110, 99, 20}, "BAUEN"), rec('C', {6, 130, 99, 20}, "ENTFERNEN"), rec('D', {6, 150, 99, 20}, ""),
         rec('D', {6, 9, 99, 20}, "FLUGHAFEN"), rec('I', {6, 33, 99, 72, 517, 0, 6})});
}

formats::FmtWindow leisure_window() {  // 41: four pictures (only the first is clicked here)
    std::vector<formats::FmtRecord> r{rec('C', {6, 300, 99, 20}, "BAUEN"), rec('C', {6, 320, 99, 20}, "ENTFERNEN"),
                                      rec('D', {6, 340, 99, 20}, ""), rec('D', {6, 9, 99, 20}, "VERGNUEGUNG")};
    for (int i = 0; i < 4; ++i) {
        r.push_back(rec('I', {6, 32 + 66 * i, 99, 64, 250 + i, 0, 1}));
    }
    return win(41, 112, 370, std::move(r));
}

formats::A4Fmt tool_fmt() {
    return make_fmt(100, {leisure_window(), hotel_window(), office_window(), land_window(), airport_window()});
}

// The ghost's test painter: every cell's flat diamond at level 3 in a colour of its sprites and MA byte (a catalogue
// row changed in place keeps its index, so the sprites themselves, not the cell type, tell the buildings apart).
void paint_cells(render::Framebuffer8& fb, const world::MapData& map, const render::MapViewport& view) {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    for (int y = 0; y < world::kMapSize; ++y) {
        for (int x = 0; x < world::kMapSize; ++x) {
            const render::Diamond d = render::cell_diamond(view, mh, {x, y}, 3);
            const auto& [top, left, right, bottom] = d.corner;
            if (right.x < view.redraw.x || left.x >= view.redraw.x + view.redraw.w || bottom.y < view.redraw.y ||
                top.y >= view.redraw.y + view.redraw.h) {
                continue;
            }
            int v = map.ma_raw(x, y) * 7;
            for (const world::CellSprite& s : map.sprites_at(x, y, false)) {
                v += s.id * 29 + s.level * 3;
            }
            const auto colour = static_cast<std::uint8_t>(0x40 + v % 0x70);
            for (std::int32_t py = top.y; py <= bottom.y; ++py) {
                for (std::int32_t px = left.x; px <= right.x; ++px) {
                    if (view.redraw.contains({px, py}) && render::diamond_contains(d, {px, py})) {
                        fb.put({px, py}, colour);
                    }
                }
            }
        }
    }
}

class ToolContext final : public app::WindowContext {
public:
    explicit ToolContext(render::Size canvas = {640, 480})
        : l16(make_font(16, "", "0123456789,-")), f8(make_font(8, "")), fmt(tool_fmt()), fb(canvas, kMapFill) {
        ui::UiResources res{.fmt = &fmt, .fonts = {&l16, &l16, &f8, &f8}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
    }

    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return nullptr; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    cmd::Result issue(const cmd::Command& c) override {
        issued.push_back(c);
        return cmd::apply(c, target());
    }
    [[nodiscard]] const sim::city::City* city_model() override { return &world.c; }
    [[nodiscard]] bool build_over_held() override { return build_over; }
    [[nodiscard]] bool reserve_held() override { return reserve; }
    bool reserve = false;  // the Optionen extra "reserve buildings" is on and Alt is held (#230)
    [[nodiscard]] bool remove_key_held() override { return ctrl; }
    bool ctrl = false;  // Modern with Ctrl held (#120)
    [[nodiscard]] bool hover_removal() override { return hover; }
    bool hover = false;       // Modern: own buildings highlighted for removal, right click removes (#117)
    bool build_over = false;  // the Optionen extra is on and Shift is held
    [[nodiscard]] bool build_over_enabled() override { return over_extra; }
    bool over_extra = false;  // the Optionen extra alone (#250)
    // Better menus (#114): the menu's right edge and one menu cell (a hit box over the left strip, event 0x82).
    [[nodiscard]] bool better_menus() override { return better; }
    [[nodiscard]] bool modern_ui() override { return modern; }
    [[nodiscard]] std::int32_t menu_right() override { return better ? kMenuEdge : 0; }
    void menu_tables(std::vector<const ui::HitTable*>& out) override { out.push_back(&menu_table); }
    void menu_click(std::uint16_t code) override { menu_clicks.push_back(code); }
    static constexpr std::int32_t kMenuEdge = 124;
    // The right panel (#245): a few boxes right of the view (pad down, movement index +, satellite map, ZOOM,
    // hourglass, stage arrow). Which of them a tool lets through is the app's rule (GameApp::tool_panel_accepts, tested
    // in app_test.cpp); the fake accepts the pad, the index and the satellite like it.
    void panel_tables(std::vector<const ui::HitTable*>& out) override { out.push_back(&panel_table); }
    [[nodiscard]] bool tool_panel_accepts(std::uint16_t code) override {
        return manager.panel_reports(code) || (code >= 0x31 && code <= 0x39) || code == 0xE6 || code == 0x9D ||
               code == 0x96 || code == 0x95;  // all but the hourglass (0x9C), as GameApp::tool_panel_accepts
    }
    void tool_panel_event(std::uint16_t code) override {
        if (!manager.offer_panel(*this, code)) {
            panel_events.push_back(code);
        }
    }
    ui::HitTable panel_table{ui::make_box(ui::kHitAbsolute, 0x32, 600, 200, 610, 210),
                             ui::make_box(ui::kHitAbsolute, 0xE6, 600, 280, 620, 294),
                             ui::make_box(ui::kHitAbsolute, 0x9D, 500, 60, 560, 140),
                             ui::make_box(ui::kHitAbsolute, 0x96, 600, 358, 620, 374),
                             ui::make_box(ui::kHitAbsolute, 0x9C, 600, 403, 620, 419),
                             ui::make_box(ui::kHitAbsolute, 0x95, 490, 131, 500, 153),
                             ui::HitEntry{}};
    std::vector<std::uint16_t> panel_events;
    [[nodiscard]] render::Rect map_view_rect() const override { return view; }
    render::Rect view{32, 16, 448, 432};
    bool better = false;
    [[nodiscard]] std::vector<render::Rect> ui_overlay_rects() override { return ui_rects; }
    std::vector<render::Rect> ui_rects;  // menus / bars over the map view (#375, #399)
    bool modern = false;
    ui::HitTable menu_table{ui::make_box(ui::kHitAbsolute, 0x82, 2, 232, 15, 335), ui::HitEntry{}};
    std::vector<std::uint16_t> menu_clicks;
    cmd::Result check(const cmd::Command& c) override {
        ++checks;
        return cmd::validate(c, target());
    }
    void message(int speaker, int dialog) override {
        messages.push_back(std::to_string(speaker) + "/" + std::to_string(dialog));
    }
    void own_message(const std::string& text) override { messages.push_back(text); }
    void note_site(int x, int y, int level) override { sites.push_back({x, y, level}); }
    bool open_window(std::string_view /*name*/) override { return false; }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override { ++map_redraws; }
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    std::optional<render::MapViewport> map_viewport() override {
        const render::Magnifier m = map_magnifier();
        return render::make_viewport(render::Camera{.cell_x = 30, .cell_y = 20},
                                     m.scale() > 1 ? m.source_rect() : kView, deepest);
    }
    // The EBENE level of the map window (#198: the level keys set it like a row of window 22).
    std::optional<MapViewSettings> map_view_settings(int /*window*/) override {
        return MapViewSettings{.level = deepest};
    }
    void set_map_view_settings(int /*window*/, const MapViewSettings& s) override {
        deepest = s.level;
        ++level_redraws;
    }
    std::int32_t deepest = 15;
    int level_redraws = 0;
    render::Magnifier map_magnifier() override { return {kView, magnify}; }
    std::int32_t magnify = 1;  // 2: the map view magnified 2x (render/magnify.hpp)
    void paint_map(render::Rect clip) override { paints.push_back(clip); }
    const sim::GameState* game_state() override { return &world.state; }
    const tr::Network* network() override { return &world.net; }

    // The ghost preview (remake extra P2, #78) like the game's: commands and network changes on copies, drawn by the
    // test painter; no palette, so the ghost is the dither (refused: kGhostRefusedInk on the odd pixels).
    bool ghost_preview() override { return ghost; }
    std::optional<app::MapPreview> preview_map(const cmd::Command& c, bool free, render::Rect clip) override {
        app::MapPreview p;
        std::optional<world::MapData> after;
        p.result = cmd::preview(c, target(), free,
                                [&](const cmd::Target& t) { after = app::network_map_data(*t.net, av, "test"); });
        if (after) {
            app::render_preview(p, app::network_map_data(world.net, av, "test"), *after, *map_viewport(),
                                map_magnifier(), clip, paint_cells);
        }
        (free ? last_free : last) = p;
        return p;
    }
    std::optional<app::MapPreview> preview_network(const std::function<void(tr::Network&)>& change,
                                                   render::Rect clip) override {
        tr::Network copy = world.net;
        change(copy);
        app::MapPreview p;
        app::render_preview(p, app::network_map_data(world.net, av, "test"), app::network_map_data(copy, av, "test"),
                            *map_viewport(), map_magnifier(), clip, paint_cells);
        ++sketches;
        last_sketch = p;
        return p;
    }
    bool ghost = false;
    std::vector<std::uint8_t> av = std::vector<std::uint8_t>(7168, 0);
    app::MapPreview last;         // the last preview of the command
    app::MapPreview last_free;    // ... of its free run
    app::MapPreview last_sketch;  // ... of the building as if the site were clear
    int sketches = 0;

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
    BuildingWorld world;
    cmd::Controls controls;
    app::WindowManager manager;
    std::vector<cmd::Command> issued;
    std::vector<std::string> messages;
    std::vector<std::array<int, 3>> sites;  // the message log's place of each refusal (#262)
    std::vector<render::Rect> paints;
    int checks = 0;
    int map_redraws = 0;
};

}  // namespace

namespace {

// The screen point of map cell `cell` at the ground level (the middle of its diamond).
render::Point cell_point(sim::transport::Cell cell) {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    const render::MapViewport view = render::make_viewport(render::Camera{.cell_x = 30, .cell_y = 20}, kView);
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

int map_changed(const ToolContext& ctx) {
    int n = 0;
    for (std::int32_t y = kView.y; y < kView.y + kView.h; ++y) {
        for (std::int32_t x = 128; x < kView.x + kView.w; ++x) {
            n += ctx.at(x, y) != kMapFill ? 1 : 0;
        }
    }
    return n;
}

// Window 42 (HOTEL) at (16, 16): BAUEN / ENTFERNEN and the nine icons of the capture layout.
const render::Point kBuild{16 + 6 + 50, 16 + 206 + 10};
const render::Point kRemove{16 + 6 + 50, 16 + 226 + 10};
render::Point icon(int i) {
    return {16 + 6 + 33 * (i % 3) + 16, 16 + 32 + 61 * (i / 3) + 17};
}
constexpr std::int32_t kPriceRow = 16 + 246 + 2 + 5;  // a glyph row of the price field

bool has_colour(const ToolContext& ctx, std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1,
                std::uint8_t colour) {
    for (std::int32_t y = y0; y <= y1; ++y) {
        for (std::int32_t x = x0; x <= x1; ++x) {
            if (ctx.at(x, y) == colour) {
                return true;
            }
        }
    }
    return false;
}

// Columns of the price field (x 28..119) that hold digit ink.
int price_ink_columns(const ToolContext& ctx, std::int32_t row) {
    int n = 0;
    for (std::int32_t x = 28; x < 120; ++x) {
        n += ctx.at(x, row) == kInk ? 1 : 0;
    }
    return n;
}

void open_hotel(ToolContext& ctx) {
    REQUIRE(ctx.open("tool_hotel"));
    ctx.click(kBuild);
    ctx.click(icon(0));
    ctx.move({300, 40});
}

}  // namespace

TEST_CASE("building tools: window 42 at (16, 16) with the marks and the empty price box", "[app][tools][g2c]") {
    ToolContext ctx;
    open_hotel(ctx);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_hotel"});
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGreen);
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGrey);
    CHECK(ctx.at(icon(0).x, icon(0).y) == kGreen);
    for (int i = 1; i < 9; ++i) {
        CHECK(ctx.at(icon(i).x, icon(i).y) == kGrey);
    }
    CHECK(map_changed(ctx) > 0);  // the footprint outline follows the mouse (unlike a straight drag, capture tools/01)
    // The cursor off the map (over the tool window): no price, the dash in the last cell (x 111, box top + 3;
    // captures tools/17, 21) of the white box.
    ctx.move({60, 100});
    CHECK(ctx.at(111, kPriceRow) == kInk);
    CHECK(ctx.at(111, 16 + 246 + 2) == kWhite);
    CHECK(ctx.at(111, 16 + 246 + 3) == kInk);
    CHECK(ctx.at(108, kPriceRow) == kWhite);
    CHECK(ctx.at(103, kPriceRow) == kWhite);

    ctx.click(icon(4));
    CHECK(ctx.at(icon(4).x, icon(4).y) == kGreen);
    CHECK(ctx.at(icon(0).x, icon(0).y) == kGrey);
    ctx.click(kRemove);
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGrey);
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGreen);
    CHECK(app::tools::tool_mode(12) == 1);
    ctx.click(kBuild);
    CHECK(app::tools::tool_mode(12) == 0);
    ctx.click(icon(0));
    CHECK(ctx.issued.empty());
}

TEST_CASE("building tools: a click issues building_place and builds what the command builds", "[app][tools][g2c]") {
    ToolContext ctx;
    open_hotel(ctx);
    ctx.world.pile(42, 40);
    ctx.move(cell_point({40, 40}));
    // The cursor shows the footprint outline and the price of the cell.
    CHECK(map_changed(ctx) > 0);
    CHECK(price_ink_columns(ctx, kPriceRow) >= 3);
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 1);
    const auto* place = std::get_if<cmd::BuildingPlace>(&ctx.issued.front());
    REQUIRE(place != nullptr);
    CHECK(cmd::to_string(*place) ==
          cmd::to_string(cmd::BuildingPlace{.tool = 12, .variant = 0, .x = 40, .ys = 34, .view_level = 15}));

    BuildingWorld direct;
    direct.pile(42, 40);
    cmd::Controls controls;
    const cmd::Result r = cmd::apply(
        *place,
        {.state = &direct.state, .rules = &direct.rules, .net = &direct.net, .city = &direct.c, .controls = &controls});
    REQUIRE(r.ok());
    CHECK(ctx.world.snapshot() == direct.snapshot());
    CHECK(ctx.world.sprite(40, 40) == 0xF0);
    CHECK(ctx.world.state.cash == direct.state.cash);
    REQUIRE(ctx.paints.size() == 1);
    CHECK(ctx.paints.front().x == 128);
    CHECK(ctx.messages.empty());

    // Remove mode: the same click issues building_remove and leaves the world the command leaves.
    ctx.click(kRemove);
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 2);
    const auto* remove = std::get_if<cmd::BuildingRemove>(&ctx.issued.back());
    REQUIRE(remove != nullptr);
    CHECK(remove->tool == 12);
    CHECK(remove->x == 40);
    CHECK(remove->ys == 34);
    REQUIRE(cmd::apply(*remove, {.state = &direct.state,
                                 .rules = &direct.rules,
                                 .net = &direct.net,
                                 .city = &direct.c,
                                 .controls = &controls})
                .ok());
    CHECK(ctx.world.snapshot() == direct.snapshot());
    CHECK(ctx.world.sprite(40, 40) != 0xF0);
    ctx.click(kBuild);
}

TEST_CASE("building tools: a refusal shows the original's message and changes nothing", "[app][tools][g2c]") {
    ToolContext ctx;
    open_hotel(ctx);
    const auto before = ctx.world.snapshot();
    ctx.move(cell_point({40, 40}));
    // No materials near: the click will refuse, but the cell passes the validation, so the box shows its price
    // (2282:17a6 before the click's steps; capture tools/19).
    CHECK(price_ink_columns(ctx, kPriceRow) >= 3);
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 1);
    CHECK(ctx.messages == std::vector<std::string>{"20/37"});  // (0x14, 0x25): materials missing
    REQUIRE(ctx.sites.size() == 1);                            // the refusal names where it happened (#262)
    CHECK(ctx.sites[0][0] >= 0);
    CHECK(ctx.world.snapshot() == before);
    CHECK(ctx.paints.empty());

    // Not enough cash: message 0x0C of the banker's row.
    ctx.world.pile(42, 40);
    ctx.world.state.cash = 0;
    ctx.messages.clear();
    ctx.move(cell_point({40, 41}));
    ctx.move(cell_point({40, 40}));
    CHECK(price_ink_columns(ctx, kPriceRow) >= 3);  // the hover still prices the cell
    ctx.click(cell_point({40, 40}));
    CHECK(ctx.messages == std::vector<std::string>{"0/12"});
    CHECK(ctx.world.sprite(40, 40) != 0xF0);
}

TEST_CASE("building tools: with the build-over extra and Shift a click issues building_replace", "[app][tools][g2c]") {
    ToolContext ctx;
    open_hotel(ctx);
    REQUIRE(ctx.world.net.map.set_cell_sprite(40, 40, 3, 0xF4));  // a city department store
    ctx.world.pile(42, 40);
    ctx.click(cell_point({40, 40}));  // vanilla: refused, nothing changes
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::holds_alternative<cmd::BuildingPlace>(ctx.issued.back()));
    CHECK(ctx.world.sprite(40, 40) == 0xF4);
    CHECK(ctx.messages == std::vector<std::string>{"20/57"});  // (0x14, 0x39)

    ctx.build_over = true;
    ctx.move(cell_point({41, 40}));
    ctx.move(cell_point({40, 40}));
    CHECK(price_ink_columns(ctx, kPriceRow) >= 3);  // the total price, not the dash
    const std::int64_t cash = ctx.world.state.cash;
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 2);
    const auto* over = std::get_if<cmd::BuildingReplace>(&ctx.issued.back());
    REQUIRE(over != nullptr);
    CHECK(over->tool == 12);
    CHECK(over->x == 40);
    CHECK(ctx.world.sprite(40, 40) == 0xF0);
    CHECK(ctx.world.state.cash < cash);
    CHECK(ctx.world.c.state.build_over_used);

    // Remove mode ignores the extra.
    ctx.click(kRemove);
    ctx.click(cell_point({40, 40}));
    CHECK(std::holds_alternative<cmd::BuildingRemove>(ctx.issued.back()));
}

TEST_CASE("building tools: with the reserve extra and Alt a click issues building_reserve (#230)",
          "[app][tools][g2c][reserve]") {
    ToolContext ctx;
    open_hotel(ctx);
    REQUIRE(ctx.world.net.map.set_cell_sprite(40, 40, 3, 1));  // own land
    ctx.reserve = true;
    ctx.move(cell_point({41, 40}));
    ctx.move(cell_point({40, 40}));
    const std::int64_t cash = ctx.world.state.cash;
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 1);
    const auto* reserve = std::get_if<cmd::BuildingReserve>(&ctx.issued.back());
    REQUIRE(reserve != nullptr);
    CHECK(reserve->tool == 12);
    CHECK(reserve->x == 40);
    CHECK(ctx.world.state.cash == cash);
    CHECK(ctx.world.sprite(40, 40) == 1);
    REQUIRE(ctx.world.c.state.reservations.size() == 1);
    // Alt released: the same click builds the reserved site for real, and the reservation is gone.
    ctx.reserve = false;
    ctx.world.pile(42, 40);
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 2);
    CHECK(std::holds_alternative<cmd::BuildingPlace>(ctx.issued.back()));
    CHECK(ctx.world.sprite(40, 40) == 0xF0);
    CHECK(ctx.world.c.state.reservations.empty());
    CHECK(ctx.world.state.cash < cash);
    // Remove mode ignores the extra.
    ctx.reserve = true;
    ctx.click(kRemove);
    ctx.click(cell_point({40, 40}));
    CHECK(std::holds_alternative<cmd::BuildingRemove>(ctx.issued.back()));
}

TEST_CASE("building tools: the cursor shows the footprint of the building", "[app][tools][g2c]") {
    ToolContext ctx;
    open_hotel(ctx);
    ctx.move(cell_point({40, 40}));
    const int one_cell = map_changed(ctx);
    // 1e54:0c40: four Bresenham lines A-B-C-D-A one pixel above / left of the cell's corners, each XORed with
    // colour 2 on its own: 64 line pixels, the four corners drawn twice and unchanged, 60 pixels changed.
    CHECK(one_cell == 60);
    CHECK_FALSE(has_colour(ctx, 128, kView.y, kView.x + kView.w - 1, kView.y + kView.h - 1,
                           static_cast<std::uint8_t>(kMapFill ^ 0xFF)));
    CHECK(has_colour(ctx, 128, kView.y, kView.x + kView.w - 1, kView.y + kView.h - 1,
                     static_cast<std::uint8_t>(kMapFill ^ 0x02)));
    ctx.click(cell_point({40, 40}), ui::Button::right);
    CHECK(ctx.manager.empty());

    REQUIRE(ctx.open("tool_airport"));
    ctx.click({16 + 6 + 50, 16 + 110 + 10});  // BAUEN
    ctx.move(cell_point({40, 40}));
    CHECK(map_changed(ctx) > one_cell);  // the 2 x 2 airport outlines four cells
    ctx.click(cell_point({40, 40}), ui::Button::right);
    CHECK(ctx.manager.empty());
    CHECK(map_clean(ctx));
}

TEST_CASE("building tools: the office tool's group buttons, storey rows and tower command", "[app][tools][g2c]") {
    ToolContext ctx;
    ctx.f8 = make_font(8, "", "0123456789");
    REQUIRE(ctx.open("tool_office"));
    const render::Point build{16 + 6 + 50, 16 + 342 + 10};
    const auto group = [](int g) { return render::Point{16 + 6 + 50, 16 + 33 + 20 * g + 10}; };
    const auto row = [](int r) { return render::Point{16 + 6 + 30, 16 + 95 + 47 * r + 20}; };
    const auto figure = [](int r) { return render::Point{16 + 76 + 15, 16 + 95 + 47 * r + 23}; };
    ctx.click(build);
    ctx.click(row(0));
    ctx.click(group(0));
    CHECK(ctx.at(group(0).x - 40, group(0).y) == kGreen);
    CHECK(ctx.at(group(1).x - 40, group(1).y) == kGrey);
    // Row 0: storeys 16 over the limit 24 (word 4 x 4, byte 6 x 4), 28ad:066e: the empty suffix cell at x 0x70 (opaque
    // 0x0B), the two ASC16L cells left of it at 0x60 / 0x68 (test digits: the left column in 0xBB), y 0x77 and 0x89.
    for (const std::int32_t y : {0x77 + 5, 0x89 + 5}) {
        CHECK(ctx.at(0x60, y) == 0xBB);
        CHECK(ctx.at(0x68, y) == 0xBB);
        CHECK(ctx.at(0x69, y) == 0x0B);
        CHECK(ctx.at(0x70, y) == 0x0B);
    }

    ctx.click(group(1));
    CHECK(ctx.at(group(1).x - 40, group(1).y) == kGreen);
    CHECK(ctx.at(group(0).x - 40, group(0).y) == kGrey);
    ctx.click(group(0));

    // A click on the figure steps the storeys: 4 -> 5 words (20 on screen); the click on the map places that tower.
    ctx.click(figure(0));
    ctx.world.pile(42, 40);
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 1);
    const auto* place = std::get_if<cmd::BuildingPlace>(&ctx.issued.front());
    REQUIRE(place != nullptr);
    CHECK(cmd::to_string(*place) ==
          cmd::to_string(cmd::BuildingPlace{
              .tool = 18, .variant = 0, .group = 0, .storeys = 5, .x = 40, .ys = 34, .view_level = 15}));
    BuildingWorld direct;
    direct.pile(42, 40);
    cmd::Controls controls;
    (void)cmd::apply(
        *place,
        {.state = &direct.state, .rules = &direct.rules, .net = &direct.net, .city = &direct.c, .controls = &controls});
    CHECK(ctx.world.snapshot() == direct.snapshot());
    // Another row: its own variant goes into the command (no sprites in this test, so no row pictures).
    ctx.click(row(2));
    ctx.world.pile(42, 46);
    ctx.click(cell_point({40, 46}));
    REQUIRE(ctx.issued.size() == 2);
    CHECK(std::get<cmd::BuildingPlace>(ctx.issued.back()).variant == 2);
    ctx.click(row(0));
    ctx.click(figure(0));  // 5 -> 6
    ctx.click(cell_point({40, 40}), ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("land tool: legend counts, a dragged rectangle buys and sells like the commands", "[app][tools][g2c]") {
    ToolContext ctx;
    REQUIRE(ctx.open("tool_land"));
    const render::Point buy{16 + 6 + 25, 16 + 126 + 10};
    const render::Point sell{16 + 56 + 25, 16 + 126 + 10};
    ctx.click(buy);
    ctx.move({300, 40});
    CHECK(ctx.at(buy.x - 20, buy.y) == kGreen);
    CHECK(ctx.at(sell.x - 20, sell.y) == kGrey);
    // The four legend counts: the last digit cell at x 0x70, rows 0x37 + 19 i.
    for (int i = 0; i < 4; ++i) {
        CHECK(has_colour(ctx, 112, 0x37 + 19 * i, 119, 0x37 + 19 * i + 13, kCountInk));
    }

    const sim::transport::Cell a{40, 40};
    const sim::transport::Cell b = ctx.world.step(a, 5, 3);
    ctx.press(cell_point(a));
    ctx.move(cell_point(b));
    CHECK(map_changed(ctx) > 0);  // the rectangle's outline while dragging
    CHECK(price_ink_columns(ctx, 16 + 147 + 2 + 5) >= 2);
    ctx.release();  // released on another cell: the rectangle ends there
    REQUIRE(ctx.issued.size() == 1);
    const auto* land = std::get_if<cmd::LandBuy>(&ctx.issued.front());
    REQUIRE(land != nullptr);
    CHECK(land->x0 == 40);
    CHECK(land->ys0 == 34);
    CHECK(land->view_level == 15);

    BuildingWorld direct;
    cmd::Controls controls;
    const sim::cmd::Target target{
        .state = &direct.state, .rules = &direct.rules, .net = &direct.net, .city = &direct.c, .controls = &controls};
    REQUIRE(cmd::apply(*land, target).ok());
    CHECK(ctx.world.snapshot() == direct.snapshot());
    CHECK(ctx.world.state.cash == direct.state.cash);
    CHECK(ctx.world.state.cash < 100'000'000);

    // VERK: the same drag sells the land again.
    ctx.click(sell);
    CHECK(ctx.at(sell.x - 20, sell.y) == kGreen);
    ctx.press(cell_point(a));
    ctx.move(cell_point(b));
    ctx.release();
    REQUIRE(ctx.issued.size() == 2);
    const auto* sold = std::get_if<cmd::LandSell>(&ctx.issued.back());
    REQUIRE(sold != nullptr);
    REQUIRE(cmd::apply(*sold, target).ok());
    CHECK(ctx.world.snapshot() == direct.snapshot());
    ctx.click(buy);
}

TEST_CASE("land tool: a click starts the rectangle, the next click ends it; no cash shows the banker",
          "[app][tools][g2c]") {
    ToolContext ctx;
    REQUIRE(ctx.open("tool_land"));
    ctx.click({16 + 6 + 25, 16 + 126 + 10});
    ctx.world.state.cash = 0;
    const sim::transport::Cell a{40, 40};
    ctx.click(cell_point(a));
    CHECK(ctx.issued.empty());
    const render::Point far = cell_point(ctx.world.step(a, 3, 2));
    ctx.move(far);
    ctx.click(far);
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::holds_alternative<cmd::LandBuy>(ctx.issued.front()));
    CHECK(ctx.messages == std::vector<std::string>{"0/12"});
    ctx.click(far, ui::Button::right);
    CHECK(ctx.manager.empty());
    CHECK(map_clean(ctx));
}

TEST_CASE("building tools: on a map magnified 2x a click hits the cell under the mouse", "[app][tools][g2c][magnify]") {
    ToolContext ctx;
    ctx.magnify = 2;
    open_hotel(ctx);
    const sim::transport::Cell cell{36, 30};
    ctx.world.pile(cell.x + 2, cell.y);
    ctx.move(cell_point_2x(cell));
    ctx.click(cell_point_2x(cell));
    REQUIRE(ctx.issued.size() == 1);
    const auto* place = std::get_if<cmd::BuildingPlace>(&ctx.issued.front());
    REQUIRE(place != nullptr);
    CHECK(place->x == cell.x);
    CHECK(place->ys == cell.y - 6);
}

TEST_CASE("land tool: the hover price is the building tools' preview, also on owned land", "[app][tools][g2c]") {
    // Verified in the original (2026-12-06): before a press the box shows 4 x land_price of the cursor cell
    // (2282:17a6; the click books 2 x land_price x 5 / 4) at the ground pick of 1f6e:07e8, '-' where that pick fails
    // (water: 35 COMO cells compared), and a price on land the player owns already (COMO (68, 77): 8,000).
    ToolContext ctx;
    REQUIRE(ctx.open("tool_land"));
    ctx.click({16 + 6 + 25, 16 + 126 + 10});  // KAUF
    const sim::transport::Cell a{40, 40};
    const std::int32_t row = 16 + 147 + 2 + 5;
    ctx.move(cell_point(a));
    REQUIRE(price_ink_columns(ctx, row) >= 2);
    // The price the click books for this one cell, and the hover's 2 x (that / 5 x 4).
    BuildingWorld direct;
    cmd::Controls controls;
    const sim::cmd::Target target{
        .state = &direct.state, .rules = &direct.rules, .net = &direct.net, .city = &direct.c, .controls = &controls};
    const cmd::Result booked =
        cmd::apply(cmd::LandBuy{.x0 = 40, .ys0 = 34, .x1 = 40, .ys1 = 34, .view_level = 15}, target);
    REQUIRE(booked.ok());
    const std::int32_t hover = 2 * ((std::abs(booked.amount) * 4 + 4) / 5);
    const std::string cells = ui::number_cells(hover, 11, ui::number_format::box);
    // Test digits have their left column set: one ink column per digit cell, none for the ',' cells.
    const auto digits = static_cast<int>(std::count_if(cells.begin(), cells.end(), [](char ch) { return ch != ' '; }));
    CHECK(price_ink_columns(ctx, row) == digits);
    CHECK(sim::city::land_hover_price(ctx.world.c, 40, 34, 15) == hover);
    // Buy the cell (a click starts the rectangle, the next click on the same cell ends it), then hover again: the
    // owned cell still shows its price (the click would buy nothing there).
    ctx.click(cell_point(a));
    ctx.click(cell_point(a));
    REQUIRE(ctx.issued.size() == 1);
    ctx.move(cell_point(ctx.world.step(a, 3, 3)));
    ctx.move(cell_point(a));
    const std::optional<std::int32_t> owned = sim::city::land_hover_price(ctx.world.c, 40, 34, 15);
    REQUIRE(owned);
    const std::string owned_cells = ui::number_cells(*owned, 11, ui::number_format::box);
    CHECK(price_ink_columns(ctx, row) ==
          static_cast<int>(std::count_if(owned_cells.begin(), owned_cells.end(), [](char ch) { return ch != ' '; })));
    ctx.click(cell_point(a), ui::Button::right);
    CHECK(ctx.manager.empty());
}

// --- remake extra P2: the building tools' ghost and the build-over price (#78) ---

namespace {

// Pixels of colour `ink` inside the diamond box of `cell`.
int ink_at_cell(const ToolContext& ctx, sim::transport::Cell cell, std::uint8_t ink) {
    const render::Point p = cell_point(cell);
    int n = 0;
    for (std::int32_t y = p.y - 7; y <= p.y + 7; ++y) {
        for (std::int32_t x = p.x - 15; x <= p.x + 15; ++x) {
            n += ctx.at(x, y) == ink ? 1 : 0;
        }
    }
    return n;
}

// Ink columns of `value` in the price box (test digits: one column per digit cell).
int digit_cells(std::int32_t value) {
    const std::string cells = ui::number_cells(value, 11, ui::number_format::box);
    return static_cast<int>(std::count_if(cells.begin(), cells.end(), [](char ch) { return ch != ' '; }));
}

constexpr std::uint8_t kRefusedInk = app::tools::kGhostRefusedInk;
const sim::transport::Cell kTown{38, 50};

// The map part of the screen right of the tool windows.
std::vector<std::uint8_t> map_pixels(const ToolContext& ctx) {
    std::vector<std::uint8_t> out;
    for (std::int32_t y = kView.y; y < kView.y + kView.h; ++y) {
        for (std::int32_t x = 128; x < kView.x + kView.w; ++x) {
            out.push_back(ctx.at(x, y));
        }
    }
    return out;
}

}  // namespace

// Issues #118 / #139: a building whose cells all hold its id is drawn piece by map position (maps.md), so the original
// moves the tool's cursor in steps of the building's size (1e54:0818, ui.md 16.3). Every mouse cell of a 2 x 2 block
// shows the same outline and ghost, the click builds there, and the building is the ghost's picture.
TEST_CASE("building tools: a 2 x 2 park moves in steps of its size; the ghost is the built park (#118, #139)",
          "[app][tools][g2c][ghost][snap]") {
    ToolContext ctx;
    ctx.ghost = true;
    REQUIRE(ctx.open("tool_leisure"));
    ctx.click({16 + 6 + 50, 16 + 300 + 10});  // BAUEN
    ctx.world.pile(44, 40);
    // Screen cell (40, 36) = map cell (40, 42) at level 3: u = 58, v = -22, both even. Its block (v rounds toward
    // zero): map cells (40, 41), (40, 43), (41, 42).
    const std::array<sim::transport::Cell, 4> block{{{40, 42}, {40, 41}, {40, 43}, {41, 42}}};
    std::vector<std::uint8_t> first;
    for (const sim::transport::Cell c : block) {
        INFO(c.x << ", " << c.y);
        ctx.move({300, 40});
        ctx.move(cell_point(c));
        REQUIRE(ctx.last.result.ok());
        REQUIRE(ctx.last.has_picture());
        const std::vector<std::uint8_t> now = map_pixels(ctx);
        if (first.empty()) {
            first = now;
            CHECK(map_changed(ctx) > 60);
        } else {
            CHECK(now == first);
        }
    }
    // The next cell along direction 5 leaves the block: the cursor moves on by the whole building.
    ctx.move(cell_point({40, 44}));
    CHECK(map_pixels(ctx) != first);

    // A click on another cell of the block builds at the block's cell, and the building is the ghost's picture.
    ctx.move(cell_point({41, 42}));
    const app::MapPreview ghost = ctx.last;
    const world::MapData before = app::network_map_data(ctx.world.net, ctx.av, "test");
    ctx.click(cell_point({41, 42}));
    REQUIRE_FALSE(ctx.issued.empty());
    const auto* place = std::get_if<cmd::BuildingPlace>(&ctx.issued.back());
    REQUIRE(place != nullptr);
    CHECK(place->tool == 11);
    CHECK(place->x == 40);
    CHECK(place->ys == 36);
    CHECK(ctx.messages.empty());
    for (const sim::transport::Cell c : std::array<sim::transport::Cell, 4>{{{40, 42}, {40, 43}, {39, 43}, {40, 44}}}) {
        CHECK(ctx.world.sprite(c.x, c.y) == 0xAA);
    }
    app::MapPreview built;
    app::render_preview(built, before, app::network_map_data(ctx.world.net, ctx.av, "test"), *ctx.map_viewport(),
                        ctx.map_magnifier(), kView, paint_cells);
    REQUIRE(built.has_picture());
    const render::Rect both = render::intersect(built.area, ghost.area);
    CHECK(both == ghost.area);  // the built picture covers the whole ghost
    int differ = 0;
    for (std::int32_t y = both.y; y < both.y + both.h; ++y) {
        for (std::int32_t x = both.x; x < both.x + both.w; ++x) {
            const render::Point g{x - ghost.area.x, y - ghost.area.y};
            const render::Point b{x - built.area.x, y - built.area.y};
            differ += ghost.after.at(g) != built.after.at(b) ? 1 : 0;
        }
    }
    CHECK(differ == 0);
}

TEST_CASE("building tools: the ghost is the building at its footprint, red on a town building's site (#78)",
          "[app][tools][g2c][ghost]") {
    ToolContext ctx;
    ctx.ghost = true;
    open_hotel(ctx);
    ctx.world.pile(42, 40);
    ctx.move(cell_point({40, 40}));
    REQUIRE(ctx.last.result.ok());
    REQUIRE(ctx.last.has_picture());
    CHECK(map_changed(ctx) > 60 + 50);  // the outline (60 pixels) and the building
    CHECK(ink_at_cell(ctx, {40, 40}, kRefusedInk) == 0);
    CHECK(price_ink_columns(ctx, kPriceRow) >= 3);  // the build price, as in the original
    CHECK(ctx.sketches == 0);

    // A town department store: the original refuses the site (and so does the free run); the ghost is the hotel as if
    // the site were clear, in red. The price box keeps the original's dash.
    REQUIRE(ctx.world.net.map.set_cell_sprite(kTown.x, kTown.y, 3, 0xF4));
    ctx.move(cell_point(kTown));
    CHECK_FALSE(ctx.last.result.ok());
    CHECK_FALSE(ctx.last_free.result.ok());
    CHECK(ctx.sketches == 1);
    REQUIRE(ctx.last_sketch.has_picture());
    CHECK(ink_at_cell(ctx, kTown, kRefusedInk) > 40);
    CHECK(price_ink_columns(ctx, kPriceRow) == 1);
    CHECK(ctx.world.net.map.cell_sprite(kTown.x, kTown.y, 3) == 0xF4);  // the game's map is untouched
    ctx.move({300, 40});
    ctx.click(cell_point(kTown), ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("building tools: Shift with the build-over extra shows the buy-out total at once (#78)",
          "[app][tools][g2c][ghost]") {
    ToolContext ctx;
    ctx.ghost = true;
    open_hotel(ctx);
    ctx.world.pile(kTown.x + 2, kTown.y);
    REQUIRE(ctx.world.net.map.set_cell_sprite(kTown.x, kTown.y, 3, 0xF4));
    ctx.move(cell_point(kTown));
    REQUIRE(price_ink_columns(ctx, kPriceRow) == 1);
    const int checks = ctx.checks;

    // Shift goes down while the mouse rests: the cell is checked again as building_replace.
    ctx.build_over = true;
    ctx.run();
    CHECK(ctx.checks == checks + 1);
    const cmd::BuildingReplace over{.tool = 12, .variant = 0, .x = kTown.x, .ys = kTown.y - 6, .view_level = 15};
    const cmd::Result total = cmd::validate(over, ctx.target());
    REQUIRE(total.ok());
    CHECK(total.amount > 2 * kPrice * 1000);  // building, land, purchase and removal
    CHECK(price_ink_columns(ctx, kPriceRow) == digit_cells(total.amount));
    REQUIRE(ctx.last.result.ok());
    CHECK(ctx.last.has_picture());
    CHECK(ink_at_cell(ctx, kTown, kRefusedInk) == 0);  // placeable now: no red

    // The cash cannot pay it: the total stays in the box, the ghost turns red (the replacement as if paid).
    ctx.world.state.cash = 10;
    ctx.move(cell_point({kTown.x + 1, kTown.y + 2}));
    ctx.move(cell_point(kTown));
    const cmd::Result poor = cmd::validate(over, ctx.target());
    REQUIRE(poor.reason == cmd::Reason::cannot_afford);
    CHECK(poor.amount == total.amount);
    CHECK(price_ink_columns(ctx, kPriceRow) == digit_cells(total.amount));
    CHECK(ink_at_cell(ctx, kTown, kRefusedInk) > 40);

    // Shift released: the original's dash again.
    ctx.build_over = false;
    ctx.run();
    CHECK(price_ink_columns(ctx, kPriceRow) == 1);
    ctx.click(cell_point(kTown), ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("building tools: the office tower's ghost over a town building (#78)", "[app][tools][g2c][ghost]") {
    ToolContext ctx;
    ctx.ghost = true;
    REQUIRE(ctx.open("tool_office"));
    ctx.click({16 + 6 + 50, 16 + 342 + 10});  // BAUEN
    ctx.click({16 + 6 + 30, 16 + 95 + 20});   // row 0
    REQUIRE(ctx.world.net.map.set_cell_sprite(kTown.x, kTown.y, 3, 0xF4));
    ctx.move(cell_point(kTown));
    CHECK_FALSE(ctx.last.result.ok());
    REQUIRE(ctx.sketches == 1);
    CHECK(ctx.last_sketch.has_picture());
    CHECK(ink_at_cell(ctx, kTown, kRefusedInk) > 40);
    ctx.click(cell_point(kTown), ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("building tools: with BAUVORSCHAU and the extra off the hover is the original's (#78)",
          "[app][tools][g2c][ghost][vanilla]") {
    ToolContext ctx;
    open_hotel(ctx);
    REQUIRE(ctx.world.net.map.set_cell_sprite(kTown.x, kTown.y, 3, 0xF4));
    ctx.move(cell_point(kTown));
    CHECK(map_changed(ctx) == 60);  // the outline only
    CHECK(price_ink_columns(ctx, kPriceRow) == 1);
    CHECK(ctx.sketches == 0);
    const std::vector<std::uint8_t> shown(ctx.fb.pixels().begin(), ctx.fb.pixels().end());
    const int checks = ctx.checks;
    ctx.run();  // a resting mouse checks nothing again
    CHECK(ctx.checks == checks);
    CHECK(std::vector<std::uint8_t>(ctx.fb.pixels().begin(), ctx.fb.pixels().end()) == shown);
}

// --- the remake's demolish tool 27 (#81, Modern only) ---

namespace {

constexpr std::int32_t kDemolishPriceRow = 16 + 33 + 2 + 5;  // a glyph row of the demolish window's price box
constexpr std::uint8_t kOkInk = render::kGhostOkInk;
const sim::transport::Cell kGround{36, 44};  // plain ground in the view

// The player's hotel at (40, 40), built with the hotel tool's command.
void own_hotel(ToolContext& ctx) {
    ctx.world.pile(42, 40);
    REQUIRE(cmd::apply(cmd::BuildingPlace{.tool = 12, .variant = 0, .x = 40, .ys = 34, .view_level = 15}, ctx.target())
                .ok());
}

}  // namespace

TEST_CASE("demolish tool: the player's hotel goes at its ENTFERNEN price; a refusal shows the original's message",
          "[app][tools][g2c][demolish]") {
    ToolContext ctx;
    own_hotel(ctx);
    BuildingWorld vanilla;  // the same hotel removed with the hotel tool's ENTFERNEN
    vanilla.pile(42, 40);
    cmd::Controls controls;
    const cmd::Target vt{.state = &vanilla.state,
                         .rules = &vanilla.rules,
                         .net = &vanilla.net,
                         .city = &vanilla.c,
                         .controls = &controls};
    REQUIRE(cmd::apply(cmd::BuildingPlace{.tool = 12, .variant = 0, .x = 40, .ys = 34, .view_level = 15}, vt).ok());
    const cmd::Result removed =
        cmd::apply(cmd::BuildingRemove{.tool = 12, .variant = 0, .x = 40, .ys = 34, .view_level = 15}, vt);
    REQUIRE(removed.ok());

    REQUIRE(ctx.open("tool_demolish"));
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_demolish"});
    CHECK(ctx.at(111, kDemolishPriceRow) == kInk);  // off the map: the dash (last cell x 111, #53)
    ctx.move(cell_point({40, 40}));
    CHECK(map_changed(ctx) > 0);  // the hotel's outline
    CHECK(price_ink_columns(ctx, kDemolishPriceRow) == digit_cells(removed.amount));
    const std::int64_t cash = ctx.world.state.cash;
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 1);
    const auto* demolish = std::get_if<cmd::BuildingDemolish>(&ctx.issued.front());
    REQUIRE(demolish != nullptr);
    CHECK(cmd::to_string(*demolish) == cmd::to_string(cmd::BuildingDemolish{.x = 40, .ys = 34, .view_level = 15}));
    CHECK(ctx.world.state.cash == cash - removed.amount);
    CHECK(ctx.world.sprite(40, 40) == vanilla.sprite(40, 40));
    CHECK(ctx.world.snapshot() == vanilla.snapshot());
    CHECK(ctx.messages.empty());

    // Plain ground: the original's message (0x14, 0x28) on the click, nothing changes; the hover showed the dash.
    const auto before = ctx.world.snapshot();
    ctx.move(cell_point(kGround));
    CHECK(price_ink_columns(ctx, kDemolishPriceRow) == 1);
    ctx.click(cell_point(kGround));
    REQUIRE(ctx.messages.size() == 1);
    CHECK(ctx.messages.front() == "20/40");
    CHECK(ctx.world.snapshot() == before);
    ctx.click(cell_point(kGround), ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("demolish tool: a town building shows its buy-out before the click and goes with it",
          "[app][tools][g2c][demolish]") {
    ToolContext ctx;
    ctx.world.c.tables.set_u8(ct::kDsCategoryValue + 2 * 4, 10);  // hotels have a market value
    REQUIRE(ctx.world.net.map.set_cell_sprite(kTown.x, kTown.y, 3, 0xF1));
    const sim::city::DemolishResult plan =
        sim::city::demolish_target(ctx.world.c, ctx.world.state, kTown.x, kTown.y - 6, 15);
    REQUIRE(plan.target == sim::city::DemolishTarget::town);
    REQUIRE(plan.total > 0);
    REQUIRE(ctx.open("tool_demolish"));
    ctx.move(cell_point(kTown));
    CHECK(price_ink_columns(ctx, kDemolishPriceRow) == digit_cells(plan.total));
    // Short of cash the box still shows the price; the click shows the original's cash message.
    const std::int64_t cash = ctx.world.state.cash;
    ctx.world.state.cash = 1'000;
    ctx.move({300, 40});
    ctx.move(cell_point(kTown));
    CHECK(price_ink_columns(ctx, kDemolishPriceRow) == digit_cells(plan.total));
    ctx.click(cell_point(kTown));
    REQUIRE(ctx.messages.size() == 1);
    CHECK(ctx.world.net.map.cell_sprite(kTown.x, kTown.y, 3) == 0xF1);
    ctx.world.state.cash = cash;
    ctx.click(cell_point(kTown));
    CHECK(ctx.messages.size() == 1);
    CHECK(ctx.world.state.cash == cash - plan.total);
    CHECK(ctx.world.net.map.cell_sprite(kTown.x, kTown.y, 3) == 1);
    CHECK(ctx.world.c.state.demolish_used);
}

TEST_CASE("demolish tool: a town house refuses as in the original, with tweak.demolish_town it goes at the shown price",
          "[app][tools][demolish]") {
    ToolContext ctx;
    REQUIRE(ctx.world.net.map.set_cell_sprite(kTown.x, kTown.y, 3, 0xBD));
    REQUIRE(ctx.open("tool_demolish"));
    // Off: the dash in the box, the original's message (0x14, 0x28) on the click, nothing changes.
    const auto before = ctx.world.snapshot();
    ctx.move(cell_point(kTown));
    CHECK(price_ink_columns(ctx, kDemolishPriceRow) == 1);
    ctx.click(cell_point(kTown));
    REQUIRE(ctx.messages.size() == 1);
    CHECK(ctx.messages.front() == "20/40");
    CHECK(ctx.world.snapshot() == before);
    // On in a Modern run: the land price plus the removal in the box, the same amount charged.
    ctx.world.net.rules.modern_construction = true;
    ctx.world.net.rules.tweak.demolish_town = true;
    const sim::city::DemolishResult plan =
        sim::city::demolish_target(ctx.world.c, ctx.world.state, kTown.x, kTown.y - 6, 15);
    REQUIRE(plan.target == sim::city::DemolishTarget::neutral);
    REQUIRE(plan.total > 0);
    ctx.move({300, 40});
    ctx.move(cell_point(kTown));
    CHECK(price_ink_columns(ctx, kDemolishPriceRow) == digit_cells(plan.total));
    const std::int64_t cash = ctx.world.state.cash;
    ctx.click(cell_point(kTown));
    CHECK(ctx.messages.size() == 1);
    CHECK(ctx.world.state.cash == cash - plan.total);
    CHECK(ctx.world.net.map.cell_sprite(kTown.x, kTown.y, 3) == 1);
    CHECK(ctx.world.c.state.demolish_town_used);
}

TEST_CASE("demolish tool: the ghost shows what goes in green, a refusal in red", "[app][tools][g2c][demolish][ghost]") {
    ToolContext ctx;
    ctx.ghost = true;
    own_hotel(ctx);
    REQUIRE(ctx.open("tool_demolish"));
    ctx.move(cell_point({40, 40}));
    REQUIRE(ctx.last.result.ok());
    REQUIRE(ctx.last.has_picture());
    CHECK(ink_at_cell(ctx, {40, 40}, kOkInk) > 20);
    CHECK(ink_at_cell(ctx, {40, 40}, kRefusedInk) == 0);
    ctx.move(cell_point(kGround));  // nothing to remove: the cursor cell in red
    CHECK(ink_at_cell(ctx, kGround, kRefusedInk) > 20);
    CHECK(ink_at_cell(ctx, kGround, kOkInk) == 0);
    CHECK(ctx.world.sprite(40, 40) == 0xF0);  // only previews
}

// --- the demolish tool on material piles (#365) ---

namespace {

// Own land around (40, 40) and a pile of 4 units on it; Modern rules.
void goods_land(ToolContext& ctx, bool land = true) {
    ctx.world.net.rules.modern_construction = true;
    if (land) {
        for (int y = 34; y <= 46; ++y) {
            for (int x = 34; x <= 46; ++x) {
                REQUIRE(ctx.world.net.map.set_cell_sprite(x, y, 3, 1));
            }
        }
    }
    ctx.world.pile(40, 40);
}

}  // namespace

TEST_CASE("demolish tool: a click on goods moves them to the nearest free cell, the hover ghosts the new place (#365)",
          "[app][tools][g2c][demolish][goods]") {
    ToolContext ctx;
    ctx.ghost = true;
    goods_land(ctx);
    const tr::Cell to = ctx.world.step({40, 40}, 1);
    REQUIRE(ctx.open("tool_demolish"));
    ctx.move(cell_point({40, 40}));
    REQUIRE(ctx.last.result.ok());
    REQUIRE(ctx.last.has_picture());
    CHECK(ctx.last.area.contains(cell_point(to)));  // the ghost reaches the cell they will land on
    CHECK(ctx.world.piece(40, 40) == 0xFE);         // only previews
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 1);
    const auto* move = std::get_if<cmd::DemolishGoods>(&ctx.issued.front());
    REQUIRE(move != nullptr);
    CHECK(move->remove == 0);
    CHECK(ctx.world.piece(40, 40) == tr::kNoSprite);
    CHECK(ctx.world.piece(to.x, to.y) == 0xFE);
    CHECK(ctx.messages.empty());
}

TEST_CASE("demolish tool: with Ctrl held the click deletes the goods and no ghost shows (#365)",
          "[app][tools][g2c][demolish][goods][ctrl]") {
    ToolContext ctx;
    ctx.ghost = true;
    goods_land(ctx);
    const tr::Cell to = ctx.world.step({40, 40}, 1);
    REQUIRE(ctx.open("tool_demolish"));
    ctx.move(cell_point({40, 40}));
    REQUIRE(ctx.last.has_picture());
    ctx.last = {};
    ctx.ctrl = true;
    ctx.run();
    CHECK_FALSE(ctx.last.has_picture());  // the ghost is gone and none is drawn
    CHECK(app::tools::tool_mode(27) == 0);
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 1);
    const auto* del = std::get_if<cmd::DemolishGoods>(&ctx.issued.front());
    REQUIRE(del != nullptr);
    CHECK(del->remove == 1);
    CHECK(ctx.world.piece(40, 40) == tr::kNoSprite);
    CHECK(ctx.world.piece(to.x, to.y) == tr::kNoSprite);  // deleted, not moved
    // Released: the click moves again.
    ctx.ctrl = false;
    ctx.run();
    ctx.world.pile(40, 40);
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 2);
    CHECK(std::get<cmd::DemolishGoods>(ctx.issued.back()).remove == 0);
    CHECK(ctx.world.piece(to.x, to.y) == 0xFE);
}

TEST_CASE(
    "demolish tool: goods with no free cell nearby show a red mark and a hint on the click, Ctrl deletes them (#365)",
    "[app][tools][g2c][demolish][goods]") {
    ToolContext ctx;
    ctx.ghost = true;
    goods_land(ctx, false);  // only the pile's own cell is land
    REQUIRE(ctx.open("tool_demolish"));
    ctx.move(cell_point({40, 40}));
    CHECK(ink_at_cell(ctx, {40, 40}, kRefusedInk) > 20);
    const auto before = ctx.world.snapshot();
    ctx.click(cell_point({40, 40}));
    CHECK(ctx.issued.empty());
    REQUIRE(ctx.messages.size() == 1);
    CHECK(ctx.messages.front() == app::text(app::Text::goods_no_room, app::Language::de));
    CHECK(ctx.world.snapshot() == before);
    ctx.ctrl = true;
    ctx.run();
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 1);
    CHECK(ctx.world.piece(40, 40) == tr::kNoSprite);
}

TEST_CASE("demolish tool: in a Classic game the goods stay", "[app][tools][g2c][demolish][goods]") {
    ToolContext ctx;
    goods_land(ctx);
    ctx.world.net.rules.modern_construction = false;
    REQUIRE(ctx.open("tool_demolish"));
    const auto before = ctx.world.snapshot();
    ctx.click(cell_point({40, 40}));
    CHECK(ctx.world.snapshot() == before);
}

// --- better menus (#114) and the variant key (#115) ---

namespace {

// The canvases of the three ratios and the Classic 640 x 480 map view's layout on them (ui/map_layout.hpp).
struct Ratio {
    const char* name;
    render::Size canvas;
};
constexpr std::array<Ratio, 3> kRatios{{{"4:3", {640, 480}}, {"16:9", {854, 480}}, {"21:9", {1120, 480}}}};
// Sizes of the windows that may move: the building tools' (112 wide), the tallest and the shortest.
constexpr std::array<render::Size, 5> kPlaceableSizes{{{112, 276}, {112, 412}, {112, 180}, {112, 62}, {124, 300}}};
// The wide windows of #143, sizes estimated from the extents of the code's coordinates (A4.FMT is not available to the
// tests; the real sizes come from window 31 / 36 / 32 / 37 / 34 / 39 / 55 / 56 at run time, the layout rule is the
// same): vehicle placement (window-relative: grid and fee box to x 124, y 424), train purchase (card to x 552), bus
// purchase (to x 232), schedule (statistics to x 584, y 356), super project (labels to x 280, y 352; with the buy-out
// panel).
constexpr render::Size kPlacement{124, 424};
constexpr render::Size kTrainPurchase{552, 360};
constexpr render::Size kBusPurchase{232, 360};
constexpr render::Size kSchedule{584, 356};
constexpr render::Size kSuperProject{288, 352 + 3 * 19 + 6};
constexpr std::array<render::Size, 5> kWideSizes{{kPlacement, kTrainPurchase, kBusPurchase, kSchedule, kSuperProject}};

}  // namespace

TEST_CASE("better menus: every window x ratio is on screen, clear of the menu and leaves the map its width",
          "[app][tools][menus][114]") {
    for (const Ratio& r : kRatios) {
        const ui::MapScreenLayout layout = ui::compute_map_screen_layout(r.canvas, 3);
        // The menu: the three toggles and the widest sub-menu (cells to x 122, picture ~124), or the quick strip.
        const std::int32_t menu_right = ToolContext::kMenuEdge;
        std::int32_t cells_right = 0;
        for (const bool quick : {false, true}) {
            for (const ui::HitEntry& e : ui::left_panel_hits(layout, quick, true, true)) {
                if (e.kind != ui::kHitEnd) {
                    cells_right = std::max(cells_right, e.kind >= ui::kHitGridMin ? e.x0 + e.cell_w : e.x2 + 1);
                }
            }
        }
        for (const render::Size& size : kPlaceableSizes) {
            INFO(r.name << " window " << size.w << " x " << size.h);
            const std::int32_t x = app::tools::better_menus_x(menu_right, size.w, size.h, r.canvas, layout.map_view);
            // On screen in any case.
            CHECK(x + size.w <= r.canvas.w);
            CHECK(app::tools::kToolWindowAt.y + size.h <= r.canvas.h);
            if (x != app::tools::kToolWindowAt.x) {
                CHECK(x >= menu_right);      // beside the menu, not over it
                CHECK(x > cells_right - 1);  // no menu hit area is covered
                CHECK(layout.map_view.x + layout.map_view.w - (x + size.w) >= app::tools::kMinMapWidth);
            } else {
                // Fallback: the original position.
                CHECK(app::tools::better_menus_x(menu_right, 5000, size.h, r.canvas, layout.map_view) == x);
            }
        }
        // The window's own width decides the fallback: one that is too wide stays at the original position.
        CHECK(app::tools::better_menus_x(menu_right, r.canvas.w, 100, r.canvas, layout.map_view) ==
              app::tools::kToolWindowAt.x);
        CHECK(app::tools::better_menus_x(menu_right, 112, 600, r.canvas, layout.map_view) ==
              app::tools::kToolWindowAt.x);
        // The ordinary building tool window fits beside the menu on every ratio.
        CHECK(app::tools::better_menus_x(menu_right, 112, 412, r.canvas, layout.map_view) == menu_right + 4);
        // #143: the wide windows stand beside the menu or at the original position, never half-way, never off the
        // screen, never over a menu cell, and the map keeps its minimum width.
        for (const render::Size& size : kWideSizes) {
            INFO(r.name << " wide window " << size.w << " x " << size.h);
            const std::int32_t x = app::tools::better_menus_x(menu_right, size.w, size.h, r.canvas, layout.map_view);
            CHECK((x == app::tools::kToolWindowAt.x || x == menu_right + 4));
            CHECK(x + size.w <= r.canvas.w);
            if (x != app::tools::kToolWindowAt.x) {
                CHECK(x > cells_right - 1);
                CHECK(layout.map_view.x + layout.map_view.w - (x + size.w) >= app::tools::kMinMapWidth);
            }
        }
        // Per ratio: the placement window and the bus purchase fit beside the menu everywhere; the wide ones only
        // where there is room (21:9), else they keep the original position.
        const auto beside = [&](const render::Size& size) {
            return app::tools::better_menus_x(menu_right, size.w, size.h, r.canvas, layout.map_view) != 16;
        };
        CHECK(beside(kPlacement));
        if (r.canvas.w == 1120) {
            CHECK(beside(kTrainPurchase));
            CHECK(beside(kSchedule));
            CHECK(beside(kSuperProject));
        } else if (r.canvas.w == 640) {
            CHECK_FALSE(beside(kTrainPurchase));
            CHECK_FALSE(beside(kSchedule));
            CHECK_FALSE(beside(kSuperProject));
            CHECK_FALSE(beside(kBusPurchase));
        }
    }
}

TEST_CASE("better menus: a tool window opens beside the menu and the menu stays clickable",
          "[app][tools][menus][114]") {
    ToolContext ctx;
    ctx.better = true;
    REQUIRE(ctx.open("tool_hotel"));
    const std::int32_t dx = ToolContext::kMenuEdge + 4 - 16;
    // The buttons, marks and the price box moved with the window.
    ctx.click({kBuild.x + dx, kBuild.y});
    CHECK(ctx.at(kBuild.x + dx - 40, kBuild.y) == kGreen);
    ctx.click({icon(2).x + dx, icon(2).y});
    CHECK(ctx.at(icon(2).x + dx, icon(2).y) == kGreen);
    CHECK(ctx.at(icon(0).x + dx, icon(0).y) == kGrey);
    ctx.move({300 + dx, 40});
    CHECK(ctx.at(111 + dx, kPriceRow) == kInk);  // the dash of the empty price box
    // Nothing of the old place is drawn on: the menu strip's pixels keep the map colour (the test canvas has no menu).
    CHECK(ctx.at(30, 100) == kMapFill);
    // A click on a menu cell closes the window and hands the click to the menu.
    ctx.click({8, 300});
    CHECK(ctx.manager.empty());
    REQUIRE(ctx.menu_clicks.size() == 1);
    CHECK(ctx.menu_clicks.front() == 0x82);
    CHECK(ctx.at(icon(2).x + dx, icon(2).y) == kMapFill);  // the window is gone
}

TEST_CASE("better menus: off, the window stays at (16, 16) and the menu is not polled", "[app][tools][menus][114]") {
    ToolContext ctx;
    REQUIRE(ctx.open("tool_hotel"));
    ctx.click(kBuild);
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGreen);
    ctx.click({8, 300});  // lies under the window at x 16.. only partly; x 8 is outside it
    CHECK_FALSE(ctx.manager.empty());
    CHECK(ctx.menu_clicks.empty());
}

TEST_CASE("better menus: a window that does not fit beside the menu keeps the original position",
          "[app][tools][menus][114]") {
    ToolContext ctx;
    ctx.view = {32, 16, 232, 432};  // so narrow that the map would keep < kMinMapWidth right of the window
    ctx.better = true;
    REQUIRE(ctx.open("tool_hotel"));
    ctx.click(kBuild);
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGreen);
    ctx.click({8, 300});  // no pass-through at the original position
    CHECK_FALSE(ctx.manager.empty());
    CHECK(ctx.menu_clicks.empty());
}

TEST_CASE("tool window: Modern picks the map wherever the window does not cover it, Classic only right of it (#222)",
          "[app][tools][g2c][pick][222]") {
    CHECK(app::tools::subtract_rect({0, 0, 10, 10}, {20, 20, 5, 5}) == std::vector<render::Rect>{{0, 0, 10, 10}});
    CHECK(app::tools::subtract_rect({0, 0, 10, 10}, {-5, -5, 30, 30}).empty());
    CHECK(app::tools::subtract_rect({0, 0, 100, 100}, {-5, -5, 50, 40}) ==
          std::vector<render::Rect>{{0, 35, 100, 65}, {45, 0, 55, 35}});  // below, right
    for (const bool modern : {false, true}) {
        INFO("modern " << modern);
        ToolContext ctx;
        ctx.modern = modern;
        open_hotel(ctx);       // window 42: (16, 16) .. (127, 291)
        ctx.click({18, 200});  // the window's frame beside the icons: never the map
        CHECK(ctx.issued.empty());
        ctx.click({80, 400});  // the map under the window's column, below it: the original blocks it
        REQUIRE(ctx.issued.size() == (modern ? 1U : 0U));
        if (modern) {
            CHECK(std::holds_alternative<cmd::BuildingPlace>(ctx.issued.back()));
        }
        ctx.click({300, 200});  // right of the window: both
        CHECK(ctx.issued.size() == (modern ? 2U : 1U));
        // The cursor outline follows the mouse below the window in Modern only.
        ctx.move({300, 40});
        const auto below = [&ctx] {
            int n = 0;
            for (std::int32_t y = 300; y < kView.y + kView.h; ++y) {
                for (std::int32_t x = kView.x; x < 128; ++x) {
                    n += ctx.at(x, y) != kMapFill ? 1 : 0;
                }
            }
            return n;
        };
        const int rest = below();
        ctx.move({80, 400});
        CHECK((below() > rest) == modern);
        ctx.click({80, 400}, ui::Button::right);
        CHECK(ctx.manager.empty());
    }
}

TEST_CASE("tool window: in Modern nothing hangs under the window, the map is clickable right below it (#316)",
          "[app][tools][g2c][pick][222]") {
    ToolContext ctx;
    ctx.modern = true;
    ctx.hover = true;  // the Ctrl / Shift extras on: still no hint strip (#316)
    open_hotel(ctx);
    ctx.click({40, 300});  // where the strip used to be (y 292 ..)
    CHECK(ctx.issued.size() == 1);
}

TEST_CASE("variant key: R and Shift+R cycle the variants of the building tool, the marks follow",
          "[app][tools][variant][115]") {
    ToolContext ctx;
    ctx.modern = true;
    REQUIRE(ctx.open("tool_hotel"));
    ctx.click(icon(0));
    const auto key = [&](bool shift) {
        ctx.desk->input().key(ui::KeyInput{.key = ui::Key::character, .ch = 'r', .shift_left = shift});
        ctx.run();
    };
    key(false);
    CHECK(ctx.at(icon(1).x, icon(1).y) == kGreen);
    CHECK(ctx.at(icon(0).x, icon(0).y) == kGrey);
    key(true);
    key(true);  // back to 0, then around to the last of the nine
    CHECK(ctx.at(icon(8).x, icon(8).y) == kGreen);
    CHECK(ctx.at(icon(0).x, icon(0).y) == kGrey);
    key(false);
    CHECK(ctx.at(icon(0).x, icon(0).y) == kGreen);
    // Classic canvas: the key does nothing.
    ctx.modern = false;
    key(false);
    CHECK(ctx.at(icon(0).x, icon(0).y) == kGreen);
}

TEST_CASE("demolish tool: own track goes one piece per click, a foreign building shows the not-ours message (#119)",
          "[app][tools][g2c][demolish]") {
    ToolContext ctx;
    ctx.world.lay({40, 40}, 5, 3, 0x41);
    const tr::Cell mid = ctx.world.step({40, 40}, 5);
    REQUIRE(ctx.world.net.map.set_cell_sprite(kGround.x + 4, kGround.y, 3, 0xAA));  // a park nobody owns
    REQUIRE(ctx.open("tool_demolish"));
    ctx.move(cell_point(mid));
    CHECK(map_changed(ctx) > 0);  // the piece's outline
    ctx.click(cell_point(mid));
    REQUIRE(ctx.issued.size() == 1);
    const auto* drag = std::get_if<cmd::TrackDrag>(&ctx.issued.front());
    REQUIRE(drag != nullptr);
    CHECK(drag->remove == 1);
    CHECK(ctx.messages.empty());
    CHECK(ctx.world.piece(mid.x, mid.y) == tr::kNoSprite);
    CHECK(ctx.world.piece(40, 40) == 0x41);

    // The park: the remove click's message (0x14, 0x2E), nothing issued, nothing changed.
    const auto before = ctx.world.snapshot();
    ctx.move(cell_point({kGround.x + 4, kGround.y}));
    CHECK(price_ink_columns(ctx, kDemolishPriceRow) == 1);  // the dash
    ctx.click(cell_point({kGround.x + 4, kGround.y}));
    CHECK(ctx.issued.size() == 1);
    REQUIRE(ctx.messages.size() == 1);
    CHECK(ctx.messages.front() == "20/46");
    CHECK(ctx.world.snapshot() == before);
}

TEST_CASE("building tools: holding Ctrl is the remove mode at once, releasing it builds again (#120)",
          "[app][tools][g2c][ctrl]") {
    ToolContext ctx;
    own_hotel(ctx);
    BuildingWorld vanilla;  // the price of the hotel tool's own ENTFERNEN
    vanilla.pile(42, 40);
    cmd::Controls controls;
    const cmd::Target vt{.state = &vanilla.state,
                         .rules = &vanilla.rules,
                         .net = &vanilla.net,
                         .city = &vanilla.c,
                         .controls = &controls};
    REQUIRE(cmd::apply(cmd::BuildingPlace{.tool = 12, .variant = 0, .x = 40, .ys = 34, .view_level = 15}, vt).ok());
    const cmd::Result removal =
        cmd::validate(cmd::BuildingRemove{.tool = 12, .variant = 0, .x = 40, .ys = 34, .view_level = 15}, vt);
    REQUIRE(removal.ok());

    open_hotel(ctx);
    ctx.move(cell_point({40, 40}));
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGreen);
    CHECK(price_ink_columns(ctx, kPriceRow) == 1);  // building on the hotel is refused: the dash
    // Ctrl down, the mouse resting: ENTFERNEN turns green, the price is the removal's.
    ctx.ctrl = true;
    ctx.run();
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGreen);
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGrey);
    CHECK(price_ink_columns(ctx, kPriceRow) == digit_cells(removal.amount));
    CHECK(app::tools::tool_mode(12) == 0);  // the stored mode byte stays BAUEN
    // A click while it is held removes with the hotel tool's ENTFERNEN.
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::holds_alternative<cmd::BuildingRemove>(ctx.issued.front()));
    CHECK(ctx.world.sprite(40, 40) == 1);
    // Released: BAUEN again at once.
    ctx.ctrl = false;
    ctx.run();
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGreen);
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGrey);
    ctx.click(cell_point(kGround));
    REQUIRE(ctx.issued.size() == 2);
    CHECK(std::holds_alternative<cmd::BuildingPlace>(ctx.issued.back()));
}

TEST_CASE("land tool: holding Ctrl sells, releasing buys again (#324)", "[app][tools][g2c][ctrl]") {
    ToolContext ctx;
    REQUIRE(ctx.open("tool_land"));
    const render::Point buy{16 + 6 + 25, 16 + 126 + 10};
    const render::Point sell{16 + 56 + 25, 16 + 126 + 10};
    ctx.click(buy);
    ctx.move({300, 40});
    ctx.ctrl = true;
    ctx.run();
    CHECK(app::tools::tool_mode(19) == 0);  // the stored mode stays KAUF
    CHECK(ctx.at(sell.x - 20, sell.y) == kGreen);
    CHECK(ctx.at(buy.x - 20, buy.y) == kGrey);

    const sim::transport::Cell a{40, 40};
    const sim::transport::Cell b = ctx.world.step(a, 5, 3);
    ctx.press(cell_point(a));
    ctx.move(cell_point(b));
    ctx.release();
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::holds_alternative<cmd::LandSell>(ctx.issued.front()));

    ctx.ctrl = false;
    ctx.run();
    CHECK(ctx.at(buy.x - 20, buy.y) == kGreen);
    CHECK(ctx.at(sell.x - 20, sell.y) == kGrey);
    ctx.press(cell_point(a));
    ctx.move(cell_point(b));
    ctx.release();
    REQUIRE(ctx.issued.size() == 2);
    CHECK(std::holds_alternative<cmd::LandBuy>(ctx.issued.back()));
}

TEST_CASE(
    "building tools: with Ctrl held hovering an own building highlights it, a right click removes it (#117, #196)",
    "[app][tools][g2c][hover][ctrl]") {
    ToolContext ctx;
    ctx.hover = true;
    own_hotel(ctx);
    ctx.world.c.tables.set_u8(ct::kDsCategoryValue + 2 * 4, 10);
    REQUIRE(ctx.world.net.map.set_cell_sprite(kTown.x, kTown.y, 3, 0xF1));  // a town hotel
    const cmd::Result removal = cmd::validate(cmd::BuildingDemolish{.x = 40, .ys = 34, .view_level = 15}, ctx.target());
    REQUIRE(removal.ok());
    REQUIRE(removal.amount > 0);

    open_hotel(ctx);
    // Without Ctrl nothing is marked: the build mode's own refusal (the dash), no remove price.
    ctx.move(cell_point({40, 40}));
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGreen);
    CHECK(price_ink_columns(ctx, kPriceRow) == 1);
    // Ctrl down over the hotel: its outline and the removal price appear at once.
    ctx.ctrl = true;
    ctx.run();
    CHECK(map_changed(ctx) > 0);
    CHECK(price_ink_columns(ctx, kPriceRow) == digit_cells(removal.amount));
    // Ctrl up: the selector goes at once.
    ctx.ctrl = false;
    ctx.run();
    CHECK(price_ink_columns(ctx, kPriceRow) == 1);
    ctx.ctrl = true;
    ctx.run();
    // Right click on the own hotel: removed with its tool's ENTFERNEN, the tool stays open.
    const std::int64_t cash = ctx.world.state.cash;
    ctx.click(cell_point({40, 40}), ui::Button::right);
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::holds_alternative<cmd::BuildingDemolish>(ctx.issued.front()));
    CHECK(ctx.world.state.cash == cash - removal.amount);
    CHECK(ctx.world.sprite(40, 40) == 1);
    CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_hotel"});
    // Right click on the town hotel: no removal, the tool closes as before.
    ctx.click(cell_point(kTown), ui::Button::right);
    CHECK(ctx.issued.size() == 1);
    CHECK(ctx.manager.empty());
    CHECK(ctx.world.net.map.cell_sprite(kTown.x, kTown.y, 3) == 0xF1);
}

TEST_CASE("building tools: without Ctrl a right click over an own building closes the tool, nothing is removed (#196)",
          "[app][tools][g2c][hover][ctrl]") {
    ToolContext ctx;
    ctx.hover = true;
    own_hotel(ctx);
    open_hotel(ctx);
    ctx.move(cell_point({40, 40}));
    ctx.click(cell_point({40, 40}), ui::Button::right);
    CHECK(ctx.issued.empty());
    CHECK(ctx.manager.empty());
    CHECK(ctx.world.sprite(40, 40) == 0xF0);
}

TEST_CASE("building tools: without the hover removal (Classic) a right click on an own building closes the tool (#117)",
          "[app][tools][g2c][hover]") {
    ToolContext ctx;
    own_hotel(ctx);
    open_hotel(ctx);
    ctx.move(cell_point({40, 40}));
    CHECK(price_ink_columns(ctx, kPriceRow) == 1);  // the build mode's dash, no highlight
    ctx.click(cell_point({40, 40}), ui::Button::right);
    CHECK(ctx.issued.empty());
    CHECK(ctx.manager.empty());
    CHECK(ctx.world.sprite(40, 40) == 0xF0);
}

TEST_CASE("building tools: with Ctrl held the hover removal gives way to the tool's remove mode (#117, #120)",
          "[app][tools][g2c][hover][ctrl]") {
    ToolContext ctx;
    ctx.hover = true;
    own_hotel(ctx);
    open_hotel(ctx);
    ctx.move(cell_point({40, 40}));
    ctx.ctrl = true;
    ctx.run();
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGreen);
    ctx.click(cell_point(kGround), ui::Button::right);  // not over the hotel: closes
    CHECK(ctx.issued.empty());
    CHECK(ctx.manager.empty());
}

TEST_CASE("build tools: with Ctrl held an own building of another kind is not offered for removal (#226)",
          "[app][tools][g2c][hover][ctrl]") {
    ToolContext ctx;
    ctx.hover = true;
    own_hotel(ctx);
    // The airport tool (22) over the player's hotel (tool 12): its own remove cursor with the refusal's dash, no
    // removal price of the hotel, and a right click ends the tool instead of removing the hotel.
    REQUIRE(ctx.open("tool_airport"));
    constexpr std::int32_t kAirportPriceRow = 16 + 150 + 2 + 5;
    ctx.move(cell_point({40, 40}));
    ctx.ctrl = true;
    ctx.run();
    CHECK(price_ink_columns(ctx, kAirportPriceRow) == 1);
    ctx.click(cell_point({40, 40}), ui::Button::right);
    CHECK(ctx.issued.empty());
    CHECK(ctx.manager.empty());
    CHECK(ctx.world.sprite(40, 40) == 0xF0);
    // The hotel tool itself still offers it.
    open_hotel(ctx);
    ctx.move(cell_point({40, 40}));
    ctx.run();
    CHECK(price_ink_columns(ctx, kPriceRow) > 1);
    ctx.click(cell_point({40, 40}), ui::Button::right);
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::holds_alternative<cmd::BuildingDemolish>(ctx.issued.front()));
}

TEST_CASE("building tools: Modern's Ctrl + click removes an own building of another variant of the menu (#323)",
          "[app][tools][g2c][ctrl]") {
    for (const bool modern : {true, false}) {
        ToolContext ctx;
        ctx.hover = modern;
        ctx.world.pile(44, 40);
        // The player's 2 x 2 park (leisure tool 11, variant 0); the tool opens on variant 1 (another building).
        REQUIRE(
            cmd::apply(cmd::BuildingPlace{.tool = 11, .variant = 0, .x = 40, .ys = 36, .view_level = 15}, ctx.target())
                .ok());
        app::GameSession::ToolChoices choices;
        choices.variants[1] = 1;
        app::tools::set_building_choices(choices);
        REQUIRE(ctx.open("tool_leisure"));
        ctx.click({16 + 6 + 50, 16 + 300 + 10});  // BAUEN
        ctx.ctrl = true;
        ctx.move(cell_point({40, 42}));
        ctx.click(cell_point({40, 42}));
        REQUIRE(ctx.issued.size() == 1);
        // Modern: the park goes (the menu's own removal); Classic: the selected variant's click is refused.
        CHECK((ctx.world.sprite(40, 42) == 0xAA) != modern);
        app::tools::set_building_choices({});
    }
}

// --- remake extra P1b: multi-cell town buildings bought whole (#22) ---

namespace {

// A town amusement park (0xAA, 2 x 2, nobody's) on the block of screen cell (40, 36) (#118: anchor (40, 42)).
const std::array<sim::transport::Cell, 4> kPark{{{40, 42}, {40, 43}, {39, 43}, {40, 44}}};

void town_park(ToolContext& ctx) {
    ctx.world.c.tables.set_u8(ct::kDsCategoryValue + 2 * 1, 10);  // category 1 has a market value
    for (const sim::transport::Cell c : kPark) {
        REQUIRE(ctx.world.net.map.set_cell_sprite(c.x, c.y, 3, 0xAA));
    }
}

}  // namespace

TEST_CASE("building tools: build over a 2 x 2 town park buys it whole; the ghost is the result (#22)",
          "[app][tools][g2c][ghost][p1b]") {
    ToolContext ctx;
    ctx.ghost = true;
    town_park(ctx);
    ctx.world.pile(46, 40);
    open_hotel(ctx);
    ctx.build_over = true;
    const sim::transport::Cell site = kPark.back();  // a cell that is not the park's anchor
    ctx.move(cell_point(site));
    REQUIRE(ctx.last.result.ok());
    REQUIRE(ctx.last.has_picture());
    const cmd::BuildingReplace over{.tool = 12, .variant = 0, .x = site.x, .ys = site.y - 6, .view_level = 15};
    const cmd::Result total = cmd::validate(over, ctx.target());
    REQUIRE(total.ok());
    // Building, land, the park's market offer on all four cells and its removal once.
    CHECK(total.amount > 2 * 2 * kPrice * 1000);
    CHECK(price_ink_columns(ctx, kPriceRow) == digit_cells(total.amount));

    // Short of cash: the total stays in the box and the red ghost shows the whole park gone.
    const std::int64_t cash = ctx.world.state.cash;
    ctx.world.state.cash = 10;
    ctx.move(cell_point(kTown));
    ctx.move(cell_point(site));
    CHECK(price_ink_columns(ctx, kPriceRow) == digit_cells(total.amount));
    for (const sim::transport::Cell c : kPark) {
        INFO(c.x << ", " << c.y);
        CHECK(ink_at_cell(ctx, c, kRefusedInk) > 20);
    }
    ctx.world.state.cash = cash;
    ctx.move(cell_point(kTown));
    ctx.move(cell_point(site));
    REQUIRE(ctx.last.result.ok());

    // The click buys and clears the whole park; the built picture is the ghost's.
    const app::MapPreview ghost = ctx.last;
    const world::MapData before = app::network_map_data(ctx.world.net, ctx.av, "test");
    ctx.click(cell_point(site));
    REQUIRE_FALSE(ctx.issued.empty());
    REQUIRE(std::holds_alternative<cmd::BuildingReplace>(ctx.issued.back()));
    CHECK(ctx.messages.empty());
    CHECK(ctx.world.state.cash == cash - total.amount);
    for (const sim::transport::Cell c : kPark) {
        CHECK(ctx.world.sprite(c.x, c.y) == (c == site ? 0xF0 : 1));
    }
    app::MapPreview built;
    app::render_preview(built, before, app::network_map_data(ctx.world.net, ctx.av, "test"), *ctx.map_viewport(),
                        ctx.map_magnifier(), kView, paint_cells);
    REQUIRE(built.has_picture());
    CHECK(built.area == ghost.area);
    int differ = 0;
    for (std::int32_t y = ghost.area.y; y < ghost.area.y + ghost.area.h; ++y) {
        for (std::int32_t x = ghost.area.x; x < ghost.area.x + ghost.area.w; ++x) {
            const render::Point p{x - ghost.area.x, y - ghost.area.y};
            differ += ghost.after.at(p) != built.after.at(p) ? 1 : 0;
        }
    }
    CHECK(differ == 0);
}

TEST_CASE("demolish tool: a 2 x 2 town park goes whole from any cell, outlined and priced whole (#22)",
          "[app][tools][g2c][demolish][ghost][p1b]") {
    ToolContext ctx;
    ctx.ghost = true;
    town_park(ctx);
    const sim::transport::Cell from = kPark[2];
    const sim::city::DemolishResult plan =
        sim::city::demolish_target(ctx.world.c, ctx.world.state, from.x, from.y - 6, 15);
    REQUIRE(plan.target == sim::city::DemolishTarget::town);
    REQUIRE(plan.cells.size() == 4);
    REQUIRE(ctx.open("tool_demolish"));
    ctx.move(cell_point(from));
    CHECK(price_ink_columns(ctx, kDemolishPriceRow) == digit_cells(plan.total));
    for (const sim::transport::Cell c : kPark) {
        INFO(c.x << ", " << c.y);
        CHECK(ink_at_cell(ctx, c, kOkInk) > 20);  // the green ghost on every cell of the park
    }
    const std::int64_t cash = ctx.world.state.cash;
    ctx.click(cell_point(from));
    CHECK(ctx.messages.empty());
    CHECK(ctx.world.state.cash == cash - plan.total);
    for (const sim::transport::Cell c : kPark) {
        CHECK(ctx.world.sprite(c.x, c.y) == 1);
    }
    CHECK(ctx.world.c.state.demolish_used);
}

TEST_CASE("building tools: without a modifier an own building is never marked or changed (#197)",
          "[app][tools][g2c][hover][ghost]") {
    ToolContext ctx;
    ctx.hover = true;
    ctx.ghost = true;
    own_hotel(ctx);
    open_hotel(ctx);
    // No Ctrl, no Shift: the normal placement preview with the build mode's refusal, no removal price.
    ctx.move(cell_point({40, 40}));
    CHECK_FALSE(ctx.last.result.ok());
    CHECK(price_ink_columns(ctx, kPriceRow) == 1);
    ctx.click(cell_point({40, 40}));  // the refused build click changes nothing
    CHECK(ctx.world.sprite(40, 40) == 0xF0);
    CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_hotel"});
}

TEST_CASE("building tools: in Modern building over a town building is refused without Shift, works with it (#197)",
          "[app][tools][g2c][hover][p1b]") {
    ToolContext ctx;
    ctx.hover = true;  // Modern
    open_hotel(ctx);
    REQUIRE(ctx.world.net.map.set_cell_sprite(40, 40, 3, 0xF4));  // a town department store
    ctx.world.pile(42, 40);
    ctx.click(cell_point({40, 40}));  // no Shift: the original's refusal, nothing changes
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::holds_alternative<cmd::BuildingPlace>(ctx.issued.back()));
    CHECK(ctx.world.sprite(40, 40) == 0xF4);
    CHECK(ctx.messages == std::vector<std::string>{"20/57"});
    ctx.build_over = true;  // Shift held with the extra on
    ctx.move(cell_point({41, 40}));
    ctx.click(cell_point({40, 40}));
    REQUIRE(ctx.issued.size() == 2);
    CHECK(std::holds_alternative<cmd::BuildingReplace>(ctx.issued.back()));
    CHECK(ctx.world.sprite(40, 40) == 0xF0);
}

// Issue #189 (owner, build 9): the land tool's hover showed a price on lots where the click books nothing. That is the
// original's preview (verified headless, Berlin, 2026-12-07: 12,000 on free soil, a field and owned land, where the
// click books 7,500, 7,500 and nothing; "-" on a road the click buys for 1,250, on a house and on water), so Classic
// keeps it; Modern shows what the click on that cell books, "-" where it books nothing. A dragged rectangle shows its
// booking in both.
TEST_CASE("land tool: the hover shows the original's preview in Classic and the click's booking in Modern (#189)",
          "[app][tools][g2c]") {
    const std::int32_t row = 16 + 147 + 2 + 5;
    const auto ink = [](std::optional<std::int32_t> price) { return price ? digit_cells(*price) : 1; };  // 1: '-'
    for (const bool modern : {false, true}) {
        INFO((modern ? "Modern" : "Classic"));
        ToolContext ctx;
        ctx.modern = modern;
        REQUIRE(ctx.open("tool_land"));
        ctx.click({16 + 6 + 25, 16 + 126 + 10});  // KAUF
        const tr::Cell free_lot{40, 40};
        const tr::Cell owned = ctx.world.step(free_lot, 3, 2);
        const tr::Cell road = ctx.world.step(free_lot, 5, 2);
        const auto buy = [](tr::Cell a, tr::Cell b) {
            return cmd::LandBuy{.x0 = a.x, .ys0 = a.y - 6, .x1 = b.x, .ys1 = b.y - 6, .view_level = 15};
        };
        REQUIRE(cmd::apply(buy(owned, owned), ctx.target()).ok());
        REQUIRE(ctx.world.net.map.set_track_sprite(road.x, road.y, 3, 0x8C));
        // What a click on the cell books (a dry run on a copy), and what the original's hover shows.
        const auto booking = [&ctx, &buy](tr::Cell a, tr::Cell b) -> std::optional<std::int32_t> {
            const cmd::Result r = cmd::validate(buy(a, b), ctx.target());
            return r.ok() && r.code > 0 ? std::optional<std::int32_t>{std::abs(r.amount)} : std::nullopt;
        };
        const auto original = [&ctx](tr::Cell c) { return ct::land_hover_price(ctx.world.c, c.x, c.y - 6, 15); };
        REQUIRE(booking(free_lot, free_lot));
        CHECK_FALSE(booking(owned, owned));
        REQUIRE(booking(road, road));
        CHECK(original(free_lot));  // 4 x land_price, more than the click books
        CHECK(*original(free_lot) != *booking(free_lot, free_lot));
        CHECK(original(owned));
        CHECK_FALSE(original(road));
        for (const tr::Cell c : {free_lot, owned, road}) {
            CAPTURE(c.x, c.y);
            ctx.move(cell_point(ctx.world.step(c, 3, 4)));
            ctx.move(cell_point(c));
            CHECK(price_ink_columns(ctx, row) == ink(modern ? booking(c, c) : original(c)));
        }
        // Two clicks on the free lot book what the Modern hover showed; on the owned lot nothing.
        for (const tr::Cell c : {free_lot, owned}) {
            const std::optional<std::int32_t> expected = booking(c, c);
            const std::int64_t cash = ctx.world.state.cash;
            ctx.click(cell_point(c));
            ctx.click(cell_point(c));
            CHECK(cash - ctx.world.state.cash == expected.value_or(0));
        }
        // A dragged rectangle over owned land, the road and free cells: the box shows the booking while dragging.
        const tr::Cell far = ctx.world.step(free_lot, 5, 3);
        const std::optional<std::int32_t> mixed = booking(owned, far);
        REQUIRE(mixed);
        ctx.click(cell_point(owned));
        ctx.move(cell_point(far));
        CHECK(price_ink_columns(ctx, row) == digit_cells(*mixed));
        const std::int64_t cash = ctx.world.state.cash;
        ctx.click(cell_point(far));
        CHECK(cash - ctx.world.state.cash == *mixed);
        ctx.click(cell_point(far), ui::Button::right);
        CHECK(ctx.manager.empty());
    }
}

TEST_CASE("level keys: Q / E change the view level of the building, land and demolish tools (#198)",
          "[app][tools][g2c][level]") {
    const auto key = [](ToolContext& ctx, char c, int times) {
        for (int i = 0; i < times; ++i) {
            ctx.desk->input().key(ui::KeyInput{.key = ui::Key::character, .ch = c});
            ctx.run();
        }
    };
    SECTION("building tool: the command carries the chosen level") {
        ToolContext ctx;
        ctx.modern = true;
        open_hotel(ctx);
        ctx.world.pile(42, 40);
        ctx.move(cell_point({40, 40}));
        key(ctx, 'q', 2);
        CHECK(ctx.deepest == 13);
        CHECK(ctx.level_redraws == 2);
        CHECK(price_ink_columns(ctx, kPriceRow) >= 3);  // the cursor cell was drawn again: price shown
        ctx.click(cell_point({40, 40}));
        REQUIRE(ctx.issued.size() == 1);
        CHECK(cmd::to_string(ctx.issued.front()) ==
              cmd::to_string(
                  cmd::Command{cmd::BuildingPlace{.tool = 12, .variant = 0, .x = 40, .ys = 34, .view_level = 13}}));
    }
    SECTION("land tool and demolish tool") {
        for (const std::string_view tool : {"tool_land", "tool_demolish"}) {
            ToolContext ctx;
            ctx.modern = true;
            REQUIRE(ctx.open(tool));
            ctx.move(cell_point({40, 40}));
            key(ctx, 'q', 20);
            CHECK(ctx.deepest == 0);
            key(ctx, 'e', 3);
            CHECK(ctx.deepest == 3);
            CHECK(ctx.level_redraws == 18);
            CHECK(ctx.manager.names() == std::vector<std::string_view>{tool});
        }
    }
    SECTION("Classic: the keys do nothing") {
        ToolContext ctx;
        open_hotel(ctx);
        key(ctx, 'q', 2);
        key(ctx, 'e', 1);
        CHECK(ctx.deepest == 15);
        CHECK(ctx.level_redraws == 0);
    }
}

namespace {

std::int32_t lowest_ink_row(const ToolContext& ctx) {
    for (std::int32_t y = 479; y >= 0; --y) {
        if (ctx.at(18, y) != kMapFill) {
            return y;
        }
    }
    return -1;
}

// Extra height the Modern extras add under the hotel window (0 since #316: no hint strip).
std::int32_t hint_height(bool hover, bool extra) {
    ToolContext plain;
    REQUIRE(plain.open("tool_hotel"));
    ToolContext ctx;
    ctx.hover = hover;
    ctx.over_extra = extra;
    REQUIRE(ctx.open("tool_hotel"));
    return lowest_ink_row(ctx) - lowest_ink_row(plain);
}

// A non-modal window on the right panel with one box (a vehicle number of the panel's grid), as the vehicle panel is.
class NumberBox final : public app::GameWindow {
public:
    explicit NumberBox(std::vector<std::uint16_t>& log) : log_(log) {}
    app::Step open(app::WindowContext& /*ctx*/) override {
        add_hit_table({ui::make_box(ui::kHitAbsolute, 0x300, 540, 300, 580, 320), ui::HitEntry{}});
        return app::Step::keep;
    }
    app::Step on_event(app::WindowContext& /*ctx*/, std::uint16_t code) override {
        log_.push_back(code);
        return app::Step::keep;
    }
    [[nodiscard]] bool modal() const noexcept override { return false; }
    [[nodiscard]] bool on_right_panel() const noexcept override { return true; }

private:
    std::vector<std::uint16_t>& log_;
};

std::vector<std::uint16_t> g_number_log;
std::unique_ptr<app::GameWindow> make_number_box(const app::WindowEntry& /*e*/) {
    return std::make_unique<NumberBox>(g_number_log);
}
const app::WindowEntry kNumberBox{.name = "test_numbers", .make = make_number_box};

}  // namespace

TEST_CASE("right panel during a tool (#245): pad, movement index, satellite and vehicle numbers run, the tool stays",
          "[app][tools][panel][245]") {
    ToolContext ctx;
    g_number_log.clear();
    REQUIRE(ctx.manager.open(ctx, kNumberBox));
    open_hotel(ctx);
    ctx.paints.clear();
    for (const render::Point p : {render::Point{605, 205}, render::Point{610, 287}, render::Point{520, 100}}) {
        const std::size_t before = ctx.panel_events.size();
        ctx.click(p);
        CHECK(ctx.panel_events.size() > before);
        CHECK(ctx.manager.names() == std::vector<std::string_view>{"test_numbers", "tool_hotel"});
    }
    CHECK(ctx.panel_events.front() == 0x32);
    CHECK(ctx.panel_events[1] == 0xE6);
    CHECK(ctx.panel_events.back() == 0x9D);
    // The map right of the tool window is drawn again after each event (the view moved under the tool).
    REQUIRE_FALSE(ctx.paints.empty());
    CHECK(ctx.paints.back().x == 128);
    // A vehicle number reaches its window, not the tool.
    ctx.click({560, 310});
    CHECK(g_number_log == std::vector<std::uint16_t>{0x300});
    CHECK(ctx.issued.empty());
    // The tool keeps working: its mode button and a pad key (keyboard codes reach the handler too).
    ctx.click(kBuild);
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGreen);
    const std::size_t keys = ctx.panel_events.size();
    ctx.desk->input().key(ui::KeyInput{.key = ui::Key::character, .ch = '2'});
    ctx.run();
    CHECK(ctx.panel_events.size() == keys + 1);
    CHECK(ctx.manager.names().size() == 2);
}

TEST_CASE("right panel during a tool (#246): zoom and the stage arrows run, the hourglass does not, the tool stays",
          "[app][tools][panel][246]") {
    ToolContext ctx;
    open_hotel(ctx);
    ctx.click({610, 411});  // hourglass: refused, as in the original
    CHECK(ctx.panel_events.empty());
    CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_hotel"});
    for (const render::Point p : {render::Point{610, 366}, render::Point{495, 140}}) {
        const std::size_t before = ctx.panel_events.size();
        ctx.click(p);
        ctx.run();
        CHECK(ctx.panel_events.size() == before + 1);
        CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_hotel"});
        // The window is drawn again over the new screen: its mode button is still green.
        CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGreen);
    }
    // The tool still reacts to the map and to Esc.
    ctx.click(cell_point({40, 40}));
    CHECK_FALSE(ctx.issued.empty());
    ctx.click({300, 200}, ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("building tools: no hint box under the window, whatever the extras (#316)", "[app][tools][g2c][hint]") {
    CHECK(hint_height(true, true) == 0);
    CHECK(hint_height(true, false) == 0);
    CHECK(hint_height(false, true) == 0);
    CHECK(hint_height(false, false) == 0);
}

TEST_CASE("tool window: the map left of the window is pickable, only the open sub-menu's own rectangle is not (#399)",
          "[app][tools][g2c][pick][399]") {
    ToolContext ctx;
    ctx.modern = true;
    ctx.better = true;                                       // the window opens beside the menu (menu edge 124)
    ctx.ui_rects = {{0, 300, ToolContext::kMenuEdge, 150}};  // the open sub-menu: a box, not a full-height band
    REQUIRE(ctx.open("tool_hotel"));
    const std::int32_t dx = ToolContext::kMenuEdge + 4 - 16;
    ctx.click({kBuild.x + dx, kBuild.y});
    ctx.click({icon(0).x + dx, icon(0).y});
    const auto changed_in = [&ctx](render::Rect r) {
        int n = 0;
        for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                n += ctx.at(x, y) != kMapFill ? 1 : 0;
            }
        }
        return n;
    };
    ctx.move({70, 120});  // map above the sub-menu, left of the window: outline and ghost follow
    CHECK(changed_in({kView.x, 20, ToolContext::kMenuEdge - kView.x, 270}) > 0);
    ctx.click({70, 120});
    CHECK(ctx.issued.size() == 1);
    ctx.move({70, 380});  // on the sub-menu's box: nothing
    ctx.click({70, 380});
    CHECK(ctx.issued.size() == 1);
}
