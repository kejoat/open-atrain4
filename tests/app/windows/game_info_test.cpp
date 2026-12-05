// G11 Spielinfo (docs/spec/ui.md 8.1, 17): windows 5-9 at Classic 640x480 on a synthetic A4.FMT of the original's
// window sizes, with synthetic fonts and a zeroed map (no game data): the menu, the three pages, the vehicle grid,
// the music interruption, the remake's marker and rule buttons, and the BMP export. Pixel values are the palette
// indices read from the captures `local/captures/ui/system/06..15`.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "../../test_tmp.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/save/save_set.hpp"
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

fs::path write_map(const fs::path& root, bool name_it) {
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
    void close_system_menu() override { ++menu_closed; }
    void request_quit() override {}

    app::Settings settings_{};
    app::SystemUiState state{};
    int menu_closed = 0;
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
    std::vector<app::LegacyWindow> legacy;

private:
    fs::path export_folder_;
};

struct Rig {
    explicit Rig(const char* name, bool modified = false, bool named = true)
        : root(oa4::test::unique_root("oa4-game-info-test") / name) {
        fs::remove_all(root);
        fs::create_directories(root);
        sim::RuleOptions rules;
        rules.fix.saturating_cash = modified;
        session = app::GameSession::new_game(write_map(root, named), 1, nullptr, rules);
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

TEST_CASE("Spielinfo: window 5 with the remake strip below, music track 7 and the way back", "[app][ui][g11]") {
    Rig rig("menu");
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    CHECK(rig.wm.modal_open());
    CHECK(ctx.services.menu_closed == 1);
    CHECK(ctx.sound.events == std::vector<std::string>{"interrupt 7"});
    // The three buttons of window 5 (B records, grey) and the strip under it: marker field, two rule buttons.
    CHECK(ctx.at(248 + 2, 100 + 28 + 2) == kLine);
    CHECK(ctx.at(248 + 2, 196 + 8 + 8) == kWhite);  // marker: original rules, white field
    CHECK(ctx.at(248, 196 + 8) == kLine);           // its border is grey
    CHECK(ctx.at(248 + 2, 196 + 28 + 2) == kLine);  // PATCHES button
    CHECK(ctx.at(248 + 2, 196 + 50 + 2) == kLine);  // SPIELREGELN button
    CHECK(ctx.at(240 + 143, 196 + 75) == kInk);     // the strip's frame

    rig.wm.close_top(ctx);
    CHECK(ctx.sound.events == std::vector<std::string>{"interrupt 7", "restore"});
    CHECK(ctx.at(248 + 2, 196 + 8 + 8) == kBackground);  // strip restored
    CHECK(ctx.at(240 + 5, 100 + 5) == kBackground);      // and window 5
}

TEST_CASE("Spielinfo: the marker turns yellow for modified rules", "[app][ui][g11]") {
    Rig rig("marker", true);
    REQUIRE(rig.open_info());
    CHECK(rig.ctx->at(248, 196 + 8) == kYellow);
}

TEST_CASE("Spielinfo: PATCHES and SPIELREGELN close it and ask for the rule pages", "[app][ui][g11]") {
    Rig rig("rules");
    REQUIRE(rig.open_info());
    rig.ctx->click({260, 196 + 28 + 5});
    CHECK_FALSE(rig.wm.modal_open());
    REQUIRE(rig.ctx->legacy.size() == 1);
    CHECK(rig.ctx->legacy[0] == app::LegacyWindow::rules_fixes);
    CHECK(rig.ctx->at(260, 196 + 28 + 5) == kBackground);

    Rig tweaks("rules_tweaks");
    REQUIRE(tweaks.open_info());
    tweaks.ctx->click({260, 196 + 50 + 5});
    REQUIRE(tweaks.ctx->legacy.size() == 1);
    CHECK(tweaks.ctx->legacy[0] == app::LegacyWindow::rules_tweaks);
}

TEST_CASE("Spielinfo: Gesamtplan frame, scale buttons, bar and the plan map", "[app][ui][g11]") {
    Rig rig("overview");
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    rig.choose(0);
    // Hatch: lines every 4 px from (40, 136) on the light grey body.
    CHECK(ctx.at(40, 136) == kLine);
    CHECK(ctx.at(41, 137) == kBody);
    CHECK(ctx.at(44, 137) == kLine);
    CHECK(ctx.at(45, 140) == kLine);
    CHECK(ctx.at(583, 300) == kLine);
    CHECK(ctx.at(300, 403) == kLine);
    // Scale 1/4 is chosen at first (green button); the thumb of the bar is about half the track.
    CHECK(ctx.at(32 + 384 + 5, 96 + 12 + 10) == kChosen);
    CHECK(ctx.at(41, 393) == kBlack);
    CHECK(ctx.at(60, 397) == kWhite);
    CHECK(ctx.at(41 + 300, 397) == kBody);
    // Cell (0, 0) is the 8 x 4 block at the view's corner.
    CHECK(ctx.at(48 + 1, 144 + 1) == kNoColour);
    // 1/8: the whole map fits, the bar is one white thumb, the green mark moves.
    ctx.click({32 + 315 + 5, 96 + 12 + 10});
    CHECK(ctx.at(32 + 315 + 5, 96 + 12 + 10) == kChosen);
    CHECK(ctx.at(32 + 384 + 5, 96 + 12 + 10) == kLine);
    CHECK(ctx.at(41 + 300, 397) == kWhite);
    CHECK(ctx.at(48 + 8 + 1, 144 + 1) == kNoColour);  // centred: 8 px padding, 4 x 2 blocks
    CHECK(ctx.at(48 + 1, 144 + 1) != kNoColour);
}

TEST_CASE("Spielinfo: the name bar shows the city and the company", "[app][ui][g11]") {
    Rig rig("namebar");
    REQUIRE(rig.open_info());
    rig.choose(0);
    // 'C' and 'A' are solid in the synthetic font: city at x 32 + 117, company at x 32 + 408, row 412 + 13 + 2.
    CHECK(rig.ctx->at(32 + 117, 412 + 13 + 4) == kInk);
    CHECK(rig.ctx->at(32 + 408, 412 + 13 + 4) == kInk);
    CHECK(rig.ctx->at(32 + 117 + 4 * 8, 412 + 13 + 4) != kInk);  // after "COMO"
}

TEST_CASE("Spielinfo: Linien page, ZUEGE / BUSSE and the black map", "[app][ui][g11]") {
    Rig rig("lines");
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    rig.choose(1);
    CHECK(ctx.at(56, 144) == kBlack);
    CHECK(ctx.at(567, 385) == kBlack);
    CHECK(ctx.at(55, 144) == kLine);  // hatch left of the black area
    CHECK(ctx.at(56, 386) == kLine);
    CHECK(ctx.at(32 + 315 + 5, 96 + 12 + 10) == kChosen);  // ZUEGE first
    CHECK(ctx.at(41 + 100, 397) == kWhite);                // the whole map fits: one white thumb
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
    CHECK(ctx.at(56, 144) == kBlack);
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

TEST_CASE("Spielinfo: BMP-ABZUG writes the map area as an 8-bit BMP", "[app][ui][g11]") {
    Rig rig("bmp");
    Context& ctx = *rig.ctx;
    REQUIRE(rig.open_info());
    rig.choose(1);
    ctx.click({32 + 460 + 5, 96 + 12 + 10});  // BMP-ABZUG: opens window 29 (name field, OK, NO)
    REQUIRE(rig.wm.names().size() == 2);
    ctx.click({243 + 8 + 3, 200 + 34 + 3});  // OK
    const fs::path file = rig.root / "export" / "A4.BMP";
    REQUIRE(fs::exists(file));
    CHECK(fs::file_size(file) == 14 + 40 + 1024 + 512 * 242);
    std::ifstream in(file, std::ios::binary);
    std::string head(2, '\0');
    in.read(head.data(), 2);
    CHECK(head == "BM");
    CHECK(rig.wm.names().size() == 1);  // back on the page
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
