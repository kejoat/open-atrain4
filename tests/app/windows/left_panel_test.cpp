// Left panel sub-menus (docs/roadmap/game-ui.md G1, ui.md 9) on synthetic pictures at Classic 640x480: drawing, hover,
// toggling and the tool events 0x100 + k of every grid cell.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../ui/ui_test_support.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/ui/map_frame.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;

constexpr std::uint8_t kGrey = 0x0B;  // the original's button grey: style 2 hover turns it yellow

class Panels final : public app::WindowContext {
public:
    explicit Panels(std::uint8_t b_value = 0x20)
        : font(make_font(16, "ABC")), fmt(make_fmt(4, {})), fb({640, 480}, 0x33) {
        pictures.add("MENUC1A.256", 32, 216, 1);
        pictures.add("MENUC1B.256", 128, 216, b_value);
        pictures.add("MENUC3A.256", 32, 216, 3);
        pictures.add("MENUC3B.256", 128, 216, b_value);
        pictures.add("MENUC4A.256", 32, 216, 5);
        pictures.add("MENUC4B.256", 128, 216, static_cast<std::uint8_t>(b_value + 1));
        pictures.add("MENUQK.256", 32, 432, 7);
        ui::UiResources res{.fmt = &fmt, .fonts = {&font, &font, &font, &font}, .pictures = &pictures};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->show_cursor();  // hover highlights only show with the cursor on
        // The map screen's own left buttons (DS:0x3102), polled after the windows' tables like GameApp does.
        base.push_back({ui::make_box(ui::kHitAbsolute, 0x80, 2, 16, 15, 230, 11),
                        ui::make_box(ui::kHitAbsolute, 0x82, 2, 232, 15, 335, 11),
                        ui::make_box(ui::kHitAbsolute, 0x83, 2, 337, 15, 447, 11), ui::HitEntry{}});
    }

    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return nullptr; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    sim::cmd::Result issue(const sim::cmd::Command& /*c*/) override { return {}; }
    void message(int /*speaker*/, int /*dialog*/) override {}
    void own_message(const std::string& text) override { messages.push_back(text); }
    bool open_window(std::string_view name) override {
        opened.emplace_back(name);
        const app::WindowEntry* e = app::find_window(name);
        return e != nullptr && manager.open(*this, *e);
    }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override { ++map_redraws; }
    void view_bounds_changed() override { ++bounds_changes; }
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    [[nodiscard]] bool full_edge_hits() const override { return full_edge; }
    [[nodiscard]] bool demolish_tool() override { return demolish; }
    bool demolish = false;  // Modern: the demolish tool's entries (#81); Classic without

    // The map screen's poll (game_app.cpp): windows' tables first, then the base tables; a code goes to the window
    // that reports it, else to the dispatch (the registry opens the sub-menu of the toggle buttons).
    std::uint16_t pump() {
        std::vector<const ui::HitTable*> tables;
        manager.collect_tables(tables);
        for (const ui::HitTable& t : base) {
            tables.push_back(&t);
        }
        const ui::PollResult r = desk->poll({.tables = tables});
        if (r.code != 0 && !manager.offer(*this, r.code)) {
            for (const app::Trigger trigger : {app::Trigger::left_panel, app::Trigger::tool}) {
                if (const app::WindowEntry* e = app::find_window(trigger, r.code)) {
                    manager.open(*this, *e);
                    break;
                }
            }
        }
        return r.code;
    }

    std::uint16_t click(render::Point p) {
        desk->input().mouse_move(p);
        desk->input().mouse_button(ui::Button::left, true);
        desk->input().mouse_button(ui::Button::left, false);
        return pump();
    }

    void hover(render::Point p) {
        desk->input().mouse_move(p);
        pump();
    }

    void open(std::string_view name) { REQUIRE(manager.open(*this, *app::find_window(name))); }
    [[nodiscard]] std::uint8_t px(std::int32_t x, std::int32_t y) const { return fb.at({x, y}); }

