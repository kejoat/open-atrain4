// Right panel: vehicle number grid and vehicle info (ui.md 10). Package G13.
//
// A non-modal window over the lower right panel (MENUSATB / MENUSATC): the TRAIN / BUS choice, the number grid
// (1822:1ada) and, at stage 3, the info of the chosen vehicle (1822:2026). The info is redrawn only on panel events:
// a number or TRAIN / BUS click, a click on the info box (0xDF) and a redraw of the whole screen; the clock and the
// simulation never touch it (ui.md 10 "Refresh").
#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <optional>
#include <string>

#include "../tools/vehicle_ui.hpp"
#include "factories.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/map_panel.hpp"
#include "oa4/app/windows/vehicle_texts.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/exe_layout.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/ui/hit.hpp"
#include "oa4/ui/map_layout.hpp"

namespace oa4::app {

VehicleTexts read_vehicle_texts_from_exe(std::span<const std::uint8_t> exe) {
    // A known build through its layout (issue #174); any other file with the reference offsets.
    const formats::ExeLayout* layout = formats::find_exe_layout(exe);
    const formats::ExeDgroup dg(exe, layout != nullptr ? *layout : formats::reference_exe_layout());
    const auto u16 = [&](std::size_t file) {
        return static_cast<std::size_t>(exe[file]) | (static_cast<std::size_t>(exe[file + 1]) << 8U);
    };
    // A table of far pointers at DS:`ds`; each target string is NUL-terminated in DS.
    const auto strings = [&](std::uint32_t ds, auto&& out, std::size_t count) {
        const std::optional<std::uint32_t> table = dg.pointer_table(ds);
        if (!table) {
            throw formats::FormatError(
                std::format("vehicle texts: the {} build has no table for DS:{:#06x}", dg.layout().name, ds));
        }
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t at =
                dg.own(static_cast<std::uint32_t>(u16(dg.own(*table + 4 * static_cast<std::uint32_t>(i), 2))));
            std::size_t end = at;
            while (end < exe.size() && exe[end] != 0) {
                ++end;
            }
            if (end >= exe.size()) {
                throw formats::FormatError(
                    std::format("vehicle texts: string at file offset {:#x} is unterminated", at));
            }
            out(i, std::string(reinterpret_cast<const char*>(exe.data()) + at, end - at));
        }
    };
    VehicleTexts t;
    strings(0x0A3C, [&](std::size_t i, std::string s) { t.model_name[i] = std::move(s); }, t.model_name.size());
    strings(0x07C0, [&](std::size_t i, std::string s) { t.type_name[i] = std::move(s); }, t.type_name.size());
    strings(0x034E, [&](std::size_t i, std::string s) { t.state_name[i] = std::move(s); }, t.state_name.size());
    strings(0x038C, [&](std::size_t i, std::string s) { t.speed_name[i] = std::move(s); }, t.speed_name.size());
    strings(0x0BD4, [&](std::size_t i, std::string s) { t.label[i] = std::move(s); }, t.label.size());
    strings(0x0DB2, [&](std::size_t i, std::string s) { t.stop_title[i] = std::move(s); }, t.stop_title.size());
    strings(0x0BB8, [&](std::size_t i, std::string s) { t.kind_title[i] = std::move(s); }, t.kind_title.size());
    const std::size_t colour = dg.at(0x42, t.model_colour.size());
    std::copy_n(exe.begin() + static_cast<std::ptrdiff_t>(colour), t.model_colour.size(), t.model_colour.begin());
    return t;
}

