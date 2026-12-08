// Package G3: vehicle placement (windows 31 / 36) and purchase (32 / 37) at Classic 640 x 480 on synthetic data
// (ui.md 16.4, transport.md 6.1, 6.2). Pixel tests: the marks of the capture of window 31 (selected slot and
// EINRICHTEN green, the fee in the box), the purchase window's KAUF / VERK, car and slot marks and the price box.
// Behaviour: the windows issue vehicle_buy / vehicle_sell / vehicle_place / vehicle_remove / vehicle_reverse with the
// original's inputs, refusals show the original's messages, and the state equals the same commands run directly.
#include <catch2/catch_test_macros.hpp>
#include <variant>

#include "../../../src/app/src/tools/tool_session.hpp"
#include "../../../src/app/src/tools/vehicle_ui.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "vehicle_test_context.hpp"

namespace {

using namespace oa4;
using namespace oa4::g3test;
namespace tr = sim::transport;

constexpr unsigned kModel = 18;  // test tables: price 6000

const tr::Cell kStart{40, 40};

// A rail line of 8 cells from kStart in direction 5 and train slot 2 (model 18, 2 cars) bought, not placed.
void setup_line(sim::test::BuildWorld& w) {
    w.lay(kStart, 5, 8, 0x41);  // build tables: 0x41 = straight along 1 / 5
    w.state.cash = 100'000'000;
    REQUIRE(tr::buy_train(w.net, w.state, 2, kModel, 2).ok());
}

// Window 31 at (16, 16): grid cell i of P 0 (6, 33) + 22, EINRICHTEN / ENTFERNEN.
render::Point place_cell(int i) {
    return {16 + 6 + 20 * (i % 5) + 9, 16 + 33 + 22 + 16 * (i / 5) + 7};
}
const render::Point kPlace{16 + 6 + 50, 16 + 342 + 10};
const render::Point kRemove{16 + 6 + 50, 16 + 362 + 10};

void open_placement(G3Context& ctx, std::string_view name, int slot_cell) {
    REQUIRE(ctx.open(name));
    ctx.click(kPlace);
    ctx.click(place_cell(slot_cell));
    ctx.move({300, 40});
}

}  // namespace

TEST_CASE("vehicle placement: window 31 with the marks of the capture", "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    open_placement(ctx, "tool_train_placement", 2);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_placement"});
    // Title box of P 0 white, the selected slot (train 3) green, the other cells grey.
    CHECK(ctx.at(16 + 6 + 3, 16 + 33 + 3) == kWhite);
    CHECK(ctx.at(16 + 6 + 40 + 1, 16 + 55 + 1) == kGreen);
    CHECK(ctx.at(16 + 6 + 1, 16 + 55 + 1) == kGrey);
    CHECK(ctx.at(16 + 6 + 20 + 1, 16 + 55 + 1) == kGrey);
    // A bought vehicle gets the model colour underline (rows 12..14 of the cell).
    CHECK(ctx.at(16 + 6 + 40 + 1, 16 + 55 + 13) == 0x40 + kModel);
    // EINRICHTEN green, ENTFERNEN grey.
    CHECK(ctx.at(kPlace.x - 40, kPlace.y) == kGreen);
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGrey);
    // Fee (6000 / 50) * 2 / 4 = 60 units: "600" with its last cell at x 104, 4 rows into the box (6, 382)
    // (captures tools/02 and 07).
    CHECK(ctx.at(104, 16 + 382 + 4 + 5) == kInk);
    CHECK(ctx.at(96, 16 + 382 + 4 + 5) == kInk);
    CHECK(ctx.at(80, 16 + 382 + 4 + 5) == kWhite);
    CHECK(ctx.at(108, 16 + 382 + 4 + 5) == kWhite);
    // Remove mode doubles the fee: 120 units.
    ctx.click(kRemove);
    CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGreen);
    CHECK(ctx.at(kPlace.x - 40, kPlace.y) == kGrey);
    CHECK(app::tools::tool_mode(1) == 1);
    ctx.click(kPlace);
    CHECK(ctx.issued.empty());
}

