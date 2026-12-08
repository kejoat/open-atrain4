#pragma once
// Buying, selling, placing and removing vehicles (docs/spec/transport.md 6.1, 6.2). Every function checks its
// inputs, books through the economy and returns the original's refusal message when it refuses (nothing changed).

#include <cstdint>

#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::transport {

enum class Refusal : std::uint8_t {
    none,
    invalid_argument,   // slot/model/cars outside what the dialogs allow (no message in the original)
    cannot_afford,      // message 0x0C (cash_check_afford)
    slot_occupied,      // (0x19, 0x3C)
    slot_empty,         // 0x3D
    on_map,             // (0x16, 0x3E): sell a vehicle that is on the map
    slope_or_switch,    // 0x37 (train tool) / 0x38 (bus tool)
    wrong_piece,        // 0x39
    cell_occupied,      // 0x3C
    layout_failed,      // (0x16, 0x39): the cars do not fit ahead of the clicked cell
    no_vehicle,         // (0x23, 0x46 / 0x47)
    bus_in_train_tool,  // 0x43
    train_in_bus_tool,  // 0x42
    project_train,      // 0x54
    stage_refused,      // station stage -23 / -24 or price 0
    catalogue_full,     // (0x23, 0xD1): the cell-type catalogue is nearly full (2142:135e)
    rebuild_failed,     // station stage -21 (rows not free) / -22 (level)
    no_track,           // 0x3F: train tool, no track piece at all on the cell (issue #275)
};

struct ActionResult {
    Refusal refusal = Refusal::none;
    std::int32_t amount = 0;  // money booked (price, sale value or fee)
    int slot = -1;            // vehicle concerned
    [[nodiscard]] bool ok() const noexcept { return refusal == Refusal::none; }
};

// cash_check_afford (economy.md 2): cash - price must not be negative.
[[nodiscard]] bool can_afford(const GameState& state, std::int32_t price) noexcept;

// Train dialog price (vehicle_book_value, x 6/10 in sell mode) and bus prices (6.1).
// `params`: the currency's money divisor (economy.currency, #274).
[[nodiscard]] std::int32_t train_price(const Tables& tables, unsigned model, unsigned cars, bool sell_mode,
                                       const RuleParams& params = {});
[[nodiscard]] std::int32_t bus_price(const Tables& tables, unsigned model, const RuleParams& params = {}) noexcept;
[[nodiscard]] std::int32_t bus_sale_value(const Tables& tables, unsigned model, const RuleParams& params = {}) noexcept;

// Trains, monorails, freight trains: slot 0..29, model 1..42, cars 2..5.
ActionResult buy_train(Network& net, GameState& state, unsigned slot, unsigned model, unsigned cars);
ActionResult sell_train(Network& net, GameState& state, unsigned slot);
// Buses: slot 30..49 (and 52..61 with tweak.more_buses, #377), model 43..52.
ActionResult buy_bus(Network& net, GameState& state, unsigned slot, unsigned model);
ActionResult sell_bus(Network& net, GameState& state, unsigned slot);

// vehicle_place_fee (42b4:0890) of the slot selected in the list: (price / 50) x n, doubled in remove mode (u16);
// the amount charged is this value / 4.
[[nodiscard]] std::uint16_t place_fee(const Network& net, unsigned selected_slot, bool remove_mode);

// Places the selected vehicle (not on the map) on the clicked cell (x, y, level) (6.2).
ActionResult place_vehicle(Network& net, GameState& state, unsigned slot, int x, int y, int level, bool bus_tool);
// Removes the vehicle on the clicked cell; the fee is that of `selected_slot` (quirk 10).
ActionResult remove_vehicle(Network& net, GameState& state, int x, int y, int level, bool bus_tool,
                            unsigned selected_slot);

}  // namespace oa4::sim::transport