namespace {

namespace net = sim::transport;

// Palette indices (palette files, ui.md 10): cell background, selection green, text colours, panel grey.
constexpr std::uint8_t kCellBg = 0x0B;
constexpr std::uint8_t kSelected = 0xCB;
constexpr std::uint8_t kOnMapText = 0xBB;
constexpr std::uint8_t kSelectedText = 0xBF;
constexpr std::uint8_t kOffMapText = 0x0F;
constexpr std::uint8_t kPanelBg = 0x0C;

// Events (ui.md 4.4, 10).
constexpr std::uint16_t kEvTrains = 0xDC;
constexpr std::uint16_t kEvBuses = 0xDD;
constexpr std::uint16_t kEvInfo = 0xDF;
constexpr std::uint16_t kEvLastChoice = 0xE0;  // 0xDE..0xE0 belong to window 0 and change nothing
constexpr std::int32_t kTrainKind = 110;       // 110 + 246 = 0x164: the first number event
constexpr std::int32_t kBusKind = 140;         // buses continue at +30 (stored slot, ui.md 10)
// Buses 21..30 of tweak.more_buses (#377): a grid of their own far above the others, since 140 + 20 would run into
// window 1's train grid (kind 160).
constexpr std::int32_t kExtraBusKind = 2800;

// Geometry relative to the left edge of the satellite panel (ui.md 4.4, 10); y is absolute (the panels are top
// anchored, the widescreen layout only lengthens them downwards).
constexpr std::int32_t kButtonY1 = 167;
constexpr std::int32_t kButtonY2 = 184;
constexpr std::int32_t kGridY = 188;  // 166 + 22 (1822:1ada)
constexpr std::int32_t kCellW = 19;
constexpr std::int32_t kCellH = 15;
constexpr std::int32_t kInfoY1 = 289;
constexpr std::int32_t kInfoY2 = 306;
constexpr std::int32_t kRightColumn = 48;  // the buttons and the pad stay in the right 48 pixels

// Right edge of the TRAIN button: the per-stage patch (3df6:0096) enables x_sat + 8..46 at stage 2 (the panel is only
// 96 pixels wide there) and 8..56 at stage 3 (ui.md 4.4). The mark recolours the same box.
constexpr std::int32_t train_button_right(int stage) noexcept {
    return stage == 2 ? 46 : 56;
}

// 3df6:13c4 (all editions, verified in the German CD, #285): in scenario 1 the toggle of stage 1 / 2 does nothing;
// stage 3's two buttons set their own choice. Classic only (the Modern panel is not tied to the satellite stage).
constexpr unsigned kToggleBlockedScenario = 1;

constexpr int kTrainSlots = 30;
constexpr int kBusSlots = 20;  // the original's; tools::bus_slots() gives 30 with tweak.more_buses (#377)

struct Geometry {
    std::int32_t x = 480;  // x_sat
    int stage = 3;
    int columns = 5;
    std::int32_t clip = 592;  // numbers right of it are not drawn (1822:1ada)
};

// "Marks" a box (1822:1362): recolours the cell background and its text to the selected or the normal look.
void mark(render::Framebuffer8& fb, render::Rect box, bool selected) {
    const std::uint8_t from_bg = selected ? kCellBg : kSelected;
    const std::uint8_t to_bg = selected ? kSelected : kCellBg;
    const std::uint8_t from_text = selected ? kOnMapText : kSelectedText;
    const std::uint8_t to_text = selected ? kSelectedText : kOnMapText;
    for (std::int32_t y = box.y; y < box.y + box.h; ++y) {
        for (std::int32_t x = box.x; x < box.x + box.w; ++x) {
            if (x < 0 || y < 0 || x >= fb.width() || y >= fb.height()) {
                continue;
            }
            const std::uint8_t p = fb.at({x, y});
            if (p == from_bg) {
                fb.put({x, y}, to_bg);
            } else if (p == from_text) {
                fb.put({x, y}, to_text);
            }
        }
    }
}

// One panel's choice (DS:0x0EB8 + 2w bus flag, 0x0EC0 + 2w train, 0x0EC4 + 2w bus).
struct Choice {
    bool buses = false;
    int train = 1;
    int bus = 1;
    [[nodiscard]] int shown() const noexcept { return buses ? bus : train; }
    [[nodiscard]] int slot_of(int number) const noexcept {
        return buses ? static_cast<int>(net::bus_slot(static_cast<unsigned>(number - 1))) : number - 1;
    }
};

// Window 1's codes (its table DS:0x2DEE): TRAIN / BUS / info +5 (0xE1, 0xE2, 0xE4; 3df6:13c4 subtracts 5), the number
// grid 50 further (0x196..., `1177:2f66(1, n)`).
constexpr std::uint16_t kWindow1Choice = 5;
constexpr std::int32_t kWindow1Grid = 50;
// Window 2 (Modern, #187): its panel's codes are window 0's + 0x700 (map_panel.hpp), so TRAIN / BUS / info 0x7DC,
// 0x7DD, 0x7DF and the number grid 0x740... (kind 110 + 1500 + 246), the bus grid 0x75E...
constexpr std::int32_t kWindow2Grid = 1500;

constexpr int kPanels = 3;

[[nodiscard]] std::uint16_t choice_offset(int w) noexcept {
    return w == 2 ? panel::kWindow2Offset : (w == 1 ? kWindow1Choice : std::uint16_t{0});
}
[[nodiscard]] std::int32_t grid_offset(int w) noexcept {
    return w == 2 ? kWindow2Grid : (w == 1 ? kWindow1Grid : 0);
}

class VehiclePanel final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        if (ctx.network() == nullptr) {
            return Step::close;  // title screen or no transport model: nothing to show
        }
        draw_all(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        for (int w = 0; w < kPanels; ++w) {
            const std::optional<Geometry> g = geometry(ctx, w);
            if (!g) {
                continue;
            }
            const std::uint16_t choice = choice_offset(w);
            const std::int32_t grid = grid_offset(w);
            Choice& c = choice_[static_cast<std::size_t>(w)];
            bool picked = false;
            if (code >= kEvTrains + choice && code <= kEvLastChoice + choice) {
                // At stage <= 2 either button toggles the choice, at stage 3 each sets its own (ui.md 10).
                if (code == kEvTrains + choice || code == kEvBuses + choice) {
                    if (g->stage >= 3) {
                        c.buses = code == kEvBuses + choice;
                    } else if (ctx.modern_ui() || ctx.scenario() != kToggleBlockedScenario) {
                        c.buses = !c.buses;
                    } else {
                        OA4_LOG_DEBUG("app", "vehicle panel {}: the toggle is blocked in scenario 1 (3df6:13c4)", w);
                    }
                }
            } else if (code >= kTrainKind + grid + 246 && code < kTrainKind + grid + 246 + kTrainSlots) {
                c.train = code - (kTrainKind + grid + 246) + 1;
                c.buses = false;
                picked = true;
            } else if (code >= kBusKind + grid + 246 && code < kBusKind + grid + 246 + kBusSlots) {
                c.bus = code - (kBusKind + grid + 246) + 1;
                c.buses = true;
                picked = true;
            } else if (code >= kExtraBusKind + grid + 246 &&
                       code < kExtraBusKind + grid + 246 + tools::bus_slots(ctx.network()) - kBusSlots) {
                c.bus = kBusSlots + code - (kExtraBusKind + grid + 246) + 1;
                c.buses = true;
                picked = true;
            } else if (code != kEvInfo + choice) {
                continue;
            }
            OA4_LOG_DEBUG("app", "vehicle panel {} event {:#x}: {} {}", w, code, c.buses ? "bus" : "train", c.shown());
            draw(ctx, w);
            if (picked) {
                follow(ctx, w);
            }
            return Step::keep;
        }
        return Step::keep;
    }

