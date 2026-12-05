// Shared parts of the vehicle and schedule windows (package G3): see vehicle_ui.hpp.
#include "vehicle_ui.hpp"

#include <algorithm>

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
    return first_slot() + index;
}

const net::Vehicle* vehicle(WindowContext& ctx, int slot) {
    const net::Network* n = ctx.network();
    if (n == nullptr || slot < 0 || slot >= static_cast<int>(net::kSlots)) {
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

std::string ui_text(WindowContext& ctx, std::string_view de, std::string_view en) {
    return to_game_text(ctx.language() == Language::de ? de : en);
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
    // Title box (0x0B outline, 0xBF fill, the title of DS:0x0BB8 centred like a D record).
    const std::int32_t w = grid.columns * 20 - 1;
    canvas.box(grid.at.x + 1, grid.at.y + 1, grid.at.x + w - 2, grid.at.y + 18, vcolour::white);
    canvas.outline(grid.at.x, grid.at.y, grid.at.x + w - 1, grid.at.y + 19, vcolour::cell);
    if (const formats::BitmapFont* f16 = desk.resources().fonts.asc16l) {
        const std::string title = grid.buses ? ui_text(ctx, "BUSSE", "BUSES") : ui_text(ctx, "ZÜGE", "TRAINS");
        const std::int32_t off = ui::FmtRenderer::centred_text_offset(w, title.size());
        ui::draw_text16(canvas, *f16, title, grid.at.x + off + 1, grid.at.y + 4, ui::colour::black);
    }
    const formats::BitmapFont* digits = desk.resources().fonts.asc08l;
    const VehicleTexts& texts = ctx.vehicle_texts();
    const int cells = std::min(grid.slots(), grid.columns * grid.rows);
    for (int i = 0; i < cells; ++i) {
        const render::Rect c = grid.cell(i);
        canvas.box(c.x, c.y, c.x + c.w - 1, c.y + c.h - 1, vcolour::cell);
        const net::Vehicle* v = vehicle(ctx, grid.first_slot() + i);
        const int n = i + 1;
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
    const int sel = selected_slot - grid.first_slot();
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
    const std::string cells = blank ? std::string{} : ui::number_cells(value, width, ui::number_format::count);
    std::string field(static_cast<std::size_t>(std::max(width, 0)), ' ');
    for (std::size_t i = 0; i < cells.size() && i < field.size(); ++i) {
        field[field.size() - 1 - i] = cells[cells.size() - 1 - i];
    }
    draw_cells(ctx, field, x - 8 * (width - 1), y, vcolour::interior);
}

void draw_vehicle_info(WindowContext& ctx, const net::Vehicle* v, std::int32_t x, std::int32_t row0,
                       std::int32_t row1) {
    const VehicleTexts& texts = ctx.vehicle_texts();
    if (!texts.loaded()) {
        OA4_LOG_DEBUG("app", "vehicle info: the executable's texts are not loaded; values only");
    }
    const bool empty = v == nullptr || v->model == 0;
    const auto label = [&](std::size_t i, std::int32_t y) {
        if (texts.loaded()) {
            draw_cells(ctx, texts.label[i], x, y, vcolour::interior);
        }
    };
    const auto value = [&](const std::string& s, std::int32_t dx, std::int32_t y) {
        if (texts.loaded()) {
            draw_cells(ctx, s, x + dx, y, vcolour::interior);
        }
    };
    label(0, row0);
    value(empty ? texts.model_name[0] : texts.model_name[std::min<std::size_t>(v->model, VehicleTexts::kModels - 1)],
          41, row0);
    label(1, row0 + 19);
    const unsigned speed = empty ? 0U : std::min<unsigned>(v->speed_delay, 2U);
    value(empty ? std::string(6, ' ') : texts.speed_name[speed], 49, row0 + 19);
    label(2, row0 + 38);
    value(texts.state_name[empty ? 0U : std::min<std::size_t>(v->state, texts.state_name.size() - 1)], 41, row0 + 38);
    if (row1 < 0) {
        return;
    }
    const bool freight = !empty && freight_model(v->model);
    const std::int32_t value_x = x + 89;
    label(freight ? 4 : 3, row1);
    draw_count(ctx, empty ? 0 : static_cast<std::int32_t>(v->load) * (freight ? 2 : 10), value_x, row1 + 19, 5, empty);
    label(5, row1 + 38);
    draw_count(ctx, empty ? 0 : static_cast<std::int16_t>(v->cost_today) * 10, value_x, row1 + 38, 5, empty);
    label(6, row1 + 57);
    draw_count(ctx, empty ? 0 : static_cast<std::int16_t>(v->income_today) * 10, value_x, row1 + 76, 5, empty);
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
