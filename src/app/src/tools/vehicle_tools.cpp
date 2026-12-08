// Vehicle tools (package G3, docs/spec/ui.md 16.4, transport.md 6.1, 6.2):
//  - placement, tools 1 / 6 (windows 31 / 36, 42b4:0000): a map tool with the vehicle grid, EINRICHTEN / ENTFERNEN,
//    the vehicle info and the fee box; a map click issues vehicle_place / vehicle_remove, a click on a car of the
//    selected vehicle toggles its reversal mark, closing the tool reverses the marked vehicles (vehicle_reverse);
//  - purchase, tools 2 / 7 (windows 32 / 37, 33d2:0006 / 3465:000e): a dialog with the model list, KAUF / VERK, the
//    slot grid, WAGENANZAHL, the price and the technical data; OK issues vehicle_buy / vehicle_sell.
// Every state change goes through a sim command; the windows only read the transport state.
#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "../windows/factories.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/fmt_window.hpp"
#include "oa4/ui/number_print.hpp"
#include "tool_session.hpp"
#include "vehicle_ui.hpp"

namespace oa4::app::tools {
namespace {

namespace net = sim::transport;
namespace cmd = sim::cmd;

// ---------------------------------------------------------------------------------------------------------------
// Placement (windows 31 / 36)

// Window-relative positions (the window opens at kToolWindowAt, or beside the left menu with better menus, #143).
constexpr render::Point kPlaceGridRel{6, 33};  // P 0 / 1 at (6, 33)
constexpr render::Point kLoadBoxRel{15, 157};  // 42b4:0a26: 1822:1df0(model, 31, 173) at the original origin
constexpr std::int32_t kInfoRelX = 7;          // labels (1822:2026 at x 24, labels 1 to the left)
constexpr std::int32_t kInfoRow0 = 177 + 20;   // TYP / KM/H / ST, pitch 19 (2026 at y 177)
constexpr std::int32_t kInfoRow1 = 234 + 20;   // load, KOST, ERTRAG (2026 at y 234)
constexpr std::int32_t kFeeBoxY = 382;         // D (6, 382): the fee box
constexpr std::int32_t kFeeCells = 10;

// The level of a click: the highest level whose map cell (x, ys + 2L) holds a track piece, else the cell's ground
// level (hypothesis: the original picks with the view level; the remake's map view has no level picking for tools).
struct MapClick {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 0;
};
std::optional<MapClick> click_cell(const net::Network& n, ScreenCell c) {
    for (int level = net::kDrLevels - 1; level >= 0; --level) {
        const int y = c.ys + 2 * level;
        if (!net::MapLayers::inside(c.x, y)) {
            continue;
        }
        if (n.map.track_sprite(c.x, y, level) != net::kNoSprite || n.map.ground_level(c.x, y) == level) {
            return MapClick{.x = c.x, .y = y, .level = level};
        }
    }
    return std::nullopt;
}

// The slots of the kind in number order: trains 0..29, buses 30..49 and with tweak.more_buses 52..61 (#377).
std::vector<unsigned> class_slots(const net::Network& n, bool bus) {
    std::vector<unsigned> out;
    const unsigned count = bus ? net::bus_count(n.rules) : net::kFirstBusSlot;
    for (unsigned i = 0; i < count; ++i) {
        out.push_back(bus ? net::bus_slot(i) : i);
    }
    return out;
}

// #214 (Modern): the first slot of the kind (separate numbering) that satisfies `want`.
template <class Pred>
std::optional<int> first_slot(const net::Network& n, bool bus, Pred want) {
    for (const unsigned s : class_slots(n, bus)) {
        if (want(n.vehicles[s])) {
            return static_cast<int>(s);
        }
    }
    return std::nullopt;
}

class PlacementTool final : public MapToolWindow {
public:
    explicit PlacementTool(const WindowEntry& entry) : MapToolWindow(entry), bus_(tool() == 6) {
        grid_.columns = 5;
        grid_.rows = 6;
        grid_.buses = bus_;
        set_price_box_y(kFeeBoxY);
        set_price_cell(104, 4);  // captures tools/02 and 07: the fee's last cell at x 104, 4 rows below the box
        // 16.1 step 2: opening tool 1 or 6 clears the reversal marks (42b4:07c6).
        selections().reverse_marks.fill(false);
    }

