// Package G2b: the station and bus-stop tools (windows 33, 38) and the station window 85 / 86 / 87 from a map click
// (ui.md 16.2, 16.3, 16.6; transport.md 3.8.4, 3.8.4b) on synthetic data. Pixel tests at Classic 640 x 480 (the
// window layout of the German A4.FMT, the marks of capture tools/04, the price field at x 104 / y 274 with a dash for
// a refused position, the station window at (128, 198) or (128, 16) with its number fields), and the behaviour: the
// commands issued equal the ones the sim tests run directly and change the same layers; refused positions issue
// nothing, refused clicks show the original's message.
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "../../../src/app/src/tools/tool_session.hpp"
#include "../../sim/build_test_util.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/render/camera.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/world/map_data.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;
namespace cmd = sim::cmd;
namespace tr = sim::transport;

constexpr std::uint8_t kMapFill = 0x33;
constexpr std::uint8_t kGrey = 0x0B;
constexpr std::uint8_t kGreen = 0xCB;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kInk = ui::kNumberBoxForeground;  // digits of the shared number printer
constexpr std::uint8_t kNumberGrey = ui::kNumberGreyBackground;
constexpr std::uint8_t kNumberInk = ui::kNumberGreyForeground;
const render::Rect kView{32, 16, 448, 432};

std::vector<formats::FmtRecord> tool_window(const std::string& title) {
    std::vector<formats::FmtRecord> r{rec('C', {6, 214, 99, 20}, "EINRICHTEN"), rec('C', {6, 234, 99, 20}, "ENTFERNEN"),
                                      rec('D', {6, 254, 99, 20}, ""), rec('D', {6, 9, 99, 20}, title)};
    for (int i = 0; i < 8; ++i) {
        r.push_back(rec('I', {i % 2 == 0 ? 6 : 56, 32 + 43 * (i / 2) + (i >= 4 ? 1 : 0), 49, 42, 545 + i, 0, 0}));
    }
    return r;
}

formats::A4Fmt station_fmt() {
    return make_fmt(
        100,
        {win(19, 240, 136,
             {rec('D', {10, 10, 51, 20}, "EDIT"), rec('C', {188, 40, 38, 20}, ""), rec('C', {188, 68, 38, 20}, ""),
              rec('C', {188, 96, 38, 20}, "")}),
         win(33, 112, 284, tool_window("BAHNHOF")), win(38, 112, 284, tool_window("HALTESTELLE")),
         win(85, 256, 112,
             {rec('D', {9, 11, 80, 20}, "BAHNHOF"), rec('B', {88, 11, 159, 20}), rec('0', {10, 37}, "PASSAGIERE/MONAT"),
              rec('l', {10, 54, 245, 54, 0, 0}), rec('0', {10, 56}, "FRACHT/MONAT"), rec('l', {10, 73, 245, 73, 0, 0}),
              rec('0', {10, 75}, "UMSATZRANG/MONAT"), rec('l', {10, 92, 245, 92, 0, 0})}),
         win(86, 256, 160,
             {rec('D', {9, 11, 80, 20}, "BAHNHOF"), rec('C', {88, 11, 159, 20}), rec('D', {9, 104, 64, 20}, "BAHNHOF"),
              rec('C', {72, 104, 88, 20}, "VERKL"), rec('C', {160, 104, 88, 20}, "VERGR"),
              rec('D', {9, 128, 64, 20}, " KOST"), rec('d', {72, 128, 88, 20}), rec('d', {159, 128, 88, 20}),
              rec('0', {10, 37}, "PASSAGIERE/MONAT:"), rec('0', {10, 56}, "FRACHT/MONAT"),
              rec('0', {10, 75}, "UMSATZRANG / MONAT")}),
         win(87, 256, 88,
             {rec('D', {9, 11, 80, 20}, "HALTEST"), rec('C', {88, 11, 159, 20}), rec('0', {10, 37}, "PASSAGIERE/MONAT"),
              rec('0', {10, 56}, "UMSATZRANG/MONAT")})});
}

