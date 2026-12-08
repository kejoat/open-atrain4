// G11 Spielinfo (docs/spec/ui.md 8.1, 17): windows 5-9 at Classic 640x480 on a synthetic A4.FMT of the original's
// window sizes, with synthetic fonts and a zeroed map (no game data): the menu, the three pages, the vehicle grid,
// the music interruption, the remake's marker and rule buttons, and the BMP export. Pixel values are the palette
// indices read from the captures `local/captures/ui/system/06..15`.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "../../../src/app/src/windows/diagram_text.hpp"
#include "../../../src/app/src/windows/info_menu.hpp"
#include "../../test_tmp.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/bmp_export.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/transport/diagram.hpp"
#include "oa4/world/game_tables.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using namespace oa4::ui::test;

constexpr std::uint8_t kBackground = 0x33;
constexpr std::uint8_t kBody = 0x0F;
constexpr std::uint8_t kLine = 0x0B;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kBlack = 0x00;
constexpr std::uint8_t kInk = 0xBB;
constexpr std::uint8_t kChosen = 0xCB;
constexpr std::uint8_t kYellow = 0xB7;
constexpr std::uint8_t kNoColour = 0xC3;
constexpr std::uint8_t kDark = 0x90;

fs::path write_map(const fs::path& root, bool name_it, std::uint16_t diagram_vehicle) {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    if (name_it) {
        const std::string city = "COMO";
        const std::string company = "AR COMPANY";
        for (std::size_t i = 0; i < city.size(); ++i) {
            av.raw[save::av::name + i] = static_cast<std::uint8_t>(city[i]);
        }
        for (std::size_t i = 0; i < company.size(); ++i) {
            av.raw[0x0E3E + i] = static_cast<std::uint8_t>(company[i]);
        }
    }
    av.set_word(0x131E, diagram_vehicle);  // 6a1a:A28E, the vehicle of the Fahrplaene page
    set.set_av(av, save::AvWriteMode::preserve);
    const fs::path folder = root / "MAP01";
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    return folder;
}

class FakeServices final : public app::SystemServices {
public:
    app::Settings& settings() override { return settings_; }
    void settings_changed() override {}
    void set_speed(int /*speed*/) override {}
    app::SystemUiState& ui_state() override { return state; }
    [[nodiscard]] render::Point menu_window_position(std::uint16_t item, render::Size size) const override {
        return item == 0 ? render::Point{(640 - size.w) / 2, (480 - size.h) / 2} : render::Point{240, 100};
    }
    void cover_system_menu() override { ++menu_closed; }
    void request_quit() override {}
    void open_info_tool(int tool) override { tools.push_back(tool); }

    app::Settings settings_{};
    app::SystemUiState state{};
    int menu_closed = 0;
    std::vector<int> tools;
};

class FakeAudio final : public app::audio::AudioService {
public:
    bool play_clip(std::string_view /*name*/) override { return false; }
    void play_music(int /*n*/) override {}
    void interrupt_music(int n) override { events.push_back("interrupt " + std::to_string(n)); }
    void restore_music() override { events.emplace_back("restore"); }
    void speak_number(std::uint32_t /*value*/) override {}
    void stop_clips() override {}
    [[nodiscard]] bool clip_playing() const override { return false; }
    std::vector<std::string> events;
};

std::vector<formats::FmtRecord> page_records(std::vector<formats::FmtRecord> extra) {
    std::vector<formats::FmtRecord> r{rec('D', {8, 12, 124, 20}, "TITLE"), rec('D', {204, 12, 112, 20}, "LABEL")};
    for (auto& e : extra) {
        r.push_back(std::move(e));
    }
    return r;
}

