// Shared parts of the vehicle and schedule windows (package G3): see vehicle_ui.hpp.
#include "vehicle_ui.hpp"

#include <algorithm>
#include <exception>

#include "oa4/app/texts.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/fmt_window.hpp"
#include "oa4/ui/number_print.hpp"

namespace oa4::app::tools {
namespace net = sim::transport;

namespace {

constexpr std::int32_t kCellW = 19;
constexpr std::int32_t kCellH = 15;
constexpr std::int32_t kGridDy = 22;  // 1822:1ada: cells start 22 rows below the widget
constexpr std::int32_t kGlyphRows = 14;

[[nodiscard]] bool freight_model(unsigned model) noexcept {
    return model >= 33 && model <= 42;
}

}  // namespace

render::Rect VehicleGrid::cell(int index) const noexcept {
    const int row = index / columns;
    const int col = index % columns;
    return {at.x + 20 * col, at.y + kGridDy + 16 * row, kCellW, kCellH};
}

ui::HitEntry VehicleGrid::hit_entry() const noexcept {
    ui::HitEntry e;
    e.kind = 60;
    e.columns = columns;
    e.cell_w = kCellW;
    e.gap_x = 1;
    e.rows = std::min(rows, (slots() + columns - 1) / columns);
    e.cell_h = kCellH;
    e.gap_y = 1;
    e.x0 = at.x;
    e.y0 = at.y + kGridDy;
    e.flags = ui::kFlagHoverGrey;
    return e;
}

std::optional<int> VehicleGrid::slot_of(std::uint16_t id) const noexcept {
    const int index = static_cast<int>(id) - kGridEvent;
    if (index < 0 || index >= slots() || index >= columns * rows) {
        return std::nullopt;
    }
    return slot_at(index);
}

int VehicleGrid::index_of(int slot) const noexcept {
    if (slot < 0) {
        return -1;
    }
    const auto s = static_cast<unsigned>(slot);
    if (!buses) {
        return net::is_train_slot(s) ? slot : -1;
    }
    if (!net::is_bus_slot(s)) {
        return -1;
    }
    const auto index = static_cast<int>(net::bus_index(s));
    return index < slots() ? index : -1;
}

int bus_slots(const net::Network* n) noexcept {
    return n != nullptr ? static_cast<int>(net::bus_count(n->rules)) : kBusSlots;
}

const net::Vehicle* vehicle(WindowContext& ctx, int slot) {
    const net::Network* n = ctx.network();
    if (n == nullptr || slot < 0 || slot >= static_cast<int>(net::kAllSlots)) {
        return nullptr;
    }
    return &n->vehicles[static_cast<std::size_t>(slot)];
}

std::string vehicle_name(const net::Vehicle& v) {
    std::string s;
    for (const std::uint8_t c : v.name) {
        if (c == 0) {
            break;
        }
        s.push_back(static_cast<char>(c));
    }
    return s;
}

std::string stop_name(const net::StopTable& table, std::size_t index) {
    std::string s;
    for (std::size_t off = 0x10; off < 0x20 && off < table.stride(); ++off) {
        const std::uint8_t c = table.byte(index, off);
        if (c == 0) {
            break;
        }
        s.push_back(static_cast<char>(c));
    }
    while (!s.empty() && s.back() == ' ') {
        s.pop_back();
    }
    return s;
}

std::string ui_text(WindowContext& ctx, std::int64_t fmt_id, std::string_view de, std::string_view en) {
    return to_game_text(ctx.window_language(fmt_id) == Language::de ? de : en);
}

void mark_box(WindowContext& ctx, render::Rect box, bool on) {
    render::Framebuffer8& fb = ctx.desktop().canvas().framebuffer();
    const std::uint8_t from_bg = on ? vcolour::cell : vcolour::selected;
    const std::uint8_t to_bg = on ? vcolour::selected : vcolour::cell;
    const std::uint8_t from_text = on ? vcolour::on_map : vcolour::marked_text;
    const std::uint8_t to_text = on ? vcolour::marked_text : vcolour::on_map;
    for (std::int32_t y = std::max(box.y, 0); y < box.y + box.h && y < fb.height(); ++y) {
        for (std::int32_t x = std::max(box.x, 0); x < box.x + box.w && x < fb.width(); ++x) {
            const std::uint8_t p = fb.at({x, y});
            if (p == from_bg) {
                fb.put({x, y}, to_bg);
            } else if (p == from_text) {
                fb.put({x, y}, to_text);
            }
        }
    }
}

void draw_vehicle_grid(WindowContext& ctx, const VehicleGrid& grid, int selected_slot) {
    ui::Desktop& desk = ctx.desktop();
    ui::Canvas& canvas = desk.canvas();
    const ui::CursorPause pause(desk);
    const VehicleTexts& texts = ctx.vehicle_texts();
    // Title box (0x0B outline, 0xBF fill) with the padded 10-character title of DS:0x0BB8 at x + 10 columns - 42
    // (1822:1ada; 2965:1c7d puts the glyph rows 4 below the box top).
    const std::int32_t w = grid.columns * 20 - 1;
    canvas.box(grid.at.x + 1, grid.at.y + 1, grid.at.x + w - 2, grid.at.y + 18, vcolour::white);
    canvas.outline(grid.at.x, grid.at.y, grid.at.x + w - 1, grid.at.y + 19, vcolour::cell);
    if (const formats::BitmapFont* f16 = desk.resources().fonts.asc16l) {
        if (texts.loaded()) {
            ui::draw_text16(canvas, *f16, texts.kind_title[grid.buses ? 1 : 0], grid.at.x + 10 * grid.columns - 42,
                            grid.at.y + 4, ui::colour::black);
        } else {
            const std::string title =
                grid.buses ? ui_text(ctx, -1, "BUSSE", "BUSES") : ui_text(ctx, -1, "ZÜGE", "TRAINS");
            const std::int32_t off = ui::FmtRenderer::centred_text_offset(w, title.size());
            ui::draw_text16(canvas, *f16, title, grid.at.x + off, grid.at.y + 4, ui::colour::black);
        }
    }
    const formats::BitmapFont* digits = desk.resources().fonts.asc08l;
    // Every cell of the grid is drawn; the bus grid's numbers 21..30 have no slot and show a dash in 0x0D (with
    // tweak.more_buses they are slots 52..61, #377).
    const int cells = grid.columns * grid.rows;
    for (int i = 0; i < cells; ++i) {
        const render::Rect c = grid.cell(i);
        canvas.box(c.x, c.y, c.x + c.w - 1, c.y + c.h - 1, vcolour::cell);
        const int n = i + 1;
        if (i >= grid.slots()) {
            if (digits != nullptr) {
                canvas.glyph_transparent(*digits, '-', c.x + 6, c.y + 3, vcolour::no_slot, 8);
            }
            continue;
        }
        const net::Vehicle* v = vehicle(ctx, grid.slot_at(i));
        if (digits != nullptr) {
            const std::uint8_t colour = v != nullptr && v->on_map() ? vcolour::on_map : vcolour::off_map;
            if (n < 10) {
                canvas.glyph_transparent(*digits, static_cast<std::uint8_t>('0' + n), c.x + 6, c.y + 3, colour, 8);
            } else {
                canvas.glyph_transparent(*digits, static_cast<std::uint8_t>('0' + n / 10), c.x + 1, c.y + 3, colour, 8);
                const std::int32_t units_x = c.x + ((n < 20 && n != 11) ? 9 : 10);
                canvas.glyph_transparent(*digits, static_cast<std::uint8_t>('0' + n % 10), units_x, c.y + 3, colour, 8);
            }
        }
        if (v != nullptr && v->model != 0 && texts.loaded() && v->model < texts.model_colour.size()) {
            canvas.box(c.x, c.y + 12, c.x + c.w - 1, c.y + 14, texts.model_colour[v->model]);
        }
    }
    const int sel = grid.index_of(selected_slot);
    if (sel >= 0 && sel < cells) {
        mark_box(ctx, grid.cell(sel), true);
    }
}

void draw_cells(WindowContext& ctx, std::string_view text, std::int32_t x, std::int32_t y, std::uint8_t background,
                std::uint8_t foreground) {
    const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
    if (font == nullptr) {
        return;
    }
    for (const char ch : text) {
        const auto code = static_cast<std::uint8_t>(ch);
        if (code < 0x20) {
            break;
        }
        ctx.desktop().canvas().glyph_inverse(*font, code, x, y, background, kGlyphRows, foreground);
        x += 8;
    }
}

void draw_count(WindowContext& ctx, std::int32_t value, std::int32_t x, std::int32_t y, std::int32_t width,
                bool blank) {
    draw_field(ctx, blank ? std::string{} : ui::number_cells(value, width, ui::number_format::count), x, y, width,
               vcolour::interior);
}

void draw_field(WindowContext& ctx, const std::string& cells, std::int32_t x, std::int32_t y, std::int32_t width,
                std::uint8_t background) {
    std::string field(static_cast<std::size_t>(std::max<std::int32_t>(width, 0)), ' ');
    if (cells.size() > field.size()) {
        field = cells;
    }
    for (std::size_t i = 0; i < cells.size(); ++i) {
        field[field.size() - 1 - i] = cells[cells.size() - 1 - i];
    }
    draw_cells(ctx, field, x - 8 * (static_cast<std::int32_t>(field.size()) - 1), y, background);
}

void draw_vehicle_values(WindowContext& ctx, const net::Vehicle* v, int kind, std::int32_t x, std::int32_t row,
                         std::uint8_t background, bool labels) {
    const VehicleTexts& texts = ctx.vehicle_texts();
    if (!texts.loaded()) {
        OA4_LOG_DEBUG("app", "vehicle info: the executable's texts are not loaded; nothing drawn");
        return;
    }
    const bool empty = v == nullptr || v->model == 0;
    const bool freight = !empty && freight_model(v->model);
    const std::int32_t value_x = x + 89;  // last cell (param + 0x58)
    const auto label = [&](std::size_t i, std::int32_t y) {
        if (labels) {
            draw_cells(ctx, texts.label[i], x, y, background);
        }
    };
    // 1822:2026 prints DS:0x384F "     -" at param + 0x30 for every value of an empty slot but the names.
    const auto dash = [&](std::int32_t y) { draw_cells(ctx, "     -", x + 49, y, background); };
    if (kind == 0) {
        label(0, row);
        draw_cells(ctx, texts.model_name[empty ? 0U : std::min<std::size_t>(v->model, VehicleTexts::kModels - 1)],
                   x + 41, row, background);
        label(1, row + 19);
        if (empty) {
            dash(row + 19);
        } else {
            draw_cells(ctx, texts.speed_name[std::min<unsigned>(v->speed_delay, 2U)], x + 49, row + 19, background);
        }
        label(2, row + 38);
        draw_cells(ctx, texts.state_name[empty ? 0U : std::min<std::size_t>(v->state, texts.state_name.size() - 1)],
                   x + 41, row + 38, background);
        return;
    }
    // Kind 1: the load (28ad:066e without a suffix glyph: number_print mode 1, 6 cells; passengers x 10, freight
    // x 2), then KOST and ERTRAG in mode 0 (the units cell shows the units of 10 DM, separators, sign; 6 cells).
    label(freight ? 4 : 3, row);
    label(5, row + 38);
    label(6, row + 57);
    if (empty) {
        dash(row + 19);
        dash(row + 38);
        dash(row + 76);
        return;
    }
    const std::int32_t load = static_cast<std::int32_t>(v->load) * (freight ? 2 : 10);
    draw_field(ctx, ui::number_cells(load, 6, ui::number_format::count), value_x, row + 19, 6, background);
    draw_field(ctx, ui::number_cells(static_cast<std::int16_t>(v->cost_today), 6, ui::number_format::grey_signed),
               value_x, row + 38, 6, background);
    draw_field(ctx, ui::number_cells(static_cast<std::int16_t>(v->income_today), 6, ui::number_format::grey_signed),
               value_x, row + 76, 6, background);
}

void draw_vehicle_info(WindowContext& ctx, const net::Vehicle* v, std::int32_t x, std::int32_t row0,
                       std::int32_t row1) {
    draw_vehicle_values(ctx, v, 0, x, row0, vcolour::interior, true);
    if (row1 >= 0) {
        draw_vehicle_values(ctx, v, 1, x, row1, vcolour::interior, true);
    }
}

void draw_load_box(WindowContext& ctx, const net::Vehicle* v, render::Point at) {
    const VehicleTexts& texts = ctx.vehicle_texts();
    const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
    ui::Canvas& canvas = ctx.desktop().canvas();
    canvas.box(at.x, at.y + 2, at.x + 0x50, at.y + 0x11, vcolour::white);
    if (!texts.loaded() || f16 == nullptr) {
        return;
    }
    // 1822:1df0: the title by model class - trains 1..30 PASSAGIERE, S-Bahn 31/32, freight 33..42 GÜTER, buses BUS,
    // an empty slot "----------".
    const unsigned m = v != nullptr ? v->model : 0U;
    std::size_t k = 6;
    if (m >= 1 && m <= 30) {
        k = 2;
    } else if (m >= 31 && m <= 32) {
        k = 5;
    } else if (m >= 33 && m <= 42) {
        k = 3;
    } else if (m >= 43 && m <= 52) {
        k = 4;
    }
    ui::draw_text16(canvas, *f16, texts.kind_title[k], at.x, at.y + 4, vcolour::cell);
}

void draw_info_frames(WindowContext& ctx, std::uint32_t fmt_id, render::Point window) {
    const formats::A4Fmt* fmt = ctx.desktop().resources().fmt;
    if (fmt == nullptr) {
        return;
    }
    ui::Canvas& canvas = ctx.desktop().canvas();
    const auto hline = [&](std::int32_t x1, std::int32_t x2, std::int32_t y) {
        canvas.line(x1, y, x2, y, vcolour::cell);
    };
    const auto vline = [&](std::int32_t x, std::int32_t y1, std::int32_t y2) {
        canvas.line(x, y1, x, y2, vcolour::cell);
    };
    try {
        for (const formats::FmtRecord& r : fmt->window(fmt_id).records) {
            if (r.type != 'P' || r.numbers.size() < 3) {
                continue;
            }
            const std::int32_t x = window.x + r.numbers[0];
            const std::int32_t y = window.y + r.numbers[1];
            if (r.numbers[2] == 6) {  // 1822:1e9c: three row rules
                for (std::int32_t i = 0; i < 3; ++i) {
                    hline(x + 1, x + 0x61, y + 19 * i + 0x13);
                }
            } else if (r.numbers[2] == 7) {  // 1822:1ee2: the steps of the load / KOST / ERTRAG block
                hline(x + 1, x + 0x2E, y + 0x13);
                vline(x + 0x2E, y + 0x13, y + 0x26);
                hline(x + 0x2E, x + 0x61, y + 0x26);
                hline(x + 1, x + 0x61, y + 0x39);
                hline(x + 1, x + 0x2E, y + 0x4C);
                vline(x + 0x2E, y + 0x4C, y + 0x5F);
                hline(x + 0x2E, x + 0x61, y + 0x5F);
            }
        }
    } catch (const std::exception& e) {
        OA4_LOG_WARN("app", "vehicle window {}: P records not read ({})", fmt_id, e.what());
    }
}

VehicleSelections& selections() noexcept {
    static VehicleSelections s;
    return s;
}

ScheduleSelection& schedule_selection() noexcept {
    static ScheduleSelection s;
    return s;
}

void reset_vehicle_ui_memory() {
    selections() = VehicleSelections{};
    schedule_selection() = ScheduleSelection{};
}

}  // namespace oa4::app::tools