class StationContext final : public app::WindowContext {
public:
    StationContext()
        : l16(make_font(16, "", "0123456789,-")), f8(make_font(8, "")), fmt(station_fmt()), fb({640, 480}, kMapFill) {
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
    [[nodiscard]] bool modern_rules() override { return modern; }
    bool modern = false;  // a Modern run (#141)
    bool station_rails() override { return rails; }
    bool rails = false;  // the remake extra station rails (#116)
    bool open_window(std::string_view name) override {
        const app::WindowEntry* e = app::find_window(name);
        return e != nullptr && manager.open(*this, *e);
    }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override { ++map_redraws; }
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    std::optional<render::MapViewport> map_viewport() override {
        const render::Magnifier m = map_magnifier();
        return render::make_viewport(render::Camera{.cell_x = 30, .cell_y = 20},
                                     m.scale() > 1 ? m.source_rect() : kView, level);
    }
    [[nodiscard]] bool modern_ui() override { return modern_ui_on; }
    bool modern_ui_on = false;  // a Modern run's comfort keys (#198); false = Classic
    std::optional<MapViewSettings> map_view_settings(int window) override {
        windows_asked.push_back(window);
        return MapViewSettings{.level = level};
    }
    // The app draws the whole map window again: here the view is filled with another colour (the tool window's pixels
    // under it must come back).
    void set_map_view_settings(int window, const MapViewSettings& s) override {
        windows_set.push_back(window);
        level = s.level;
        fb.fill_rect(kView, kRedrawn);
        ++level_redraws;
    }
    static constexpr std::uint8_t kRedrawn = 0x34;
    int level = 15;  // the deepest visible level of the map window (EBENE)
    int level_redraws = 0;
    std::vector<int> windows_asked;
    std::vector<int> windows_set;
    render::Magnifier map_magnifier() override { return {kView, magnify}; }
    std::int32_t magnify = 1;  // 2: the map view magnified 2x (render/magnify.hpp)
    void paint_map(render::Rect clip) override { paints.push_back(clip); }
    const tr::Network* network() override { return &world.net; }
    const sim::GameState* game_state() override { return &world.state; }
    [[nodiscard]] const sim::city::City* city_model() override { return &world.c; }
    [[nodiscard]] bool hover_removal() override { return hover; }
    bool hover = false;  // a Modern run: the removal takes the own object of the menu (#323)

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
    // A left click on the map without a tool: the map screen opens the map-click entry with the mouse there.
    bool map_click(render::Point p) {
        desk->input().mouse_move(p);
        const app::WindowEntry* e = app::find_window(app::Trigger::map_click, 0xA0);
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
    int map_redraws = 0;
};

// The screen point of map cell `cell` at level 3 (the middle of its diamond).
render::Point cell_point(tr::Cell cell) {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    const render::MapViewport view = render::make_viewport(render::Camera{.cell_x = 30, .cell_y = 20}, kView);
    const render::Diamond d = render::cell_diamond(view, mh, {cell.x, cell.y}, 3);
    const render::Point p{d.corner[0].x, (d.corner[0].y + d.corner[3].y) / 2};
    REQUIRE(p.x >= 128);
    REQUIRE(p.x < kView.x + kView.w);
    REQUIRE(p.y >= kView.y);
    REQUIRE(p.y < kView.y + kView.h);
    return p;
}

// The canvas point of a cell on the map magnified 2x: the cell is picked in the source picture (render/magnify.hpp).
render::Point cell_point_2x(tr::Cell cell) {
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

const render::Point kBuild{16 + 6 + 50, 16 + 214 + 10};
const render::Point kRemove{16 + 6 + 50, 16 + 234 + 10};
render::Point icon(int t) {
    return {16 + (t % 2 == 0 ? 6 : 56) + 24, 16 + 32 + 43 * (t / 2) + 20};
}
// The last cell of the price field (3c1f:0ab8: x 104, y 274); a set pixel of the test font's left column.
constexpr std::int32_t kPriceX = 104;
constexpr std::int32_t kPriceY = 274;

bool price_cell_inked(const StationContext& ctx) {
    for (std::int32_t y = kPriceY; y < kPriceY + 14; ++y) {
        if (ctx.at(kPriceX, y) == kInk) {
            return true;
        }
    }
    return false;
}

int map_changed(const StationContext& ctx) {
    int n = 0;
    for (std::int32_t y = kView.y; y < kView.y + kView.h; ++y) {
        for (std::int32_t x = 128; x < kView.x + kView.w; ++x) {
            n += ctx.at(x, y) != kMapFill ? 1 : 0;
        }
    }
    return n;
}

// The cursor of a type-1 station site: the track row (cursor + c, c = 7) holds five straight rails along a = 5.
const tr::Cell kSite{40, 44};
void lay_station_track(sim::test::BuildWorld& w, tr::Cell cursor) {
    w.lay(w.step(cursor, 7), 5, 5, 0x41);
}

void open_fresh(StationContext& ctx, std::string_view name, int type) {
    REQUIRE(ctx.open(name));
    ctx.click(kBuild);
    ctx.click(icon(type));
}

}  // namespace

TEST_CASE("station tool: window 33 with the marks of the capture and the dash of a refused position",
          "[app][tools][g2b]") {
    StationContext ctx;
    open_fresh(ctx, "tool_station", 0);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_station"});
    CHECK(ctx.at(16 + 6 + 2, 16 + 9 + 2) == kWhite);  // title box
    // The cursor is over the window, not the map: the price field shows its dash (capture tools/04).
    CHECK(price_cell_inked(ctx));
    CHECK(ctx.at(kPriceX - 8, kPriceY + 2) == kWhite);
    CHECK(ctx.at(kBuild.x - 40, kBuild.y) == kGreen);
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGrey);
    CHECK(ctx.at(icon(0).x, icon(0).y) == kGreen);
    for (int t = 1; t < 8; ++t) {
        CHECK(ctx.at(icon(t).x, icon(t).y) == kGrey);
    }
    ctx.click(icon(5));
    CHECK(ctx.at(icon(5).x, icon(5).y) == kGreen);
    CHECK(ctx.at(icon(0).x, icon(0).y) == kGrey);
    // Over bare ground the position is refused (code -1): footprint outline, the price box with a dash.
    ctx.move(cell_point({38, 60}));
    CHECK(map_changed(ctx) > 0);
    CHECK(price_cell_inked(ctx));
    CHECK(ctx.at(kPriceX - 8, kPriceY + 2) == kWhite);  // the other cells blank
    ctx.click(cell_point({38, 60}));
    CHECK(ctx.issued.empty());  // a click with a non-zero status code does nothing
    CHECK(ctx.messages.empty());
    ctx.click(kRemove);
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGreen);
    CHECK(app::tools::tool_mode(3) == 1);
    ctx.click(kBuild);
    ctx.click(cell_point({38, 60}), ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("station tool: a click on a valid site issues station_tool and builds what the command builds",
          "[app][tools][g2b]") {
    StationContext ctx;
    lay_station_track(ctx.world, kSite);
    open_fresh(ctx, "tool_station", 1);
    ctx.move(cell_point(kSite));
    // A valid position: the price (a units cell '0' last), no dash.
    bool digits = false;
    for (std::int32_t x = 24; x < kPriceX; x += 8) {
        digits = digits || ctx.at(x, kPriceY + 2) == kInk;
    }
    CHECK(digits);
    ctx.click(cell_point(kSite));
    REQUIRE(ctx.issued.size() == 1);
    const auto* st = std::get_if<cmd::StationTool>(&ctx.issued.front());
    REQUIRE(st != nullptr);
    CHECK(cmd::to_string(*st) ==
          cmd::to_string(cmd::StationTool{.bus = 0, .type = 1, .remove = 0, .x = 40, .ys = 38, .view_level = 15}));
    sim::test::BuildWorld direct;
    direct.state.cash = 100'000'000;
    lay_station_track(direct, kSite);
    cmd::Controls controls;
    const cmd::Result r = cmd::apply(
        *st,
        {.state = &direct.state, .rules = &direct.rules, .net = &direct.net, .city = &direct.c, .controls = &controls});
    REQUIRE(r.ok());
    CHECK(ctx.world.snapshot() == direct.snapshot());
    CHECK(ctx.world.net.stations.active(0));
    REQUIRE(ctx.paints.size() == 1);
    CHECK(ctx.messages.empty());
    // Remove mode on the same cursor removes it again.
    ctx.click(kRemove);
    ctx.click(cell_point(kSite));
    REQUIRE(ctx.issued.size() == 2);
    CHECK(std::get<cmd::StationTool>(ctx.issued.back()).remove == 1);
    CHECK(!ctx.world.net.stations.active(0));
    ctx.click(kBuild);
}

TEST_CASE("station tool: Modern's remove mode takes a station of another selected type, Classic does not (#323)",
          "[app][tools][g2b]") {
    for (const bool modern : {true, false}) {
        StationContext ctx;
        ctx.hover = modern;
        lay_station_track(ctx.world, kSite);
        open_fresh(ctx, "tool_station", 1);
        ctx.click(cell_point(kSite));
        REQUIRE(ctx.world.net.stations.active(0));
        ctx.click(icon(2));  // another type (orientation) is selected
        ctx.click(kRemove);
        ctx.click(cell_point(kSite));
        // Classic: the other orientation's cursor finds no station there, the click is refused and issues nothing.
        REQUIRE(ctx.issued.size() == (modern ? 2U : 1U));
        CHECK(ctx.world.net.stations.active(0) == !modern);
        if (modern) {
            const auto& last = std::get<cmd::StationTool>(ctx.issued.back());
            CHECK(last.remove == 1);
            CHECK(last.type == 1);  // the station's own type, not the selected one
        }
    }
}

TEST_CASE("station tool: a click the cash refuses shows the original's message and changes nothing",
          "[app][tools][g2b]") {
    StationContext ctx;
    lay_station_track(ctx.world, kSite);
    ctx.world.state.cash = 10;
    open_fresh(ctx, "tool_station", 1);
    const auto before = ctx.world.snapshot();
    ctx.click(cell_point(kSite));
    REQUIRE(ctx.issued.size() == 1);
    CHECK(ctx.messages.size() == 1);
    CHECK(ctx.world.snapshot() == before);
    CHECK(ctx.paints.empty());
}

TEST_CASE("station tool with station rails: bare ground shows the total and one click builds rails and station",
          "[app][tools][g2b][rails]") {
    StationContext ctx;
    ctx.rails = true;
    open_fresh(ctx, "tool_station", 1);
    ctx.move(cell_point(kSite));
    // A valid position although no rail is there: the price field shows digits, not the dash.
    bool digits = false;
    for (std::int32_t x = 24; x < kPriceX; x += 8) {
        digits = digits || ctx.at(x, kPriceY + 2) == kInk;
    }
    CHECK(digits);
    const cmd::StationTool want{.bus = 0, .type = 1, .remove = 0, .x = 40, .ys = 38, .view_level = 15, .rails = 1};
    // The total is what the rail tool's drag and the station would book one after the other.
    sim::test::BuildWorld by_hand;
    by_hand.state.cash = 100'000'000;
    cmd::Controls controls;
    const cmd::Target hand{.state = &by_hand.state,
                           .rules = &by_hand.rules,
                           .net = &by_hand.net,
                           .city = &by_hand.c,
                           .controls = &controls};
    const tr::Cell track = by_hand.step(kSite, 7);
    const cmd::Result rails = cmd::apply(
        cmd::TrackDrag{.tool = 0, .x = track.x, .ys = track.y - 6, .view_level = 15, .dir = 5, .steps = 4}, hand);
    REQUIRE(rails.ok());
    REQUIRE(rails.code == 5);  // cells built
    cmd::StationTool plain = want;
    plain.rails = 0;
    const cmd::Result station = cmd::apply(plain, hand);
    REQUIRE(station.ok());
    const cmd::Result total = ctx.check(want);
    REQUIRE(total.ok());
    CHECK(total.amount == rails.amount + station.amount);

    ctx.click(cell_point(kSite));
    REQUIRE(ctx.issued.size() == 1);  // one command: one journal entry, one undo step
    CHECK(cmd::to_string(ctx.issued.front()) == cmd::to_string(cmd::Command{want}));
    CHECK(ctx.world.net.stations.active(0));
    CHECK(ctx.world.snapshot() == by_hand.snapshot());
    CHECK(ctx.messages.empty());
    // Remove mode does not carry the extra.
    ctx.click(kRemove);
    ctx.click(cell_point(kSite));
    REQUIRE(ctx.issued.size() == 2);
    CHECK(std::get<cmd::StationTool>(ctx.issued.back()).rails == 0);
    ctx.click(kBuild);
}

TEST_CASE("station tool with station rails: a refused part refuses the whole click", "[app][tools][g2b][rails]") {
    StationContext ctx;
    ctx.rails = true;
    // Track in the building row: the rails could be laid, the station not (-6).
    const tr::Cell building = ctx.world.step(kSite, 5, 4);
    REQUIRE(ctx.world.net.map.set_track_sprite(building.x, building.y, 3, 0x41));
    open_fresh(ctx, "tool_station", 1);
    const auto before = ctx.world.snapshot();
    ctx.move(cell_point(kSite));
    CHECK(price_cell_inked(ctx));  // the dash
    ctx.click(cell_point(kSite));
    CHECK(ctx.issued.empty());
    CHECK(ctx.world.snapshot() == before);
    // Cash for neither: the click is issued, refused with the original's message, nothing changes.
    REQUIRE(ctx.world.net.map.set_track_sprite(building.x, building.y, 3, tr::kNoSprite));
    ctx.world.state.cash = 10;
    const auto poor = ctx.world.snapshot();
    ctx.click(cell_point(kSite));
    REQUIRE(ctx.issued.size() == 1);
    CHECK(ctx.messages.size() == 1);
    CHECK(ctx.world.snapshot() == poor);
}

TEST_CASE("station tool without station rails (the original): bare ground stays refused", "[app][tools][g2b][rails]") {
    StationContext ctx;
    open_fresh(ctx, "tool_station", 1);
    const auto before = ctx.world.snapshot();
    ctx.move(cell_point(kSite));
    CHECK(price_cell_inked(ctx));
    ctx.click(cell_point(kSite));
    CHECK(ctx.issued.empty());
    CHECK(ctx.world.snapshot() == before);
    // The command without the extra is the original's click.
    CHECK(cmd::apply(cmd::StationTool{.bus = 0, .type = 1, .remove = 0, .x = 40, .ys = 38, .view_level = 15},
                     ctx.target())
              .reason == cmd::Reason::position_refused);
    CHECK(
        cmd::apply(cmd::StationTool{.bus = 0, .type = 1, .x = 40, .ys = 38, .view_level = 15, .rails = 2}, ctx.target())
            .reason == cmd::Reason::invalid_argument);
    CHECK(ctx.world.snapshot() == before);
}

TEST_CASE("bus-stop tool: window 38, one-cell footprint, station_tool with bus = 1", "[app][tools][g2b]") {
    StationContext ctx;
    // Type 3: c = 5, so the road cell is cursor + 5; the road runs along 3 / 7.
    const tr::Cell road{36, 50};
    ctx.world.lay(road, 3, 6, 0x8D);
    const tr::Cell cursor = ctx.world.step(ctx.world.step(road, 3, 2), 1);
    open_fresh(ctx, "tool_bus_stop", 3);
    CHECK(ctx.at(icon(3).x, icon(3).y) == kGreen);
    ctx.move(cell_point(cursor));
    CHECK(map_changed(ctx) > 0);
    ctx.click(cell_point(cursor));
    REQUIRE(ctx.issued.size() == 1);
    const auto& st = std::get<cmd::StationTool>(ctx.issued.front());
    CHECK(st.bus == 1);
    CHECK(st.type == 3);
    CHECK(st.x == cursor.x);
    CHECK(st.ys == cursor.y - 6);
    CHECK(ctx.world.net.bus_stops.active(0));
}

TEST_CASE("station window: a map click on a large station opens window 86; VERGR issues station_stage",
          "[app][windows][g2b]") {
    StationContext ctx;
    lay_station_track(ctx.world, kSite);
    REQUIRE(cmd::apply(cmd::StationTool{.bus = 0, .type = 5, .remove = 0, .x = 40, .ys = 38, .view_level = 15},
                       ctx.target())
                .ok());
    ctx.world.net.stations.set_stat(0, tr::kStatPassengers, 276);
    const render::Point p = cell_point(kSite);
    REQUIRE(ctx.map_click(p));
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"station_window"});
    const std::int32_t y0 = p.y < 198 ? 198 : 16;
    // The name in its grey box, the passengers (2760) in the grey number form, last cell at x + 0xE4.
    CHECK(ctx.at(128 + 0x5A + 2, y0 + 0x0C + 2) == kGrey);
    CHECK(ctx.at(128 + 0xE4, y0 + 0x26 + 2) == kNumberInk);
    CHECK(ctx.at(128 + 0xE4 - 4 * 8, y0 + 0x26 + 2) == kNumberGrey);  // only four digits
    // The prices of VERKL (0: nothing to reduce) and VERGR in the white boxes.
    CHECK(ctx.at(128 + 0x95, y0 + 0x84 + 2) == kInk);
    CHECK(ctx.at(128 + 0x95 - 8, y0 + 0x84 + 2) == kWhite);
    CHECK(ctx.at(128 + 0xEC - 8 * 5, y0 + 0x84 + 2) == kInk);
    // VERKL refused (stage -24): stays open, nothing booked.
    const auto before = ctx.world.snapshot();
    ctx.click({128 + 72 + 40, y0 + 104 + 10});
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::get<cmd::StationStage>(ctx.issued.back()).expand == 0);
    CHECK(ctx.world.snapshot() == before);
    CHECK(!ctx.manager.empty());
    // VERGR: stage 3 applied, the window closes and the map is redrawn.
    ctx.click({128 + 160 + 40, y0 + 104 + 10});
    REQUIRE(ctx.issued.size() == 2);
    CHECK(cmd::to_string(ctx.issued.back()) ==
          cmd::to_string(cmd::Command{cmd::StationStage{.station = 0, .expand = 1, .view_level = 15}}));
    CHECK(ctx.world.net.stations.byte(0, tr::kStationTrack) == 0x75);
    CHECK(ctx.manager.empty());
    CHECK(ctx.map_redraws == 1);
}

