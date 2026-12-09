// Remake extra P2: ghost preview and removal highlight (docs/design/ghost-preview.md) on synthetic data. The context
// previews commands like the game (cmd::preview on a copy, the map of the copy through app::network_map_data and
// app::render_preview) with a test painter that colours every cell's diamond by its layers, and a test palette.
// Checked: the palette mixes, the ghost styles and their exact restore, the cells a command changes, the station tool's
// valid / refused / removal ghosts (no reason box on hover, #77), a rail drag (a track extension), the station window's
// VERGR / VERKL stage preview, the super-project dialog's line (SP.4: valid / refused, the pick on the main map), and
// that with the options off the tool screens are pixel-identical to a context without the extras.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "../../../src/app/src/tools/ghost.hpp"
#include "../../../src/app/src/tools/tool_session.hpp"
#include "../../sim/build_test_util.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/window_memory.hpp"
#include "oa4/app/windows/map_preview.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/render/camera.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/transport/super_project.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/world/map_data.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;
namespace cmd = sim::cmd;
namespace tr = sim::transport;
using app::tools::GhostStyle;
using app::tools::PaletteMixer;

constexpr std::uint8_t kMapFill = 0x33;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kBlack = 0xBB;
const render::Rect kView{32, 16, 448, 432};

// A palette whose UI white and black are the only pure white / black entries, the rest a smooth spread.
formats::Palette test_palette() {
    formats::Palette p;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const auto v = static_cast<int>(i);
        p.colors[i] = {static_cast<std::uint8_t>(16 + (v * 7) % 224), static_cast<std::uint8_t>(16 + (v * 13) % 224),
                       static_cast<std::uint8_t>(16 + (v * 29) % 224)};
    }
    p.colors[kWhite] = {255, 255, 255};
    p.colors[kBlack] = {0, 0, 0};
    return p;
}

// The test painter: every cell's flat diamond at level 3 in a colour of its cell type, track entry and MA byte.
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
            const int v = map.cell_type(x, y) * 29 + map.track_entry(x, y) * 13 + map.ma_raw(x, y) * 7;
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

std::vector<formats::FmtRecord> station_tool_window(const std::string& title) {
    std::vector<formats::FmtRecord> r{rec('C', {6, 214, 99, 20}, "EINRICHTEN"), rec('C', {6, 234, 99, 20}, "ENTFERNEN"),
                                      rec('D', {6, 254, 99, 20}, ""), rec('D', {6, 9, 99, 20}, title)};
    for (int i = 0; i < 8; ++i) {
        r.push_back(rec('I', {i % 2 == 0 ? 6 : 56, 32 + 43 * (i / 2) + (i >= 4 ? 1 : 0), 49, 42, 545 + i, 0, 0}));
    }
    return r;
}

std::vector<formats::FmtRecord> track_tool_window(std::int32_t buttons_y, const std::string& title,
                                                  const std::vector<std::vector<std::int32_t>>& icons) {
    std::vector<formats::FmtRecord> r{rec('C', {6, buttons_y, 99, 20}, "VERLEGEN"),
                                      rec('C', {6, buttons_y + 20, 99, 20}, "ENTFERNEN"),
                                      rec('D', {6, buttons_y + 40, 99, 20}, ""), rec('D', {6, 9, 99, 20}, title)};
    for (const auto& i : icons) {
        r.push_back(rec('I', i));
    }
    return r;
}

formats::A4Fmt ghost_fmt() {
    return make_fmt(
        100,
        {win(30, 112, 372,
             {rec('C', {6, 302, 99, 20}, "VERLEGEN"), rec('C', {6, 322, 99, 20}, "ENTFERNEN"),
              rec('D', {6, 342, 99, 20}, ""), rec('D', {6, 9, 99, 20}, "GLEIS"),
              rec('I', {6, 32, 99, 48, 532, 112, 4})}),
         win(33, 112, 284, station_tool_window("BAHNHOF")),
         // The other track tools (#31): road 35, tunnel 50, bridge 51, monorail 54 (layout of track_tools_test).
         win(35, 112, 372, track_tool_window(302, "FAHRBAHN", {{6, 32, 99, 48, 537, 112, 4}})),
         win(50, 112, 228,
             track_tool_window(158, "TUNNEL", {{6, 32, 99, 56, 557, 120, 106}, {6, 90, 99, 56, 558, 120, 106}})),
         win(51, 112, 228, track_tool_window(158, "BRUECKE", {{6, 32, 99, 56, 542, 0, 4}, {6, 90, 99, 56, 543, 0, 4}})),
         win(54, 112, 180, track_tool_window(110, "S-BAHN", {{6, 32, 99, 64, 544, 4, 12}})),
         // Super-project windows 55 / 56: the direction buttons 1000 / 1001 and ANNEHMEN 0x3EA (1002).
         win(55, 296, 372,
             {rec('C', {20, 30, 60, 16}, "LINKS"), rec('C', {100, 30, 60, 16}, "RECHTS"),
              rec('C', {180, 30, 60, 16}, "ANNEHMEN")}),
         win(56, 296, 372,
             {rec('C', {20, 30, 60, 16}, "LINKS"), rec('C', {100, 30, 60, 16}, "RECHTS"),
              rec('C', {180, 30, 60, 16}, "ANNEHMEN")}),
         win(86, 256, 160,
             {rec('D', {9, 11, 80, 20}, "BAHNHOF"), rec('C', {88, 11, 159, 20}), rec('D', {9, 104, 64, 20}, "BAHNHOF"),
              rec('C', {72, 104, 88, 20}, "VERKL"), rec('C', {160, 104, 88, 20}, "VERGR"),
              rec('D', {9, 128, 64, 20}, " KOST"), rec('d', {72, 128, 88, 20}), rec('d', {159, 128, 88, 20}),
              rec('0', {10, 37}, "PASSAGIERE/MONAT:"), rec('0', {10, 56}, "FRACHT/MONAT"),
              rec('0', {10, 75}, "UMSATZRANG / MONAT")})});
}

// A context like the game's for the map tools, without the extra (what the other tool tests use).
class PlainContext : public app::WindowContext {
public:
    PlainContext()
        : l16(make_font(16, "ABCDEFGHIJKLMNOPQRSTUVWXYZ", "0123456789,-")),
          f8(make_font(8, "")),
          fmt(ghost_fmt()),
          fb({640, 480}, kMapFill) {
        app::reset_window_memory();  // tool modes and variants of earlier tests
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
    cmd::Result check(const cmd::Command& c) override { return cmd::validate(c, target()); }
    void message(int speaker, int dialog) override {
        messages.push_back(std::to_string(speaker) + "/" + std::to_string(dialog));
    }
    void own_message(const std::string& text) override { messages.push_back(text); }
    bool open_window(std::string_view name) override {
        const app::WindowEntry* e = app::find_window(name);
        return e != nullptr && manager.open(*this, *e);
    }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override {}
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    std::optional<render::MapViewport> map_viewport() override {
        return render::make_viewport(render::Camera{.cell_x = 30, .cell_y = 20}, kView);
    }
    render::Magnifier map_magnifier() override { return {kView, 1}; }
    void paint_map(render::Rect /*clip*/) override {}
    const tr::Network* network() override { return &world.net; }
    const sim::GameState* game_state() override { return &world.state; }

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
    void press(render::Point p) {
        desk->input().mouse_move(p);
        desk->input().mouse_button(ui::Button::left, true);
        run();
    }
    void release() {
        desk->input().mouse_button(ui::Button::left, false);
        run();
    }
    void click(render::Point p, ui::Button b = ui::Button::left) {
        desk->input().mouse_move(p);
        desk->input().mouse_button(b, true);
        run();
        desk->input().mouse_button(b, false);
        run();
    }
    bool open(std::string_view name) {
        const app::WindowEntry* e = app::find_window(name);
        REQUIRE(e != nullptr);
        return manager.open(*this, *e);
    }
    bool map_click(render::Point p) {
        desk->input().mouse_move(p);
        const app::WindowEntry* e = app::find_window(app::Trigger::map_click, 0xA0);
        REQUIRE(e != nullptr);
        return manager.open(*this, *e);
    }
    [[nodiscard]] std::vector<std::uint8_t> pixels() const { return {fb.pixels().begin(), fb.pixels().end()}; }
    // The part of the map view right of the tool windows (x 128..479), row by row.
    [[nodiscard]] std::vector<std::uint8_t> map_area() const {
        std::vector<std::uint8_t> out;
        for (std::int32_t y = kView.y; y < kView.y + kView.h; ++y) {
            for (std::int32_t x = 128; x < kView.x + kView.w; ++x) {
                out.push_back(fb.at({x, y}));
            }
        }
        return out;
    }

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
};

// The same with the ghost preview (on unless `ghost` is cleared).
class GhostContext final : public PlainContext {
public:
    bool ghost_preview() override { return ghost; }
    const formats::Palette* screen_palette() override { return with_palette ? &palette : nullptr; }
    std::optional<app::MapPreview> preview_map(const cmd::Command& c, bool free, render::Rect clip) override {
        ++previews;
        last_command = c;
        app::MapPreview p;
        std::optional<world::MapData> after;
        p.result = cmd::preview(c, target(), free,
                                [&](const cmd::Target& t) { after = app::network_map_data(*t.net, av, "test"); });
        if (after) {
            const world::MapData before = app::network_map_data(world.net, av, "test");
            app::render_preview(p, before, *after, *map_viewport(), map_magnifier(), clip, paint_cells);
        }
        (free ? last_free : last) = p;
        return p;
    }
    std::optional<app::MapPreview> preview_network(const std::function<void(tr::Network&)>& change,
                                                   render::Rect clip) override {
        ++previews;
        tr::Network copy = world.net;
        change(copy);
        app::MapPreview p;
        const world::MapData before = app::network_map_data(world.net, av, "test");
        const world::MapData after = app::network_map_data(copy, av, "test");
        app::render_preview(p, before, after, *map_viewport(), map_magnifier(), clip, paint_cells);
        last_net = p;
        return p;
    }
    bool super_project_map() override { return project_map; }
    bool super_project_build_over() override { return sp_build_over; }
    bool station_rails() override { return rails; }
    const sim::city::City* city_model() override { return &world.c; }