    void on_screen_redraw(WindowContext& ctx) override { draw_all(ctx); }
    // 3df6:034e(w): the grid and info of that panel only (dual view on, window 1's stage or split, Umsatz closed).
    void on_panel_redraw(WindowContext& ctx, int window) override { draw(ctx, window); }

    [[nodiscard]] bool modal() const noexcept override { return false; }
    [[nodiscard]] bool on_right_panel() const noexcept override { return true; }

private:
    // 1177:2f66(w, n) after a number click: a vehicle on the map is brought into the middle of map window w's view.
    void follow(WindowContext& ctx, int w) const {
        const net::Network* network = ctx.network();
        if (network == nullptr) {
            return;
        }
        const Choice& c = choice_[static_cast<std::size_t>(w)];
        const net::Vehicle& v = network->vehicles.at(static_cast<std::size_t>(c.slot_of(c.shown())));
        if (!v.on_map()) {
            return;
        }
        // Modern (#192): a vehicle waiting outside the map has no place on it to show; the original jumps to the
        // portal at the map edge (verified headless), Classic keeps that.
        if (ctx.modern_ui() && (v.flags & net::kFlagOutside) != 0) {
            OA4_LOG_DEBUG("app", "vehicle panel {}: slot {} waits outside the map, the view stays", w,
                          c.slot_of(c.shown()));
            return;
        }
        const net::Car& head = v.cars[0];
        ctx.follow_vehicle_in(w, head.x, head.y, static_cast<int>(head.level & 0x0FU));
    }

