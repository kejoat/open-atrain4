#pragma once
// Shared part of the building tools 10-18, 22, 23 and the land tool 19 (ui.md 16.2, transport.md 3.8.5): the price box
// under the mode buttons with its "-" for a refused cell, and the lookup of the box in the tool's A4.FMT window.
#include <cstdint>
#include <memory>

#include "oa4/app/session.hpp"
#include "oa4/app/windows/registry.hpp"
#include "tool_session.hpp"

namespace oa4::app::tools {

class BuildToolWindow : public MapToolWindow {
protected:
    explicit BuildToolWindow(const WindowEntry& entry) noexcept : MapToolWindow(entry), fmt_id_(entry.fmt_id) {
        set_price_cell(kPriceLastCell, cell_dy_);
    }

    // The last cell of the price field: the digits' last ink column is x 115, the dash's x 111..117 (captures
    // tools/17, 19, 25, 26, catalog/buildings).
    static constexpr std::int32_t kPriceLastCell = 0x6F;
    // The cells' top below the price box's top: 3 in the building windows (captures tools/17, 19, 25), 2 in the land
    // tool's window 49 (capture tools/26).
    void set_cell_dy(std::int32_t dy) noexcept {
        cell_dy_ = dy;
        set_price_cell(kPriceLastCell, dy);
    }

    // Finds the price box (the first empty D record of the window); call from draw_state before the first price.
    void locate_price_box(WindowContext& ctx);
    // The price of the cell under the cursor in the white box (last cell at x 111), or "-" when `price` is empty
    // (refused cell, mouse off the map: captures tools/12, 17).
    void show_price_or_dash(WindowContext& ctx, std::optional<std::int32_t> price);
    void show_removal_price(WindowContext& ctx, std::optional<std::int32_t> price) override {
        show_price_or_dash(ctx, price);
    }
    // A tool window built by the remake (no A4.FMT window to look the box up in): its price box at window y `y`.
    void set_price_box(std::int32_t y) noexcept {
        price_y_ = y;
        set_price_box_y(y);
    }

private:
    std::int32_t fmt_id_;
    std::int32_t price_y_ = -1;
    std::int32_t cell_dy_ = 3;
};

[[nodiscard]] std::unique_ptr<GameWindow> make_land_tool(const WindowEntry& entry);
// The remake's demolish tool 27 (#81, demolish_tool.cpp).
[[nodiscard]] std::unique_ptr<GameWindow> make_demolish_tool(const WindowEntry& entry);

// The variants the building tools start on and the office group (DS:0x103C + 2k, DS:0x0FDC): taken from the game when
// it starts or loads, handed back before a save (GameSession::tool_choices, AV 0x0106 / 0x00C8).
void set_building_choices(const GameSession::ToolChoices& choices) noexcept;
[[nodiscard]] GameSession::ToolChoices building_choices() noexcept;

}  // namespace oa4::app::tools