    void close(WindowContext& ctx) override {
        // 16.1 step 7: the marked vehicles are reversed (42b4:07e2), then the window closes.
        auto& marks = selections().reverse_marks;
        for (std::size_t slot = 0; slot < marks.size(); ++slot) {
            if (marks[slot]) {
                const cmd::Result r = ctx.issue(cmd::VehicleReverse{.slot = static_cast<std::int32_t>(slot)});
                OA4_LOG_INFO("app", "tool {}: reversal mark of slot {} -> {}", tool(), slot,
                             cmd::reason_name(r.reason));
                marks[slot] = false;
            }
        }
        MapToolWindow::close(ctx);
    }

protected:
    [[nodiscard]] bool placeable() const noexcept override { return true; }

    void on_window_drawn(WindowContext& ctx) override {
        // Modern (#214): the first vehicle that is bought but not yet on the map; none keeps the original's choice.
        if (ctx.modern_ui() && !remove_mode()) {
            if (const net::Network* n = ctx.network()) {
                if (const std::optional<int> s =
                        first_slot(*n, bus_, [](const net::Vehicle& v) { return v.model != 0 && !v.on_map(); })) {
                    selected() = *s;
                    OA4_LOG_DEBUG("app", "tool {}: first unplaced vehicle slot {} preselected", tool(), *s);
                }
            }
        }
        grid_.at = {origin().x + kPlaceGridRel.x, origin().y + kPlaceGridRel.y};
        grid_.bus_count = bus_slots(ctx.network());
    }

    void draw_state(WindowContext& ctx) override {
        if (!grid_table_added_) {
            add_hit_table({grid_.hit_entry(), ui::HitEntry{}});
            grid_table_added_ = true;
        }
        const ui::CursorPause pause(ctx.desktop());
        const bool hovered = ctx.desktop().hover().suspend(ctx.desktop().canvas());
        mark_buttons(ctx, static_cast<std::uint16_t>(kBuildButton + (remove_mode() ? 1 : 0)), 0, 1);
        const int slot = selected();
        draw_vehicle_grid(ctx, grid_, slot);
        const net::Vehicle* v = vehicle(ctx, slot);
        draw_info_frames(ctx, static_cast<std::uint32_t>(tool() + 30), origin());
        draw_load_box(ctx, v, {origin().x + kLoadBoxRel.x, origin().y + kLoadBoxRel.y});
        draw_vehicle_info(ctx, v, origin().x + kInfoRelX, kInfoRow0, kInfoRow1);
        if (const net::Network* n = ctx.network()) {
            // vehicle_place_fee (42b4:0890) of the selected slot, shown as c / 4 (/ 6 dollars, / 10 pounds; #274).
            show_price(
                ctx,
                net::place_fee(*n, static_cast<unsigned>(slot), remove_mode()) / sim::money_divisor(n->rules.params),
                kFeeCells);
        }
        ctx.desktop().hover().resume(ctx.desktop().canvas(), hovered);
    }

    void on_button(WindowContext& ctx, std::uint16_t id) override {
        if (const std::optional<int> slot = grid_.slot_of(id)) {
            selected() = *slot;
            OA4_LOG_DEBUG("app", "tool {}: vehicle slot {} selected", tool(), *slot);
            draw_state(ctx);
        }
    }

    // Ctrl went down or up (#317): the cursor cell shows the removal marker or the plain outline again.
    void on_mode(WindowContext& ctx) override { on_cursor(ctx, cursor_cell()); }

