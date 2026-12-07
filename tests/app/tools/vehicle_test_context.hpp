#pragma once
// Test fixture of package G3 (vehicle tools and schedules): the synthetic A4.FMT windows 23, 28, 31, 32, 34, 36, 37,
// 39 with the German file's box records (P widgets and I pictures left out, like the remake's renderer does), the
// construction world of the sim tests as transport state, and a WindowContext that runs the issued commands on it.
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <vector>

#include "../../sim/build_test_util.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/render/camera.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::g3test {

using namespace oa4::ui::test;
namespace cmd = sim::cmd;

inline constexpr std::uint8_t kMapFill = 0x33;
inline constexpr std::uint8_t kGrey = 0x0B;
inline constexpr std::uint8_t kGreen = 0xCB;
inline constexpr std::uint8_t kWhite = 0xBF;
inline constexpr std::uint8_t kInk = ui::kNumberBoxForeground;  // digits of the shared number printer
inline const render::Rect kView{32, 16, 448, 432};

inline std::vector<formats::FmtRecord> placement_records(const std::string& title) {
    return {rec('D', {6, 9, 99, 20}, title), rec('E', {6, 157, 99, 20}, ""), rec('C', {6, 342, 99, 20}, "EINRICHTEN"),
            rec('C', {6, 362, 99, 20}, "ENTFERNEN"), rec('D', {6, 382, 99, 20}, "")};
}

inline std::vector<formats::FmtRecord> schedule_records(const std::string& title) {
    return {rec('D', {8, 9, 297, 20}, title),         rec('D', {8, 106, 99, 20}, ""),
            rec('C', {106, 106, 198, 20}, ""),        rec('C', {217, 36, 86, 20}, ""),
            rec('C', {217, 36, 86, 20}, "SPEZIAL"),   rec('C', {217, 78, 86, 20}, "VERL"),
            rec('C', {217, 58, 86, 20}, "LOESCHEN"),  rec('C', {164, 149, 18, 20}, ""),
            rec('C', {187, 149, 18, 20}, ""),         rec('C', {206, 149, 18, 20}, ""),
            rec('C', {231, 149, 18, 20}, ""),         rec('C', {259, 157, 46, 11}, ""),
            rec('C', {259, 169, 46, 11}, ""),         rec('A', {8, 188, 13, 21}, ""),
            rec('C', {8, 188, 13, 21}, ""),           rec('C', {8, 320, 13, 21}, ""),
            rec('d', {312, 9, 256, 20}, " BAHNHOF:"), rec('M', {391, 9, 177, 20}, ""),
            rec('C', {139, 138, 17, 20}, ""),         rec('C', {139, 159, 17, 20}, ""),
            rec('C', {259, 133, 46, 11}, "")};
}

inline formats::A4Fmt g3_fmt() {
    std::vector<formats::FmtRecord> months{rec('d', {8, 9, 289, 20}, " SPEZIAL")};
    for (int m = 0; m < 12; ++m) {
        months.push_back(rec('C', {8 + 24 * m, 34, 25, 19}, ""));
    }
    return make_fmt(
        100,
        {win(19, 240, 136,
             {rec('D', {10, 10, 51, 20}, "EDIT"), rec('C', {188, 40, 38, 20}, ""), rec('C', {188, 68, 38, 20}, ""),
              rec('C', {188, 96, 38, 20}, "")}),
         win(23, 360, 120, {rec('D', {8, 11, 346, 13}, "")}), win(28, 304, 64, months),
         win(31, 112, 412, placement_records("INVENTAR")), win(36, 112, 412, placement_records("FAHRZEUGE")),
         win(32, 528, 352,
             {rec('D', {8, 9, 408, 20}, "ZUGAUSWAHL"), rec('C', {421, 9, 50, 20}, "KAUF"),
              rec('C', {471, 9, 50, 20}, "VERK"), rec('D', {421, 154, 99, 20}, "WAGENANZAHL"),
              rec('C', {421, 173, 25, 20}, "2"), rec('C', {446, 173, 25, 20}, "3"), rec('C', {471, 173, 25, 20}, "4"),
              rec('C', {496, 173, 26, 20}, "5"), rec('D', {421, 196, 99, 19}, ""), rec('C', {421, 216, 99, 20}, ""),
              rec('e', {264, 282, 256, 20}, ""), rec('e', {264, 301, 256, 20}, " KAP"),
              rec('e', {264, 320, 256, 20}, " TARIF")}),
         win(37, 224, 352,
             {rec('D', {8, 9, 104, 20}, "BUSAUSWAHL"), rec('C', {117, 9, 50, 20}, "KAUF"),
              rec('C', {167, 9, 50, 20}, "VERK"), rec('D', {117, 154, 99, 19}, ""), rec('C', {117, 174, 99, 20}, ""),
              rec('e', {8, 282, 208, 20}, ""), rec('e', {8, 301, 208, 20}, " KAP"),
              rec('e', {8, 320, 208, 20}, " TARIF")}),
         win(34, 576, 352, schedule_records("ZUG-FAHRPLAN")), win(39, 576, 352, schedule_records("BUS-FAHRPLAN"))});
}

