// The right panel's map-window windows (ui.md 4.4.1) on synthetic data: positions, the chosen button, when the
// settings reach the game (after the window closed, or at once for the 180-degree view) and the EBENE column.
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../ui/ui_test_support.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/ui/fmt_window.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;
using Settings = app::WindowContext::MapViewSettings;

constexpr std::uint8_t kBack = 0x40;

formats::A4Fmt map_window_fmt() {
    return make_fmt(30, {win(20, 240, 48,
                             {rec('D', {8, 10, 97, 20}, "ANZEIGE"), rec('C', {104, 10, 64, 20}, "NORMAL"),
                              rec('C', {168, 10, 65, 20}, "BREIT")}),
                         win(21, 224, 48,
                             {rec('D', {8, 10, 129, 20}, "ANZEIGE"), rec('C', {144, 10, 23, 20}),
                              rec('C', {166, 10, 23, 20}), rec('C', {192, 10, 23, 20})}),
                         win(22, 96, 176, {rec('d', {8, 10, 80, 20}), rec('P', {35, 35, 9})}),
                         win(27, 352, 40, {rec('D', {8, 10, 336, 20}, "SCHNELLGANG")})});
}

class MapWindowContext final : public app::WindowContext {
public:
    MapWindowContext()
        : font16(make_font(16, "")), font8(make_font(8, "")), fmt(map_window_fmt()), fb({640, 480}, kBack) {
        ui::UiResources res{.fmt = &fmt, .fonts = {&font16, &font16, &font8, &font8}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
    }
    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return nullptr; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    sim::cmd::Result issue(const sim::cmd::Command& /*c*/) override { return {}; }
    void message(int /*speaker*/, int /*dialog*/) override {}
    void own_message(const std::string& /*text*/) override {}
    bool open_window(std::string_view /*name*/) override { return false; }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override {}
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    [[nodiscard]] int panel_window() const override { return window; }
    [[nodiscard]] std::string fast_forward_label() override { return turbo; }
    [[nodiscard]] std::int32_t panel_right_edge(int w) const override { return w == 0 ? 640 : 352; }
    std::optional<Settings> map_view_settings(int /*w*/) override { return settings; }
    void set_map_view_settings(int w, const Settings& s) override {
        applied.push_back(s);
        applied_window = w;
        settings = s;
        // The map is drawn at once: paint the whole screen so a later restore of a stale background shows.
        fb.fill(0x11);
    }

    formats::BitmapFont font16;
    formats::BitmapFont font8;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    int window = 0;
    Settings settings{};
    std::vector<Settings> applied;
    int applied_window = -1;
    std::string turbo;  // Modern fast-forward multiplier (#204), empty = Classic
};

std::unique_ptr<app::GameWindow> make(const char* name) {
    const app::WindowEntry* e = app::find_window(name);
    REQUIRE(e != nullptr);
    return e->make(*e);
}

}  // namespace

TEST_CASE("ANZEIGE (20): left of window 0's panel column, the choice applies after the close",
          "[app][windows][map-windows]") {
    MapWindowContext ctx;
    auto w = make("display_mode");
    REQUIRE(w->open(ctx) == app::Step::keep);
    CHECK(ctx.fb.at({352, 320}) == 0xBB);        // frame corner at (640 - 48 - 240, 320)
    CHECK(ctx.fb.at({352 + 110, 335}) == 0xCB);  // NORMAL is chosen (zoom 1)
    CHECK(ctx.fb.at({352 + 175, 335}) == 0x0B);
    CHECK(w->on_event(ctx, 1001) == app::Step::close);
    CHECK(ctx.applied.empty());
    w->close(ctx);
    REQUIRE(ctx.applied.size() == 1);
    CHECK(ctx.applied[0].zoom == 2);
    CHECK(ctx.fb.at({400, 340}) == 0x11);  // the map is drawn after the window's background came back
}

TEST_CASE("ANZEIGE (20): Esc changes nothing; window 1's button puts it left of the split",
          "[app][windows][map-windows]") {
    MapWindowContext ctx;
    ctx.window = 1;
    auto w = make("display_mode");
    REQUIRE(w->open(ctx) == app::Step::keep);
    CHECK(ctx.fb.at({352 - 48 - 240, 320}) == 0xBB);
    w->close(ctx);
    CHECK(ctx.applied.empty());
    CHECK(ctx.fb.at({100, 330}) == kBack);
}

TEST_CASE("180 degrees (21): each choice turns the map at once, Esc turns it back", "[app][windows][map-windows]") {
    MapWindowContext ctx;
    auto w = make("view_rotate");
    REQUIRE(w->open(ctx) == app::Step::keep);
    const std::int32_t x = 640 - 48 - 224;
    CHECK(ctx.fb.at({x + 150, 335}) == 0xCB);          // up = normal view chosen
    CHECK(w->on_event(ctx, 1002) == app::Step::keep);  // toggle
    REQUIRE(ctx.applied.size() == 1);
    CHECK(ctx.applied[0].rotated);
    CHECK(ctx.fb.at({x + 170, 335}) == 0xCB);  // down chosen in the window drawn again over the turned map
    CHECK(ctx.fb.at({x + 166, 335}) == 0xCB);
    CHECK(ctx.fb.at({x + 150, 335}) == 0x0B);
    CHECK(w->on_event(ctx, 1001) == app::Step::keep);  // already turned: no new picture
    CHECK(ctx.applied.size() == 1);
    w->close(ctx);
    REQUIRE(ctx.applied.size() == 2);
    CHECK_FALSE(ctx.applied[1].rotated);
}