TEST_CASE("station window: VERGR over water - silent in the original, Modern refuses with the site message (#141)",
          "[app][windows][g2b]") {
    for (const bool modern : {false, true}) {
        StationContext ctx;
        ctx.modern = modern;
        ctx.world.net.rules.modern_construction = modern;  // the game sets both for a Modern run
        // Rows 2..7 of the station (anchor = cursor kSite + 2 a, rows along c = 7, cells along a = 5 / 1) become water,
        // before the station takes the free cell types of the catalogue.
        const tr::Cell anchor = ctx.world.step(kSite, 5, 2);
        for (int r = 2; r <= 7; ++r) {
            const tr::Cell row = ctx.world.step(anchor, 7, r);
            for (int j = -2; j <= 2; ++j) {
                const tr::Cell c = j < 0 ? ctx.world.step(row, 1, -j) : ctx.world.step(row, 5, j);
                const std::size_t i = tr::MapLayers::index(c.x, c.y);
                ctx.world.net.map.mh[i] = 4;
                ctx.world.net.map.mb[i] = 1;
            }
        }
        ctx.world.net.map.recount();
        lay_station_track(ctx.world, kSite);
        REQUIRE(cmd::apply(cmd::StationTool{.bus = 0, .type = 5, .remove = 0, .x = 40, .ys = 38, .view_level = 15},
                           ctx.target())
                    .ok());
        REQUIRE(ctx.world.net.stations.x(0) == anchor.x);
        REQUIRE(ctx.world.net.stations.y(0) == anchor.y);
        const render::Point p = cell_point(kSite);
        REQUIRE(ctx.map_click(p));
        const std::int32_t y0 = p.y < 198 ? 198 : 16;
        const auto before = ctx.world.snapshot();
        ctx.click({128 + 160 + 40, y0 + 104 + 10});  // VERGR
        REQUIRE(ctx.issued.size() == 1);
        if (!modern) {
            CHECK(ctx.world.net.stations.byte(0, tr::kStationTrack) == 0x75);  // built over the water
            CHECK(ctx.messages.empty());
        } else {
            CHECK(ctx.world.snapshot() == before);
            CHECK(ctx.messages == std::vector<std::string>{"20/57"});
            CHECK(!ctx.manager.empty());  // the window stays open, as for every refused stage
        }
    }
}