inline app::VehicleTexts g3_texts() {
    app::VehicleTexts t;
    const std::array<const char*, 7> labels{"TYP:", "KM/H:", "ST:", "PASSAGIERE:", "GUETER:", "KOST:", "ERTRAG:"};
    for (std::size_t i = 0; i < labels.size(); ++i) {
        t.label[i] = labels[i];
    }
    for (std::size_t m = 0; m < t.model_name.size(); ++m) {
        t.model_name[m] = "MODEL" + std::to_string(m);
        t.model_colour[m] = static_cast<std::uint8_t>(0x40 + m);
    }
    t.speed_name = {"NIEDER", "MITTEL", "HOCH  "};
    for (std::size_t s = 0; s < t.state_name.size(); ++s) {
        t.state_name[s] = "STATE" + std::to_string(s);
    }
    return t;
}

class G3Context final : public app::WindowContext {
public:
    G3Context()
        : l16(make_font(16, "KAUF<O>", "0123456789,qrt")),  // q r t: the schedule rows' pass / AV / DP marks
          f8(make_font(8, "")),
          fmt(g3_fmt()),
          fb({640, 480}, kMapFill),
          texts(g3_texts()) {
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
    void redraw_map() override { ++map_redraws; }
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    std::optional<render::MapViewport> map_viewport() override {
        const render::Magnifier m = map_magnifier();
        return render::make_viewport(render::Camera{.cell_x = 30, .cell_y = 20},
                                     m.scale() > 1 ? m.source_rect() : kView);
    }
    render::Magnifier map_magnifier() override { return {kView, magnify}; }
    std::int32_t magnify = 1;  // 2: the map view magnified 2x (render/magnify.hpp)
    void paint_map(render::Rect /*clip*/) override {}
    [[nodiscard]] const app::VehicleTexts& vehicle_texts() const override { return texts; }
    const sim::transport::Network* network() override { return &world.net; }
    [[nodiscard]] bool modern_ui() override { return modern; }
    [[nodiscard]] bool remove_key_held() override { return modern && ctrl; }
    bool modern = false;  // a Modern run (#192), Modern extras (#214, #215)
    bool ctrl = false;    // Ctrl held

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
    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const { return fb.at({x, y}); }

    formats::BitmapFont l16;
    formats::BitmapFont f8;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    sim::test::BuildWorld world;
    cmd::Controls controls;
    app::VehicleTexts texts;
    app::WindowManager manager;
    std::vector<cmd::Command> issued;
    std::vector<std::string> messages;
    int map_redraws = 0;
};

// Runs `commands` on a fresh world with the same set-up and compares every byte a command can change.
template <class Setup>
bool same_state_as_commands(G3Context& ctx, const std::vector<cmd::Command>& commands, Setup&& setup) {
    sim::test::BuildWorld other;
    other.state.cash = 100'000'000;
    setup(other);
    cmd::Controls controls;
    const cmd::Target t{
        .state = &other.state, .rules = &other.rules, .net = &other.net, .city = &other.c, .controls = &controls};
    for (const cmd::Command& c : commands) {
        (void)cmd::apply(c, t);
    }
    return other.snapshot() == ctx.world.snapshot();
}

// The screen point of map cell `cell` at level 3 (the middle of its diamond).
inline render::Point cell_point(sim::transport::Cell cell) {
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
inline render::Point cell_point_2x(sim::transport::Cell cell) {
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

}  // namespace oa4::g3test