    formats::BitmapFont font;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    FakePictures pictures;
    std::unique_ptr<ui::Desktop> desk;
    app::WindowManager manager;
    std::vector<ui::HitTable> base;
    std::vector<std::string> opened;
    std::vector<std::string> messages;
    int map_redraws = 0;
    int bounds_changes = 0;
    bool full_edge = false;
};

// Centre of cell `row` of a column of 18-pixel pitch (17 / 18 high cells, gap 1) starting at y0.
std::int32_t cell_y(std::int32_t y0, int row, int pitch = 19) {
    return y0 + row * pitch + 8;
}

}  // namespace

TEST_CASE("left panel: BUSSE & ZUEGE draws MENUC1B over the upper panel and toggles", "[app][windows][g1]") {
    Panels p;
    CHECK(p.px(20, 150) == 0x33);
    p.open("submenu_trains");
    CHECK(p.px(20, 150) == 0x20);   // inside the 128-wide picture
    CHECK(p.px(127, 231) == 0x20);  // its last pixel
    CHECK(p.px(128, 100) == 0x33);  // beyond it nothing was touched
    CHECK(p.px(10, 15) == 0x33);    // above it (the title bar)
    CHECK(p.px(10, 232) == 0x33);   // the lower panel is not touched
    CHECK(p.bounds_changes == 1);

    p.hover({8, 100});                 // the toggle strip (2-15 x 16-230)
    CHECK(p.click({8, 100}) == 0x80);  // 0x80 again closes
    CHECK(p.manager.empty());
    CHECK(p.px(20, 150) == 1);  // MENUC1A again
    CHECK(p.map_redraws >= 1);  // the map repaints what the wider picture covered
}

TEST_CASE("left panel: the 0x80 button opens the sub-menu through the registry", "[app][windows][g1]") {
    Panels p;
    CHECK(p.click({8, 100}) == 0x80);
    CHECK(p.manager.names() == std::vector<std::string_view>{"submenu_trains"});
    CHECK(p.px(20, 150) == 0x20);
}

TEST_CASE("left panel: every cell of the upper grid sends 0x100 + k", "[app][windows][g1]") {
    Panels p;
    p.open("submenu_trains");
    for (int k = 0; k < 10; ++k) {
        INFO("tool " << k);
        p.opened.clear();
        CHECK(p.click({71, cell_y(26, k)}) == 0x100 + k);
        REQUIRE(p.opened.size() == 1);
        CHECK(p.opened[0] == app::find_window(app::Trigger::tool, static_cast<std::uint16_t>(0x100 + k))->name);
    }
    CHECK(p.click({71, 26 + 18}) == 0);  // the gap between cells 0 and 1 misses
    CHECK(p.click({20, 40}) == 0);       // left of the grid (x 21..121)
    CHECK(p.click({122, 40}) == 0);      // right of it
    CHECK(p.manager.size() == 1);        // the stub tool windows closed again, the sub-menu stays
}

TEST_CASE("left panel: BAUEN grid sends 0x10A..0x113 and PROJEKT 0x114..0x11A", "[app][windows][g1]") {
    Panels p;
    p.open("submenu_build");
    CHECK(p.px(20, 350) == 0x20);
    CHECK(p.px(10, 231) == 0x33);  // upper half untouched
    for (int k = 0; k < 10; ++k) {
        INFO("tool " << 10 + k);
        CHECK(p.click({71, cell_y(249, k)}) == 0x10A + k);
    }
    // Switch to PROJEKT: the picture changes, the window stays one.
    CHECK(p.click({8, 400}) == 0x83);
    CHECK(p.manager.size() == 1);
    CHECK(p.px(20, 350) == 0x21);
    for (int k = 0; k < 5; ++k) {
        INFO("tool " << 20 + k);
        CHECK(p.click({71, cell_y(249, k, 21)}) == 0x114 + k);
    }
    for (int k = 0; k < 2; ++k) {
        INFO("tool " << 25 + k);
        CHECK(p.click({71, cell_y(376, k, 21)}) == 0x119 + k);
    }
    CHECK(p.click({71, 249 + 18 + 1}) == 0);  // gap 3
    // The old build grid is gone: a cell below the five rows reports nothing but the second grid's rows.
    CHECK(p.click({71, 330}) == 0);
    // BAUEN again switches back; its own button closes it and restores the A picture of the last choice.
    CHECK(p.click({8, 280}) == 0x82);
    CHECK(p.px(20, 350) == 0x20);
    CHECK(p.click({8, 280}) == 0x82);
    CHECK(p.manager.empty());
    CHECK(p.px(20, 350) == 3);  // MENUC3A
}