    std::vector<render::Rect> ui_overlay_rects() override { return ui_rects; }
    bool modern_ui() override { return modern; }
    bool modern = false;

    std::vector<render::Rect> ui_rects;  // menus / bars over the map view (#375); empty = Classic
    bool ghost = true;
    bool project_map = false;
    bool sp_build_over = false;
    bool rails = false;        // the remake extra station rails (#116)
    app::MapPreview last_net;  // the last network preview (super-project line)
    bool with_palette = true;
    formats::Palette palette = test_palette();
    std::vector<std::uint8_t> av = std::vector<std::uint8_t>(7168, 0);
    int previews = 0;
    app::MapPreview last;                      // the last preview of the command itself
    app::MapPreview last_free;                 // ... and of its free run (refusals)
    std::optional<cmd::Command> last_command;  // the command of the last preview
};

render::Point cell_point(tr::Cell cell) {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    const render::MapViewport view = render::make_viewport(render::Camera{.cell_x = 30, .cell_y = 20}, kView);
    const render::Diamond d = render::cell_diamond(view, mh, {cell.x, cell.y}, 3);
    return {d.corner[0].x, (d.corner[0].y + d.corner[3].y) / 2};
}

const render::Point kOffMap{16 + 6 + 50, 16 + 9 + 10};  // the tool window's title box: no button, no map
const render::Point kStationBuild{16 + 6 + 50, 16 + 214 + 10};
const render::Point kStationRemove{16 + 6 + 50, 16 + 234 + 10};
render::Point station_icon(int t) {
    return {16 + (t % 2 == 0 ? 6 : 56) + 24, 16 + 32 + 43 * (t / 2) + 20};
}
const tr::Cell kSite{40, 44};
void lay_station_track(sim::test::BuildWorld& w, tr::Cell cursor) {
    w.lay(w.step(cursor, 7), 5, 5, 0x41);
}

void open_station_tool(PlainContext& ctx, int type) {
    REQUIRE(ctx.open("tool_station"));
    ctx.click(kStationBuild);
    ctx.click(station_icon(type));
}

// How the ghost pixels of `p` must look on the uniform map fill in `style` (outline pixels, which `outline` marks as
// changed in the run without the extra, are skipped). Returns the number of pixels checked.
int check_ghost(const PlainContext& ctx, const std::vector<std::uint8_t>& outline, const app::MapPreview& p,
                GhostStyle style, const formats::Palette& palette) {
    PaletteMixer mix(palette);
    int n = 0;
    for (std::int32_t y = 0; y < p.area.h; ++y) {
        for (std::int32_t x = 0; x < p.area.w; ++x) {
            const render::Point c{p.area.x + x, p.area.y + y};
            const auto i = static_cast<std::size_t>(c.y) * 640 + static_cast<std::size_t>(c.x);
            const std::uint8_t a = p.after.at({x, y});
            const std::uint8_t b = p.before.at({x, y});
            if (a == b || outline[i] != kMapFill || ctx.fb.at(c) == kWhite || ctx.fb.at(c) == kBlack) {
                continue;  // unchanged, the outline or the reason box
            }
            std::uint8_t want = kMapFill;
            switch (style) {
                case GhostStyle::place:
                    want = mix.half(a, kMapFill);
                    break;
                case GhostStyle::place_faint:
                    want = mix.half(mix.half(a, kMapFill), kMapFill);
                    break;
                case GhostStyle::place_refused:
                    want = mix.half(mix.red(a), kMapFill);
                    break;
                case GhostStyle::remove:
                    want = mix.half(mix.amber(kMapFill), a);
                    break;
                case GhostStyle::remove_refused:
                    want = mix.red(kMapFill);
                    break;
                case GhostStyle::remove_ok:
                    want = mix.green(kMapFill);
                    break;
            }
            CHECK(ctx.fb.at(c) == want);
            ++n;
        }
    }
    return n;
}

// Empty when the two pictures are equal, else the number of differing pixels and the first one (for the report).
std::string diff(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    if (a.size() != b.size()) {
        return "sizes differ";
    }
    std::string first;
    int n = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] != b[i]) {
            if (n++ == 0) {
                first = "(" + std::to_string(i % 640) + ", " + std::to_string(i / 640) + ") " + std::to_string(a[i]) +
                        " -> " + std::to_string(b[i]);
            }
        }
    }
    return n == 0 ? std::string{} : std::to_string(n) + " pixels, first " + first;
}

int count(const PlainContext& ctx, std::uint8_t v) {
    int n = 0;
    for (const std::uint8_t px : ctx.fb.pixels()) {
        n += px == v ? 1 : 0;
    }
    return n;
}

}  // namespace

TEST_CASE("ghost preview: palette mixes are the nearest entries, cached and symmetric", "[app][tools][ghost]") {
    formats::Palette p;  // black except three entries
    p.colors[1] = {200, 0, 0};
    p.colors[2] = {0, 0, 200};
    p.colors[3] = {100, 0, 100};
    p.colors[4] = {240, 40, 40};
    PaletteMixer mix(p);
    CHECK(mix.half(1, 2) == 3);
    CHECK(mix.half(2, 1) == 3);
    CHECK(mix.half(3, 3) == 3);
    CHECK(mix.half(0, 0) == 0);
    CHECK(mix.red(1) == 1);  // red stays red
    CHECK(mix.red(2) == 3);  // blue turns purple
    CHECK(mix.red(4) == 4);
}

TEST_CASE("ghost preview: styles draw only the changed pixels and restore exactly", "[app][tools][ghost]") {
    render::Framebuffer8 fb({16, 8}, kMapFill);
    app::MapPreview p;
    p.area = {4, 2, 4, 2};
    p.before.resize({4, 2}, 0x50);
    p.after.resize({4, 2}, 0x50);
    p.after.put({1, 0}, 0x60);
    p.after.put({2, 1}, 0x61);
    const formats::Palette pal = test_palette();
    PaletteMixer mix(pal);
    const std::vector<std::uint8_t> clean(fb.pixels().begin(), fb.pixels().end());
    for (const GhostStyle style :
         {GhostStyle::place, GhostStyle::place_refused, GhostStyle::remove, GhostStyle::remove_refused}) {
        app::tools::SavedPixels saved;
        app::tools::draw_ghost(fb, p, style, &mix, render::PaintRegion({0, 0, 16, 8}), saved);
        CHECK(saved.size() <= 2);
        CHECK(fb.at({4, 2}) == kMapFill);  // unchanged pixel of the area
        saved.restore(fb);
        CHECK(std::vector<std::uint8_t>(fb.pixels().begin(), fb.pixels().end()) == clean);
    }
    // Without a palette: a checkerboard dither of the new pixel and the map ((x + y) even: the new pixel).
    p.after.put({0, 0}, 0x62);  // canvas (4, 2): even
    app::tools::SavedPixels saved;
    app::tools::draw_ghost(fb, p, GhostStyle::place, nullptr, render::PaintRegion({0, 0, 16, 8}), saved);
    CHECK(fb.at({4, 2}) == 0x62);
    CHECK(fb.at({5, 2}) == kMapFill);  // odd: the map stays
    app::tools::draw_ghost(fb, p, GhostStyle::place_refused, nullptr, render::PaintRegion({0, 0, 16, 8}), saved);
    CHECK(fb.at({5, 2}) == app::tools::kGhostRefusedInk);
    saved.restore(fb);
    CHECK(std::vector<std::uint8_t>(fb.pixels().begin(), fb.pixels().end()) == clean);
    // The excluded rectangle and pixels outside the clip are left alone.
    app::tools::draw_ghost(fb, p, GhostStyle::place, nullptr,
                           render::PaintRegion({0, 0, 16, 8}, std::array{render::Rect{4, 2, 4, 2}}), saved);
    CHECK(saved.empty());
    app::tools::draw_ghost(fb, p, GhostStyle::place, nullptr, render::PaintRegion({0, 0, 4, 8}), saved);
    CHECK(saved.empty());
}

