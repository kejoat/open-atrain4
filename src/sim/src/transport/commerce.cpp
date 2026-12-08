#include "oa4/sim/transport/commerce.hpp"

#include <algorithm>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::transport {
namespace {

ActionResult refuse(Refusal r, int slot = -1) {
    OA4_LOG_DEBUG("transport", "action refused: reason {} slot {}", static_cast<int>(r), slot);
    return {.refusal = r, .amount = 0, .slot = slot};
}

void set_name(Vehicle& v, const std::string& text) {
    v.name.fill(0);
    std::copy_n(text.begin(), std::min(text.size(), v.name.size() - 1), v.name.begin());
}

bool allowed_kind(const RuleOptions& rules, unsigned model, int kind) {
    if (model >= 43 && model <= 52) {
        // Quirk 11: buses also on monorail track.
        return kind == kKindRoad || (kind == kKindMonorail && !rules.fix.bus_on_monorail);
    }
    if (model == 31 || model == 32) {
        return kind == kKindMonorail;
    }
    return kind == kKindRail || kind == kKindStation || kind == kKindStation2;
}

}  // namespace

bool can_afford(const GameState& state, std::int32_t price) noexcept {
    return static_cast<std::int64_t>(state.cash) - price >= 0;
}

std::int32_t train_price(const Tables& tables, unsigned model, unsigned cars, bool sell_mode,
                         const RuleParams& params) {
    return economy::vehicle_book_value(tables.price(model), static_cast<std::uint8_t>(model),
                                       static_cast<std::uint8_t>(cars), sell_mode, money_divisor(params));
}

std::int32_t bus_price(const Tables& tables, unsigned model, const RuleParams& params) noexcept {
    return static_cast<std::int32_t>(tables.price(model)) * 25 / money_divisor(params);
}

std::int32_t bus_sale_value(const Tables& tables, unsigned model, const RuleParams& params) noexcept {
    return static_cast<std::int32_t>(tables.price(model)) * 25 * 3 / 5 / money_divisor(params);
}

ActionResult buy_train(Network& net, GameState& state, unsigned slot, unsigned model, unsigned cars) {
    OA4_LOG_SCOPE("buy_train", "slot={} model={} cars={} cash={}", slot, model, cars, state.cash);
    if (slot >= kFirstBusSlot || model < 1 || model > 42 || cars < 2 || cars > kCarsMax) {
        OA4_LOG_ERROR("transport", "buy_train: invalid slot {} / model {} / cars {} (0..29, 1..42, 2..5)", slot, model,
                      cars);
        return refuse(Refusal::invalid_argument, static_cast<int>(slot));
    }
    Vehicle& v = net.vehicles[slot];
    if (v.model != 0) {
        return refuse(Refusal::slot_occupied, static_cast<int>(slot));
    }
    const std::int32_t price = train_price(net.tables, model, cars, false, net.rules.params);
    if (!can_afford(state, price)) {
        return refuse(Refusal::cannot_afford, static_cast<int>(slot));
    }
    v = Vehicle{};
    net.freight.clear_slot(slot);  // remake per-stop freight settings (#200): a new train starts automatic
    v.flags = static_cast<std::uint8_t>((is_freight_model(model) ? kFlagFreight : 0U) |
                                        ((static_cast<unsigned>(net.tables.slot_flag(slot)) << 2U) & 0xFFU));
    v.model = static_cast<std::uint8_t>(model);
    v.cars_n = static_cast<std::uint8_t>(cars);
    v.state = static_cast<std::uint8_t>(VehicleState::bought);
    v.speed_delay = net.tables.speed_delay(model);
    std::string name = net.tables.train_name_template;
    if (name.size() >= 8) {
        name[6] = static_cast<char>(name[6] + static_cast<char>((slot + 1) / 10));
        name[7] = static_cast<char>(name[7] + static_cast<char>((slot + 1) % 10));
    }
    set_name(v, name);
    economy::book_expense(state, Category::trains, price);
    sync_economy(net, state);
    OA4_LOG_DEBUG("transport", "bought model {} x {} into slot {} for {}", model, cars, slot, price);
    return {.refusal = Refusal::none, .amount = price, .slot = static_cast<int>(slot)};
}