    void on_press(WindowContext& ctx, ScreenCell cell) override {
        const net::Network* n = ctx.network();
        if (n == nullptr) {
            return;
        }
        const std::optional<MapClick> at = click_cell(*n, cell);
        if (!at) {
            OA4_LOG_DEBUG("app", "tool {}: click at screen cell ({}, {}) is off the map", tool(), cell.x, cell.ys);
            return;
        }
        const int slot = selected();
        // Modern (#215): Ctrl + click takes the vehicle under the cursor off the map, the remove mode's command.
        if (remove_mode() || ctx.remove_key_held()) {
            build(ctx, cmd::VehicleRemove{
                           .x = at->x, .y = at->y, .level = at->level, .bus_tool = bus_ ? 1 : 0, .selected = slot});
        } else {
            const net::Vehicle& v = n->vehicles[static_cast<std::size_t>(slot)];
            if (v.model != 0 && v.on_map()) {
                toggle_mark(slot, v, *at);
                return;
            }
            build(ctx, cmd::VehiclePlace{.slot = slot, .x = at->x, .y = at->y, .level = at->level});
        }
        draw_state(ctx);
    }

    void on_cursor(WindowContext& ctx, std::optional<ScreenCell> cell) override {
        if (cell) {
            if (const std::vector<ScreenCell> cars = ctrl_removal_cells(ctx, *cell); !cars.empty()) {
                show_removal_marker(ctx, *cell, cars);
                return;
            }
            show_outline(ctx, {*cell});
        } else {
            hide_outline(ctx);
        }
    }

    // Ctrl is the temporary remove mode (#317): the green button follows it, the mode byte stays.
    [[nodiscard]] bool ctrl_switches_mode() const noexcept override { return true; }

private:
    // Cells of the vehicle under `cell` while Ctrl is held (Modern, #215); empty otherwise.
    [[nodiscard]] std::vector<ScreenCell> ctrl_removal_cells(WindowContext& ctx, ScreenCell cell) const {
        std::vector<ScreenCell> out;
        const net::Network* n = ctx.network();
        if (n == nullptr || !ctx.remove_key_held()) {
            return out;
        }
        const std::optional<MapClick> at = click_cell(*n, cell);
        if (!at) {
            return out;
        }
        for (const unsigned s : class_slots(*n, bus_)) {
            const net::Vehicle& v = n->vehicles[s];
            if (v.model == 0 || !v.on_map()) {
                continue;
            }
            const bool hit = std::any_of(v.cars.begin(), v.cars.begin() + v.n(), [&](const net::Car& c) {
                return c.x == at->x && c.y == at->y && static_cast<std::int32_t>(c.level & 0x0FU) == at->level;
            });
            if (hit) {
                for (unsigned j = 0; j < v.n(); ++j) {
                    out.push_back({v.cars[j].x, v.cars[j].y - 2 * static_cast<std::int32_t>(v.cars[j].level & 0x0FU)});
                }
                break;
            }
        }
        return out;
    }

    // The green remove marker of #196 over the vehicle's cars.
    void show_removal_marker(WindowContext& ctx, ScreenCell cell, const std::vector<ScreenCell>& cars) {
        show_outline(ctx, cars);
        if (const net::Network* n = ctx.network()) {
            if (const std::optional<MapClick> at = click_cell(*n, cell)) {
                set_green_removal(true);
                show_ghost(
                    ctx,
                    cmd::VehicleRemove{
                        .x = at->x, .y = at->y, .level = at->level, .bus_tool = bus_ ? 1 : 0, .selected = selected()},
                    true, cars);
                set_green_removal(false);
            }
        }
    }

    [[nodiscard]] int& selected() noexcept { return bus_ ? selections().place_bus : selections().place_train; }

    // 42b4:080a: a click on a car of the selected vehicle that is already on the map toggles its reversal mark.
    void toggle_mark(int slot, const net::Vehicle& v, const MapClick& at) const {
        for (unsigned j = 0; j < v.n(); ++j) {
            const net::Car& car = v.cars[j];
            if (car.x == at.x && car.y == at.y && static_cast<std::int32_t>(car.level & 0x0FU) == at.level) {
                bool& mark = selections().reverse_marks[static_cast<std::size_t>(slot)];
                mark = !mark;
                OA4_LOG_INFO("app", "tool {}: reversal mark of slot {} {}", tool(), slot, mark ? "set" : "cleared");
                return;
            }
        }
        OA4_LOG_DEBUG("app", "tool {}: slot {} is on the map; the click is not on one of its cars", tool(), slot);
    }