TEST_CASE("EBENE (22): the column, the chosen level and the apply on close", "[app][windows][map-windows]") {
    MapWindowContext ctx;
    auto w = make("view_level");
    REQUIRE(w->open(ctx) == app::Step::keep);
    const std::int32_t x = 640 - 48 - 96;
    const std::int32_t cx = x + 35;
    const std::int32_t cy = 272 + 35;
    CHECK(ctx.fb.at({cx, cy + 4}) == 0xBB);       // column outline
    CHECK(ctx.fb.at({cx + 5, cy + 4}) == 0xCB);   // level 15: green from the top row
    CHECK(ctx.fb.at({cx + 5, cy + 8}) == 0xBB);   // row line
    CHECK(ctx.fb.at({cx - 20, cy + 8}) == 0x0B);  // rule under the height label
    // The row grid: kind 310, ids 0x22C + row.
    const std::vector<const ui::HitTable*> tables{&w->hit_tables().back()};
    const auto hit = ui::hit_test(tables, {cx + 10, cy + 1 + 8 * 3 + 2}, {0, 0});
    REQUIRE(hit);
    CHECK(hit->id == 0x22C + 3);
    CHECK(w->on_event(ctx, 0x22C + 3) == app::Step::keep);  // D = 12
    CHECK(ctx.applied.empty());
    CHECK(ctx.fb.at({cx + 5, cy + 4}) == 0x0B);  // rows above the level grey again
    CHECK(ctx.fb.at({cx + 5, cy + 8 * 3 + 4}) == 0xCB);
    w->close(ctx);
    REQUIRE(ctx.applied.size() == 1);
    CHECK(ctx.applied[0].level == 12);
}

TEST_CASE("EBENE (22): closing without a change does not redraw the map", "[app][windows][map-windows]") {
    MapWindowContext ctx;
    auto w = make("view_level");
    REQUIRE(w->open(ctx) == app::Step::keep);
    CHECK(w->on_event(ctx, 0x22C) == app::Step::keep);  // row 0 = D 15, the level it had
    w->close(ctx);
    CHECK(ctx.applied.empty());
}

TEST_CASE("SCHNELLGANG (27): a non-modal banner at (152, 208)", "[app][windows][map-windows]") {
    MapWindowContext ctx;
    auto w = make("fast_forward_banner");
    REQUIRE(w->open(ctx) == app::Step::keep);
    CHECK_FALSE(w->modal());
    CHECK(ctx.fb.at({152, 208}) == 0xBB);
    CHECK(ctx.fb.at({503, 247}) == 0xBB);
    ctx.fb.fill(0x11);
    w->on_map_redrawn(ctx);
    CHECK(ctx.fb.at({152, 208}) == 0xBB);
    CHECK(ctx.fb.at({300, 252}) == 0x11);  // Classic: no multiplier box
    w->close(ctx);
}

TEST_CASE("SCHNELLGANG (27), Modern (#204): the multiplier box under the banner follows each click",
          "[app][windows][map-windows][turbo]") {
    MapWindowContext ctx;
    ctx.turbo = "X1";
    auto w = make("fast_forward_banner");
    REQUIRE(w->open(ctx) == app::Step::keep);
    CHECK(ctx.fb.at({152, 208}) == 0xBB);
    // 56 x 40 under the banner's middle: (152 + 148, 208 + 44); its D field (8, 10, 40, 20) is white.
    CHECK(ctx.fb.at({300, 252}) == 0xBB);
    CHECK(ctx.fb.at({355, 291}) == 0xBB);
    CHECK(ctx.fb.at({300 + 9, 252 + 11}) == ui::colour::white);
    CHECK(ctx.fb.at({356, 252}) == kBack);
    ctx.turbo = "X1.5";
    ctx.fb.fill(0x11);
    CHECK(w->retrigger(ctx) == app::Step::keep);  // another click: only the box is drawn again
    CHECK(ctx.fb.at({300, 252}) == 0xBB);
    CHECK(ctx.fb.at({152, 208}) == 0x11);
    w->on_map_redrawn(ctx);
    CHECK(ctx.fb.at({152, 208}) == 0xBB);
    CHECK(ctx.fb.at({300, 252}) == 0xBB);
    w->close(ctx);  // both come off: the background saved at the opening is back
    CHECK(ctx.fb.at({300, 252}) == kBack);
    CHECK(ctx.fb.at({152, 208}) == kBack);
}