ActionResult sell_train(Network& net, GameState& state, unsigned slot) {
    OA4_LOG_SCOPE("sell_train", "slot={} cash={}", slot, state.cash);
    if (slot >= kFirstBusSlot) {
        return refuse(Refusal::invalid_argument, static_cast<int>(slot));
    }
    Vehicle& v = net.vehicles[slot];
    if (v.model == 0) {
        return refuse(Refusal::slot_empty, static_cast<int>(slot));
    }
    if (v.on_map()) {
        return refuse(Refusal::on_map, static_cast<int>(slot));
    }
    const std::int32_t value = train_price(net.tables, v.model, v.cars_n, true, net.rules.params);
    v = Vehicle{};
    net.freight.clear_slot(slot);
    economy::book_income(state, Category::trains, value);
    sync_economy(net, state);
    return {.refusal = Refusal::none, .amount = value, .slot = static_cast<int>(slot)};
}

ActionResult buy_bus(Network& net, GameState& state, unsigned slot, unsigned model) {
    OA4_LOG_SCOPE("buy_bus", "slot={} model={} cash={}", slot, model, state.cash);
    if (!is_bus_slot(slot) || model < 43 || model > 52) {
        OA4_LOG_ERROR("transport", "buy_bus: invalid slot {} / model {} (30..49 or 52..61, 43..52)", slot, model);
        return refuse(Refusal::invalid_argument, static_cast<int>(slot));
    }
    if (is_extra_bus_slot(slot) && !net.rules.tweak.more_buses) {
        // Buses 21..30 exist only with tweak.more_buses (#377); the original's dialog has 20 bus buttons.
        OA4_LOG_WARN("transport", "buy_bus: slot {} is bus {}, which needs tweak.more_buses", slot,
                     bus_index(slot) + 1);
        return refuse(Refusal::invalid_argument, static_cast<int>(slot));
    }
    Vehicle& v = net.vehicles[slot];
    if (v.model != 0) {
        return refuse(Refusal::slot_occupied, static_cast<int>(slot));
    }
    const std::int32_t price = bus_price(net.tables, model, net.rules.params);
    if (!can_afford(state, price)) {
        return refuse(Refusal::cannot_afford, static_cast<int>(slot));
    }
    v = Vehicle{};
    v.model = static_cast<std::uint8_t>(model);
    v.cars_n = 1;
    v.state = static_cast<std::uint8_t>(VehicleState::bought);
    v.speed_delay = net.tables.speed_delay(model);
    set_name(v, std::format("BUS {:02}", bus_index(slot) + 1));
    economy::book_expense(state, Category::buses, price);
    sync_economy(net, state);
    return {.refusal = Refusal::none, .amount = price, .slot = static_cast<int>(slot)};
}

ActionResult sell_bus(Network& net, GameState& state, unsigned slot) {
    OA4_LOG_SCOPE("sell_bus", "slot={} cash={}", slot, state.cash);
    if (!is_bus_slot(slot)) {
        return refuse(Refusal::invalid_argument, static_cast<int>(slot));
    }
    Vehicle& v = net.vehicles[slot];
    if (v.model == 0) {
        return refuse(Refusal::slot_empty, static_cast<int>(slot));
    }
    if (v.on_map()) {
        return refuse(Refusal::on_map, static_cast<int>(slot));
    }
    const std::int32_t value = bus_sale_value(net.tables, v.model, net.rules.params);
    if (!net.rules.fix.bus_sale && !can_afford(state, value)) {  // quirk 8: the sale is tested like a purchase
        return refuse(Refusal::cannot_afford, static_cast<int>(slot));
    }
    v = Vehicle{};
    economy::book_income(state, Category::buses, value);
    sync_economy(net, state);
    return {.refusal = Refusal::none, .amount = value, .slot = static_cast<int>(slot)};
}