    bool bus_;
    VehicleGrid grid_;
    bool grid_table_added_ = false;
};

// ---------------------------------------------------------------------------------------------------------------
// Purchase (windows 32 / 37)

constexpr std::int32_t kTrainWindow = 32;
constexpr std::uint8_t kModelFrame = 0x0F;  // 33d2:0752 / 3465:0538: every model cell's frame
constexpr std::uint8_t kModelMark = 0xCC;   // the chosen model's frame
constexpr std::int32_t kFirstBusModel = 43;
constexpr std::int32_t kLastModel = 52;
// TECHNISCHE ANGABEN picture TCARD<model - 1>.256 (33d2:05e0), window relative: trains (264, 240), buses (8, 240).
constexpr render::Point kTrainCardRel{264, 240};
constexpr render::Point kBusCardRel{8, 240};

// One model frame (inclusive corners, screen coordinates).
struct ModelFrame {
    std::int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

// The frames of 33d2:0752 (trains) and 3465:0538 (buses), ui.md 16.4: 20 pixels high, so neighbouring frames share
// a line. Trains: 3 columns x 10 rows of models 1..30, then two columns of one monorail row (31, 32) and five
// freight rows (33..42, column-wise); buses: one column of ten (43..52).
std::vector<ModelFrame> model_frames(bool bus, render::Point at) {
    const std::int32_t ox = at.x;
    const std::int32_t oy = at.y;
    std::vector<ModelFrame> out;
    if (bus) {
        for (std::int32_t r = 0; r < 10; ++r) {
            out.push_back({ox + 8, oy + 32 + 19 * r, ox + 111, oy + 51 + 19 * r});
        }
        return out;
    }
    for (std::int32_t c = 0; c < 3; ++c) {
        for (std::int32_t r = 0; r < 10; ++r) {
            out.push_back({ox + 8 + 136 * c, oy + 33 + 19 * r, ox + 8 + 136 * (c + 1) - c / 2, oy + 52 + 19 * r});
        }
    }
    const auto lower = [&](std::int32_t c, std::int32_t i) {
        const std::int32_t y = oy + (i == 0 ? 225 : 227 + 19 * i);
        return ModelFrame{ox + 8 + 124 * c, y, ox + 132 + 123 * c, y + 19};
    };
    for (std::int32_t c = 0; c < 2; ++c) {
        out.push_back(lower(c, 0));
    }
    for (std::int32_t c = 0; c < 2; ++c) {
        for (std::int32_t i = 1; i <= 5; ++i) {
            out.push_back(lower(c, i));
        }
    }
    return out;  // index = model - 1
}

// P widgets 10..13 of the window (33d2:05a0): the whole picture SYARYO<n - 9>.256, opaque, at the record's position.
void draw_model_pictures(WindowContext& ctx, std::uint32_t fmt_id, render::Point at) {
    ui::Desktop& desk = ctx.desktop();
    const formats::A4Fmt* fmt = desk.resources().fmt;
    if (fmt == nullptr) {
        return;
    }
    for (const formats::FmtRecord& r : fmt->window(fmt_id).records) {
        if (r.type != 'P' || r.numbers.size() < 3 || r.numbers[2] < 10 || r.numbers[2] > 13) {
            continue;
        }
        const std::string name = std::format("SYARYO{}.256", r.numbers[2] - 9);
        if (!desk.draw_picture(name, at.x + r.numbers[0], at.y + r.numbers[1])) {
            OA4_LOG_WARN("app", "vehicle purchase: model picture {} of window {} not drawn", name, fmt_id);
        }
    }
}

// Remake hit ids of the A4.FMT boxes (the P widgets have no entries in the remake's table, so the boxes start at
// 1000; the original's ids in brackets, transport.md 6.1).
constexpr std::uint16_t kBuy = 1000;      // KAUF (0x3EF)
constexpr std::uint16_t kSell = 1001;     // VERK (0x3F0)
constexpr std::uint16_t kCars2 = 1002;    // 2..5 (0x3F2..0x3F5), train window only
constexpr std::uint16_t kTrainOk = 1006;  // OK (0x3F6)
constexpr std::uint16_t kBusOk = 1002;

constexpr std::uint16_t kFirstModelEvent = 0x1C8;     // kind 210: model 1
constexpr std::uint16_t kFirstBusModelEvent = 0x1F2;  // kind 252: model 43

struct ModelColumn {
    std::int32_t kind = 0;
    std::int32_t dx = 0;
    std::int32_t dy = 0;
    std::int32_t w = 0;
    std::int32_t rows = 0;
};

class PurchaseWindow final : public GameWindow {
public:
    explicit PurchaseWindow(const WindowEntry& entry)
        : bus_(entry.fmt_id != kTrainWindow), fmt_id_(static_cast<std::uint32_t>(entry.fmt_id)) {
        grid_.buses = bus_;
        grid_.columns = 5;
        grid_.rows = 6;
    }