TEST_CASE("left panel: closing PROJEKT leaves MENUC4A", "[app][windows][g1]") {
    Panels p;
    CHECK(p.click({8, 400}) == 0x83);
    CHECK(p.px(20, 350) == 0x21);
    CHECK(p.click({8, 400}) == 0x83);
    CHECK(p.manager.empty());
    CHECK(p.px(20, 350) == 5);
}

TEST_CASE("left panel: both sub-menus can be open at once; closing one repaints the map for it", "[app][windows][g1]") {
    Panels p;
    p.open("submenu_trains");
    p.open("submenu_build");
    CHECK(p.manager.size() == 2);
    CHECK(p.px(100, 100) == 0x20);
    CHECK(p.px(100, 300) == 0x20);
    // A map redraw paints over x >= 32; the windows put their pictures back (ui.md 9).
    p.fb.fill_rect({32, 16, 448, 432}, 0);
    p.manager.map_redrawn(p);
    CHECK(p.px(100, 100) == 0x20);
    CHECK(p.px(100, 300) == 0x20);
    CHECK(p.px(200, 300) == 0);
    p.manager.close_all(p);
    CHECK(p.px(20, 150) == 1);
    CHECK(p.px(20, 350) == 3);
}

TEST_CASE("left panel: hover highlights the cell under the cursor", "[app][windows][g1]") {
    Panels p(kGrey);
    p.open("submenu_trains");
    CHECK(p.px(110, 40) == kGrey);
    p.hover({71, cell_y(26, 1)});   // cell 1 spans y 45..62
    CHECK(p.px(110, 50) == 0xB7);   // style 2: grey -> yellow
    CHECK(p.px(110, 70) == kGrey);  // another cell is not lit
    p.hover({71, cell_y(26, 3)});
    CHECK(p.px(110, 50) == kGrey);
    CHECK(p.px(110, 90) == 0xB7);
}

TEST_CASE("left panel: the toggle strip hover inverts the indices", "[app][windows][g1]") {
    Panels p(0x20);
    p.open("submenu_trains");
    p.hover({8, 100});
    CHECK(p.px(5, 200) == 255 - 0x20);  // flags 11: index i -> 255 - i
    p.hover({300, 300});
    CHECK(p.px(5, 200) == 0x20);
}

TEST_CASE("left panel: the quick panel sends 0x100..0x11A from its four columns", "[app][windows][g1]") {
    Panels p;
    // SYMBOLLEISTE EIN: the map screen draws MENUQK and polls DS:0x3140 instead of DS:0x3102 (no window).
    const ui::MapScreenLayout l = ui::compute_map_screen_layout({640, 480}, 3);
    ui::draw_left_panels(*p.desk, l, {.quick_panel = true});
    p.base.clear();
    p.base.push_back(ui::left_panel_hits(l, true));
    CHECK(p.px(10, 16) == 7);
    CHECK(p.px(10, 447) == 7);
    CHECK(p.px(32, 100) == 0x33);
    for (int k = 0; k < 5; ++k) {
        CHECK(p.click({8, 73 + k * 18 + 8}) == 0x100 + k);
        CHECK(p.click({23, 77 + k * 18 + 8}) == 0x105 + k);
    }
    for (int k = 0; k < 10; ++k) {
        CHECK(p.click({8, 178 + k * 18 + 8}) == 0x10A + k);
    }
    for (int k = 0; k < 7; ++k) {
        CHECK(p.click({23, 183 + k * 18 + 8}) == 0x114 + k);
    }
    CHECK(p.click({8, 73 + 17}) == 0);  // the separator line between two cells
    p.hover({8, 73 + 8});
    CHECK(p.px(5, 73 + 3) == 255 - 7);  // inverted hover
    p.hover({300, 300});
    // SYMBOLLEISTE AUS: both A pictures again, MENUC4A when PROJEKT was the last lower button (DS:0x0EEE).
    ui::draw_left_panels(*p.desk, l, {.lower_alt = true});
    CHECK(p.px(20, 150) == 1);
    CHECK(p.px(20, 350) == 5);
}