TEST_CASE("ghost preview: changed cells and the before / after pictures of a command", "[app][tools][ghost]") {
    sim::test::BuildWorld w;
    lay_station_track(w, kSite);
    const std::vector<std::uint8_t> av(7168, 0);
    const world::MapData before = app::network_map_data(w.net, av, "test");
    CHECK(app::changed_cells(before, before).empty());
    cmd::Controls controls;
    const cmd::Target t{.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c, .controls = &controls};
    std::optional<world::MapData> after;
    const cmd::Result r =
        cmd::preview(cmd::StationTool{.bus = 0, .type = 1, .remove = 0, .x = 40, .ys = 38, .view_level = 15}, t, false,
                     [&](const cmd::Target& copy) { after = app::network_map_data(*copy.net, av, "test"); });
    REQUIRE(r.ok());
    REQUIRE(after.has_value());
    CHECK_FALSE(w.net.stations.active(0));  // the real network is untouched
    const std::vector<render::Point> cells = app::changed_cells(before, *after);
    CHECK(!cells.empty());
    app::MapPreview p;
    const render::MapViewport view = render::make_viewport(render::Camera{.cell_x = 30, .cell_y = 20}, kView);
    app::render_preview(p, before, *after, view, {kView, 1}, kView, paint_cells);
    REQUIRE(p.has_picture());
    CHECK(p.area.y == kView.y);
    CHECK(p.area.h == kView.h);
    CHECK(p.area.w < kView.w);  // only the columns of the changed cells
    int differ = 0;
    for (std::int32_t y = 0; y < p.area.h; ++y) {
        for (std::int32_t x = 0; x < p.area.w; ++x) {
            differ += p.before.at({x, y}) != p.after.at({x, y}) ? 1 : 0;
        }
    }
    CHECK(differ > 0);
    // A clip that leaves out the changed columns gives no picture.
    app::MapPreview none;
    app::render_preview(none, before, *after, view, {kView, 1}, {kView.x, kView.y, 8, 8}, paint_cells);
    CHECK_FALSE(none.has_picture());
}

TEST_CASE("ghost preview: the station tool shows the station semi-transparent, refusals red with the reason",
          "[app][tools][ghost]") {
    // The run without the extra: only the original's outline.
    PlainContext plain;
    lay_station_track(plain.world, kSite);
    open_station_tool(plain, 1);
    plain.move(cell_point(kSite));
    const std::vector<std::uint8_t> outline = plain.pixels();

    GhostContext ctx;
    lay_station_track(ctx.world, kSite);
    open_station_tool(ctx, 1);
    ctx.move(kOffMap);
    const std::vector<std::uint8_t> clean = ctx.map_area();  // the price field keeps its last value (original)
    ctx.move(cell_point(kSite));
    REQUIRE(ctx.last.result.ok());
    REQUIRE(ctx.last.has_picture());
    CHECK(check_ghost(ctx, outline, ctx.last, GhostStyle::place, ctx.palette) > 50);
    CHECK(count(ctx, kWhite) == count(plain, kWhite));  // no reason box for a valid site
    CHECK(ctx.issued.empty());                          // a preview issues nothing
    // Off the map: everything restored.
    ctx.move(kOffMap);
    CHECK(diff(clean, ctx.map_area()) == std::string{});

    // The cash refuses the click: the station in red (from the free run) and the reason box.
    ctx.world.state.cash = 10;
    ctx.move(cell_point(kSite));
    REQUIRE_FALSE(ctx.last.result.ok());
    REQUIRE(ctx.last_free.has_picture());
    CHECK(check_ghost(ctx, outline, ctx.last_free, GhostStyle::place_refused, ctx.palette) > 50);
    CHECK(count(ctx, kWhite) < count(plain, kWhite) + 200);  // no reason box on hover (the click's message box only)
    ctx.move(kOffMap);
    CHECK(diff(clean, ctx.map_area()) == std::string{});

    // Bare ground: refused even without the cash test, so the five footprint cells are tinted red.
    ctx.world.state.cash = 100'000'000;
    ctx.move(cell_point({38, 60}));
    REQUIRE_FALSE(ctx.last.result.ok());
    CHECK_FALSE(ctx.last_free.result.ok());
    PaletteMixer mix(ctx.palette);
    const render::Point centre = cell_point({38, 60});
    CHECK(ctx.fb.at({centre.x, centre.y + 1}) == mix.red(kMapFill));
    CHECK(count(ctx, kWhite) < count(plain, kWhite) + 200);  // no reason box on hover
    ctx.move(kOffMap);
    CHECK(diff(clean, ctx.map_area()) == std::string{});
}

TEST_CASE("ghost preview: with station rails the ghost shows the station and the rails it lays (#116)",
          "[app][tools][ghost][rails]") {
    // Without the extra bare ground is refused even in the free run: no picture, the footprint tinted red.
    GhostContext off;
    open_station_tool(off, 1);
    off.move(cell_point(kSite));
    CHECK_FALSE(off.last.result.ok());
    CHECK_FALSE(off.last_free.result.ok());

    PlainContext plain;
    open_station_tool(plain, 1);
    plain.move(cell_point(kSite));
    const std::vector<std::uint8_t> outline = plain.pixels();
    GhostContext ctx;
    ctx.rails = true;
    open_station_tool(ctx, 1);
    ctx.move(cell_point(kSite));
    REQUIRE(ctx.last.result.ok());
    REQUIRE(ctx.last.has_picture());
    REQUIRE(ctx.last_command.has_value());
    CHECK(std::get<cmd::StationTool>(*ctx.last_command).rails == 1);
    CHECK(check_ghost(ctx, outline, ctx.last, GhostStyle::place, ctx.palette) > 50);
    CHECK(ctx.issued.empty());
    CHECK(ctx.world.net.map.track_sprite(ctx.world.step(kSite, 7).x, ctx.world.step(kSite, 7).y, 3) == tr::kNoSprite);
    // The cells the ghost is drawn from: the building row and the five cells of the track row the rails take.
    std::optional<world::MapData> after;
    const world::MapData before = app::network_map_data(ctx.world.net, ctx.av, "test");
    REQUIRE(cmd::preview(*ctx.last_command, ctx.target(), false, [&](const cmd::Target& t) {
                after = app::network_map_data(*t.net, ctx.av, "test");
            }).ok());
    REQUIRE(after.has_value());
    const std::vector<render::Point> cells = app::changed_cells(before, *after);
    for (int j = 0; j < 5; ++j) {
        const tr::Cell track = ctx.world.step(ctx.world.step(kSite, 7), 5, j);
        const tr::Cell building = ctx.world.step(kSite, 5, j);
        CAPTURE(j);
        CHECK(std::ranges::find(cells, render::Point{track.x, track.y}) != cells.end());
        CHECK(std::ranges::find(cells, render::Point{building.x, building.y}) != cells.end());
    }
}

TEST_CASE("ghost preview: the ghost is drawn below the tool window, cut only by the window itself (#77)",
          "[app][tools][ghost]") {
    // The cursor sits just right of the tool window, far below it; the ghost reaches left of the window's right edge
    // (x 128). The original's pick band (right of the window, whole height) must not clip it: below the window (y >
    // 300) the ghost is drawn, only the window's own rectangle hides pixels.
    constexpr std::int32_t kEdge = 128;
    constexpr std::int32_t kBelow = 300;
    int found = 0;
    for (int cy = 0; cy < 100 && found == 0; ++cy) {
        for (int cx = 0; cx < 100 && found == 0; ++cx) {
            const tr::Cell site{cx, cy};
            const render::Point at = cell_point(site);
            if (at.x < kEdge || at.x > kEdge + 40 || at.y < kBelow + 40 || at.y > 400) {
                continue;
            }
            PlainContext plain;
            lay_station_track(plain.world, site);
            open_station_tool(plain, 1);
            plain.move(at);
            const std::vector<std::uint8_t> outline = plain.pixels();

            GhostContext ctx;
            lay_station_track(ctx.world, site);
            open_station_tool(ctx, 1);
            ctx.move(at);
            if (!ctx.last.has_picture()) {
                continue;
            }
            PaletteMixer mix(ctx.palette);
            int left_of_edge = 0;
            for (std::int32_t y = 0; y < ctx.last.area.h; ++y) {
                for (std::int32_t x = 0; x < ctx.last.area.w; ++x) {
                    const render::Point c{ctx.last.area.x + x, ctx.last.area.y + y};
                    const std::uint8_t a = ctx.last.after.at({x, y});
                    if (c.x < kEdge && c.y > kBelow && a != ctx.last.before.at({x, y}) &&
                        outline[static_cast<std::size_t>(c.y) * 640 + static_cast<std::size_t>(c.x)] == kMapFill) {
                        ++left_of_edge;
                        CHECK(ctx.fb.at(c) == mix.half(a, kMapFill));
                    }
                }
            }
            if (left_of_edge > 0) {
                found = left_of_edge;
            }
        }
    }
    CHECK(found > 20);
}