    // Panel w's place; nullopt for window 1 outside the dual view and for window 2 without three views.
    [[nodiscard]] static std::optional<Geometry> geometry(WindowContext& ctx, int w) {
        Geometry g;
        const render::Size size = ctx.desktop().canvas().framebuffer().size();
        if (w == 0) {
            g.stage = std::clamp(ctx.satellite_stage(), 1, 3);
            g.x = ui::compute_map_screen_layout(size, g.stage).satellite_x;
            g.clip = size.w - kRightColumn;
        } else {
            const std::optional<WindowContext::PanelPlace> p = ctx.split_panel(w);
            if (!p) {
                return std::nullopt;
            }
            g.stage = std::clamp(p->stage, 1, 3);
            g.x = p->x_sat;
            g.clip = g.x + ui::satellite_panel_width(g.stage) - kRightColumn;
        }
        g.columns = g.stage == 3 ? 5 : (g.stage == 2 ? 2 : 0);
        return g;
    }

    void build_table(const Geometry& g, int w, int buses) {
        if (g.stage < 2) {
            return;
        }
        const Choice& c = choice_[static_cast<std::size_t>(w)];
        const std::uint16_t choice = choice_offset(w);
        const std::int32_t kinds = grid_offset(w);
        ui::HitTable t;
        t.push_back(ui::make_box(ui::kHitAbsolute, kEvTrains + choice, g.x + 8, kButtonY1,
                                 g.x + train_button_right(g.stage), kButtonY2));
        if (g.stage >= 3) {
            t.push_back(ui::make_box(ui::kHitAbsolute, kEvBuses + choice, g.x + 58, kButtonY1, g.x + 106, kButtonY2));
            t.push_back(ui::make_box(ui::kHitAbsolute, kEvInfo + choice, g.x + 58, kInfoY1, g.x + 106, kInfoY2));
        }
        ui::HitEntry grid;
        grid.kind = (c.buses ? kBusKind : kTrainKind) + kinds;
        grid.columns = g.columns;
        grid.cell_w = kCellW;
        grid.gap_x = 1;
        grid.rows = c.buses ? (kBusSlots + g.columns - 1) / g.columns : (kTrainSlots + g.columns - 1) / g.columns;
        grid.rows = std::min(grid.rows, 6);
        grid.cell_h = kCellH;
        grid.gap_y = 1;
        grid.x0 = 1000 + g.x + 8;  // >= 1000: absolute coordinates, the poll's offset is not added (hit.hpp)
        grid.y0 = 1000 + kGridY;
        t.push_back(grid);
        // Buses 21..30 (#377): the rows after bus 20 (5 and 2 columns both end a row there).
        if (c.buses && buses > kBusSlots && grid.rows < 6) {
            ui::HitEntry extra = grid;
            extra.kind = kExtraBusKind + kinds;
            extra.rows = std::min((buses - kBusSlots + g.columns - 1) / g.columns, 6 - grid.rows);
            extra.y0 = grid.y0 + 16 * grid.rows;
            t.push_back(extra);
        }
        t.push_back(ui::HitEntry{});
        add_hit_table(std::move(t));
    }

    // The hit tables of the panels (window 1 only in the dual view, window 2 only with three views).
    void build_tables(WindowContext& ctx) {
        close_fmt_windows(ctx);  // no A4.FMT window here: this only clears the old hit tables
        for (int w = 0; w < kPanels; ++w) {
            if (const std::optional<Geometry> g = geometry(ctx, w)) {
                build_table(*g, w, tools::bus_slots(ctx.network()));
            }
        }
    }

    void draw_all(WindowContext& ctx) {
        build_tables(ctx);
        for (int w = 0; w < kPanels; ++w) {
            paint(ctx, w);
        }
    }

    void draw(WindowContext& ctx, int w) {
        build_tables(ctx);
        paint(ctx, w);
    }

    void paint(WindowContext& ctx, int w) {
        const std::optional<Geometry> g = geometry(ctx, w);
        if (!g || g->stage < 2) {
            return;
        }
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        const net::Network* network = ctx.network();
        const Choice& c = choice_[static_cast<std::size_t>(w)];
        draw_grid(desk, *g, c, network, ctx.vehicle_texts());
        draw_marks(desk, *g, c, tools::bus_slots(network));
        if (g->stage >= 3) {
            draw_info(desk, *g, c, network, ctx);
        }
        desk.hover().resume(desk.canvas(), hovered);
    }