TEST_CASE("left panel: full edge hit areas reach x 0 of the toggle strips and the quick icons", "[app][windows][g1]") {
    const ui::MapScreenLayout l = ui::compute_map_screen_layout({640, 480}, 3);
    for (const bool full : {true, false}) {
        CAPTURE(full);
        {  // the quick panel (SYMBOLLEISTE EIN): its grid already takes x 0 (x0 1 counts from the column before)
            Panels p;
            p.base.clear();
            p.base.push_back(ui::left_panel_hits(l, true, full));
            CHECK(p.click({0, 73 + 8}) == 0x100);
            CHECK(p.click({0, 178 + 8}) == 0x10A);
            CHECK(p.click({1, 73 + 8}) == 0x100);
            CHECK(p.click({16, 77 + 8}) == 0x105);  // the second column is untouched
        }
        {  // the map screen's toggle strips
            Panels p;
            p.base.clear();
            p.base.push_back(ui::left_panel_hits(l, false, full));
            CHECK(p.click({0, 100}) == (full ? 0x80 : 0));
            CHECK(p.click({0, 300}) == (full ? 0x82 : 0));
            CHECK(p.click({1, 100}) == (full ? 0x80 : 0));
            CHECK(p.click({2, 100}) == 0x80);
        }
        {  // an open sub-menu's own strip
            Panels p;
            p.full_edge = full;
            p.open("submenu_trains");
            CHECK(p.click({0, 100}) == (full ? 0x80 : 0));
            CHECK(p.manager.empty() == full);
        }
    }
}

TEST_CASE("left panel: widescreen canvases lengthen the lower panel and its PROJEKT button", "[app][windows][g1]") {
    Panels p;
    p.fb.resize({1280, 720}, 0x33);
    p.desk = std::make_unique<ui::Desktop>(
        p.fb, ui::UiResources{.fmt = &p.fmt, .fonts = {&p.font, &p.font, &p.font, &p.font}, .pictures = &p.pictures},
        test_cursor());
    p.desk->hide_cursor();
    p.open("submenu_project");
    CHECK(p.px(10, 232) == 0x21);
    CHECK(p.px(10, 700) == 0x21);  // lengthened with the third-last row of the picture
}

