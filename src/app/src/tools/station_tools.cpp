// Station and bus-stop tools 3 / 8 (windows 33, 38; ui.md 16.2, 16.3, transport.md 3.8.4, 3.8.4b). Package G2b.
//
// The window shows EINRICHTEN / ENTFERNEN and eight type icons (T = 0..7, DS:0x108A for stations, DS:0x1092 for bus
// stops; ids 0x3EA + T). Each mouse move over the map revalidates the position with the station_tool command on a
// copy (the original's status code DS:0x47EA) and prints the price of 3c1f:0ab8 (tool price + land, a quarter of each)
// in the white box, or a dash while the position is refused (capture tools/04). The footprint outline is the building
// row: 5 cells from the cursor along the row direction a (5 x 1 / 1 x 5 by the type), 1 cell for a bus stop. A click
// with a valid position issues station_tool; a refused position does nothing, like the original's click with a
// non-zero status code. Refusals of the click itself (cash, a nearly full catalogue, a full record table) show the
// original's message.
//
// Remake extra station rails (transport.md 3.8.4d, issue #116; WindowContext::station_rails): building a train
// station, the command carries rails = 1, so a site without its five straight rails lays them with the rail tool's
// drag first. The check and the ghost run that same command on a copy: the price field shows rails plus station, the
// ghost both; a refused part refuses the whole.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "../windows/factories.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/number_print.hpp"
#include "tool_session.hpp"

namespace oa4::app::tools {
namespace {

constexpr std::uint16_t kFirstIcon = 0x3EA;
constexpr int kTypes = 8;
constexpr std::size_t kFirstIconEntry = 2;  // hit entries: the two mode buttons, then the eight I pictures
// 3c1f:0ab8: number_print(price, 0x68, 0x112, white box, signed, 10 cells).
constexpr std::int32_t kPriceX = 0x68;
constexpr std::int32_t kPriceY = 0x112;
constexpr std::int32_t kPriceWidth = 10;
constexpr std::int32_t kPriceBoxY = 254;  // the empty D record under the mode buttons (window-relative)
// Row direction a per orientation T & 3 (DS:0x47C6).
constexpr std::array<int, 4> kRowDir{3, 5, 5, 3};

// DS:0x108A (stations) and DS:0x1092 (bus stops): the chosen type, kept for the run like the original's DGROUP words.
int& type_of(bool bus) noexcept {
    static std::array<int, 2> types{};
    return types[bus ? 1 : 0];
}

class StationToolWindow final : public MapToolWindow {
public:
    explicit StationToolWindow(const WindowEntry& entry) : MapToolWindow(entry) { set_price_box_y(kPriceBoxY); }

protected:
    [[nodiscard]] bool placeable() const noexcept override { return true; }

    // #115: R / Shift+R step through the four orientations (the icons).
    bool cycle_variant(WindowContext& ctx, int dir) override {
        type_of(bus()) = (type_of(bus()) + dir + kTypes) % kTypes;
        OA4_LOG_DEBUG("app", "station tool {}: type {} by key", tool(), type_of(bus()));
        draw_state(ctx);
        on_cursor(ctx, cursor_cell());
        return true;
    }

    void draw_state(WindowContext& ctx) override {
        mark_buttons(ctx, mode_button(), 0, 1);
        mark_buttons(ctx, static_cast<std::uint16_t>(kFirstIcon + type_of(bus())), kFirstIconEntry,
                     kFirstIconEntry + kTypes - 1);
    }

    void on_button(WindowContext& ctx, std::uint16_t id) override {
        const int t = static_cast<int>(id) - kFirstIcon;
        if (t < 0 || t >= kTypes) {
            OA4_LOG_TRACE("app", "station tool {}: button {:#x} ignored", tool(), id);
            return;
        }
        type_of(bus()) = t;
        OA4_LOG_DEBUG("app", "station tool {}: type {}", tool(), t);
        draw_state(ctx);
        on_cursor(ctx, cursor_cell());
    }

    void on_mode(WindowContext& ctx) override { on_cursor(ctx, cursor_cell()); }
    [[nodiscard]] bool ctrl_removes() const noexcept override { return true; }
    void show_removal_price(WindowContext& ctx, std::optional<std::int32_t> price) override { draw_price(ctx, price); }

