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
#include <string>
#include <string_view>

#include "factories.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/vehicle_texts.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/ui/hit.hpp"
#include "oa4/ui/map_layout.hpp"
#include "oa4/ui/number_print.hpp"

namespace oa4::app {

VehicleTexts read_vehicle_texts_from_exe(std::span<const std::uint8_t> exe) {
    constexpr std::size_t kDsToFile = 0x6A240;  // file offset of DS:0 (same base as the clock names)
    const auto u16 = [&](std::size_t at) {
        if (at + 2 > exe.size()) {
            throw formats::FormatError(
                std::format("vehicle texts: file offset {:#x} is outside the {}-byte file", at, exe.size()));
        }
        return static_cast<std::size_t>(exe[at]) | (static_cast<std::size_t>(exe[at + 1]) << 8U);
    };
    // A table of far pointers at DS:`ds`; each target string is NUL-terminated in DS.
    const auto strings = [&](std::size_t ds, auto&& out, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t at = u16(kDsToFile + ds + 4 * i) + kDsToFile;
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
    if (kDsToFile + 0x42 + t.model_colour.size() > exe.size()) {
        throw formats::FormatError("vehicle texts: model colour table is outside the file");
    }
    std::copy_n(exe.begin() + static_cast<std::ptrdiff_t>(kDsToFile + 0x42), t.model_colour.size(),
                t.model_colour.begin());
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

constexpr int kTrainSlots = 30;
constexpr int kBusSlots = 20;

struct Geometry {
    std::int32_t x = 480;  // x_sat
    int stage = 3;
    int columns = 5;
    std::int32_t clip = 592;  // numbers right of it are not drawn (1822:1ada)
};

[[nodiscard]] bool freight_model(unsigned model) noexcept {
    return model >= 33 && model <= 42;
}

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

class VehiclePanel final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        if (ctx.network() == nullptr) {
            return Step::close;  // title screen or no transport model: nothing to show
        }
        draw(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        const Geometry g = geometry(ctx);
        if (code >= kEvTrains && code <= kEvLastChoice) {
            // At stage <= 2 either button toggles the choice, at stage 3 each sets its own (ui.md 10).
            if (code == kEvTrains || code == kEvBuses) {
                buses_ = g.stage >= 3 ? code == kEvBuses : !buses_;
            }
        } else if (code >= kTrainKind + 246 && code < kTrainKind + 246 + kTrainSlots) {
            train_ = code - (kTrainKind + 246) + 1;
            buses_ = false;
        } else if (code >= kBusKind + 246 && code < kBusKind + 246 + kBusSlots) {
            bus_ = code - (kBusKind + 246) + 1;
            buses_ = true;
        } else if (code != kEvInfo) {
            return Step::keep;
        }
        OA4_LOG_DEBUG("app", "vehicle panel event {:#x}: {} {}", code, buses_ ? "bus" : "train", shown());
        draw(ctx);
        return Step::keep;
    }

    void on_screen_redraw(WindowContext& ctx) override { draw(ctx); }

    [[nodiscard]] bool modal() const noexcept override { return false; }

private:
    [[nodiscard]] int shown() const noexcept { return buses_ ? bus_ : train_; }

    [[nodiscard]] static Geometry geometry(WindowContext& ctx) {
        Geometry g;
        g.stage = std::clamp(ctx.satellite_stage(), 1, 3);
        const render::Size size = ctx.desktop().canvas().framebuffer().size();
        g.x = ui::compute_map_screen_layout(size, g.stage).satellite_x;
        g.columns = g.stage == 3 ? 5 : (g.stage == 2 ? 2 : 0);
        g.clip = size.w - kRightColumn;
        return g;
    }

    void build_tables(const Geometry& g) {
        if (g.stage < 2) {
            return;
        }
        ui::HitTable t;
        t.push_back(ui::make_box(ui::kHitAbsolute, kEvTrains, g.x + 8, kButtonY1, g.x + 56, kButtonY2));
        if (g.stage >= 3) {
            t.push_back(ui::make_box(ui::kHitAbsolute, kEvBuses, g.x + 58, kButtonY1, g.x + 106, kButtonY2));
            t.push_back(ui::make_box(ui::kHitAbsolute, kEvInfo, g.x + 58, kInfoY1, g.x + 106, kInfoY2));
        }
        ui::HitEntry grid;
        grid.kind = buses_ ? kBusKind : kTrainKind;
        grid.columns = g.columns;
        grid.cell_w = kCellW;
        grid.gap_x = 1;
        grid.rows = buses_ ? (kBusSlots + g.columns - 1) / g.columns : (kTrainSlots + g.columns - 1) / g.columns;
        grid.rows = std::min(grid.rows, 6);
        grid.cell_h = kCellH;
        grid.gap_y = 1;
        grid.x0 = 1000 + g.x + 8;  // >= 1000: absolute coordinates, the poll's offset is not added (hit.hpp)
        grid.y0 = 1000 + kGridY;
        t.push_back(grid);
        t.push_back(ui::HitEntry{});
        add_hit_table(std::move(t));
    }

    void draw(WindowContext& ctx) {
        const Geometry g = geometry(ctx);
        if (g.stage < 2) {
            return;
        }
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        close_fmt_windows(ctx);  // no A4.FMT window here: this only clears the old hit tables
        build_tables(g);
        const net::Network* network = ctx.network();
        draw_grid(desk, g, network, ctx.vehicle_texts());
        draw_marks(desk, g);
        if (g.stage >= 3) {
            draw_info(desk, g, network, ctx.vehicle_texts());
        }
        desk.hover().resume(desk.canvas(), hovered);
    }

    [[nodiscard]] int slot_of(int number) const noexcept {
        return (buses_ ? static_cast<int>(net::kFirstBusSlot) : 0) + number - 1;
    }

    // 1822:1ada: one 19 x 15 cell per slot with its number and, for a bought vehicle, the model colour underlined.
    void draw_grid(ui::Desktop& desk, const Geometry& g, const net::Network* network, const VehicleTexts& texts) const {
        ui::Canvas& canvas = desk.canvas();
        const formats::BitmapFont* digits = desk.resources().fonts.asc08l;
        const int total = buses_ ? kBusSlots : kTrainSlots;
        const int rows = 6;
        for (int row = 0; row < rows; ++row) {
            for (int col = 0; col < g.columns; ++col) {
                const int n = row * g.columns + col + 1;
                const std::int32_t x = g.x + 8 + 20 * col;
                const std::int32_t y = kGridY + 16 * row;
                if (n > total) {
                    canvas.box(x, y, x + kCellW - 1, y + kCellH - 1, kPanelBg);  // cells of the other grid
                    continue;
                }
                canvas.box(x, y, x + kCellW - 1, y + kCellH - 1, kCellBg);
                const net::Vehicle* v =
                    network != nullptr ? &network->vehicles.at(static_cast<std::size_t>(slot_of(n))) : nullptr;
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
    void draw_marks(ui::Desktop& desk, const Geometry& g) const {
        render::Framebuffer8& fb = desk.canvas().framebuffer();
        mark(fb, {g.x + 8, kButtonY1, 49, kButtonY2 - kButtonY1 + 1}, !buses_);
        if (g.stage >= 3) {
            mark(fb, {g.x + 58, kButtonY1, 49, kButtonY2 - kButtonY1 + 1}, buses_);
        }
        const int n = shown() - 1;
        const int total = buses_ ? kBusSlots : kTrainSlots;
        if (n >= 0 && n < total && g.columns > 0) {
            const int row = n / g.columns;
            const int col = n % g.columns;
            if (row < 6) {
                mark(fb, {g.x + 8 + 20 * col, kGridY + 16 * row, kCellW, kCellH}, true);
            }
        }
    }

    static void text(ui::Canvas& canvas, const formats::BitmapFont& font, std::string_view s, std::int32_t x,
                     std::int32_t y) {
        for (const char ch : s) {
            const auto code = static_cast<std::uint8_t>(ch);
            if (code < 0x20 || code == 0x70) {  // 28ad:046c ends at a control code and at 'p'
                break;
            }
            canvas.glyph_inverse(font, code, x, y, kPanelBg, 14);
            x += 8;
        }
    }

    // A count right-aligned to the cell at x, 5 cells wide (number printer mode 1).
    // `blank`: the cells only (an empty slot has no values).
    static void number(ui::Canvas& canvas, const formats::BitmapFont& font, std::int32_t value, std::int32_t x,
                       std::int32_t y, bool blank = false) {
        const std::string cells = blank ? std::string{} : ui::number_cells(value, 5, ui::number_format::count);
        for (std::int32_t i = 0; i < 5; ++i) {
            const auto pos = static_cast<std::size_t>(i);
            const char ch = pos < cells.size() ? cells[cells.size() - 1 - pos] : ' ';
            canvas.glyph_inverse(font, static_cast<std::uint8_t>(ch), x - 8 * i, y, kPanelBg, 14);
        }
    }

    // 1822:2026 for kind 0 (TYP, KM/H, ST) and kind 1 (PASSAGIERE or GÜTER, KOST, ERTRAG) at stage 3.
    void draw_info(ui::Desktop& desk, const Geometry& g, const net::Network* network, const VehicleTexts& texts) const {
        const formats::BitmapFont* font = desk.resources().fonts.asc16l;
        if (font == nullptr || !texts.loaded() || network == nullptr) {
            return;
        }
        ui::Canvas& canvas = desk.canvas();
        const net::Vehicle& v = network->vehicles.at(static_cast<std::size_t>(slot_of(shown())));
        const std::int32_t x = g.x + 8;
        const auto label = [&](std::size_t i, std::int32_t y) { text(canvas, *font, texts.label[i], x - 1, y); };

        // Kind 0: rows 0..2 at 268 + 19 row + 20.
        constexpr std::int32_t kRow0 = 268 + 20;
        label(0, kRow0);
        text(canvas, *font, texts.model_name[std::min<std::size_t>(v.model, texts.model_name.size() - 1)], x + 40,
             kRow0);
        label(1, kRow0 + 19);
        const unsigned speed = v.speed_delay == 0 ? 0 : (v.speed_delay == 1 ? 1 : 2);
        text(canvas, *font, v.model != 0 ? texts.speed_name[speed] : std::string(6, ' '), x + 48, kRow0 + 19);
        label(2, kRow0 + 38);
        text(canvas, *font, texts.state_name[std::min<std::size_t>(v.state, texts.state_name.size() - 1)], x + 40,
             kRow0 + 38);

        // Kind 1 at 328: passengers (load x 10) or freight (load x 2), cost, income (x 10 with DS:0x0EEA = 3).
        constexpr std::int32_t kBase = 328;
        const bool freight = freight_model(v.model);
        const std::int32_t value_x = x + 88;
        label(freight ? 4 : 3, kBase + 20);
        const std::int32_t load = static_cast<std::int32_t>(v.load) * (freight ? 2 : 10);
        label(5, kBase + 38 + 20);
        label(6, kBase + 57 + 20);
        const bool blank = v.model == 0;
        number(canvas, *font, load, value_x, kBase + 19 + 20, blank);
        number(canvas, *font, static_cast<std::int16_t>(v.cost_today) * 10, value_x, kBase + 38 + 20, blank);
        number(canvas, *font, static_cast<std::int16_t>(v.income_today) * 10, value_x, kBase + 57 + 19 + 20, blank);
    }

    bool buses_ = false;
    int train_ = 1;
    int bus_ = 1;
};

}  // namespace

namespace factory {

std::unique_ptr<GameWindow> vehicle_panel(const WindowEntry& /*entry*/) {
    return std::make_unique<VehiclePanel>();
}

}  // namespace factory

}  // namespace oa4::app
