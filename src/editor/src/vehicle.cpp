// Vehicles and schedules in the map editor (roadmap M9.8): the editor-only commands (vehicle names in UTF-8, junction
// choices), the game tools' inputs from map cells and the readers of the schedule bits and junction choices.
#include <algorithm>
#include <format>
#include <string>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/editor/vehicle_tools.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "vehicle_detail.hpp"

namespace oa4::editor {
namespace {

namespace tr = sim::transport;

Result refuse(Refusal r, std::string message) {
    OA4_LOG_WARN("editor.cmd", "{}", message);
    Result out;
    out.refusal = r;
    out.message = std::move(message);
    return out;
}

// The record with key (x, y, level) in a junction table (AP / PB: the list ends at byte 0 = 0); -1 when none.
int junction_record(const std::vector<std::uint8_t>& bytes, std::size_t stride, int x, int y, int level) {
    for (std::size_t i = 0; i < bytes.size() / stride; ++i) {
        const std::uint8_t* r = bytes.data() + i * stride;
        if (r[0] == 0) {
            break;
        }
        if (r[0] == x && r[1] == y && r[2] == level) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// Index of a slot in its stop table's per-vehicle fields: trains = slot, buses = bus number - 1 (transport.md 4.8; 20..29
// for the buses 21..30 of tweak.more_buses, #377).
unsigned stop_index(std::int32_t slot) noexcept {
    return bus_slot(slot) ? tr::bus_index(static_cast<unsigned>(slot)) : static_cast<unsigned>(slot);
}

}  // namespace

bool editable_slot(std::int32_t slot) noexcept {
    // Trains 0..29, buses 30..49 and 52..61 (#377); 50 / 51 are the Super Project trains.
    return slot >= 0 && (tr::is_train_slot(static_cast<unsigned>(slot)) || tr::is_bus_slot(static_cast<unsigned>(slot)));
}

bool bus_slot(std::int32_t slot) noexcept {
    return slot >= 0 && tr::is_bus_slot(static_cast<unsigned>(slot));
}

std::array<std::int32_t, 2> model_range(std::int32_t slot) noexcept {
    if (!editable_slot(slot)) {
        return {0, 0};
    }
    return bus_slot(slot) ? std::array{kFirstBusModel, kLastBusModel} : std::array{kFirstTrainModel, kLastTrainModel};
}

std::int32_t vehicle_level(const tr::MapLayers& map, MapCell cell, std::optional<std::int32_t> working) {
    if (working) {
        return std::clamp(*working, 0, tr::kDrLevels - 1);
    }
    const int x = std::clamp(cell.x, 0, tr::kMapSize - 1);
    const int y = std::clamp(cell.y, 0, tr::kMapSize - 1);
    for (int level = tr::kDrLevels - 1; level >= 0; --level) {
        if (map.track_sprite(x, y, level) != tr::kNoSprite) {
            return level;
        }
    }
    return std::clamp(map.ground_level(x, y), 0, tr::kDrLevels - 1);
}

std::optional<std::int32_t> vehicle_at(const tr::Network& net, MapCell cell, std::int32_t level) {
    if (!tr::MapLayers::inside(cell.x, cell.y) || level < 0 || level >= tr::kDrLevels) {
        return std::nullopt;
    }
    const int slot = tr::vehicle_at(net, cell.x, cell.y, level);
    return slot < 0 ? std::nullopt : std::optional<std::int32_t>{slot};
}

sim::cmd::VehiclePlace place_command(std::int32_t slot, MapCell cell, std::int32_t level) {
    return {.slot = slot, .x = cell.x, .y = cell.y, .level = level};
}

std::optional<sim::cmd::VehicleRemove> remove_command(const tr::Network& net, MapCell cell, std::int32_t level) {
    const auto slot = vehicle_at(net, cell, level);
    if (!slot || !editable_slot(*slot)) {
        return std::nullopt;
    }
    return sim::cmd::VehicleRemove{
        .x = cell.x, .y = cell.y, .level = level, .bus_tool = bus_slot(*slot) ? 1 : 0, .selected = *slot};
}

std::optional<sim::cmd::VehicleReverse> reverse_command(const tr::Network& net, MapCell cell, std::int32_t level) {
    const auto slot = vehicle_at(net, cell, level);
    if (!slot || !editable_slot(*slot)) {
        return std::nullopt;
    }
    return sim::cmd::VehicleReverse{.slot = *slot};
}

ScheduleEntry schedule_entry(const tr::Network& net, std::int32_t slot, std::size_t stop) {
    const tr::StopTable& t = bus_slot(slot) ? net.bus_stops : net.stations;
    if (!editable_slot(slot) || stop >= t.count()) {
        return {};
    }
    // Buses 21..30 keep their fields in ExtraBuses; stop_fields picks the place.
    const tr::StopFields f = tr::stop_fields(net, static_cast<unsigned>(slot), stop);
    return {.departure = static_cast<std::int32_t>(f.nibble), .pm = f.pm != 0, .turn = f.turn != 0};
}

std::vector<JunctionChoiceRow> junction_choices(const tr::Network& net, std::int32_t slot) {
    std::vector<JunctionChoiceRow> out;
    if (!editable_slot(slot)) {
        return out;
    }
    const bool bus = bus_slot(slot);
    const std::vector<std::uint8_t>& bytes = bus ? net.pb : net.ap;
    const std::size_t stride = bus ? tr::kPbBytes : tr::kApBytes;
    for (std::size_t i = 0; i < bytes.size() / stride; ++i) {
        const std::uint8_t* r = bytes.data() + i * stride;
        if (r[0] == 0) {
            break;
        }
        JunctionChoiceRow row{.record = i, .cell = {r[0], r[1]}, .level = r[2]};
        row.piece = net.map.track_sprite(r[0], r[1], r[2]);
        if (bus) {
            const auto b = static_cast<unsigned>(tr::pb_field_byte(net, i, static_cast<unsigned>(slot)));
            for (unsigned f = 0; f < 4; ++f) {
                row.values[f] = static_cast<std::int32_t>((b >> (2U * f)) & 3U);
            }
        } else {
            const auto s = static_cast<unsigned>(slot);
            row.values[0] = static_cast<std::int32_t>((static_cast<unsigned>(r[3 + s / 8]) >> (s % 8U)) & 1U);
        }
        out.push_back(row);
    }
    return out;
}

namespace detail {

Result run_vehicle(const SetVehicleName& e, const sim::cmd::Target& t) {
    if (!editable_slot(e.slot)) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_vehicle_name slot {}: the editor edits slots 0..49 and 52..61 (50/51 are the Super "
                                  "Project trains, E10)",
                                  e.slot));
    }
    if (t.net->vehicles[static_cast<std::size_t>(e.slot)].model == 0) {
        return refuse(Refusal::invalid_argument, std::format("set_vehicle_name slot {}: the slot is empty", e.slot));
    }
    const std::string game = formats::utf8_to_game_text(e.name);
    // utf8_to_game_text writes '?' for what the font cannot show.
    const bool lossy = std::ranges::count(game, '?') != std::ranges::count(e.name, '?');
    if (game.empty() || game.size() > static_cast<std::size_t>(sim::cmd::NameText::kMaxLength) || lossy) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_vehicle_name \"{}\": 1..17 characters of the game font (letters, digits, "
                                  "punctuation, umlauts)",
                                  e.name));
    }
    // The game's name button (vehicle_rename), free like every sim command of the editor.
    const sim::cmd::Command c = sim::cmd::VehicleRename{.slot = e.slot, .name = sim::cmd::make_name_text(game)};
    Result r;
    r.sim = sim::cmd::apply(c, t, true);
    if (!r.sim.ok()) {
        r.refusal = Refusal::sim_refused;
        r.message = std::format("set_vehicle_name \"{}\": {} refused ({})", e.name, sim::cmd::to_string(c),
                                sim::cmd::reason_name(r.sim.reason));
        OA4_LOG_WARN("editor.cmd", "{}", r.message);
    }
    return r;
}