class Context final : public app::WindowContext {
public:
    explicit Context(app::GameSession* s, const fs::path& export_folder)
        : big(make_font(16, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-:_ ")),
          small(make_font(8, "0123456789", "", formats::FontVariant::small)),
          fmt(make_fmt(100,
                       {win(5, 144, 96,
                            {rec('D', {8, 9, 128, 13}, "INFO"), rec('B', {8, 28, 128, 18}, "GESAMTPLAN"),
                             rec('B', {8, 47, 128, 18}, "LINIEN"), rec('B', {8, 66, 128, 18}, "FAHRPLAENE")}),
                        win(6, 560, 316,
                            page_records({rec('C', {315, 12, 69, 20}, " 1/8"), rec('C', {384, 12, 70, 20}, " 1/4")})),
                        win(7, 560, 316,
                            page_records({rec('C', {315, 12, 69, 20}, "ZUEGE"), rec('C', {384, 12, 70, 20}, "BUSSE"),
                                          rec('C', {460, 12, 92, 20}, "BMP-ABZUG")})),
                        win(8, 560, 352,
                            page_records({rec('C', {460, 12, 92, 20}, "BMP-ABZUG"), rec('C', {12, 48, 13, 21}, ""),
                                          rec('C', {12, 315, 13, 21}, "")})),
                        win(9, 560, 36, {rec('D', {8, 10, 98, 20}, "STADT")}),
                        win(29, 153, 80,
                            {rec('D', {8, 10, 51, 20}, "NAME"), rec('C', {60, 10, 84, 20}, ""),
                             rec('B', {8, 34, 67, 20}, "OK"), rec('B', {75, 34, 68, 20}, "NO")}),
                        win(92, 432, 40, {rec('D', {24, 10, 384, 20}, "ERROR")})})),
          fb({640, 480}, kBackground),
          game(s),
          export_folder_(export_folder) {
        const ui::UiResources res{.fmt = &fmt, .fonts = {&big, &big, &small, &small}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
        tables.satellite.thumb_step = {12, 4, 2};  // a valid table: SatelliteMap rejects a zero thumb step
    }

    ui::Desktop& desktop() override { return *desk; }
    [[nodiscard]] bool modern_ui() override { return modern; }
    app::GameSession* session() override { return game; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    sim::cmd::Result issue(const sim::cmd::Command& /*c*/) override { return {}; }
    void message(int /*speaker*/, int /*dialog*/) override {}
    void own_message(const std::string& /*text*/) override {}
    bool open_window(std::string_view name) override {
        const app::WindowEntry* e = app::find_window(name);
        return e != nullptr && manager != nullptr && manager->open(*this, *e);
    }
    void open_legacy(app::LegacyWindow w) override { legacy.push_back(w); }
    void redraw_map() override {}
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    app::SystemServices* system() override { return &services; }
    app::audio::AudioService* audio() override { return &sound; }
    [[nodiscard]] const world::GameTables* game_tables() const override { return with_tables ? &tables : nullptr; }
    [[nodiscard]] fs::path export_dir() const override { return export_folder_; }
    const formats::Palette* screen_palette() override { return with_palette ? &palette : nullptr; }
    // The overview's off-screen bands: every pixel of the redraw rectangle gets (x / 4 + y / 4) mod 256, so the
    // shrunk picture shows where each destination pixel was taken from.
    bool render_map(render::Framebuffer8& out, const render::MapViewport& view,
                    const render::MapViewState& state) override {
        views.push_back(view);
        meshes.push_back(state.mesh);
        for (std::int32_t y = view.redraw.y; y < view.redraw.y + view.redraw.h; ++y) {
            for (std::int32_t x = view.redraw.x; x < view.redraw.x + view.redraw.w; ++x) {
                out.put({x, y}, static_cast<std::uint8_t>((x / 4 + y / 4) & 0xFF));
            }
        }
        return true;
    }

    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const { return fb.at({x, y}); }
    void click(render::Point p, ui::Button b = ui::Button::left) {
        desk->input().mouse_move(p);
        desk->input().mouse_button(b, true);
        desk->input().mouse_button(b, false);
        manager->update(*this);
    }
    void escape() {
        desk->input().key({.key = ui::Key::escape});
        manager->update(*this);
    }

    formats::BitmapFont big;
    formats::BitmapFont small;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    app::GameSession* game;
    app::WindowManager* manager = nullptr;
    FakeServices services;
    FakeAudio sound;
    world::GameTables tables;
    bool with_tables = true;
    bool modern = false;
    bool with_palette = false;
    formats::Palette palette{};
    std::vector<render::MapViewport> views;
    std::vector<int> meshes;
    std::vector<app::LegacyWindow> legacy;

private:
    fs::path export_folder_;
};

struct Rig {
    explicit Rig(const char* name, bool modified = false, bool named = true, std::uint16_t diagram_vehicle = 0)
        : root(oa4::test::unique_root("oa4-game-info-test") / name) {
        fs::remove_all(root);
        fs::create_directories(root);
        sim::RuleOptions rules;
        rules.fix.saturating_cash = modified;
        session = app::GameSession::new_game(write_map(root, named, diagram_vehicle), 1, nullptr, rules);
        ctx = std::make_unique<Context>(session.get(), root / "export");
        ctx->manager = &wm;
    }
    // Opens Spielinfo and returns whether it stayed open.
    bool open_info() {
        const app::WindowEntry* e = app::find_window("info");
        REQUIRE(e != nullptr);
        return wm.open(*ctx, *e);
    }
    // Window 5 at (240, 100): the three buttons start at y 128, 147, 166 (x 248..375).
    void choose(int row) { ctx->click({260, 100 + 28 + 19 * row + 5}); }

    fs::path root;
    std::unique_ptr<app::GameSession> session;
    app::WindowManager wm;
    std::unique_ptr<Context> ctx;
};

}  // namespace

TEST_CASE("Spielinfo: window 5 alone (no strip below it), music track 7 and the way back", "[app][ui][g11]") {
    Rig rig("menu", true);
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    CHECK(rig.wm.modal_open());
    CHECK(ctx.services.menu_closed == 1);
    CHECK(ctx.sound.events == std::vector<std::string>{"interrupt 7"});
    CHECK(ctx.at(248 + 2, 100 + 28 + 2) == kLine);  // the original's buttons are there
    for (const render::Point p : {render::Point{248, 196 + 8}, {248 + 2, 196 + 28 + 2}, {240 + 143, 196 + 75}}) {
        CHECK(ctx.at(p.x, p.y) == kBackground);  // no marker, no PATCHES / SPIELREGELN, no frame (#92, #111)
    }
    ctx.click({260, 196 + 28 + 5});  // where PATCHES used to be
    CHECK(rig.wm.modal_open());
    CHECK(ctx.legacy.empty());

    rig.wm.close_top(ctx);
    CHECK(ctx.sound.events == std::vector<std::string>{"interrupt 7", "restore"});
    CHECK(ctx.at(240 + 5, 100 + 5) == kBackground);  // window 5 is gone
}

TEST_CASE("Spielinfo: Gesamtplan frame, scale buttons, thumb and the shrunk map bands (4b7c:015e)", "[app][ui][g11]") {
    Rig rig("overview");
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    rig.choose(0);
    // Hatch 544 x 256 from (40, 136), 0x0B lines every 4 px, frames to y 392 and 403.
    CHECK(ctx.at(40, 136) == kLine);
    CHECK(ctx.at(41, 137) == kBody);
    CHECK(ctx.at(44, 137) == kLine);
    CHECK(ctx.at(45, 140) == kLine);
    CHECK(ctx.at(583, 300) == kLine);
    CHECK(ctx.at(300, 403) == kLine);
    // 1/4 first: the thumb, 284 wide, at the left end of the bar (0xBF framed 0x90), the rest of the bar 0x0F.
    CHECK(ctx.at(32 + 384 + 5, 96 + 12 + 10) == kChosen);
    CHECK(ctx.at(41, 393) == kDark);
    CHECK(ctx.at(60, 397) == kWhite);
    CHECK(ctx.at(324, 397) == kDark);
    CHECK(ctx.at(325, 397) == kBody);
    // The bands as the oracle traced them: 4 x 6 full-size redraws of (0, 480) 640 x 176 (the last 192 wide), camera
    // (1 + 20 k, -59 + 22 j), origin (32, 16), no mesh; shrunk to (48 + 160 k, 144 + 44 j), clip from y 146.
    REQUIRE(ctx.views.size() == 24);
    CHECK(ctx.views[0].cell_x == 1);
    CHECK(ctx.views[0].cell_y == -59);
    CHECK(ctx.views[0].zoom == 1);
    CHECK(ctx.views[0].origin == render::Point{32, 16});
    CHECK(ctx.views[0].redraw == render::Rect{0, 480, 640, 176});
    CHECK(ctx.views[5].cell_y == 51);
    CHECK(ctx.views[23].cell_x == 61);
    CHECK(ctx.views[23].redraw == render::Rect{0, 480, 192, 176});
    CHECK(ctx.meshes[0] == 0);
    // Destination (48 + c, 146 + r) of band 0 strip 0 = source (4 c, 480 + 4 (r + 2)).
    CHECK(ctx.at(48, 146) == static_cast<std::uint8_t>(0 + (480 + 8) / 4));
    CHECK(ctx.at(48 + 10, 146 + 3) == static_cast<std::uint8_t>(10 + (480 + 20) / 4));
    CHECK(ctx.at(48, 145) == kLine);  // clipped: the hatch stays
    // 1/8: half size, 8 x 6 bands of (32, 480) 256 x 88, camera (1 + 16 k, -119 + 22 j), into (64 + 64 k, 204 + 22 j).
    ctx.views.clear();
    // The original redraws the map but leaves the green mark on the scale the page opened with (headless capture
    // 2026-12-06); reopened, the page marks 1/8.
    ctx.click({32 + 315 + 5, 96 + 12 + 10});
    CHECK(ctx.at(32 + 315 + 5, 96 + 12 + 10) == kLine);
    CHECK(ctx.at(32 + 384 + 5, 96 + 12 + 10) == kChosen);
    CHECK(ctx.at(41, 393) == kDark);
    CHECK(ctx.at(41 + 300, 397) == kWhite);  // the whole bar is white
    REQUIRE(ctx.views.size() == 48);
    CHECK(ctx.views[0].zoom == 2);
    CHECK(ctx.views[0].cell_y == -119);
    CHECK(ctx.views[0].redraw == render::Rect{32, 480, 256, 88});
    CHECK(ctx.views[47].cell_x == 113);
    CHECK(ctx.views[47].redraw == render::Rect{32, 480, 224, 88});
    CHECK(ctx.at(64 + 5, 204 + 2) == static_cast<std::uint8_t>((32 + 20) / 4 + (480 + 8) / 4));
    CHECK(ctx.at(63, 210) != ctx.at(64, 210));  // left of the clip
    ctx.escape();                               // back to window 5
    ctx.views.clear();
    rig.choose(0);
    CHECK(ctx.at(32 + 315 + 5, 96 + 12 + 10) == kChosen);
    CHECK(ctx.at(32 + 384 + 5, 96 + 12 + 10) == kLine);
    CHECK(ctx.views.size() == 48);
    // A click on the bar moves the thumb (centre at the click) and the first column follows: (x - 183) * 100 / 431.
    ctx.click({32 + 384 + 5, 96 + 12 + 10});
    ctx.views.clear();
    ctx.click({400, 397});
    REQUIRE_FALSE(ctx.views.empty());
    CHECK(ctx.views[0].cell_x == 1 + (400 - 183) * 100 / 431);
    CHECK(ctx.at(400 - 142, 397) == kDark);  // thumb from x 258
}

TEST_CASE("Spielinfo: the name bar shows the city and the company", "[app][ui][g11]") {
    Rig rig("namebar");
    REQUIRE(rig.open_info());
    rig.choose(0);
    // 'C' and 'A' are solid in the synthetic font: city at (150, 424), company at (441, 424), glyphs from y + 2.
    CHECK(rig.ctx->at(150, 426 + 2) == kInk);
    CHECK(rig.ctx->at(441, 426 + 2) == kInk);
    CHECK(rig.ctx->at(149, 426 + 2) != kInk);
    CHECK(rig.ctx->at(150 + 4 * 8, 426 + 2) != kInk);  // after "COMO"
}

TEST_CASE("Spielinfo: Linien page, ZUEGE / BUSSE and the large satellite cells (3df6:0b4c)", "[app][ui][g11]") {
    Rig rig("lines");
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    rig.choose(1);
    // An empty map: every cell has type 0 -> 0xB2, 4 x 2 pixels from (56, 144) for rows 6..126.
    CHECK(ctx.at(56, 144) == 0xB2);
    CHECK(ctx.at(567, 385) == 0xB2);
    // Odd rows start with 2 pixels of the colour carried from the previous odd row (0 before the first).
    CHECK(ctx.at(56, 146) == 0);
    CHECK(ctx.at(57, 147) == 0);
    CHECK(ctx.at(58, 146) == 0xB2);
    CHECK(ctx.at(56, 150) == 0xB2);   // row 9: carried from row 7's last group
    CHECK(ctx.at(55, 144) == kLine);  // hatch left of the map
    CHECK(ctx.at(56, 386) == kLine);
    CHECK(ctx.at(32 + 315 + 5, 96 + 12 + 10) == kChosen);  // ZUEGE first
    CHECK(ctx.at(41 + 100, 397) == kWhite);                // white bar framed 0x90
    CHECK(ctx.at(41, 393) == kDark);
    ctx.click({32 + 384 + 5, 96 + 12 + 10});
    CHECK(ctx.at(32 + 384 + 5, 96 + 12 + 10) == kChosen);
    CHECK(ctx.at(32 + 315 + 5, 96 + 12 + 10) == kLine);
}

TEST_CASE("Spielinfo: Fahrplaene page, vehicle grid and timetable rows", "[app][ui][g11]") {
    Rig rig("diagram");
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    rig.choose(2);
    // No name bar on this page; the grid: title boxes and 5 x 6 train cells, 5 x 4 bus cells (19 x 15 on 20 x 16).
    CHECK(ctx.at(480 + 2, 144 + 10) == kWhite);
    CHECK(ctx.at(480 + 1, 166 + 14) == kChosen);  // train 1 chosen: green cell
    CHECK(ctx.at(480 + 21, 166 + 14) == kLine);
    CHECK(ctx.at(480 + 1, 268 + 10) == kWhite);  // BUSSE title
    CHECK(ctx.at(480 + 1, 290 + 14) == kLine);
    // Timetable rows: 14 of 19 px from y 165, first column 64..223, the yellow arrow column 281..297.
    CHECK(ctx.at(64 + 150, 165 + 9) == kBody);
    CHECK(ctx.at(281 + 8, 165 + 3) == kYellow);
    CHECK(ctx.at(281 + 8, 165 + 19 * 13 + 3) == kYellow);
    // Choose train 5 (cell 4 of the first row): the green mark moves.
    ctx.click({480 + 80 + 5, 166 + 5});
    CHECK(ctx.at(480 + 80 + 1, 166 + 14) == kChosen);
    CHECK(ctx.at(480 + 1, 166 + 14) == kLine);
    // Bus 3 (third cell of the bus grid).
    ctx.click({480 + 40 + 5, 290 + 5});
    CHECK(ctx.at(480 + 40 + 1, 290 + 14) == kChosen);
    CHECK(ctx.at(480 + 80 + 1, 166 + 14) == kLine);
}

TEST_CASE("Spielinfo: Fahrplaene starts at the vehicle of AV 0x131E and keeps the choice in the game",
          "[app][ui][g11]") {
    Rig rig("diagram_vehicle", false, true, 15);  // PLAN COMO's AV.DAT holds 15: TRAIN 16 (capture system/13)
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    rig.choose(2);
    CHECK(ctx.at(480 + 1, 166 + 16 * 3 + 14) == kChosen);  // cell 16: first column, fourth row
    CHECK(ctx.at(480 + 1, 166 + 14) == kLine);
    // Bus 2: stored at once (4a2b:0bf9), so Esc and a new open show it again.
    ctx.click({480 + 20 + 5, 290 + 5});
    CHECK(rig.session->diagram_vehicle() == 31);
    ctx.escape();
    rig.choose(2);
    CHECK(ctx.at(480 + 20 + 1, 290 + 14) == kChosen);
    CHECK(ctx.at(480 + 1, 166 + 16 * 3 + 14) == kLine);
    // And the next save writes it.
    const fs::path folder = rig.root / "SAV01";
    REQUIRE(rig.session->save(folder).ok());
    std::ifstream in(folder / "AV.DAT", std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    REQUIRE(raw.size() == save::kAvSize);
    CHECK(static_cast<std::uint8_t>(raw[0x131E]) == 31);
    CHECK(raw[0x131F] == 0);
}

TEST_CASE("Spielinfo: an empty slot shows the speed class as a dash on colour 8", "[app][ui][g11]") {
    Rig rig("diagram_empty");
    Context& ctx = *rig.ctx;
    ctx.big = make_font(16, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-:_");  // a blank space glyph shows the box colour
    REQUIRE(rig.open_info());
    rig.choose(2);
    // 4a2b:0860: "     -" as inverse cells at (424, 112), box colour 8 (the magenta box of capture system/14).
    CHECK(ctx.at(424, 112) == 0x08);
    CHECK(ctx.at(424 + 39, 112 + 13) == 0x08);
    CHECK(ctx.at(424 + 40, 112) == kBlack);  // the dash cell (a solid glyph here)
    CHECK(ctx.at(424 + 48, 112) != 0x08);
    // No black end-of-list bar for an empty slot: the first row stays grey.
    CHECK(ctx.at(64 + 150, 165 + 9) == kBody);
}

TEST_CASE("Spielinfo: the wheel is taken by the Fahrplaene page only", "[app][ui][g11][wheel]") {
    Rig rig("wheel");
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    CHECK(rig.wm.wheel(ctx, -1, {300, 200}));  // the menu: nothing to scroll, stays open
    CHECK(rig.wm.modal_open());
    rig.choose(2);
    CHECK(rig.wm.wheel(ctx, -3, {300, 200}));  // timetable down (no vehicle bought: stays on row 0)
    CHECK(rig.wm.wheel(ctx, 3, {300, 200}));
    CHECK(rig.wm.modal_open());
    CHECK(ctx.at(281 + 8, 165 + 3) == kYellow);
}

TEST_CASE("Spielinfo: Esc on a page returns to window 5, Esc there closes and restores the music", "[app][ui][g11]") {
    Rig rig("escape");
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    rig.choose(1);
    CHECK(ctx.at(56, 144) == 0xB2);
    ctx.escape();
    CHECK(rig.wm.modal_open());
    CHECK(ctx.at(56, 144) == kBackground);                               // page gone
    CHECK(ctx.at(248 + 2, 100 + 28 + 2) == kLine);                       // window 5 is back
    CHECK(ctx.sound.events == std::vector<std::string>{"interrupt 7"});  // the music runs on
    ctx.escape();
    CHECK_FALSE(rig.wm.modal_open());
    CHECK(ctx.sound.events == std::vector<std::string>{"interrupt 7", "restore"});
    CHECK(ctx.at(248 + 2, 100 + 28 + 2) == kBackground);
}

TEST_CASE("Spielinfo: BMP-ABZUG writes the whole page as the original's BMP (4ccc:0324)", "[app][ui][g11]") {
    Rig rig("bmp");
    Context& ctx = *rig.ctx;
    ctx.with_palette = true;
    ctx.palette.colors[0xB2] = {formats::expand_6bit(10), formats::expand_6bit(20), formats::expand_6bit(30)};
    REQUIRE(rig.open_info());
    rig.choose(1);
    ctx.click({32 + 460 + 5, 96 + 12 + 10});  // BMP-ABZUG: window 29 at (440, 16)
    REQUIRE(rig.wm.names().size() == 2);
    CHECK(ctx.at(440 + 1, 16 + 1) != kBackground);  // drawn there
    ctx.click({440 + 8 + 3, 16 + 34 + 3});          // OK
    const fs::path file = rig.root / "export" / "A4.BMP";
    REQUIRE(fs::exists(file));
    CHECK(fs::file_size(file) == 0x436 + 560 * 352);
    std::ifstream in(file, std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto u8 = [&raw](std::size_t i) { return static_cast<std::uint8_t>(raw.at(i)); };
    CHECK(u8(0) == 'B');
    CHECK(u8(14 + 4) == 0x30);                 // width 560 = 0x230
    CHECK(u8(0x36 + 4 * 0xB2) == 30 * 4 + 2);  // blue, green, red of entry 0xB2 as 4 v + 2
    CHECK(u8(0x36 + 4 * 0xB2 + 2) == 10 * 4 + 2);
    // The last file row is the page's top row (96); the first is its bottom row (447).
    CHECK(u8(0x436 + 351 * 560 + (56 - 32)) == ctx.at(56, 96));
    CHECK(u8(0x436 + (447 - 144) * 560 + (56 - 32)) == ctx.at(56, 144));
    CHECK(rig.wm.names().size() == 2);       // window 29 stays for another name (4ccc:0324)
    ctx.click({440 + 75 + 3, 16 + 34 + 3});  // ABBRECHEN
    CHECK(rig.wm.names().size() == 1);       // back on the page
}

TEST_CASE("Spielinfo: without the tables or a game the pages draw their frames only", "[app][ui][g11]") {
    Rig rig("no_tables");
    rig.ctx->with_tables = false;
    REQUIRE(rig.open_info());
    rig.choose(0);
    CHECK(rig.ctx->at(40, 136) == kLine);
    CHECK(rig.ctx->at(48 + 1, 144 + 1) != kNoColour);  // no map picture
    rig.ctx->escape();
    rig.ctx->escape();
    CHECK_FALSE(rig.wm.modal_open());
}

TEST_CASE("BMP export: header, palette and rows as 4ccc:0040 writes them", "[app][ui][g11]") {
    render::Framebuffer8 fb({8, 4}, 0);
    for (std::int32_t y = 0; y < 4; ++y) {
        for (std::int32_t x = 0; x < 8; ++x) {
            fb.put({x, y}, static_cast<std::uint8_t>(16 * y + x));
        }
    }
    formats::Palette pal{};
    pal.colors[1] = {formats::expand_6bit(63), formats::expand_6bit(0), formats::expand_6bit(1)};
    pal.colors[2] = {0x81, 0x40, 0x07};  // not a widened 6-bit value: taken >> 2
    const std::vector<std::uint8_t> b = app::encode_bmp(fb, {1, 1, 3, 2}, pal);  // odd width: no row padding
    REQUIRE(b.size() == 0x436 + 6);
    const auto u32 = [&b](std::size_t i) {
        return static_cast<std::uint32_t>(b[i] | (b[i + 1] << 8U) | (b[i + 2] << 16U) | (b[i + 3] << 24U));
    };
    CHECK(b[0] == 'B');
    CHECK(b[1] == 'M');
    CHECK(u32(2) == 0x436 + 6);
    CHECK(u32(6) == 0);
    CHECK(u32(10) == 0x436);
    CHECK(u32(14) == 40);
    CHECK(u32(18) == 3);
    CHECK(u32(22) == 2);
    CHECK((b[26] | (b[27] << 8U)) == 1);
    CHECK((b[28] | (b[29] << 8U)) == 8);
    CHECK(u32(30) == 0);
    CHECK(u32(34) == 6);
    CHECK(u32(38) == 0);
    CHECK(u32(42) == 0);
    CHECK(u32(46) == 0);
    CHECK(u32(50) == 0);
    // Entry 0 black: 2, 2, 2, 0; entry 1: B = 1*4+2, G = 2, R = 63*4+2; entry 2: (7>>2)*4+2, (0x40>>2)*4+2,
    // (0x81>>2)*4+2.
    CHECK(std::vector<std::uint8_t>(b.begin() + 54, b.begin() + 66) ==
          std::vector<std::uint8_t>{2, 2, 2, 0, 6, 2, 254, 0, 6, 66, 130, 0});
    // Bottom row first: (1..3, 2) then (1..3, 1).
    CHECK(std::vector<std::uint8_t>(b.begin() + 0x436, b.end()) == std::vector<std::uint8_t>{33, 34, 35, 17, 18, 19});
}

TEST_CASE("BMP export: the file name of 4ccc:05fc", "[app][ui][g11]") {
    CHECK(app::bmp_file_stem("A4") == "A4");
    CHECK(app::bmp_file_stem("MY MAP.X") == "MY@MAP@X");
    CHECK(app::bmp_file_stem("A/B") == "A@B");
    CHECK(app::bmp_file_stem("ABCDEFGHIJK") == "ABCDEFGHI");
}

// Formatting of the timetable as the oracle drew it (ui.md 17.3; Berlin, train 1: "KI21000 HOCH", "10:00",
// one-hour arrows).
TEST_CASE("Spielinfo: timetable texts (4a2b:0860, 0f94, 28ad:08a2)", "[app][ui][g11]") {
    namespace dt = app::diagram_text;
    CHECK(dt::model_type("KI 21000") == "KI21000");
    CHECK(dt::model_type("ABpCD") == "AB     ");
    CHECK(dt::model_type("A B C D E F") == "ABCD   ");  // only 8 characters are read
    CHECK(dt::hour_cells(0) == "00:00");
    CHECK(dt::hour_cells(23) == "23:00");
    CHECK(dt::arrow_kind(0) == 1);
    CHECK(dt::arrow_kind(sim::transport::kDiagramFixedTime) == 2);
    CHECK(dt::arrow_kind(sim::transport::kDiagramOneHour) == 2);
    CHECK(dt::arrow_kind(sim::transport::kDiagramOneHour | sim::transport::kDiagramTurn) == 3);
    CHECK(dt::arrow_kind(sim::transport::kDiagramFirst | sim::transport::kDiagramOneHour) == 4);
    CHECK(dt::name_x(7) == 194 + 23 * 4);  // "TRAIN 1" centred over the 238-pixel box
}

TEST_CASE("INFORMATION menu layout (#314): further buttons in the same style, equal widths when it must grow",
          "[app][ui][i314]") {
    const formats::FmtWindow original = win(5, 144, 96,
                                            {rec('D', {8, 9, 128, 13}, "INFO"), rec('B', {8, 28, 128, 18}, "A"),
                                             rec('B', {8, 47, 128, 18}, "B"), rec('B', {8, 66, 128, 18}, "C")});
    const std::vector<std::string> short_labels{"NACHRICHTEN-LOG", "FAHRZEUGLISTE", "STATIONSLISTE", "VERLAUF"};
    const auto fits = app::info_menu::build(original, short_labels);
    REQUIRE(fits.has_value());
    CHECK(fits->width == 144);  // 15 letters of 8 pixels fit the 128-wide button
    CHECK(fits->height == 96 + 4 * 19);
    std::vector<std::int32_t> ys;
    for (const formats::FmtRecord& r : fits->records) {
        if (r.type == 'B') {
            CHECK(r.numbers[0] == 8);
            CHECK(r.numbers[2] == 128);
            CHECK(r.numbers[3] == 18);
            ys.push_back(r.numbers[1]);
        }
    }
    CHECK(ys == std::vector<std::int32_t>{28, 47, 66, 85, 104, 123, 142});
    // A longer label widens the window and every button, the heading bar too; the pitch stays.
    const auto wide = app::info_menu::build(original, {"A VERY LONG LABEL OF 21", "X", "Y", "Z"});
    REQUIRE(wide.has_value());
    CHECK(wide->width == 144 + (8 * 23 + 8 - 128));
    for (const formats::FmtRecord& r : wide->records) {
        if (r.type == 'B' || r.type == 'D') {
            CHECK(r.numbers[2] == 8 * 23 + 8);
        }
    }
    // Not window 5's shape: nothing built.
    CHECK_FALSE(app::info_menu::build(win(5, 144, 100, {}), short_labels).has_value());
}

TEST_CASE("Spielinfo: Modern window 5 has the log and the lists as further buttons (#314)", "[app][ui][i314]") {
    Rig rig("modern-menu");
    Context& ctx = *rig.ctx;
    ctx.modern = true;
    REQUIRE(rig.open_info());
    // Seven buttons from y 128 on, 19 apart, in the style of the original three.
    for (int row = 0; row < 7; ++row) {
        CHECK(ctx.at(248 + 2, 100 + 28 + 19 * row + 2) == kLine);
    }
    CHECK(ctx.at(248 + 2, 100 + 172 + 2) == kBackground);  // the window ends 172 rows tall
    for (int row = 3; row < 7; ++row) {
        Rig again((std::string("modern-menu-") + std::to_string(row)).c_str());
        again.ctx->modern = true;
        REQUIRE(again.open_info());
        again.choose(row);
        CHECK(again.ctx->services.tools == std::vector<int>{row - 3});
        CHECK_FALSE(again.wm.modal_open());
    }
    // Classic: no fourth button.
    Rig classic("classic-menu");
    REQUIRE(classic.open_info());
    CHECK(classic.ctx->at(248 + 2, 100 + 28 + 19 * 3 + 2) == kBody);  // no button, the window ends at 96
    CHECK(classic.ctx->at(248 + 2, 100 + 96 + 2) == kBackground);
}