TEST_CASE("station window: the name button renames the station with station_rename", "[app][windows][g2b]") {
    StationContext ctx;
    lay_station_track(ctx.world, kSite);
    REQUIRE(cmd::apply(cmd::StationTool{.bus = 0, .type = 5, .remove = 0, .x = 40, .ys = 38, .view_level = 15},
                       ctx.target())
                .ok());
    ctx.world.net.stations.set_byte(0, tr::kStopLastHour, 7);
    const render::Point p = cell_point(kSite);
    REQUIRE(ctx.map_click(p));
    const std::int32_t y0 = p.y < 198 ? 198 : 16;
    ctx.click({128 + 88 + 40, y0 + 11 + 10});  // name button 0x3E8
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"station_window", "text_input"});
    const render::Point at{128 + 16, y0 + 31};
    ctx.click({at.x + 188 + 10, at.y + 96 + 5});  // DEL: the first character goes
    ctx.click({at.x + 188 + 10, at.y + 40 + 5});  // OK
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"station_window"});
    REQUIRE(ctx.issued.size() == 1);
    const auto& rename = std::get<cmd::StationRename>(ctx.issued.back());
    CHECK(rename.bus == 0);
    CHECK(rename.station == 0);
    const std::string name = cmd::name_text(rename.name);
    CHECK(ctx.world.net.stations.byte(0, 0x10) == static_cast<std::uint8_t>(name.front()));
    CHECK(ctx.world.net.stations.byte(0, tr::kStopLastHour) == 0);  // the zero after 17 bytes (quirk)
}