TEST_CASE("vehicle placement: a map click places, a second removes; the state equals the commands",
          "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    open_placement(ctx, "tool_train_placement", 2);
    const tr::Cell click = ctx.world.step(kStart, 5, 5);
    const std::int64_t cash = ctx.world.state.cash;
    ctx.click(cell_point(click));
    REQUIRE(ctx.issued.size() == 1);
    CHECK(cmd::to_string(ctx.issued[0]) ==
          cmd::to_string(cmd::VehiclePlace{.slot = 2, .x = click.x, .y = click.y, .level = 3}));
    CAPTURE(ctx.messages);
    CHECK(ctx.world.net.vehicles[2].on_map());
    CHECK(ctx.world.state.cash == cash - 60);
    CHECK(ctx.messages.empty());
    // The grid shows the number of a vehicle on the map in black now (the cell is marked: black -> white).
    const tr::Car car = ctx.world.net.vehicles[2].cars[1];
    ctx.click(kRemove);
    ctx.click(cell_point({car.x, car.y}));
    REQUIRE(ctx.issued.size() == 2);
    CHECK(cmd::to_string(ctx.issued[1]) ==
          cmd::to_string(cmd::VehicleRemove{.x = car.x, .y = car.y, .level = 3, .bus_tool = 0, .selected = 2}));
    CHECK_FALSE(ctx.world.net.vehicles[2].on_map());
    CHECK(same_state_as_commands(ctx, ctx.issued, setup_line));
    ctx.click({300, 300}, ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("vehicle placement: refusals show the original's messages and change nothing", "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    open_placement(ctx, "tool_train_placement", 0);  // slot 0 is empty
    const std::vector<std::uint8_t> before = ctx.world.snapshot();
    ctx.click(cell_point(ctx.world.step(kStart, 5, 5)));
    CHECK(ctx.messages == std::vector<std::string>{"0/61"});  // 0x3D: no vehicle in the slot
    ctx.click(place_cell(2));
    ctx.click(cell_point(ctx.world.step(kStart, 3, 2)));  // no track
    CHECK(ctx.messages.back() == "0/63");                 // 0x3F
    CHECK(ctx.world.snapshot() == before);
}

TEST_CASE("vehicle placement: reversal marks are applied when the tool closes", "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    open_placement(ctx, "tool_train_placement", 2);
    ctx.click(cell_point(ctx.world.step(kStart, 5, 5)));
    REQUIRE(ctx.world.net.vehicles[2].on_map());
    const tr::Car head = ctx.world.net.vehicles[2].cars[0];
    ctx.click(cell_point({head.x, head.y}));  // a car of the selected vehicle: mark, no command
    REQUIRE(ctx.issued.size() == 1);
    ctx.click({300, 300}, ui::Button::right);
    CHECK(ctx.manager.empty());
    REQUIRE(ctx.issued.size() == 2);
    CHECK(cmd::to_string(ctx.issued[1]) == cmd::to_string(cmd::VehicleReverse{.slot = 2}));
    CHECK(same_state_as_commands(ctx, ctx.issued, setup_line));
}

TEST_CASE("vehicle purchase: window 32 buys and sells with the original's inputs", "[app][tools][g3]") {
    G3Context ctx;
    REQUIRE(ctx.open("tool_train_purchase"));
    // Model 18: column 2 of P 10 (models 11..20), row 7.
    ctx.click({16 + 8 + 137 + 20, 16 + 34 + 19 * 7 + 9});
    ctx.click({16 + 446 + 12, 16 + 173 + 10});         // WAGENANZAHL 3
    ctx.click({16 + 421 + 80 + 9, 16 + 33 + 22 + 7});  // slot 4 (train 5)
    // Marks: KAUF green, VERK grey, "3" green, slot 5 green.
    CHECK(ctx.at(16 + 421 + 3, 16 + 9 + 3) == kGreen);
    CHECK(ctx.at(16 + 471 + 3, 16 + 9 + 3) == kGrey);
    CHECK(ctx.at(16 + 446 + 3, 16 + 173 + 3) == kGreen);
    CHECK(ctx.at(16 + 421 + 3, 16 + 173 + 3) == kGrey);
    CHECK(ctx.at(16 + 421 + 80 + 1, 16 + 55 + 1) == kGreen);
    // Price ((6000 / 3 + 6000) * 333) / 4 = 666,000 units: the last cell at box x + 83, glyph rows from y + 3
    // (captures tools/03 and 08).
    CHECK(ctx.at(16 + 421 + 83, 16 + 196 + 3 + 5) == kInk);
    CHECK(ctx.at(16 + 421 + 86, 16 + 196 + 3 + 5) != kInk);
    ctx.click({16 + 421 + 50, 16 + 216 + 10});  // OK
    REQUIRE(ctx.issued.size() == 1);
    CHECK(cmd::to_string(ctx.issued[0]) == cmd::to_string(cmd::VehicleBuy{.slot = 4, .model = 18, .cars = 3}));
    CHECK(ctx.world.net.vehicles[4].model == kModel);
    // The same slot again: refused with (0x19, 0x3C).
    ctx.click({16 + 421 + 50, 16 + 216 + 10});
    CHECK(ctx.messages == std::vector<std::string>{"25/60"});
    // VERK + OK sells it.
    ctx.click({16 + 471 + 25, 16 + 9 + 10});
    CHECK(ctx.at(16 + 471 + 3, 16 + 9 + 3) == kGreen);
    ctx.click({16 + 421 + 50, 16 + 216 + 10});
    REQUIRE(ctx.issued.size() == 3);
    CHECK(cmd::to_string(ctx.issued[2]) == cmd::to_string(cmd::VehicleSell{.slot = 4}));
    CHECK(ctx.world.net.vehicles[4].model == 0);
    CHECK(same_state_as_commands(ctx, ctx.issued, [](sim::test::BuildWorld&) {}));
    ctx.click({16 + 421 + 25, 16 + 9 + 10});  // back to KAUF for the next test run
    ctx.click({300, 400}, ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("vehicle purchase: TECHNISCHE ANGABEN text and numbers sit where the capture has them", "[app][tools][g3]") {
    // Captures tools/03 and 08 (window 32 at (16, 16)): model name from x 288, type text from x 360, glyph rows from
    // y 302; the last cell of the KAPAZITAET and GRUNDTARIF numbers at x 424, rows from 321 / 340. Test glyphs of the
    // digits have only their left column set.
    G3Context ctx;
    ctx.texts.model_name[18] = "7777777";
    ctx.texts.type_name[18] = "8888";
    REQUIRE(ctx.open("tool_train_purchase"));
    ctx.click({16 + 8 + 137 + 20, 16 + 34 + 19 * 7 + 9});  // model 18
    namespace vc = app::tools::vcolour;
    const int row = 302 + 5;
    CHECK(ctx.at(288, row) == vc::ink);
    CHECK(ctx.at(287, row) != vc::ink);
    CHECK(ctx.at(296, row) == vc::ink);
    CHECK(ctx.at(360, row) == vc::ink);  // type text
    CHECK(ctx.at(359, row) == vc::white);
    for (const int y : {321, 340}) {  // value 0 prints one digit, in the last cell
        CHECK(ctx.at(424, y + 5) == vc::ink);
        CHECK(ctx.at(422, y + 5) == vc::white);
    }
}

TEST_CASE("vehicle purchase: in VERK mode the texts are the chosen slot's model like the picture", "[app][tools][g3]") {
    // 33d2:05e0 draws the TCARD picture and the texts for the same model: the slot's in VERK mode.
    G3Context ctx;
    REQUIRE(tr::buy_train(ctx.world.net, ctx.world.state, 4, 18, 2).ok());
    ctx.texts.model_name[1] = "";
    ctx.texts.model_name[18] = "7777777";
    REQUIRE(ctx.open("tool_train_purchase"));
    ctx.click({16 + 8 + 20, 16 + 34 + 9});             // model 1: no name
    ctx.click({16 + 421 + 80 + 9, 16 + 33 + 22 + 7});  // slot 4 (train 5, model 18)
    namespace vc = app::tools::vcolour;
    const int row = 302 + 5;
    CHECK(ctx.at(288, row) != vc::ink);
    ctx.click({16 + 471 + 25, 16 + 9 + 10});  // VERK
    CHECK(ctx.at(288, row) == vc::ink);
    ctx.click({16 + 421 + 25, 16 + 9 + 10});  // back to KAUF for the next test run
    ctx.click({300, 400}, ui::Button::right);
    CHECK(ctx.manager.empty());
}

// First column (x) of the OK box text's ink (the text colour is ui::colour::black) in glyph row y (#90).
static std::int32_t ok_text_left(const G3Context& ctx, std::int32_t y, std::int32_t x0, std::int32_t x1) {
    for (std::int32_t x = x0; x < x1; ++x) {
        if (ctx.at(x, y) == ui::colour::black) {
            return x;
        }
    }
    return -1;
}

TEST_CASE("vehicle purchase: the BUSAUSWAHL OK text starts at x 148 (capture tools/08, #90)", "[app][tools][g3]") {
    G3Context ctx;
    REQUIRE(ctx.open("tool_bus_purchase"));
    // Box x 133..231, glyph rows from y 194; the ZUGAUSWAHL text (ink from x 454) stays centred in the full box width.
    CHECK(ok_text_left(ctx, 194 + 6, 134, 231) == 148);
    G3Context train;
    REQUIRE(train.open("tool_train_purchase"));
    CHECK(ok_text_left(train, 16 + 216 + 4 + 6, 16 + 421 + 2, 16 + 421 + 98) ==
          454);  // capture catalog/trains: ink from x 454
}

TEST_CASE("vehicle purchase: the model columns' boxes end where the captures' frames end (#90)", "[app][tools][g3]") {
    // Column 2 of P 10 (models 11..20) spans x 161..295 (captures catalog/trains/02, 04); the first freight column
    // x 25..147 and the second x 149..270 (captures 23, 24, 31): a click on the last pixel picks that model.
    struct Case {
        std::int32_t x, y;
        std::int32_t model;
    };
    const std::int32_t freight_y = 16 + 226 + 21 + 9;
    for (const Case c : {Case{295, 16 + 34 + 9, 11}, Case{147, freight_y, 33}, Case{270, freight_y, 38}}) {
        G3Context ctx;
        REQUIRE(ctx.open("tool_train_purchase"));
        ctx.click({c.x, c.y});
        ctx.click({16 + 421 + 9, 16 + 33 + 22 + 7});  // slot 0
        ctx.click({16 + 421 + 50, 16 + 216 + 10});    // OK
        REQUIRE(ctx.issued.size() == 1);
        const auto* buy = std::get_if<cmd::VehicleBuy>(&ctx.issued[0]);
        REQUIRE(buy != nullptr);
        CHECK(buy->model == c.model);
        ctx.click({300, 400}, ui::Button::right);
    }
}

TEST_CASE("vehicle purchase: window 37 buys a bus", "[app][tools][g3]") {
    G3Context ctx;
    REQUIRE(ctx.open("tool_bus_purchase"));
    ctx.click({16 + 9 + 20, 16 + 33 + 9});        // model 43 (first row of P 13)
    ctx.click({16 + 117 + 9, 16 + 33 + 22 + 7});  // bus 1 (slot 30)
    CHECK(ctx.at(16 + 117 + 1, 16 + 55 + 1) == kGreen);
    ctx.click({16 + 117 + 50, 16 + 174 + 10});  // OK
    REQUIRE(ctx.issued.size() == 1);
    CHECK(cmd::to_string(ctx.issued[0]) == cmd::to_string(cmd::VehicleBuy{.slot = 30, .model = 43, .cars = 1}));
    CHECK(ctx.world.net.vehicles[30].model == 43);
    CHECK(same_state_as_commands(ctx, ctx.issued, [](sim::test::BuildWorld&) {}));
}

TEST_CASE("vehicle placement: the bus tool selects bus slots", "[app][tools][g3]") {
    G3Context ctx;
    REQUIRE(tr::buy_bus(ctx.world.net, ctx.world.state, 31, 43).ok());
    open_placement(ctx, "tool_bus_placement", 1);
    CHECK(app::tools::selections().place_bus == 31);
    CHECK(ctx.at(16 + 6 + 20 + 1, 16 + 55 + 1) == kGreen);
    // A bus on rail: refused with 0x39 (wrong piece), no booking.
    ctx.click(cell_point(ctx.world.step(kStart, 3, 2)));
    CHECK(ctx.messages == std::vector<std::string>{"0/57"});
    CHECK(ctx.issued.size() == 1);
}

TEST_CASE("vehicle placement: on a map magnified 2x a click hits the cell under the mouse",
          "[app][tools][g3][magnify]") {
    G3Context ctx;
    ctx.magnify = 2;
    // The line of setup_line, moved into the part of the map the 2x view shows.
    const tr::Cell start = ctx.world.step({36, 30}, 1, 5);  // the click cell (36, 30) is 5 steps along the line
    ctx.world.lay(start, 5, 8, 0x41);
    ctx.world.state.cash = 100'000'000;
    REQUIRE(tr::buy_train(ctx.world.net, ctx.world.state, 2, kModel, 2).ok());
    open_placement(ctx, "tool_train_placement", 2);
    const tr::Cell click = ctx.world.step(start, 5, 5);
    ctx.click(cell_point_2x(click));
    REQUIRE(ctx.issued.size() == 1);
    CHECK(cmd::to_string(ctx.issued[0]) ==
          cmd::to_string(cmd::VehiclePlace{.slot = 2, .x = click.x, .y = click.y, .level = 3}));
}

TEST_CASE("vehicle purchase: Modern preselects the first free slot, Classic keeps the choice (#214)",
          "[app][tools][g3][modern]") {
    for (const bool modern : {true, false}) {
        G3Context ctx;
        ctx.modern = modern;
        app::tools::selections() = {};
        for (unsigned s : {0U, 1U, 2U}) {
            REQUIRE(tr::buy_train(ctx.world.net, ctx.world.state, s, kModel, 2).ok());
        }
        REQUIRE(ctx.open("tool_train_purchase"));
        CHECK(app::tools::selections().buy_slot == (modern ? 3 : 0));
        ctx.manager.close_all(ctx);
    }
    G3Context gap;
    gap.modern = true;
    app::tools::selections() = {};
    for (unsigned s : {0U, 2U}) {
        REQUIRE(tr::buy_train(gap.world.net, gap.world.state, s, kModel, 2).ok());
    }
    REQUIRE(gap.open("tool_train_purchase"));
    CHECK(app::tools::selections().buy_slot == 1);
    gap.manager.close_all(gap);
    // All 30 used: the original's choice stays.
    G3Context full;
    full.modern = true;
    app::tools::selections() = {};
    app::tools::selections().buy_slot = 7;
    for (unsigned s = 0; s < 30; ++s) {
        REQUIRE(tr::buy_train(full.world.net, full.world.state, s, kModel, 2).ok());
    }
    REQUIRE(full.open("tool_train_purchase"));
    CHECK(app::tools::selections().buy_slot == 7);
    full.manager.close_all(full);
    // Buses count separately: bus slot 30 used, train slots free.
    G3Context bus;
    bus.modern = true;
    app::tools::selections() = {};
    REQUIRE(tr::buy_bus(bus.world.net, bus.world.state, 30, 43).ok());
    REQUIRE(bus.open("tool_bus_purchase"));
    CHECK(app::tools::selections().buy_bus_slot == 31);
    bus.manager.close_all(bus);
    app::tools::selections() = {};
}

TEST_CASE("vehicle placement: Modern preselects the first unplaced vehicle (#214)", "[app][tools][g3][modern]") {
    for (const bool modern : {true, false}) {
        G3Context ctx;
        ctx.modern = modern;
        app::tools::selections() = {};
        setup_line(ctx.world);  // train 2 bought, not placed
        REQUIRE(tr::buy_train(ctx.world.net, ctx.world.state, 4, kModel, 2).ok());
        REQUIRE(ctx.open("tool_train_placement"));
        CHECK(app::tools::selections().place_train == (modern ? 2 : 0));
        ctx.manager.close_all(ctx);
    }
    app::tools::selections() = {};
}

TEST_CASE("vehicle placement: Modern Ctrl + click removes the vehicle, a plain click places it (#215)",
          "[app][tools][g3][modern]") {
    for (const bool modern : {true, false}) {
        G3Context ctx;
        ctx.modern = modern;
        setup_line(ctx.world);
        open_placement(ctx, "tool_train_placement", 2);
        const tr::Cell click = ctx.world.step(kStart, 5, 5);
        ctx.click(cell_point(click));  // plain click: places
        REQUIRE(ctx.world.net.vehicles[2].on_map());
        const tr::Car car = ctx.world.net.vehicles[2].cars[1];
        ctx.ctrl = true;
        ctx.move(cell_point({car.x, car.y}));
        ctx.click(cell_point({car.x, car.y}));
        if (modern) {
            REQUIRE(ctx.issued.size() == 2);
            CHECK(cmd::to_string(ctx.issued[1]) ==
                  cmd::to_string(cmd::VehicleRemove{.x = car.x, .y = car.y, .level = 3, .bus_tool = 0, .selected = 2}));
            CHECK_FALSE(ctx.world.net.vehicles[2].on_map());
        } else {
            CHECK(ctx.issued.size() == 1);  // Classic: the click only marks the car for reversal
            CHECK(ctx.world.net.vehicles[2].on_map());
        }
    }
}

TEST_CASE("vehicle placement: Modern holding Ctrl is the remove mode, releasing it places again (#317)",
          "[app][tools][g3][modern][ctrl]") {
    for (const bool modern : {true, false}) {
        for (const char* name : {"tool_train_placement", "tool_bus_placement"}) {
            const bool bus = std::string_view(name) == "tool_bus_placement";
            G3Context ctx;
            ctx.modern = modern;
            app::tools::selections() = {};
            if (bus) {
                REQUIRE(tr::buy_bus(ctx.world.net, ctx.world.state, 31, 43).ok());
                ctx.world.lay(kStart, 5, 8, 0x41);
            } else {
                setup_line(ctx.world);
            }
            REQUIRE(ctx.open(name));
            ctx.move({300, 40});
            CHECK(ctx.at(kPlace.x - 40, kPlace.y) == kGreen);
            CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGrey);
            ctx.ctrl = true;
            ctx.run();
            // Modern: the green moves to ENTFERNEN at once; Classic ignores Ctrl. The stored mode byte stays.
            CHECK(ctx.at(kPlace.x - 40, kPlace.y) == (modern ? kGrey : kGreen));
            CHECK(ctx.at(kRemove.x - 40, kRemove.y) == (modern ? kGreen : kGrey));
            CHECK(app::tools::tool_mode(bus ? 6 : 1) == 0);
            ctx.ctrl = false;
            ctx.run();
            CHECK(ctx.at(kPlace.x - 40, kPlace.y) == kGreen);
            CHECK(ctx.at(kRemove.x - 40, kRemove.y) == kGrey);
            ctx.manager.close_all(ctx);
        }
    }
    app::tools::selections() = {};
}

TEST_CASE("vehicle purchase: Modern holding Ctrl is the sell mode, releasing it buys again (#318)",
          "[app][tools][g3][modern][ctrl]") {
    for (const bool modern : {true, false}) {
        for (const bool bus : {false, true}) {
            G3Context ctx;
            ctx.modern = modern;
            app::tools::selections() = {};
            const int slot = bus ? 30 : 4;
            if (bus) {
                REQUIRE(tr::buy_bus(ctx.world.net, ctx.world.state, 30, 43).ok());
            } else {
                REQUIRE(tr::buy_train(ctx.world.net, ctx.world.state, 4, kModel, 2).ok());
            }
            REQUIRE(ctx.open(bus ? "tool_bus_purchase" : "tool_train_purchase"));
            const std::int32_t x0 = bus ? 16 + 117 : 16 + 421;
            const std::int32_t ok_y = bus ? 16 + 174 + 10 : 16 + 216 + 10;
            ctx.click({x0 + (bus ? 9 : 80 + 9), 16 + 33 + 22 + 7});  // the bought slot
            const int kauf_x = bus ? 16 + 117 + 3 : 16 + 421 + 3;
            const int verk_x = bus ? 16 + 167 + 3 : 16 + 471 + 3;
            const int by = bus ? 16 + 9 + 3 : 16 + 9 + 3;
            CHECK(ctx.at(kauf_x, by) == kGreen);
            CHECK(ctx.at(verk_x, by) == kGrey);
            ctx.ctrl = true;
            ctx.run();
            CHECK(ctx.at(kauf_x, by) == (modern ? kGrey : kGreen));
            CHECK(ctx.at(verk_x, by) == (modern ? kGreen : kGrey));
            const bool stored = bus ? app::tools::selections().bus_sell_mode : app::tools::selections().sell_mode;
            CHECK_FALSE(stored);
            ctx.click({x0 + 50, ok_y});  // OK while Ctrl is held
            REQUIRE(ctx.issued.size() == 1);
            if (modern) {
                CHECK(cmd::to_string(ctx.issued[0]) == cmd::to_string(cmd::VehicleSell{.slot = slot}));
                CHECK(ctx.world.net.vehicles[static_cast<std::size_t>(slot)].model == 0);
            } else {
                CHECK(std::holds_alternative<cmd::VehicleBuy>(ctx.issued[0]));
            }
            ctx.ctrl = false;
            ctx.run();
            CHECK(ctx.at(kauf_x, by) == kGreen);
            CHECK(ctx.at(verk_x, by) == kGrey);
            ctx.manager.close_all(ctx);
        }
    }
    app::tools::selections() = {};
}