// The pixels of `r` on the canvas.
std::vector<std::uint8_t> rect_pixels(const PlainContext& ctx, render::Rect r) {
    std::vector<std::uint8_t> out;
    for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
            out.push_back(ctx.fb.at({x, y}));
        }
    }
    return out;
}

TEST_CASE("ghost preview: ghost, red refusal and outline never touch menus, bars and panels (#375)",
          "[app][tools][ghost]") {
    constexpr std::uint8_t kUi = 0x77;
    const tr::Cell site{40, 44};
    const render::Point at = cell_point(site);
    // Stand-ins for the left menu, the bottom bar and the right panel: bands over the station's footprint and beside
    // it.
    const std::vector<render::Rect> bands{{at.x - 60, at.y - 60, 70, 120},    // left of / through the ghost
                                          {at.x - 40, at.y - 3, 100, 6},      // a bar crossing the ghost
                                          {at.x + 10, at.y - 60, 100, 120}};  // a panel right of the cursor
    for (const bool refused : {false, true}) {
        for (const render::Rect band : bands) {
            CAPTURE(refused, band.x, band.y, band.w, band.h);
            GhostContext ctx;
            ctx.ui_rects = {band};
            lay_station_track(ctx.world, site);
            if (refused) {
                ctx.world.state.cash = 10;
            }
            open_station_tool(ctx, 1);
            ctx.move(kOffMap);
            const std::vector<std::uint8_t> clean = ctx.pixels();
            ctx.fb.fill_rect(band, kUi);  // the UI part, drawn over the map
            const std::vector<std::uint8_t> ui_only = ctx.pixels();
            ctx.move(at);
            CHECK((refused ? ctx.last_free : ctx.last).has_picture());
            CHECK(diff(rect_pixels(ctx, band), std::vector<std::uint8_t>(rect_pixels(ctx, band).size(), kUi)) ==
                  std::string{});
            CHECK(ctx.pixels() != ui_only);  // something was drawn outside the band
            // A UI part painted over the ghost (a menu opened) and the pointer leaving: the UI keeps its pixels.
            ctx.fb.fill_rect(band, kUi);
            ctx.move(kOffMap);
            CHECK(diff(rect_pixels(ctx, band), std::vector<std::uint8_t>(rect_pixels(ctx, band).size(), kUi)) ==
                  std::string{});
            // Outside the band the map is as before.
            ctx.fb.fill_rect(band, 0);
            std::vector<std::uint8_t> after = ctx.pixels();
            std::vector<std::uint8_t> want = clean;
            for (std::int32_t y = band.y; y < band.y + band.h; ++y) {
                for (std::int32_t x = band.x; x < band.x + band.w; ++x) {
                    want[static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)] = 0;
                }
            }
            CHECK(diff(want, after) == std::string{});
        }
    }
}

TEST_CASE("ghost preview: the footprint outline is one solid ink in Modern, the XOR outline in Classic (#376)",
          "[app][tools][ghost]") {
    PlainContext plain;
    lay_station_track(plain.world, kSite);
    open_station_tool(plain, 1);
    plain.move(kOffMap);
    const std::vector<std::uint8_t> before = plain.pixels();
    plain.move(cell_point(kSite));
    const std::vector<std::uint8_t> xored = plain.pixels();
    std::vector<std::size_t> outline;  // the pixels the original's XOR outline changes
    for (std::size_t i = 0; i < before.size(); ++i) {
        if (before[i] != xored[i] && i % 640 >= 128) {
            outline.push_back(i);
        }
    }
    REQUIRE(outline.size() > 20);

    GhostContext ctx;
    ctx.modern = true;
    lay_station_track(ctx.world, kSite);
    open_station_tool(ctx, 1);
    ctx.move(kOffMap);
    const std::vector<std::uint8_t> clean = ctx.map_area();
    ctx.move(cell_point(kSite));
    std::uint8_t ink = 0;
    for (const std::size_t i : outline) {
        const std::uint8_t v = ctx.pixels()[i];
        ink = ink == 0 ? v : ink;
        CHECK(v == ink);  // no terrain-dependent colours along the edge
    }
    ctx.move(kOffMap);
    CHECK(diff(clean, ctx.map_area()) == std::string{});
}

TEST_CASE("ghost preview: in remove mode the station under the cursor is highlighted", "[app][tools][ghost]") {
    PlainContext plain;
    lay_station_track(plain.world, kSite);
    REQUIRE(cmd::apply(cmd::StationTool{.bus = 0, .type = 1, .remove = 0, .x = 40, .ys = 38, .view_level = 15},
                       plain.target())
                .ok());
    open_station_tool(plain, 1);
    plain.click(kStationRemove);
    plain.move(cell_point(kSite));
    const std::vector<std::uint8_t> outline = plain.pixels();

    GhostContext ctx;
    lay_station_track(ctx.world, kSite);
    REQUIRE(cmd::apply(cmd::StationTool{.bus = 0, .type = 1, .remove = 0, .x = 40, .ys = 38, .view_level = 15},
                       ctx.target())
                .ok());
    open_station_tool(ctx, 1);
    ctx.click(kStationRemove);
    ctx.move(cell_point(kSite));
    REQUIRE(ctx.last.result.ok());
    REQUIRE(ctx.last.has_picture());
    CHECK(check_ghost(ctx, outline, ctx.last, GhostStyle::remove, ctx.palette) > 50);
    CHECK(ctx.world.net.stations.active(0));  // still there
    ctx.click(kStationBuild);
}

TEST_CASE("ghost preview: a rail drag shows the track it would add", "[app][tools][ghost]") {
    GhostContext ctx;
    REQUIRE(ctx.open("tool_rail"));
    ctx.move(kOffMap);  // no hover ghost (#31) in the reference picture
    const std::vector<std::uint8_t> clean = ctx.map_area();
    const tr::Cell a{40, 50};
    const tr::Cell b = ctx.world.step(a, 3, 4);
    ctx.press(cell_point(a));
    ctx.move(cell_point(b));
    REQUIRE(ctx.last.result.ok());
    REQUIRE(ctx.last.has_picture());
    int ghost = 0;
    for (std::int32_t y = 0; y < ctx.last.area.h; ++y) {
        for (std::int32_t x = 0; x < ctx.last.area.w; ++x) {
            const render::Point c{ctx.last.area.x + x, ctx.last.area.y + y};
            ghost += ctx.last.before.at({x, y}) != ctx.last.after.at({x, y}) && ctx.fb.at(c) != kMapFill ? 1 : 0;
        }
    }
    CHECK(ghost > 50);
    CHECK(ctx.issued.empty());
    ctx.click(cell_point(b), ui::Button::right);  // Esc: the tool closes and takes the ghost with it
    CHECK(ctx.manager.empty());
    CHECK(diff(clean, ctx.map_area()) == std::string{});
}