std::uint16_t place_fee(const Network& net, unsigned selected_slot, bool remove_mode) {
    if (selected_slot >= kAllSlots) {
        return 0;
    }
    const Vehicle& v = net.vehicles[selected_slot];
    auto c = static_cast<std::uint16_t>((net.tables.price(v.model) / 50U) * v.cars_n);
    if (remove_mode) {
        c = static_cast<std::uint16_t>(c * 2U);
    }
    return c;
}

ActionResult place_vehicle(Network& net, GameState& state, unsigned slot, int x, int y, int level, bool bus_tool) {
    OA4_LOG_SCOPE("place_vehicle", "slot={} cell=({}, {}) level={} cash={}", slot, x, y, level, state.cash);
    if (slot >= kAllSlots || is_project_slot(slot) || is_bus_slot(slot) != bus_tool || !MapLayers::inside(x, y) ||
        level < 0 || level >= kDrLevels) {
        OA4_LOG_ERROR("transport", "place_vehicle: slot {} does not fit the {} tool or cell ({}, {}) L{} is invalid",
                      slot, bus_tool ? "bus" : "train", x, y, level);
        return refuse(Refusal::invalid_argument, static_cast<int>(slot));
    }
    Vehicle& v = net.vehicles[slot];
    if (v.model == 0) {
        return refuse(Refusal::slot_empty, static_cast<int>(slot));
    }
    if (v.on_map()) {
        // A click on an own car toggles the UI reversal mark (42b4:080a); not part of the simulation state.
        return refuse(Refusal::invalid_argument, static_cast<int>(slot));
    }
    const std::uint8_t t = net.map.track_sprite(x, y, level);
    const int kind = net.tables.track_kind(t);
    if (kind == kKindRailSlope || kind == kKindRoadSlope || t == 0x8E || (t >= 0x50 && t <= 0x5F)) {
        return refuse(Refusal::slope_or_switch, static_cast<int>(slot));
    }
    if (t == kNoSprite && !bus_tool) {
        // Original (verified, open water): "keine Eisenbahnlinie" (0x3F); the bus tool is not verified, keeps 0x39.
        return refuse(Refusal::no_track, static_cast<int>(slot));
    }
    if (!allowed_kind(net.rules, v.model, kind)) {
        return refuse(Refusal::wrong_piece, static_cast<int>(slot));
    }
    if (vehicle_at(net, x, y, level) >= 0) {
        return refuse(Refusal::cell_occupied, static_cast<int>(slot));
    }
    const int cls = vehicle_class(v.model);
    int first = -1;
    for (int d = 0; d < 8; ++d) {
        if (route_next(net.tables, cls, t, d) != -1) {
            first = d;
            break;
        }
    }
    const unsigned n = v.n();
    v.flags = static_cast<std::uint8_t>(v.flags | kFlagOnMap | kFlagReversed);
    v.state = static_cast<std::uint8_t>(VehicleState::running);
    v.dirs[n] = static_cast<std::uint8_t>(first & 7);
    Position p{.x = x, .y = y, .level = static_cast<std::uint8_t>(level), .d = first & 7};
    for (int j = static_cast<int>(n) - 1; j >= 0 && first >= 0; --j) {
        if (follow(net, slot, p, FollowMode::move) != kMoved) {
            first = -1;
            break;
        }
        const auto uj = static_cast<std::size_t>(j);
        v.cars[uj] = {.x = static_cast<std::uint8_t>(p.x), .y = static_cast<std::uint8_t>(p.y), .level = p.level};
        v.dirs[uj] = static_cast<std::uint8_t>(p.d & 7);
    }
    if (first < 0) {
        v.flags = static_cast<std::uint8_t>(v.flags & 0x24U);
        v.state = static_cast<std::uint8_t>(VehicleState::bought);
        return refuse(Refusal::layout_failed, static_cast<int>(slot));
    }
    v.diagram_id = 0xFF;
    reverse(net, slot);
    v.flags = static_cast<std::uint8_t>(v.flags & ~kFlagReversed);
    // The first step runs at once with delay and countdown forced to 0 (6.2, 4390:00e4 called from 42b4:04fe).
    const std::uint8_t delay = v.speed_delay;
    v.speed_delay = 0;
    v.speed_countdown = 0;
    v.countdown = 0;
    vehicle_step(net, state, slot);
    net.vehicles[slot].speed_delay = delay;
    const std::int32_t fee = place_fee(net, slot, false) / money_divisor(net.rules.params);
    economy::book_expense(state, is_bus_slot(slot) ? Category::buses : Category::trains, fee);
    OA4_LOG_DEBUG("transport", "placed slot {} at ({}, {}) L{}, fee {}", slot, x, y, level, fee);
    return {.refusal = Refusal::none, .amount = fee, .slot = static_cast<int>(slot)};
}