TEST_CASE("station window: window 85 for a small station, window 87 for a bus stop, nothing elsewhere",
          "[app][windows][g2b]") {
    StationContext ctx;
    lay_station_track(ctx.world, kSite);
    REQUIRE(cmd::apply(cmd::StationTool{.bus = 0, .type = 1, .remove = 0, .x = 40, .ys = 38, .view_level = 15},
                       ctx.target())
                .ok());
    CHECK(!ctx.map_click(cell_point({38, 60})));  // bare ground
    REQUIRE(ctx.map_click(cell_point(kSite)));
    const render::Point p = cell_point(kSite);
    const std::int32_t y0 = p.y < 198 ? 198 : 16;
    // Window 85 has no buttons: a click where VERGR would be does nothing.
    ctx.click({128 + 160 + 40, y0 + 104 + 10});
    CHECK(ctx.issued.empty());
    CHECK(!ctx.manager.empty());
    ctx.click(p, ui::Button::right);
    CHECK(ctx.manager.empty());

    const tr::Cell road{36, 56};
    ctx.world.lay(road, 3, 6, 0x8D);
    const tr::Cell cursor = ctx.world.step(ctx.world.step(road, 3, 2), 1);
    REQUIRE(cmd::apply(
                cmd::StationTool{.bus = 1, .type = 3, .remove = 0, .x = cursor.x, .ys = cursor.y - 6, .view_level = 15},
                ctx.target())
                .ok());
    REQUIRE(ctx.map_click(cell_point(cursor)));
    // Window 87: the rank (1) in the second row.
    const std::int32_t yb = cell_point(cursor).y < 198 ? 198 : 16;
    CHECK(ctx.at(128 + 0xE4, yb + 0x39 + 2) == kNumberInk);
    ctx.click(cell_point(cursor), ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("station window: with the larger country station a small station opens window 86 and expands once (#220)",
          "[app][windows][g2b][country]") {
    StationContext ctx;
    ctx.world.net.rules.tweak.larger_country_station = true;
    lay_station_track(ctx.world, kSite);
    REQUIRE(cmd::apply(cmd::StationTool{.bus = 0, .type = 1, .remove = 0, .x = 40, .ys = 38, .view_level = 15},
                       ctx.target())
                .ok());
    const render::Point p = cell_point(kSite);
    const std::int32_t y0 = p.y < 198 ? 198 : 16;
    REQUIRE(ctx.map_click(p));
    // VERGR shows its price (window 86) and runs the one expansion: rows 0..3, platform word 0x0035.
    CHECK(ctx.at(128 + 0xEC - 8 * 5, y0 + 0x84 + 2) == kInk);
    ctx.click({128 + 160 + 40, y0 + 104 + 10});
    REQUIRE(ctx.issued.size() == 1);
    CHECK(std::get<cmd::StationStage>(ctx.issued.back()).expand == 1);
    CHECK(ctx.world.net.stations.byte(0, tr::kStationTrack) == tr::kCountryExpanded);
    CHECK(ctx.manager.empty());
    // Opened again: VERGR has nothing to do (price 0, refused), VERKL takes the expansion back.
    REQUIRE(ctx.map_click(p));
    CHECK(ctx.at(128 + 0xEC - 8 * 5, y0 + 0x84 + 2) == kWhite);
    const auto before = ctx.world.snapshot();
    ctx.click({128 + 160 + 40, y0 + 104 + 10});
    REQUIRE(ctx.issued.size() == 2);
    CHECK(ctx.world.snapshot() == before);
    CHECK(!ctx.manager.empty());
    ctx.click({128 + 72 + 40, y0 + 104 + 10});
    REQUIRE(ctx.issued.size() == 3);
    CHECK(ctx.world.net.stations.byte(0, tr::kStationTrack) == 0x01);
    // The switch off: window 85 again, no buttons.
    ctx.world.net.rules.tweak.larger_country_station = false;
    REQUIRE(ctx.map_click(p));
    ctx.click({128 + 160 + 40, y0 + 104 + 10});
    CHECK(ctx.issued.size() == 3);
}

TEST_CASE("station tool: on a map magnified 2x a click hits the cell under the mouse", "[app][tools][g2b][magnify]") {
    StationContext ctx;
    ctx.magnify = 2;
    const tr::Cell site{36, 30};
    lay_station_track(ctx.world, site);
    open_fresh(ctx, "tool_station", 1);
    ctx.move(cell_point_2x(site));
    ctx.click(cell_point_2x(site));
    REQUIRE(ctx.issued.size() == 1);
    const auto* st = std::get_if<cmd::StationTool>(&ctx.issued.front());
    REQUIRE(st != nullptr);
    CHECK(st->x == site.x);
    CHECK(st->ys == site.y - 6);
}

namespace {

// A plain letter key as the poll sees it (#198: 'q' level down, 'e' level up).
void press_key(StationContext& ctx, char c, int times = 1) {
    for (int i = 0; i < times; ++i) {
        ctx.desk->input().key(ui::KeyInput{.key = ui::Key::character, .ch = c});
        ctx.run();
    }
}

// The five straight rails of the type-1 / type-5 site at level `level` (screen cells as kSite's track row).
void lay_station_track_at(sim::test::BuildWorld& w, tr::Cell cursor, int level) {
    tr::Cell p = w.step(cursor, 7);
    for (int k = 0; k < 5; ++k) {
        REQUIRE(w.net.map.set_track_sprite(p.x, p.y + 2 * (level - 3), level, 0x41));
        p = w.step(p, 5);
    }
}

}  // namespace

TEST_CASE("level keys: Q / E step the view level of the tool's map window, clamped to 0..15 (#198)",
          "[app][tools][g2b][level]") {
    StationContext ctx;
    ctx.modern_ui_on = true;
    open_fresh(ctx, "tool_station", 1);
    ctx.move(cell_point(kSite));
    // At the top already: nothing to do, the map is not drawn again.
    press_key(ctx, 'e');
    CHECK(ctx.level == 15);
    CHECK(ctx.level_redraws == 0);
    press_key(ctx, 'q');
    CHECK(ctx.level == 14);
    CHECK(ctx.level_redraws == 1);
    CHECK(ctx.windows_set == std::vector<int>{0});  // the window the tools pick in
    // The map window was drawn again under the tool window, which keeps its pixels (the green mode button).
    CHECK(ctx.at(kBuild.x - 30, kBuild.y) == kGreen);
    CHECK(ctx.at(200, 400) == StationContext::kRedrawn);
    CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_station"});
    press_key(ctx, 'q', 20);
    CHECK(ctx.level == 0);
    CHECK(ctx.level_redraws == 15);
    press_key(ctx, 'e', 2);
    CHECK(ctx.level == 2);
    CHECK(ctx.issued.empty());
    CHECK(ctx.messages.empty());
}

TEST_CASE("level keys: the player's own keys replace E / Q, the old keys do nothing (#244)",
          "[app][tools][g2b][level][keybindings]") {
    struct Defaults {  // the key table is process-wide
        Defaults() { app::set_key_overrides({}); }
        ~Defaults() { app::set_key_overrides({}); }
    } const defaults;
    app::set_key_overrides({{"level_up", "x"}, {"level_down", "y"}});
    StationContext ctx;
    ctx.modern_ui_on = true;
    open_fresh(ctx, "tool_station", 1);
    ctx.move(cell_point(kSite));
    press_key(ctx, 'y');
    CHECK(ctx.level == 14);
    press_key(ctx, 'q');  // the old keys: no effect
    press_key(ctx, 'e');
    CHECK(ctx.level == 14);
    CHECK(ctx.level_redraws == 1);
    press_key(ctx, 'x');
    CHECK(ctx.level == 15);
    CHECK(ctx.level_redraws == 2);
}

TEST_CASE("level keys: a Classic run keeps the original's keys only (#198)", "[app][tools][g2b][level]") {
    StationContext ctx;
    open_fresh(ctx, "tool_station", 1);
    ctx.move(cell_point(kSite));
    press_key(ctx, 'q', 3);
    press_key(ctx, 'e');
    CHECK(ctx.level == 15);
    CHECK(ctx.level_redraws == 0);
    CHECK(ctx.windows_set.empty());
    CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_station"});
}

TEST_CASE("level keys: the station goes on the track the lowered view level reaches (#198)",
          "[app][tools][g2b][level]") {
    // Rails at the ground level 3 and an elevated line at level 5 over the same screen cells (transport.md 3.8.4b:
    // the level is the highest track piece at or below min(view level, 11)).
    const auto prepare = [](StationContext& ctx) {
        ctx.modern_ui_on = true;
        lay_station_track_at(ctx.world, kSite, 3);
        lay_station_track_at(ctx.world, kSite, 5);
        open_fresh(ctx, "tool_station", 5);
        ctx.move(cell_point(kSite));
    };
    SECTION("view level 15: the elevated line") {
        StationContext ctx;
        prepare(ctx);
        ctx.click(cell_point(kSite));
        REQUIRE(ctx.issued.size() == 1);
        CHECK(std::get<cmd::StationTool>(ctx.issued.front()).view_level == 15);
        REQUIRE(ctx.world.net.stations.active(0));
        CHECK(ctx.world.net.stations.level(0) == 5);
    }
    SECTION("Q down to level 4: the ground line") {
        StationContext ctx;
        prepare(ctx);
        press_key(ctx, 'q', 11);
        REQUIRE(ctx.level == 4);
        ctx.click(cell_point(kSite));
        REQUIRE(ctx.issued.size() == 1);
        CHECK(std::get<cmd::StationTool>(ctx.issued.front()).view_level == 4);
        REQUIRE(ctx.world.net.stations.active(0));
        CHECK(ctx.world.net.stations.level(0) == 3);
    }
}

TEST_CASE("level keys: no level places a station where no track is (the original's rule, #198)",
          "[app][tools][g2b][level]") {
    StationContext ctx;
    ctx.modern_ui_on = true;
    ctx.modern = true;
    open_fresh(ctx, "tool_station", 5);
    const auto before = ctx.world.snapshot();
    ctx.move(cell_point(kSite));
    for (int step = 0; step < 16; ++step) {
        ctx.click(cell_point(kSite));
        CHECK(price_cell_inked(ctx));  // the dash: code -1, no track at or below the view level
        press_key(ctx, 'q');
    }
    CHECK(ctx.level == 0);
    CHECK(ctx.issued.empty());
    CHECK(ctx.world.snapshot() == before);
    for (int level = 0; level <= 15; ++level) {
        for (const int type : {1, 5}) {
            CHECK(cmd::validate(cmd::StationTool{.bus = 0, .type = type, .x = 40, .ys = 38, .view_level = level},
                                ctx.target())
                      .reason == cmd::Reason::position_refused);
        }
    }
}