// #31: before the press the track tools show the start piece of a line from the cursor cell (a drag of length 0 the way
// of the tool's last drag), semi-transparent; refused red with the reason. On the ground the bridge and monorail starts
// are refused (level >= 4 with free air, transport.md 3.8.2): red with the click's message. The tunnel shows nothing
// above ground (its click is refused by the tool itself).
TEST_CASE("ghost preview: the track tools show the start piece under the cursor before the press (#31)",
          "[app][tools][ghost]") {
    const tr::Cell site{40, 50};
    for (const std::string_view tool : {"tool_rail", "tool_road"}) {
        INFO(tool);
        // The original's screen: no cursor before the press.
        PlainContext plain;
        REQUIRE(plain.open(tool));
        plain.move(cell_point(site));
        const std::vector<std::uint8_t> outline = plain.pixels();

        GhostContext ctx;
        REQUIRE(ctx.open(tool));
        ctx.move(kOffMap);
        const std::vector<std::uint8_t> clean = ctx.map_area();
        ctx.move(cell_point(site));
        REQUIRE(ctx.previews >= 1);
        CHECK(ctx.issued.empty());  // a preview issues nothing
        REQUIRE(ctx.last.result.ok());
        REQUIRE(ctx.last.has_picture());
        CHECK(check_ghost(ctx, outline, ctx.last, GhostStyle::place, ctx.palette) > 20);
        CHECK(count(ctx, kWhite) == count(plain, kWhite));  // no reason box
        ctx.move(kOffMap);
        CHECK(diff(clean, ctx.map_area()) == std::string{});

        // Refused by the cash: the piece in red (the free run) and the reason box.
        ctx.world.state.cash = 0;
        ctx.move(cell_point(site));
        REQUIRE_FALSE(ctx.last.result.ok());
        REQUIRE(ctx.last_free.has_picture());
        CHECK(check_ghost(ctx, outline, ctx.last_free, GhostStyle::place_refused, ctx.palette) > 20);
        CHECK(count(ctx, kWhite) < count(plain, kWhite) + 200);  // no reason box on hover
        ctx.move(kOffMap);
        CHECK(diff(clean, ctx.map_area()) == std::string{});
        CHECK(ctx.issued.empty());
    }
    for (const std::string_view tool : {"tool_bridge", "tool_monorail"}) {
        INFO(tool);
        PlainContext plain;
        REQUIRE(plain.open(tool));
        plain.move(cell_point(site));
        GhostContext ctx;
        REQUIRE(ctx.open(tool));
        ctx.move(kOffMap);
        const std::vector<std::uint8_t> clean = ctx.map_area();
        ctx.move(cell_point(site));
        REQUIRE_FALSE(ctx.last.result.ok());
        // The start check's message, the one a press shows (bridge: no free air at L >= 4; monorail: no monorail).
        CHECK(ctx.last.result.message_a == 0x14);
        CHECK((ctx.last.result.message_b == 0x4E || ctx.last.result.message_b == 0x4F));
        CHECK(count(ctx, kWhite) < count(plain, kWhite) + 200);  // no reason box on hover
        CHECK(diff(clean, ctx.map_area()) != std::string{});     // the footprint in red
        ctx.move(kOffMap);
        CHECK(diff(clean, ctx.map_area()) == std::string{});
        CHECK(ctx.issued.empty());
    }
    GhostContext tunnel;
    REQUIRE(tunnel.open("tool_tunnel"));
    tunnel.move(kOffMap);
    const std::vector<std::uint8_t> clean = tunnel.map_area();
    tunnel.move(cell_point(site));
    CHECK(tunnel.previews == 0);
    CHECK(diff(clean, tunnel.map_area()) == std::string{});
}

TEST_CASE("ghost preview: the hover start piece points the way of the tool's last drag (#31)", "[app][tools][ghost]") {
    GhostContext ctx;
    REQUIRE(ctx.open("tool_rail"));
    const tr::Cell a{40, 50};
    const tr::Cell hover{60, 40};
    const auto hover_dir = [&ctx] {
        REQUIRE(ctx.last_command);
        const auto* d = std::get_if<cmd::TrackDrag>(&*ctx.last_command);
        REQUIRE(d != nullptr);
        CHECK(d->steps == 0);
        return d->dir;
    };
    ctx.move(cell_point(hover));
    REQUIRE(ctx.last.result.ok());
    REQUIRE(ctx.last.has_picture());
    CHECK(hover_dir() == 1);  // before the first drag
    // A drag the other way (direction 6), then the hover again: another start piece on the same cell.
    ctx.press(cell_point(a));
    ctx.move(cell_point(ctx.world.step(a, 6, 3)));
    ctx.release();
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::get<cmd::TrackDrag>(ctx.issued.back()).dir == 6);
    ctx.move(kOffMap);
    ctx.move(cell_point(hover));
    REQUIRE(ctx.last.result.ok());
    CHECK(hover_dir() == 6);
    // The command of that ghost puts the diagonal piece of the tool's table on the hovered cell (checked on a copy: the
    // test painter's colours can coincide).
    std::optional<std::uint8_t> piece;
    const auto* drag = std::get_if<cmd::TrackDrag>(&*ctx.last_command);
    REQUIRE(drag != nullptr);
    const int level = ctx.last.result.index;  // the drag's level
    REQUIRE(cmd::preview(*drag, ctx.target(), false, [&](const cmd::Target& t) {
                piece = t.net->map.track_sprite(drag->x, drag->ys + 2 * level, level);
            }).ok());
    CHECK(piece == std::optional<std::uint8_t>{0x42});
    // A press and release on the same cell (the line follows the mouse) keeps the start piece under the cursor.
    ctx.press(cell_point(hover));
    ctx.release();
    REQUIRE(ctx.last.result.ok());
    CHECK(hover_dir() == 6);
    CHECK(ctx.issued.size() == 1);
    ctx.click(cell_point(hover), ui::Button::right);
}

TEST_CASE("ghost preview: with the option off the track tools' hover is pixel-identical to the original's (#31)",
          "[app][tools][ghost][vanilla]") {
    for (const std::string_view tool : {"tool_rail", "tool_road", "tool_tunnel", "tool_bridge", "tool_monorail"}) {
        INFO(tool);
        PlainContext plain;
        GhostContext off;
        off.ghost = false;
        const auto steps = [tool](PlainContext& c) {
            std::vector<std::vector<std::uint8_t>> shots;
            REQUIRE(c.open(tool));
            c.move(cell_point({40, 50}));
            shots.push_back(c.pixels());
            c.world.state.cash = 0;
            c.move(cell_point({42, 50}));
            shots.push_back(c.pixels());
            c.press(cell_point({42, 50}));
            c.release();
            c.move(cell_point({44, 50}));
            shots.push_back(c.pixels());
            return shots;
        };
        CHECK(steps(plain) == steps(off));
        CHECK(off.previews == 0);
    }
}

TEST_CASE("ghost preview: VERGR / VERKL of the station window preview what the stage adds or takes away",
          "[app][windows][ghost]") {
    GhostContext ctx;
    lay_station_track(ctx.world, kSite);
    REQUIRE(cmd::apply(cmd::StationTool{.bus = 0, .type = 5, .remove = 0, .x = 40, .ys = 38, .view_level = 15},
                       ctx.target())
                .ok());
    const render::Point p = cell_point(kSite);
    REQUIRE(ctx.map_click(p));
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"station_window"});
    const std::int32_t y0 = p.y < 198 ? 198 : 16;
    const render::Rect window{128, y0, 256, 160};
    ctx.move({128 + 20, y0 + 50});  // inside the window, on no button
    const std::vector<std::uint8_t> open = ctx.pixels();
    CHECK(ctx.previews == 0);

    // VERGR: the platforms of the next stage, outside the window only.
    ctx.move({128 + 160 + 40, y0 + 104 + 10});
    REQUIRE(ctx.previews >= 1);
    REQUIRE(ctx.last.result.ok());
    REQUIRE(ctx.last.has_picture());
    int ghost = 0;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const auto i = static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x);
            if (ctx.fb.pixels()[i] != open[i]) {
                CHECK_FALSE(window.contains({x, y}));
                ++ghost;
            }
        }
    }
    CHECK(ghost > 20);
    CHECK(ctx.issued.empty());
    // Off the button: restored exactly.
    ctx.move({128 + 20, y0 + 50});
    CHECK(diff(open, ctx.pixels()) == std::string{});

    // VERKL at the first stage is refused: no picture, the reason box beside the window.
    ctx.move({128 + 72 + 40, y0 + 104 + 10});
    REQUIRE_FALSE(ctx.last.result.ok());
    CHECK(count(ctx, kWhite) == static_cast<int>(std::count(open.begin(), open.end(), kWhite)));  // no reason box
    ctx.move({128 + 20, y0 + 50});
    CHECK(diff(open, ctx.pixels()) == std::string{});

    // A click on VERGR still runs the stage and closes the window.
    ctx.click({128 + 160 + 40, y0 + 104 + 10});
    CHECK(ctx.manager.empty());
    CHECK(ctx.world.net.stations.byte(0, tr::kStationTrack) == 0x75);
}

TEST_CASE("ghost preview: with the option off the tool screens are pixel-identical to the original's",
          "[app][tools][ghost][vanilla]") {
    PlainContext plain;
    GhostContext off;
    off.ghost = false;
    for (PlainContext* c : {static_cast<PlainContext*>(&plain), static_cast<PlainContext*>(&off)}) {
        lay_station_track(c->world, kSite);
        c->world.state.cash = 10;
    }
    const auto steps = [](PlainContext& c) {
        std::vector<std::vector<std::uint8_t>> shots;
        open_station_tool(c, 1);
        shots.push_back(c.pixels());
        c.move(cell_point(kSite));  // valid position, refused by the cash at the click
        shots.push_back(c.pixels());
        c.move(cell_point({38, 60}));  // refused position
        shots.push_back(c.pixels());
        c.click(kStationRemove);
        c.move(cell_point(kSite));
        shots.push_back(c.pixels());
        c.click(kStationBuild);
        c.click(cell_point({38, 60}), ui::Button::right);
        REQUIRE(c.open("tool_rail"));
        c.press(cell_point({40, 50}));
        c.move(cell_point({44, 50}));
        shots.push_back(c.pixels());
        return shots;
    };
    CHECK(steps(plain) == steps(off));
    CHECK(off.previews == 0);
}

// --- SP.4: the super-project dialog (windows 55 / 56)
// -----------------------------------------------------------------