    // Better menus (#143): the dialog may stand beside the left menu, which then stays clickable.
    [[nodiscard]] bool passes_menu_clicks() const noexcept override { return at_.x > kToolWindowAt.x; }

    Step open(WindowContext& ctx) override {
        OA4_LOG_SCOPE("PurchaseWindow::open", "window={}", fmt_id_);
        try {
            at_ = window_origin(ctx, fmt_window_size(ctx, fmt_id_));
            grid_.at = {at_.x + (bus_ ? 117 : 421), at_.y + 33};
            grid_.bus_count = bus_slots(ctx.network());
            draw_fmt(ctx, fmt_id_, at_);
            draw_model_pictures(ctx, fmt_id_, at_);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "vehicle purchase: A4.FMT window {} not drawn ({})", fmt_id_, e.what());
            return Step::close;
        }
        ui::HitTable t{grid_.hit_entry()};
        for (const ModelColumn& c : columns()) {
            t.push_back(model_entry(c, at_));
        }
        t.push_back(ui::HitEntry{});
        add_hit_table(std::move(t));
        // Modern (#214): the first free slot of the kind; all used keeps the original's choice.
        if (ctx.modern_ui() && !selling()) {
            if (const net::Network* n = ctx.network()) {
                if (const std::optional<int> s =
                        first_slot(*n, bus_, [](const net::Vehicle& v) { return v.model == 0; })) {
                    slot() = *s;
                    OA4_LOG_DEBUG("app", "vehicle purchase {}: first free slot {} preselected", fmt_id_, *s);
                }
            }
        }
        if (selling() && slot_model(ctx) != 0) {
            model() = slot_model(ctx);
        }
        draw_state(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        auto& sel = selections();
        if (code == kBuy || code == kSell) {
            sell_mode() = code == kSell;
        } else if (!bus_ && code >= kCars2 && code < kCars2 + 4) {
            sel.buy_cars = code - kCars2 + 2;
        } else if (code == (bus_ ? kBusOk : kTrainOk)) {
            confirm(ctx);
        } else if (const std::optional<int> s = grid_.slot_of(code)) {
            slot() = *s;
        } else if (const std::optional<int> m = model_of(code)) {
            model() = *m;
        } else {
            return Step::keep;
        }
        OA4_LOG_DEBUG("app", "vehicle purchase {:#x}: mode {} slot {} model {} cars {}", code,
                      selling() ? "sell" : "buy", slot(), model(), sel.buy_cars);
        draw_state(ctx);
        return Step::keep;
    }

