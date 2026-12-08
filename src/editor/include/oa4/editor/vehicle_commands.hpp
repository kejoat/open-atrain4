#pragma once
// Vehicle and schedule commands of the map editor that the game has no tool for in that form (roadmap M9.8,
// docs/design/map-editor.md 4.8). Buying, selling, placing, removing, reversing, the month mask, the departure
// nibbles and the schedule-window edits (with the router) are the game's own commands in free mode (SimCommand with
// vehicle_buy, vehicle_place, schedule_set, schedule_stop, ...); these two are the editor-only additions. Both refuse
// the Super Project slots 50 / 51 (E10: a later package) and empty slots, and change nothing when refused.

#include <cstdint>
#include <string>
#include <string_view>

namespace oa4::editor {

// The name of the vehicle in `slot` (AT +0x2E): UTF-8, converted to the game font's encoding like the stop names
// (formats::utf8_to_game_text), 1..17 characters; then the game's vehicle_rename (17 bytes and a zero, the schedule
// window's name button). Characters the font cannot show are refused.
struct SetVehicleName {
    static constexpr std::string_view kName = "set_vehicle_name";
    std::int32_t slot = 0;  // 0..29 trains, 30..49 and 52..61 buses (#382)
    std::string name{};
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
        f("name", s.name);
    }
};

// One junction choice of a vehicle (transport.md 3.5; saves.md 7) at the junction record with key (x, y, level):
// trains (slots 0..29) use the AP record, bit slot % 8 of byte 3 + slot / 8 (value 0 = the default direction r, 1 =
// the branch); buses (slots 30..49; 52..61 the ExtraBuses byte, #382) the PB record, byte 3 + slot - 30, 2-bit field `field` = (r & 7) / 2 of the
// junction's outgoing default direction r (value 0 = r, 1 = r + 2, 2 = r - 2, 3 = r). The game writes these only
// through the schedule router (schedule_stop); the editor sets them directly. The record must exist (the track tools
// and repair_junctions create them).
struct SetJunctionChoice {
    static constexpr std::string_view kName = "set_junction_choice";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 3;  // 0..11
    std::int32_t slot = 0;
    std::int32_t field = 0;  // buses: 0..3; trains: 0
    std::int32_t value = 0;  // trains 0..1, buses 0..3
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
        f("slot", s.slot);
        f("field", s.field);
        f("value", s.value);
    }
};

}  // namespace oa4::editor