TEST_CASE("left panel: Modern adds the demolish cell below the Schwebebahn cell, PROJEKT moves down (#140)",
          "[app][windows][g1][demolish]") {
    const render::Rect c = ui::kQuickDemolishCell;
    CHECK(c.y == 183 + 7 * 18);  // the right column's eighth cell, right under the Schwebebahn cell
    for (const render::Size size : {render::Size{640, 480}, render::Size{800, 600}, render::Size{1280, 720},
                                    render::Size{1920, 1080}, render::Size{2560, 1080}}) {
        Panels p;
        p.fb.resize(size, 0x33);
        p.desk = std::make_unique<ui::Desktop>(
            p.fb,
            ui::UiResources{.fmt = &p.fmt, .fonts = {&p.font, &p.font, &p.font, &p.font}, .pictures = &p.pictures},
            test_cursor());
        p.desk->hide_cursor();
        const ui::MapScreenLayout l = ui::compute_map_screen_layout(size, 3);
        // Classic: MENUQK alone, nothing reacts there.
        ui::draw_left_panels(*p.desk, l, {.quick_panel = true});
        p.base.clear();
        p.base.push_back(ui::left_panel_hits(l, true));
        CHECK(p.px(c.x + 1, c.y + 2) == 7);
        CHECK(p.click({c.x + 7, c.y + 8}) == 0);
        // Modern: the framed cell with the remake's icon, event 0x11B (tool 27).
        ui::draw_left_panels(*p.desk, l, {.quick_panel = true, .demolish_tool = true});
        p.base.clear();
        p.base.push_back(ui::left_panel_hits(l, true, false, true));
        CHECK(p.px(c.x - 1, c.y - 1) == 0xF2);        // the column's cell frame, shared with the Schwebebahn cell
        CHECK(p.px(c.x - 1, c.y + c.h) == 0xF2);      // and under the new cell
        CHECK(p.px(c.x + 4, c.y + 2) == 0x0A);        // the icon's first pixel (the bucket's top)
        CHECK(p.px(c.x + c.w - 1, c.y + 1) == 0xFC);  // the cell's fill
        CHECK(p.px(c.x + 1, c.y + c.h + 3) == 7);     // the moved label area below
        CHECK(p.click({c.x + 7, c.y + 8}) == ui::kDemolishToolEvent);
        CHECK(p.click({23, 183 + 6 * 18 + 8}) == 0x11A);  // the Schwebebahn cell is unchanged
    }
}

TEST_CASE("left panel: the PROJEKT label moves one cell pitch down with the demolish cell (#140)",
          "[app][windows][g1][demolish]") {
    Panels p;
    p.desk->hide_cursor();
    const ui::MapScreenLayout l = ui::compute_map_screen_layout({640, 480}, 3);
    ui::draw_left_panels(*p.desk, l, {.quick_panel = true});
    // A mark where the label's first letter is (picture row 303), one in the left column, one at the label's end.
    p.desk->canvas().pixel(20, 16 + 303, 0x55);
    p.desk->canvas().pixel(20, 16 + 347, 0x56);
    p.desk->canvas().pixel(6, 16 + 303, 0x57);
    ui::draw_quick_demolish(p.desk->canvas());
    CHECK(p.px(20, 16 + 303 + ui::kQuickLabelShift) == 0x55);
    CHECK(p.px(20, 16 + 347 + ui::kQuickLabelShift) == 0x56);
    CHECK(p.px(6, 16 + 303) == 0x57);  // the left column (BAUEN) stays
    // The moved area stays inside the picture above its lengthened bottom edge (MENUQK split row 430).
    CHECK(16 + 389 + ui::kQuickLabelShift < 16 + 430);
}

TEST_CASE("left panel: the demolish icon is the owner's excavator, 12x12 in ink on the cell (#205)",
          "[app][windows][g1][demolish]") {
    static constexpr std::array<std::string_view, 12> kIcon{
        "..##........", ".#.#.#......", ".#.#..##....", ".#.#....##..", ".#.#......#.", "...#...#####",
        ".##....#.#.#", "####...#####", "####...#####", ".##..#######", ".....#.....#", ".....#######"};
    Panels p;
    p.desk->hide_cursor();
    const ui::MapScreenLayout l = ui::compute_map_screen_layout({640, 480}, 3);
    ui::draw_left_panels(*p.desk, l, {.quick_panel = true});
    ui::draw_quick_demolish(p.desk->canvas());
    const render::Rect& c = ui::kQuickDemolishCell;
    for (std::int32_t y = 0; y < 12; ++y) {
        for (std::int32_t x = 0; x < 12; ++x) {
            const bool ink = kIcon[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] == '#';
            CHECK(p.px(c.x + 1 + x, c.y + 2 + y) == (ink ? 0x0A : 0xFC));
        }
    }
}