namespace {

const render::Point kProjectOffMap{16 + 56, 16 + 19};  // inside the dialog, above the reduced map, on no button
const render::Point kProjectMapPoint{420, 300};        // a main-map point right of the dialog

// Opens the Schwebebahn dialog with direction flag 1 (d = 5) and returns the pick of the line through the main-map
// cell under kProjectMapPoint (picked on the plane of level 4 like the window) and the reduced-map point of that line.
struct ProjectLine {
    tr::Cell cell{};
    tr::Cell pick{};
    render::Point hover{};
};
ProjectLine open_project_dialog(PlainContext& ctx) {
    ctx.world.state.super_projects[1].flag = 1;
    REQUIRE(ctx.open("tool_maglev"));
    const std::optional<render::Point> cell = app::tools::map_cell_at(ctx, kProjectMapPoint, 4);
    REQUIRE(cell);
    const std::optional<tr::Cell> pick = tr::pick_through_cell(ctx.world.net.tables, 1, cell->x, cell->y);
    REQUIRE(pick);
    return {.cell = {cell->x, cell->y},
            .pick = *pick,
            .hover = {tr::kReducedMapX + 2 * pick->x, tr::kReducedMapY + pick->y}};
}

void press_key(PlainContext& ctx, char ch) {
    ctx.desk->input().key({.key = ui::Key::character, .ch = ch});
    ctx.run();
}

}  // namespace

TEST_CASE("ghost preview: the super-project dialog shows the hovered line on the main map (SP.4)",
          "[app][tools][ghost][project]") {
    GhostContext ctx;
    const ProjectLine line = open_project_dialog(ctx);
    ctx.move(kProjectOffMap);
    const std::vector<std::uint8_t> clean = ctx.pixels();
    CHECK(ctx.previews == 0);  // no valid pick stored (L = -1): no ghost

    // Hovering the line on the reduced map: the line as it stands once finished, semi-transparent.
    ctx.move(line.hover);
    REQUIRE(ctx.last_net.has_picture());
    CHECK(check_ghost(ctx, clean, ctx.last_net, GhostStyle::place, ctx.palette) > 50);
    CHECK(ctx.world.state.super_projects[1].level == -1);  // a preview picks nothing
    // Nothing of it is drawn over the dialog.
    for (std::int32_t y = 16; y < 16 + 372; ++y) {
        for (std::int32_t x = 16; x < 16 + 296; ++x) {
            const auto i = static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x);
            if (y < tr::kReducedMapY || y >= tr::kReducedMapY + tr::kReducedMapH) {
                REQUIRE(ctx.fb.at({x, y}) == clean[i]);
            }
        }
    }
    ctx.move(kProjectOffMap);
    CHECK(diff(clean, ctx.pixels()) == std::string{});

    // The pick: the stored line keeps its ghost while nothing is hovered.
    ctx.click(line.hover);
    REQUIRE(ctx.world.state.super_projects[1].level > 0);
    ctx.move(kProjectOffMap);
    CHECK(check_ghost(ctx, clean, ctx.last_net, GhostStyle::place, ctx.palette) > 50);
    // ACCEPT (state 1): the ghost goes, the map is as before.
    ctx.world.state.cash = 1'000'000'000;
    ctx.click({16 + 180 + 10, 16 + 30 + 5});
    REQUIRE(ctx.world.state.super_projects[1].state == 1);
    ctx.move(kProjectOffMap);
    CHECK(diff(clean, ctx.map_area()).empty() == false);  // the dialog shows its state labels now ...
    const std::vector<std::uint8_t> after = ctx.map_area();
    for (std::size_t i = 0; i < after.size(); ++i) {
        const std::int32_t x = 128 + static_cast<std::int32_t>(i % 352);
        if (x >= 16 + 296) {
            REQUIRE(after[i] == kMapFill);  // ... and the main map has no ghost left
        }
    }
}

TEST_CASE("ghost preview: the chosen super-project line keeps its ghost while another is hovered (#80)",
          "[app][tools][ghost][project]") {
    GhostContext ctx;
    const ProjectLine line = open_project_dialog(ctx);
    ctx.move(kProjectOffMap);
    const std::vector<std::uint8_t> clean = ctx.pixels();
    ctx.click(line.hover);
    REQUIRE(ctx.world.state.super_projects[1].level > 0);
    ctx.move(kProjectOffMap);
    const std::vector<std::uint8_t> chosen = ctx.pixels();
    REQUIRE(diff(clean, chosen) != std::string{});

    // Another line on the reduced map: the chosen one stays, the hovered one is added at a quarter strength.
    render::Point other = line.hover;
    bool found = false;
    for (int dx = 6; dx <= 60 && !found; dx += 6) {
        other = {line.hover.x + dx, line.hover.y};
        ctx.move(other);
        for (std::int32_t y = kView.y; y < kView.y + kView.h && !found; ++y) {
            for (std::int32_t x = 16 + 296; x < kView.x + kView.w; ++x) {
                found = found ||
                        ctx.fb.at({x, y}) != chosen[static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)];
            }
        }
    }
    REQUIRE(found);
    const std::vector<std::uint8_t> both = ctx.pixels();
    PaletteMixer mix(ctx.palette);
    int kept = 0;
    int added = 0;
    for (std::int32_t y = kView.y; y < kView.y + kView.h; ++y) {
        for (std::int32_t x = 16 + 296; x < kView.x + kView.w; ++x) {
            const auto i = static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x);
            if (chosen[i] != clean[i]) {
                ++kept;
                // The chosen line's pixels: the same full ghost, or (where the hovered line crosses) the faint one over
                // it.
                const bool same = both[i] == chosen[i] || both[i] == mix.half(mix.half(both[i], chosen[i]), chosen[i]);
                CHECK(same);
            } else if (both[i] != clean[i]) {
                ++added;
            }
        }
    }
    CHECK(kept > 50);
    CHECK(added > 20);
    ctx.move(kProjectOffMap);  // the pointer leaves: only the chosen ghost remains, exactly as before
    CHECK(diff(chosen, ctx.pixels()) == std::string{});

    // Cancel (closing the window): no ghost left.
    ctx.manager.close_all(ctx);
    for (std::int32_t y = kView.y; y < kView.y + kView.h; ++y) {
        for (std::int32_t x = 16 + 296; x < kView.x + kView.w; ++x) {
            const auto i = static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x);
            REQUIRE(ctx.fb.at({x, y}) == clean[i]);
        }
    }
}

TEST_CASE("ghost preview: a refused super-project line is red with the reason (SP.4)", "[app][tools][ghost][project]") {
    GhostContext ctx;
    ctx.world.state.super_projects[1].flag = 1;
    // A tower (terrain class 4) on the cell under the main-map point: the level rule refuses the line.
    const std::optional<render::Point> cell = app::tools::map_cell_at(ctx, kProjectMapPoint, 4);
    REQUIRE(cell);
    REQUIRE(ctx.world.net.map.set_cell_sprite(cell->x, cell->y, 3, 0x96));
    const ProjectLine line = open_project_dialog(ctx);
    const tr::PickPreview pv = tr::project_preview(ctx.world.net, 1, 1, line.pick.x, line.pick.y);
    REQUIRE(pv.level == -1);
    ctx.move(kProjectOffMap);
    const std::vector<std::uint8_t> clean = ctx.pixels();
    const int white = count(ctx, kWhite);

    ctx.project_map = true;
    ctx.move(kProjectMapPoint);
    REQUIRE(ctx.last_net.has_picture());  // the line up to the tower, replayed on the level that runs farther
    CHECK(check_ghost(ctx, clean, ctx.last_net, GhostStyle::place_refused, ctx.palette) > 20);
    CHECK(count(ctx, kWhite) == white);  // no reason box on hover
    // The tower cell's diamond on the track level is tinted red.
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    const render::Diamond d = render::cell_diamond(*ctx.map_viewport(), mh, *cell, pv.cell_level + 1);
    const render::Point centre{d.corner[0].x, (d.corner[0].y + d.corner[3].y) / 2};
    PaletteMixer mix(ctx.palette);
    CHECK(ctx.fb.at(centre) ==
          mix.red(clean[static_cast<std::size_t>(centre.y) * 640 + static_cast<std::size_t>(centre.x)]));
    // A click refuses like the dialog: the original's message, no pick.
    ctx.click(kProjectMapPoint);
    CHECK(ctx.messages == std::vector<std::string>{"22/57"});
    CHECK(ctx.world.state.super_projects[1].level == -1);
    ctx.move(kProjectOffMap);
    // The main map right of the dialog is as before (the reduced map keeps the refused pick's line, as the original).
    for (std::int32_t y = kView.y; y < kView.y + kView.h; ++y) {
        for (std::int32_t x = 16 + 296; x < kView.x + kView.w; ++x) {
            REQUIRE(ctx.fb.at({x, y}) == clean[static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)]);
        }
    }
}