    // Modern (#318): a held Ctrl is the sell mode for as long as it is down; the stored mode stays.
    void on_poll(WindowContext& ctx) override {
        if (const bool held = ctx.remove_key_held(); held != ctrl_) {
            ctrl_ = held;
            OA4_LOG_DEBUG("app", "vehicle purchase {}: Ctrl {}: {} mode", fmt_id_, held ? "held" : "released",
                          selling() ? "sell" : "buy");
            draw_state(ctx);
        }
    }

private:
    [[nodiscard]] bool selling() const noexcept { return sell_mode() || ctrl_; }
    [[nodiscard]] bool& sell_mode() const noexcept {
        return bus_ ? selections().bus_sell_mode : selections().sell_mode;
    }
    [[nodiscard]] int& slot() const noexcept { return bus_ ? selections().buy_bus_slot : selections().buy_slot; }
    [[nodiscard]] int& model() const noexcept { return bus_ ? selections().buy_bus_model : selections().buy_model; }
    [[nodiscard]] int slot_model(WindowContext& ctx) const {
        const net::Vehicle* v = vehicle(ctx, slot());
        return v != nullptr ? v->model : 0;
    }

    [[nodiscard]] std::vector<ModelColumn> columns() const {
        if (bus_) {
            return {{.kind = 252, .dx = 8 + 1, .dy = 33, .w = 102, .rows = 10}};  // P 13 at (8, 33)
        }
        // P 10 at (8, 34): three columns of ten passenger trains; P 12 at (8, 226): the monorails, then the freight
        // trains in two columns of five from y + 21 (ui.md 2.9; widths of 242 / 247 hypothesis).
        return {{.kind = 210, .dx = 8 + 1, .dy = 34, .w = 135, .rows = 10},
                {.kind = 220, .dx = 8 + 137, .dy = 34, .w = 135, .rows = 10},
                {.kind = 230, .dx = 8 + 273, .dy = 34, .w = 134, .rows = 10},
                {.kind = 240, .dx = 8 + 1, .dy = 226, .w = 123, .rows = 1},
                {.kind = 241, .dx = 8 + 125, .dy = 226, .w = 122, .rows = 1},
                {.kind = 242, .dx = 8 + 1, .dy = 226 + 21, .w = 123, .rows = 5},
                {.kind = 247, .dx = 8 + 125, .dy = 226 + 21, .w = 122, .rows = 5}};
    }

    [[nodiscard]] static ui::HitEntry model_entry(const ModelColumn& c, render::Point at) {
        ui::HitEntry e;
        e.kind = c.kind;
        e.columns = 1;
        e.cell_w = c.w;
        e.gap_x = 1;
        e.rows = c.rows;
        e.cell_h = 18;
        e.gap_y = 1;
        e.x0 = at.x + c.dx;
        e.y0 = at.y + c.dy;
        e.flags = 0x1007;  // XOR outline in colour 7 as hover (ui.md 2.9)
        return e;
    }

    [[nodiscard]] std::optional<int> model_of(std::uint16_t id) const {
        const int first = bus_ ? kFirstBusModelEvent : kFirstModelEvent;
        const int count = bus_ ? 10 : 42;
        const int k = static_cast<int>(id) - first;
        if (k < 0 || k >= count) {
            return std::nullopt;
        }
        return (bus_ ? 43 : 1) + k;
    }

    // Box `index` of the window's A4.FMT table; empty when the file has fewer boxes (a different or modded file).
    [[nodiscard]] render::Rect box(std::size_t index) const {
        if (hit_tables().empty() || index >= hit_tables().front().size() ||
            hit_tables().front()[index].kind == ui::kHitEnd) {
            OA4_LOG_WARN("app", "vehicle purchase: window {} has no box {}", fmt_id_, index);
            return {};
        }
        const ui::HitEntry& e = hit_tables().front()[index];
        return {e.x1, e.y1, e.x2 - e.x1 + 1, e.y2 - e.y1 + 1};
    }

    void draw_state(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        const auto& sel = selections();
        mark_box(ctx, box(0), !selling());
        mark_box(ctx, box(1), selling());
        if (!bus_) {
            for (int k = 0; k < 4; ++k) {
                mark_box(ctx, box(static_cast<std::size_t>(2 + k)), sel.buy_cars == k + 2);
            }
        }
        draw_vehicle_grid(ctx, grid_, slot());
        draw_model_frames(ctx);
        draw_card(ctx);
        draw_price(ctx);
        draw_ok(ctx);
        draw_data(ctx);
        desk.hover().resume(desk.canvas(), hovered);
    }