TEST_CASE("left panel: Modern adds the demolish row as BAUEN's last row where the panel is long enough (#81, #140)",
          "[app][windows][g1][demolish]") {
    Panels p;
    p.fb.resize({960, 540}, 0x33);
    p.desk = std::make_unique<ui::Desktop>(
        p.fb, ui::UiResources{.fmt = &p.fmt, .fonts = {&p.font, &p.font, &p.font, &p.font}, .pictures = &p.pictures},
        test_cursor());
    p.desk->hide_cursor();
    const std::int32_t row = ui::kDemolishRowY;
    // Classic: the lengthened picture only, no eleventh row.
    p.open("submenu_build");
    CHECK(p.px(30, row + 3) == 0x20);
    CHECK(p.click({60, row + 8}) == 0);
    p.manager.close_all(p);
    // Modern: the row with its button, the icon box and the remake's icon; a click opens tool 27.
    p.demolish = true;
    p.open("submenu_build");
    CHECK(p.px(30, row + 3) == 0x0B);   // the label button
    CHECK(p.px(110, row + 2) == 0x0A);  // the icon's first pixel
    // The label in the remake's mixed-case letters, centred like the original rows' labels, top 6 rows down.
    const std::int32_t w = ui::menu_label_width("Abreißen");
    CHECK(w > 50);
    CHECK(w < 82);
    const std::int32_t x0 = 22 + (82 - w) / 2;
    int ink = 0;
    for (std::int32_t y = row; y < row + 18; ++y) {
        for (std::int32_t x = 22; x <= 103; ++x) {
            if (p.px(x, y) == 0x0A) {
                ++ink;
                CHECK(x >= x0);
                CHECK(x < x0 + w);
                CHECK(y >= row + 6);
                CHECK(y < row + 13);
            }
        }
    }
    CHECK(ink > 60);
    CHECK(p.px(x0 + 3, row + 6) == 0x0A);  // the top of the A
    CHECK(p.px(120, row + 16) == 0xFC);    // the icon box
    CHECK(p.px(30, row - 3) == 0x20);      // the tenth row (Grundstück) stays
    CHECK(p.click({60, row + 8}) == ui::kDemolishToolEvent);
    REQUIRE_FALSE(p.opened.empty());
    CHECK(p.opened.back() == "tool_demolish");
    p.manager.close_all(p);
    // PROJEKT has no such row.
    p.opened.clear();
    p.open("submenu_project");
    CHECK(p.click({60, row + 8}) == 0);
    CHECK(p.opened.empty());
    p.manager.close_all(p);

    // The Classic-sized panel (640 x 480) has no room for it: no row even in Modern.
    Panels small;
    small.desk->hide_cursor();
    small.demolish = true;
    small.open("submenu_build");
    CHECK(small.px(30, row + 3) == 0x20);
    CHECK(small.click({60, row + 3}) == 0);
}

TEST_CASE("left panel: an open sub-menu's rectangle is exactly the pixels it drew (#395)", "[app][windows][g1]") {
    for (const render::Size size : {render::Size{640, 480}, render::Size{1280, 720}}) {
        for (const char* name : {"submenu_trains", "submenu_build", "submenu_project"}) {
            Panels p;
            p.fb.resize(size, 0x33);
            p.desk = std::make_unique<ui::Desktop>(
                p.fb,
                ui::UiResources{.fmt = &p.fmt, .fonts = {&p.font, &p.font, &p.font, &p.font}, .pictures = &p.pictures},
                test_cursor());
            p.desk->hide_cursor();
            p.open(name);
            const std::vector<render::Rect> rects = p.manager.rects();
            REQUIRE(rects.size() == 1);
            int mismatches = 0;
            for (std::int32_t y = 0; y < size.h; ++y) {
                for (std::int32_t x = 0; x < size.w; ++x) {
                    mismatches += (p.px(x, y) != 0x33) != rects[0].contains({x, y}) ? 1 : 0;
                }
            }
            CHECK(mismatches == 0);
        }
    }
}