TEST_CASE("ghost preview: the super-project ghost is the finished line, also past an obstacle (#32)",
          "[app][tools][ghost][project]") {
    GhostContext ctx;
    ctx.world.state.super_projects[1].flag = 1;
    // A tower on the line: the game's step would wait there for good; the ghost goes on behind it to the edge.
    const std::optional<render::Point> cell = app::tools::map_cell_at(ctx, kProjectMapPoint, 4);
    REQUIRE(cell);
    const tr::Cell tower{cell->x, cell->y};
    REQUIRE(ctx.world.net.map.set_cell_sprite(tower.x, tower.y, 3, 0x96));
    const ProjectLine line = open_project_dialog(ctx);
    ctx.move(kProjectOffMap);
    const std::vector<std::uint8_t> clean = ctx.pixels();
    ctx.move(line.hover);
    REQUIRE(ctx.last_net.has_picture());
    const tr::PickPreview pv = tr::project_preview(ctx.world.net, 1, 1, line.pick.x, line.pick.y);
    // The copy the ghost was drawn from: the finished line, the tower cell as it is.
    tr::Network copy = ctx.world.net;
    const tr::ReplayResult r = tr::project_finished_line(copy, 1, 1, line.pick.x, line.pick.y, pv.cell_level);
    REQUIRE((r.edge && r.blocked));
    const auto drawn = [&](tr::Cell c) {
        const render::Point at = cell_point(c);
        REQUIRE(kView.contains(at));
        const auto i = static_cast<std::size_t>(at.y) * 640 + static_cast<std::size_t>(at.x);
        return ctx.fb.at(at) != clean[i];
    };
    CHECK(drawn(ctx.world.step(tower, 1)));     // ahead of the tower
    CHECK(drawn(ctx.world.step(tower, 5, 2)));  // behind it: built on past the obstacle
    CHECK(copy.map.track_sprite(tower.x, tower.y, pv.cell_level + 1) ==
          ctx.world.net.map.track_sprite(tower.x, tower.y, pv.cell_level + 1));
    // The two portals and the train of the completion are in the copy too.
    CHECK(copy.vehicles[51].model == 54);
    ctx.move(kProjectOffMap);
    CHECK(diff(clean, ctx.pixels()) == std::string{});
    CHECK(ctx.world.state.super_projects[1].level == -1);  // the preview picked nothing
}

TEST_CASE("super project on the main map: the cell picks the same line as the dialog, R turns (SP.4)",
          "[app][tools][project]") {
    PlainContext dialog;
    const ProjectLine a = open_project_dialog(dialog);
    dialog.move(kProjectOffMap);  // the button that opened the window is up again
    dialog.click(a.hover);

    GhostContext map;
    map.ghost = false;  // the pick extra alone
    map.project_map = true;
    const ProjectLine b = open_project_dialog(map);
    map.move(kProjectOffMap);
    map.click(kProjectMapPoint);
    REQUIRE(dialog.world.state.super_projects[1].level > 0);
    CHECK(map.world.state.super_projects[1] == dialog.world.state.super_projects[1]);
    CHECK(cmd::to_string(map.issued.back()) == cmd::to_string(dialog.issued.back()));
    CHECK((b.pick == a.pick));
    CHECK(map.previews == 0);

    press_key(map, 'r');
    CHECK(map.world.state.super_projects[1].flag == 0);
    press_key(dialog, 'r');  // without the extra the key does nothing
    CHECK(dialog.world.state.super_projects[1].flag == 1);
}

TEST_CASE("super project dialog: with the extras off the screens are pixel-identical to the original's (SP.4)",
          "[app][tools][ghost][project][vanilla]") {
    PlainContext plain;
    GhostContext off;
    off.ghost = false;
    const auto steps = [](PlainContext& c) {
        std::vector<std::vector<std::uint8_t>> shots;
        const ProjectLine line = open_project_dialog(c);
        shots.push_back(c.pixels());
        c.move(line.hover);
        shots.push_back(c.pixels());
        c.move(kProjectMapPoint);  // the main map picks nothing without the extra
        shots.push_back(c.pixels());
        c.click(kProjectMapPoint);
        press_key(c, 'r');
        shots.push_back(c.pixels());
        c.click(line.hover);
        c.move(kProjectOffMap);
        shots.push_back(c.pixels());
        return shots;
    };
    CHECK(steps(plain) == steps(off));
    CHECK(off.previews == 0);
    CHECK(off.world.state.super_projects[1] == plain.world.state.super_projects[1]);
}

TEST_CASE("super project dialog: fix.construction.super_project_cost shows the real total", "[app][tools][project]") {
    // The Berlin lines of the Schwebebahn (super-projects.md 4.4): the i16 sum 42,019 wraps in the original.
    const auto total_row = [](bool fix) {
        PlainContext ctx;
        ctx.world.net.rules.fix.super_project_cost = fix;
        sim::SuperProject& r = ctx.world.state.super_projects[1];
        r.flag = 1;
        r.level = 4;
        r.px = 70;
        r.hx = 70;
        r.hy = 6;
        r.lines = {702, 3450, 16525, 17587, 3755};
        REQUIRE(ctx.open("tool_maglev"));
        ctx.move(kProjectOffMap);
        // The total field: 13 cells left of and including the last one at (264, 315), 14 glyph rows.
        std::vector<std::uint8_t> row;
        for (std::int32_t y = 315; y < 315 + 14; ++y) {
            for (std::int32_t x = 264 - 12 * 8; x < 264 + 8; ++x) {
                row.push_back(ctx.fb.at({x, y}));
            }
        }
        // The same field drawn alone with the expected value.
        render::Framebuffer8 ref({640, 480}, kMapFill);
        ui::Canvas canvas(ref);
        ui::draw_number(canvas, ctx.l16, fix ? 42'019 * 3'750 : -88'188'750, 264, 315, 13,
                        ui::number_format::grey_signed);
        std::vector<std::uint8_t> want;
        for (std::int32_t y = 315; y < 315 + 14; ++y) {
            for (std::int32_t x = 264 - 12 * 8; x < 264 + 8; ++x) {
                want.push_back(ref.at({x, y}));
            }
        }
        CHECK(row == want);
        return row;
    };
    CHECK(total_row(false) != total_row(true));
}

// Issue #33: the remake extra PROJEKT ÜBERBAUEN in the dialog (super-projects.md 12).
TEST_CASE("super project dialog: build over takes a line blocked by a city building and buys it at ACCEPT",
          "[app][tools][project][sp_build_over]") {
    GhostContext ctx;
    ctx.ghost = false;
    ctx.sp_build_over = true;
    ctx.world.state.super_projects[1].flag = 1;
    const std::optional<render::Point> cell = app::tools::map_cell_at(ctx, kProjectMapPoint, 4);
    REQUIRE(cell);
    REQUIRE(ctx.world.net.map.set_cell_sprite(cell->x, cell->y, 3, 0x96));  // a city tower: terrain class 4
    const ProjectLine line = open_project_dialog(ctx);
    // The buy-out panel right below the window (296 x 372 at (16, 16)).
    constexpr std::int32_t kPanelY = 16 + 372;
    CHECK(ctx.fb.at({16 + 2, kPanelY + 2}) != kMapFill);
    CHECK(ctx.fb.at({16 + 2, kPanelY + 60}) != kMapFill);  // three rows (#42)
    CHECK(ctx.fb.at({16 + 2, kPanelY + 66}) == kMapFill);
    ctx.move(kProjectOffMap);
    ctx.click(line.hover);
    CHECK(ctx.messages.empty());  // the original refuses this line (see the refused-line test above)
    const sim::SuperProject& r = ctx.world.state.super_projects[1];
    REQUIRE(r.level > 0);
    const sim::city::LineBuyOut b =
        sim::city::project_line_buy_out(ctx.world.c, ctx.world.state, 1, line.pick.x, line.pick.y);
    REQUIRE(b.replaced.size() == 1);
    CHECK((b.replaced[0].x == cell->x && b.replaced[0].y == cell->y));
    REQUIRE_FALSE(b.land.cells.empty());  // the empty cells of the line (#42)
    REQUIRE(b.land.price > 0);
    // The rows: the buildings, the land and the window's total with both, in the cost lines' number column (last cell
    // at x 264).
    const auto field = [](const render::Framebuffer8& fb, std::int32_t y0) {
        std::vector<std::uint8_t> out;
        for (std::int32_t y = y0; y < y0 + 14; ++y) {
            for (std::int32_t x = 264 - 12 * 8; x < 264 + 8; ++x) {
                out.push_back(fb.at({x, y}));
            }
        }
        return out;
    };
    render::Framebuffer8 ref({640, 480}, 0xBF);
    ui::Canvas canvas(ref);
    const std::int32_t total = tr::project_total(1, r) + b.buildings + b.land.price;
    ui::draw_number(canvas, ctx.l16, b.buildings, 264, kPanelY + 4, 13, ui::number_format::grey_signed);
    ui::draw_number(canvas, ctx.l16, b.land.price, 264, kPanelY + 23, 13, ui::number_format::grey_signed);
    ui::draw_number(canvas, ctx.l16, total, 264, kPanelY + 42, 13, ui::number_format::grey_signed);
    CHECK(field(ctx.fb, kPanelY + 4) == field(ref, kPanelY + 4));
    CHECK(field(ctx.fb, kPanelY + 23) == field(ref, kPanelY + 23));
    CHECK(field(ctx.fb, kPanelY + 42) == field(ref, kPanelY + 42));

    // ACCEPT carries the extra: the tower is bought and removed, the game is marked.
    ctx.world.state.cash = 1'000'000'000;
    ctx.click({16 + 180 + 10, 16 + 30 + 5});
    REQUIRE(r.state == 1);
    CHECK(ctx.world.net.map.cell_sprite(cell->x, cell->y, 3) == 1);
    for (const sim::city::LandCell& c : b.land.cells) {
        REQUIRE(ctx.world.net.map.cell_sprite(c.x, c.y, c.level) == 1);
    }
    CHECK(ctx.world.c.state.sp_build_over_used);
    int picks = 0;
    for (const cmd::Command& c : ctx.issued) {
        if (std::holds_alternative<cmd::SuperProjectPick>(c) || std::holds_alternative<cmd::SuperProjectStart>(c)) {
            CHECK(cmd::to_string(c).ends_with("build_over=1"));
            ++picks;
        }
    }
    CHECK(picks == 2);
    // Closing restores what was under the panel.
    ctx.desk->input().key({.key = ui::Key::escape});
    ctx.run();
    for (std::int32_t x = 16; x < 16 + 296; ++x) {
        REQUIRE(ctx.fb.at({x, kPanelY + 2}) == kMapFill);
        REQUIRE(ctx.fb.at({x, kPanelY + 60}) == kMapFill);
    }
}