Result run_vehicle(const SetJunctionChoice& e, tr::Network& net) {
    const bool bus = bus_slot(e.slot);
    const std::string_view what = bus ? "PB" : "AP";
    if (!editable_slot(e.slot) || !tr::MapLayers::inside(e.x, e.y) || e.level < 0 || e.level >= tr::kDrLevels) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_junction_choice ({}, {}) L{} slot {}: outside the map, levels 0..11 or slots "
                                  "0..49 / 52..61 (50/51 are the Super Project trains, E10)",
                                  e.x, e.y, e.level, e.slot));
    }
    if (net.vehicles[static_cast<std::size_t>(e.slot)].model == 0) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_junction_choice slot {}: the slot is empty (choices only for vehicles that "
                                  "exist)",
                                  e.slot));
    }
    const bool good_value = bus ? (e.field >= 0 && e.field <= 3 && e.value >= 0 && e.value <= 3)
                                : (e.field == 0 && (e.value == 0 || e.value == 1));
    if (!good_value) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_junction_choice slot {}: field {} value {} (trains: field 0, value 0..1; "
                                  "buses: field 0..3, value 0..3)",
                                  e.slot, e.field, e.value));
    }
    std::vector<std::uint8_t>& bytes = bus ? net.pb : net.ap;
    const std::size_t stride = bus ? tr::kPbBytes : tr::kApBytes;
    const int rec = junction_record(bytes, stride, e.x, e.y, e.level);
    if (rec < 0) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_junction_choice ({}, {}) L{}: no {} record there (build the junction with the "
                                  "track tools or run repair_junctions)",
                                  e.x, e.y, e.level, what));
    }
    const unsigned i = stop_index(e.slot);
    std::uint8_t old = 0;
    std::uint8_t now = 0;
    if (bus) {
        // Buses 21..30 (#377) keep the byte in ExtraBuses; the accessors pick the place.
        const auto slot = static_cast<unsigned>(e.slot);
        old = tr::pb_field_byte(net, static_cast<std::size_t>(rec), slot);
        const unsigned shift = 2U * static_cast<unsigned>(e.field);
        const unsigned keep = static_cast<unsigned>(old) & ~(3U << shift);
        now = static_cast<std::uint8_t>(keep | (static_cast<unsigned>(e.value) << shift));
        tr::set_pb_field_byte(net, static_cast<std::size_t>(rec), slot, now);
    } else {
        const std::size_t at = static_cast<std::size_t>(rec) * stride + 3 + i / 8;
        const unsigned bit = 1U << (i % 8U);
        old = bytes[at];
        const auto o = static_cast<unsigned>(old);
        now = static_cast<std::uint8_t>(e.value != 0 ? (o | bit) : (o & ~bit));
        bytes[at] = now;
    }
    OA4_LOG_DEBUG("editor.cmd", "set_junction_choice {} record {} slot {}: byte {:#04x} -> {:#04x}", what, rec, e.slot,
                  old, now);
    return {};
}

}  // namespace detail

}  // namespace oa4::editor