    void on_cursor(WindowContext& ctx, std::optional<ScreenCell> cell) override {
        if (!cell) {
            // Off the map (also when the tool opens over the sub-menu): no price, the field shows its dash
            // (capture tools/04).
            hide_outline(ctx);
            draw_price(ctx, std::nullopt);
            return;
        }
        // Footprint (16.3): the building row from the cursor along a.
        const int n = bus() ? 1 : 5;
        const int a = kRowDir[static_cast<std::size_t>(type_of(bus()) & 3)];
        std::vector<ScreenCell> cells;
        if (const auto plan = category_removal(ctx, *cell)) {
            cells = plan_cells(*plan);
        }
        for (int i = 0; cells.empty() && i < n; ++i) {
            cells.push_back(step(*cell, a, i));
        }
        show_outline(ctx, cells);
        const sim::cmd::Result r = ctx.check(command(ctx, *cell));
        // 3c1f:0ab8(1) only for status code 0; the cash and catalogue tests run at the click. The amount of the check
        // is the booking, so a position the cash would refuse shows 0 here (the original shows its price).
        const bool valid = r.reason != sim::cmd::Reason::position_refused &&
                           r.reason != sim::cmd::Reason::unavailable && r.reason != sim::cmd::Reason::invalid_argument;
        draw_price(ctx, valid ? std::optional<std::int32_t>{r.amount} : std::nullopt);
        show_ghost(ctx, command(ctx, *cell), remove_mode(), cells);
    }

    void on_press(WindowContext& ctx, ScreenCell cell) override {
        const sim::cmd::StationTool cmd = command(ctx, cell);
        const sim::cmd::Result probe = ctx.check(cmd);
        if (probe.reason == sim::cmd::Reason::position_refused) {
            OA4_LOG_DEBUG("app", "station tool {}: click at ({}, {}) with status code {}; nothing done", tool(), cell.x,
                          cell.ys, probe.code);
            return;
        }
        build(ctx, cmd);
        on_cursor(ctx, cursor_cell());
    }

private:
    [[nodiscard]] bool bus() const noexcept { return tool() == 8; }

    [[nodiscard]] sim::cmd::StationTool command(WindowContext& ctx, ScreenCell cell) const {
        // Modern (#323): the remove mode takes any own station (or stop) of this menu, not only the selected type.
        if (const auto plan = category_removal(ctx, cell)) {
            if (const auto* s = std::get_if<sim::cmd::StationTool>(&*plan->command)) {
                return *s;
            }
        }
        return {.bus = bus() ? 1 : 0,
                .type = type_of(bus()),
                .remove = remove_mode() ? 1 : 0,
                .x = cell.x,
                .ys = cell.ys,
                .view_level = view_level(ctx),
                .rails = !bus() && !remove_mode() && ctx.station_rails() ? 1 : 0};
    }

    // The price field; nullopt = a refused position: the field with a dash in its last cell (capture tools/04).
    void draw_price(WindowContext& ctx, std::optional<std::int32_t> price) const {
        ui::Desktop& desk = ctx.desktop();
        const formats::BitmapFont* font = desk.resources().fonts.asc16l;
        if (font == nullptr) {
            return;
        }
        const ui::CursorPause pause(desk);
        ui::draw_number(desk.canvas(), *font, price.value_or(0), kPriceX + dx(), kPriceY, kPriceWidth,
                        ui::number_format::box_signed);
        if (!price) {
            desk.canvas().glyph_inverse(*font, static_cast<std::uint8_t>('-'), kPriceX + dx(), kPriceY,
                                        ui::kNumberBoxBackground, 14, ui::kNumberBoxForeground);
        }
    }
};

}  // namespace

void reset_station_tool_memory() noexcept {
    type_of(false) = 0;
    type_of(true) = 0;
}

}  // namespace oa4::app::tools

namespace oa4::app::factory {

std::unique_ptr<GameWindow> station_tools(const WindowEntry& entry) {
    switch (entry.event) {
        case 0x103:  // station
        case 0x108:  // bus stop
            return std::make_unique<tools::StationToolWindow>(entry);
        default:
            return factory::tool_session(entry);
    }
}

}  // namespace oa4::app::factory