ActionResult remove_vehicle(Network& net, GameState& state, int x, int y, int level, bool bus_tool,
                            unsigned selected_slot) {
    OA4_LOG_SCOPE("remove_vehicle", "cell=({}, {}) level={} selected={} cash={}", x, y, level, selected_slot,
                  state.cash);
    const int kind = net.tables.track_kind(net.map.track_sprite(x, y, level));
    const bool slope_ok = net.rules.fix.remove_on_slope && (kind == kKindRailSlope || kind == kKindRoadSlope);
    if (kind != kKindRail && kind != kKindMonorail && kind != kKindRoad && kind != kKindStation &&
        kind != kKindStation2 && !slope_ok) {
        return refuse(Refusal::wrong_piece);
    }
    const int found = vehicle_at(net, x, y, level);
    if (found < 0) {
        return refuse(Refusal::no_vehicle);
    }
    const auto slot = static_cast<unsigned>(found);
    if (!bus_tool && is_bus_slot(slot)) {
        return refuse(Refusal::bus_in_train_tool, found);
    }
    if (bus_tool && !is_bus_slot(slot)) {
        return refuse(Refusal::train_in_bus_tool, found);
    }
    if (is_project_slot(slot)) {
        return refuse(Refusal::project_train, found);
    }
    Vehicle& v = net.vehicles[slot];
    // Quirk 10: the fee of the vehicle selected in the list, doubled; the fix charges the removed vehicle's
    // placement fee (computed before the record is cleared).
    const std::int32_t d = money_divisor(net.rules.params);
    const std::int32_t fee =
        net.rules.fix.removal_fee ? place_fee(net, slot, false) / d : place_fee(net, selected_slot, true) / d;
    auto bytes = v.to_bytes();
    bytes[0] = static_cast<std::uint8_t>(bytes[0] & 0x24U);
    bytes[0x1C] = static_cast<std::uint8_t>(VehicleState::bought);
    const auto zero = [&bytes](std::size_t from, std::size_t to) {
        std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(from),
                  bytes.begin() + static_cast<std::ptrdiff_t>(to) + 1, std::uint8_t{0});
    };
    zero(0x02, 0x16);
    zero(0x18, 0x1B);
    zero(0x1E, 0x2D);
    v = Vehicle::from_bytes(bytes);
    economy::book_expense(state, is_bus_slot(slot) ? Category::buses : Category::trains, fee);
    OA4_LOG_DEBUG("transport", "removed slot {} from ({}, {}) L{}, fee {}", slot, x, y, level, fee);
    return {.refusal = Refusal::none, .amount = fee, .slot = found};
}

}  // namespace oa4::sim::transport