TEST_CASE("super project on the main map: the dialog's cost lines show the hovered pick's estimate (SP.4)",
          "[app][tools][project]") {
    // The dialog's number fields: 13 cells, last at x 264; rows 219 + 19 k, total 315.
    const auto fields = [](const render::Framebuffer8& fb) {
        std::vector<std::uint8_t> out;
        for (const std::int32_t y : {219, 238, 257, 276, 295, 315}) {
            for (std::int32_t py = y; py < y + 14; ++py) {
                for (std::int32_t px = 264 - 12 * 8; px < 264 + 8; ++px) {
                    out.push_back(fb.at({px, py}));
                }
            }
        }
        return out;
    };
    for (const bool fix : {false, true}) {
        INFO("fix " << fix);
        for (const bool ghost : {false, true}) {
            INFO("ghost " << ghost);
            GhostContext ctx;
            ctx.ghost = ghost;
            ctx.project_map = true;
            ctx.world.net.rules.fix.super_project_cost = fix;
            (void)open_project_dialog(ctx);
            ctx.move(kProjectOffMap);
            const std::vector<std::uint8_t> before = fields(ctx.fb);
            // Hovering the main map shows the estimate in the window's own fields; no box is drawn beside the cursor.
            ctx.move(kProjectMapPoint);
            REQUIRE(ctx.world.state.super_projects[1].level == -1);  // hovering picks nothing
            const std::vector<std::uint8_t> estimate = fields(ctx.fb);
            CHECK(estimate != before);
            if (!ghost) {
                CHECK(ctx.previews == 0);
                const render::Point beside{kProjectMapPoint.x + 12, kProjectMapPoint.y + 12};
                CHECK(ctx.fb.at(beside) != ui::colour::light_grey);
            }
            // The pick: the dialog prints the same lines and total.
            ctx.click(kProjectMapPoint);
            REQUIRE(ctx.world.state.super_projects[1].level > 0);
            ctx.move(kProjectOffMap);
            CHECK(fields(ctx.fb) == estimate);
            // Leaving the map shows the chosen pick again; hovering elsewhere does not touch the record (ANNEHMEN).
            const sim::SuperProject chosen = ctx.world.state.super_projects[1];
            ctx.move(kProjectMapPoint);
            ctx.move(kProjectOffMap);
            CHECK(fields(ctx.fb) == estimate);
            CHECK(ctx.world.state.super_projects[1].lines == chosen.lines);
        }
    }
}

TEST_CASE("super project on the main map: a refused pick keeps the chosen pick's values in the window (SP.4)",
          "[app][tools][project]") {
    GhostContext ctx;
    ctx.project_map = true;
    ctx.world.state.super_projects[1].flag = 1;
    const std::optional<render::Point> cell = app::tools::map_cell_at(ctx, kProjectMapPoint, 4);
    REQUIRE(cell);
    REQUIRE(ctx.world.net.map.set_cell_sprite(cell->x, cell->y, 3, 0x96));  // a tower: the level rule refuses
    (void)open_project_dialog(ctx);
    ctx.move(kProjectOffMap);
    const std::vector<std::uint8_t> clean = ctx.pixels();
    ctx.move(kProjectMapPoint);
    // The dialog is unchanged (the window area is as before).
    for (std::int32_t y = 16; y < 16 + 372; ++y) {
        for (std::int32_t x = 16; x < 16 + 296; ++x) {
            if (y >= 70 && y < 70 + 130 && x >= 25 && x < 25 + 260) {
                continue;  // the reduced map's hover line
            }
            REQUIRE(ctx.fb.at({x, y}) == clean[static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)]);
        }
    }
}

TEST_CASE("super project on the main map: vanilla shows no estimate (SP.4)", "[app][tools][project][vanilla]") {
    GhostContext ctx;
    ctx.ghost = false;
    ctx.project_map = false;
    (void)open_project_dialog(ctx);
    ctx.move(kProjectOffMap);
    const std::vector<std::uint8_t> clean = ctx.pixels();
    ctx.move(kProjectMapPoint);
    CHECK(ctx.pixels() == clean);
}

TEST_CASE("super project on the main map: with build over the buy-out panel follows the hovered pick (#18, #42)",
          "[app][tools][project][sp_build_over]") {
    GhostContext ctx;
    ctx.ghost = false;
    ctx.project_map = true;
    ctx.sp_build_over = true;
    ctx.world.state.super_projects[1].flag = 1;
    const std::optional<render::Point> cell = app::tools::map_cell_at(ctx, kProjectMapPoint, 4);
    REQUIRE(cell);
    REQUIRE(ctx.world.net.map.set_cell_sprite(cell->x, cell->y, 3, 0x96));  // a city tower: bought by the extra
    (void)open_project_dialog(ctx);
    constexpr std::int32_t kPanelY = 16 + 372;
    const auto panel = [&ctx] {
        std::vector<std::uint8_t> out;
        for (const std::int32_t y : {kPanelY + 4, kPanelY + 23, kPanelY + 42}) {
            for (std::int32_t py = y; py < y + 14; ++py) {
                for (std::int32_t px = 264 - 12 * 8; px < 264 + 8; ++px) {
                    out.push_back(ctx.fb.at({px, py}));
                }
            }
        }
        return out;
    };
    ctx.move(kProjectOffMap);
    const std::vector<std::uint8_t> before = panel();
    // Hovering: the level rule reads the line without the tower, so the estimate and its buy-out show.
    ctx.move(kProjectMapPoint);
    REQUIRE(ctx.world.state.super_projects[1].level == -1);  // hovering picks nothing
    const std::vector<std::uint8_t> hovered = panel();
    CHECK(hovered != before);
    // The pick books the same figures into the record: the panel then shows them for the stored pick.
    ctx.click(kProjectMapPoint);
    const sim::SuperProject& r = ctx.world.state.super_projects[1];
    REQUIRE(r.level > 0);
    ctx.move(kProjectOffMap);
    CHECK(panel() == hovered);
    // The hovered rows are the dialog's: ABLÖSE (the tower), GRUNDSTÜCKE (the line's empty land, #42) and MIT ABLÖSE
    // (the estimate's total plus both), from the same project_line_buy_out as ACCEPT.
    const sim::city::LineBuyOut b = sim::city::project_line_buy_out(ctx.world.c, ctx.world.state, 1, r.px, r.py);
    REQUIRE(b.replaced.size() == 1);
    REQUIRE(b.land.price > 0);
    render::Framebuffer8 ref({640, 480}, 0xBF);
    ui::Canvas canvas(ref);
    ui::draw_number(canvas, ctx.l16, b.buildings, 264, kPanelY + 4, 13, ui::number_format::grey_signed);
    ui::draw_number(canvas, ctx.l16, b.land.price, 264, kPanelY + 23, 13, ui::number_format::grey_signed);
    ui::draw_number(canvas, ctx.l16, tr::project_total(1, r) + b.total, 264, kPanelY + 42, 13,
                    ui::number_format::grey_signed);
    std::vector<std::uint8_t> want;
    for (const std::int32_t y : {kPanelY + 4, kPanelY + 23, kPanelY + 42}) {
        for (std::int32_t py = y; py < y + 14; ++py) {
            for (std::int32_t px = 264 - 12 * 8; px < 264 + 8; ++px) {
                want.push_back(ref.at({px, py}));
            }
        }
    }
    CHECK(hovered == want);
}