    // 1822:1ada: one 19 x 15 cell per slot with its number and, for a bought vehicle, the model colour underlined.
    static void draw_grid(ui::Desktop& desk, const Geometry& g, const Choice& c, const net::Network* network,
                          const VehicleTexts& texts) {
        ui::Canvas& canvas = desk.canvas();
        const formats::BitmapFont* digits = desk.resources().fonts.asc08l;
        const int total = c.buses ? tools::bus_slots(network) : kTrainSlots;
        const int rows = 6;
        for (int row = 0; row < rows; ++row) {
            for (int col = 0; col < g.columns; ++col) {
                const int n = row * g.columns + col + 1;
                const std::int32_t x = g.x + 8 + 20 * col;
                const std::int32_t y = kGridY + 16 * row;
                canvas.box(x, y, x + kCellW - 1, y + kCellH - 1, kCellBg);
                if (n > total) {  // bus numbers 21..30: no slot, a dash in 0x0D (1822:1ada); #377 gives them one
                    if (digits != nullptr && x < g.clip) {
                        canvas.glyph_transparent(*digits, '-', x + 6, y + 3, tools::vcolour::no_slot, 8);
                    }
                    continue;
                }
                const net::Vehicle* v =
                    network != nullptr ? &network->vehicles.at(static_cast<std::size_t>(c.slot_of(n))) : nullptr;
                if (digits != nullptr && x < g.clip) {
                    const std::uint8_t colour = v != nullptr && v->on_map() ? kOnMapText : kOffMapText;
                    if (n < 10) {
                        canvas.glyph_transparent(*digits, static_cast<std::uint8_t>('0' + n), x + 6, y + 3, colour, 8);
                    } else {
                        canvas.glyph_transparent(*digits, static_cast<std::uint8_t>('0' + n / 10), x + 1, y + 3, colour,
                                                 8);
                        const std::int32_t units_x = x + ((n < 20 && n != 11) ? 9 : 10);
                        canvas.glyph_transparent(*digits, static_cast<std::uint8_t>('0' + n % 10), units_x, y + 3,
                                                 colour, 8);
                    }
                }
                if (v != nullptr && v->model != 0 && v->model < texts.model_colour.size()) {
                    const std::uint8_t line = texts.model_colour[v->model];
                    for (std::int32_t dy = 12; dy <= 14; ++dy) {
                        canvas.line(x, y + dy, x + kCellW - 1, y + dy, line);
                    }
                }
            }
        }
    }

    // 1822:1362 on the choice buttons and the number cells.
    static void draw_marks(ui::Desktop& desk, const Geometry& g, const Choice& c, int buses) {
        render::Framebuffer8& fb = desk.canvas().framebuffer();
        mark(fb, {g.x + 8, kButtonY1, train_button_right(g.stage) - 8 + 1, kButtonY2 - kButtonY1 + 1}, !c.buses);
        if (g.stage >= 3) {
            mark(fb, {g.x + 58, kButtonY1, 49, kButtonY2 - kButtonY1 + 1}, c.buses);
        }
        const int n = c.shown() - 1;
        const int total = c.buses ? buses : kTrainSlots;
        if (n >= 0 && n < total && g.columns > 0) {
            const int row = n / g.columns;
            const int col = n % g.columns;
            if (row < 6) {
                mark(fb, {g.x + 8 + 20 * col, kGridY + 16 * row, kCellW, kCellH}, true);
            }
        }
    }

    // 1822:2026 kinds 0 and 1 at stage 3 (labels at x_sat + 7, values to x_sat + 96; an empty slot shows dashes).
    static void draw_info(ui::Desktop& desk, const Geometry& g, const Choice& c, const net::Network* network,
                          WindowContext& ctx) {
        if (desk.resources().fonts.asc16l == nullptr || !ctx.vehicle_texts().loaded() || network == nullptr) {
            return;
        }
        const net::Vehicle& v = network->vehicles.at(static_cast<std::size_t>(c.slot_of(c.shown())));
        tools::draw_vehicle_values(ctx, &v, 0, g.x + 7, 268 + 20, kPanelBg, true);
        tools::draw_vehicle_values(ctx, &v, 1, g.x + 7, 328 + 20, kPanelBg, true);
    }

    std::array<Choice, kPanels> choice_{};
};

}  // namespace

namespace factory {

std::unique_ptr<GameWindow> vehicle_panel(const WindowEntry& /*entry*/) {
    return std::make_unique<VehiclePanel>();
}

}  // namespace factory

}  // namespace oa4::app