    // 33d2:0752 / 3465:0538: all frames in 0x0F, then the chosen model's frame in 0xCC.
    void draw_model_frames(WindowContext& ctx) const {
        ui::Canvas& canvas = ctx.desktop().canvas();
        const std::vector<ModelFrame> frames = model_frames(bus_, at_);
        for (const ModelFrame& f : frames) {
            canvas.outline(f.x0, f.y0, f.x1, f.y1, kModelFrame);
        }
        const int k = model() - (bus_ ? kFirstBusModel : 1);
        if (k >= 0 && k < static_cast<int>(frames.size())) {
            const ModelFrame& f = frames[static_cast<std::size_t>(k)];
            canvas.outline(f.x0, f.y0, f.x1, f.y1, kModelMark);
        }
    }

    // TECHNISCHE ANGABEN picture (33d2:05e0): TCARD<model - 1>.256 for models 1..52, in sell mode the chosen slot's
    // model; nothing for an empty slot (the previous picture stays, like the original).
    void draw_card(WindowContext& ctx) const {
        const int m = selling() ? slot_model(ctx) : model();
        if (m < 1 || m > kLastModel) {
            return;
        }
        const render::Point rel = bus_ ? kBusCardRel : kTrainCardRel;
        const render::Point at{at_.x + rel.x, at_.y + rel.y};
        if (!ctx.desktop().draw_picture(std::format("TCARD{:02}.256", m - 1), at.x, at.y)) {
            OA4_LOG_WARN("app", "vehicle purchase: TCARD picture of model {} not drawn", m);
        }
    }

    // The price box (D under WAGENANZAHL / the bus grid): the buy price of the chosen model and cars, in sell mode
    // the sale value of the chosen slot's vehicle (transport.md 6.1).
    [[nodiscard]] std::int32_t price(WindowContext& ctx) const {
        const net::Network* n = ctx.network();
        if (n == nullptr) {
            return 0;
        }
        if (selling()) {
            const net::Vehicle& v = n->vehicles[static_cast<std::size_t>(slot())];
            if (v.model == 0) {
                return 0;
            }
            return bus_ ? net::bus_sale_value(n->tables, v.model, n->rules.params)
                        : net::train_price(n->tables, v.model, v.cars_n, true, n->rules.params);
        }
        return bus_ ? net::bus_price(n->tables, static_cast<unsigned>(model()), n->rules.params)
                    : net::train_price(n->tables, static_cast<unsigned>(model()),
                                       static_cast<unsigned>(selections().buy_cars), false);
    }

    void draw_price(WindowContext& ctx) const {
        const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
        if (f16 == nullptr) {
            return;
        }
        const render::Point b =
            bus_ ? render::Point{at_.x + 117, at_.y + 154} : render::Point{at_.x + 421, at_.y + 196};
        // Last cell at box x + 83, glyph rows from y + 3 (captures tools/03 and 08).
        ui::draw_number(ctx.desktop().canvas(), *f16, price(ctx), b.x + 83, b.y + 3, 11, ui::number_format::box);
    }

    // KAUF<OK> / VERK<OK>: the text of the OK box is written by the display routine (the record's text is empty).
    void draw_ok(WindowContext& ctx) const {
        const render::Rect b = box(bus_ ? 2 : 6);
        if (b.w <= 2 || b.h <= 2) {
            return;
        }
        ui::Canvas& canvas = ctx.desktop().canvas();
        canvas.box(b.x + 1, b.y + 1, b.x + b.w - 2, b.y + b.h - 2, vcolour::cell);
        const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
        if (f16 == nullptr) {
            return;
        }
        const std::string s =
            selling() ? ui_text(ctx, fmt_id_, "VERK<OK>", "SELL<OK>") : ui_text(ctx, fmt_id_, "KAUF<OK>", "BUY<OK>");
        // BUSAUSWAHL centres in a box 4 px narrower than its record (ink from x 148 in capture tools/08, #90);
        // ZUGAUSWAHL centres in the full width.
        const std::int32_t off = ui::FmtRenderer::centred_text_offset(bus_ ? b.w - 4 : b.w, s.size());
        ui::draw_text16(canvas, *f16, s, b.x + off + 1, b.y + 4, ui::colour::black);
    }

    // TECHNISCHE ANGABEN: model name, type text (DS:0x07C0), KAPAZITÄT (passengers per car, "-" for freight),
    // GRUNDTARIF (fare / 4).
    void draw_data(WindowContext& ctx) const {
        const net::Network* n = ctx.network();
        const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
        if (n == nullptr || f16 == nullptr) {
            return;
        }
        // 33d2:05e0 prints at (x + 8, y + 46) of the TCARD picture; the cells' glyph rows start 2 lower than the
        // e records' (captures tools/03 and 08: name y 302, KAPAZITÄT value 321, GRUNDTARIF value 340).
        const std::int32_t x = at_.x + (bus_ ? 8 : 264);
        const std::int32_t y = at_.y + 284;
        // The same routine as the picture (33d2:05e0): the chosen model, in VERK mode the chosen slot's; nothing for
        // an empty slot.
        const int m = selling() ? slot_model(ctx) : model();
        if (m < 1 || m > kLastModel || m >= static_cast<int>(net::kModelCount)) {
            return;
        }
        const VehicleTexts& texts = ctx.vehicle_texts();
        if (texts.loaded() && m < static_cast<int>(VehicleTexts::kModels)) {
            draw_cells(ctx, texts.model_name[static_cast<std::size_t>(m)], x + 8, y + 2, vcolour::white);
            draw_cells(ctx, texts.type_name[static_cast<std::size_t>(m)], x + 80, y + 2, vcolour::white);
        }
        const auto um = static_cast<std::uint32_t>(m);
        const std::int32_t value_x = x + 144;  // last cell of the number (capture tools/01)
        const bool freight = m >= 33 && m <= 42;
        if (freight) {
            draw_cells(ctx, "    -", value_x - 32, y + 19 + 2, vcolour::white);
        } else {
            draw_field(ctx, n->tables.u8(0x01C6 + um), value_x, y + 19 + 2);
        }
        draw_field(ctx, n->tables.u16(0x0158 + 2 * um) / sim::money_divisor(n->rules.params), value_x, y + 38 + 2);
    }

    static void draw_field(WindowContext& ctx, std::int32_t value, std::int32_t x, std::int32_t y) {
        const std::string cells = ui::number_cells(value, 5, ui::number_format::count);
        std::string field(5, ' ');
        for (std::size_t i = 0; i < cells.size() && i < field.size(); ++i) {
            field[field.size() - 1 - i] = cells[cells.size() - 1 - i];
        }
        draw_cells(ctx, field, x - 32, y, vcolour::white);
    }

    void confirm(WindowContext& ctx) {
        const cmd::Command c = selling()
                                   ? cmd::Command{cmd::VehicleSell{.slot = slot()}}
                                   : cmd::Command{cmd::VehicleBuy{
                                         .slot = slot(), .model = model(), .cars = bus_ ? 1 : selections().buy_cars}};
        const cmd::Result r = ctx.issue(c);
        OA4_LOG_INFO("app", "vehicle purchase: {} -> {} (amount {})", cmd::to_string(c), cmd::reason_name(r.reason),
                     r.amount);
        if (r.message_a != 0 || r.message_b != 0) {
            ctx.message(r.message_a, r.message_b);
        }
    }

    bool bus_;
    bool ctrl_ = false;  // Ctrl held (Modern)
    std::uint32_t fmt_id_;
    VehicleGrid grid_;
    render::Point at_ = kToolWindowAt;  // top-left corner of the window
};

}  // namespace
}  // namespace oa4::app::tools

namespace oa4::app::factory {

std::unique_ptr<GameWindow> vehicle_tools(const WindowEntry& entry) {
    const int k = static_cast<int>(entry.event) - 0x100;
    if (k == 1 || k == 6) {
        return std::make_unique<tools::PlacementTool>(entry);
    }
    return std::make_unique<tools::PurchaseWindow>(entry);
}

}  // namespace oa4::app::factory
