#pragma once
// Editor commands (docs/design/map-editor.md 6): plain value types with parameters only; they never carry undo data
// (the Document records byte-diff mementos). Two families:
//   - SimCommand wraps a player command of oa4::sim::cmd, executed with the `free` flag (no affordability test, no
//     booking): the editor changes the map with the game's own rules.
//   - Editor-only edits for what the game has no tool for (raw heights, catalogue-setter sprite edits, MA bytes, the
//     map name). They go through the shared setters of sim where one exists (1f6e:00aa, 1f6e:037e).
//
// Every command has a stable name and named fields, so the journal can store and replay it (journal.hpp).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "oa4/save/json.hpp"
#include "oa4/sim/commands/command.hpp"

namespace oa4::editor {

// A player command of the simulation, executed in free mode.
struct SimCommand {
    sim::cmd::Command command{};
};

// MH corner point (x, y): height bits 0..5 (quarter levels 0..63); bits 6..7 are kept (maps.md "Heights"). A raw
// edit: the corner spread and propagation rules are the terrain tools' job (M9.4).
struct SetHeight {
    static constexpr std::string_view kName = "set_height";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t height = 12;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("height", s.height);
    }
};

// One level of a cell's DB stack through the cell-type setter 1f6e:00aa (catalogue reuse, DC kept).
struct SetCellSprite {
    static constexpr std::string_view kName = "set_cell_sprite";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 3;   // 0..15
    std::int32_t sprite = 0;  // 0..255, 0xFF = nothing
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
        f("sprite", s.sprite);
    }
};

// One level of a cell's DR stack through the track setter 1f6e:037e (transport.md 3.6a).
struct SetTrackSprite {
    static constexpr std::string_view kName = "set_track_sprite";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 3;   // 0..11
    std::int32_t sprite = 0;  // 0..255, 0xFF = nothing
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
        f("sprite", s.sprite);
    }
};

// The MA byte of a cell (maps.md "Office towers", saves.md 9). Tower semantics are checked by M9.6.
struct SetBuildingState {
    static constexpr std::string_view kName = "set_building_state";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t value = 0;  // 0..255
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("value", s.value);
    }
};

// AV 0x0020: map name, at most 16 characters of printable ASCII (the game charset beyond ASCII is open).
struct SetMapName {
    static constexpr std::string_view kName = "set_map_name";
    std::string name{};
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("name", s.name);
    }
};

using Command = std::variant<SimCommand, SetHeight, SetCellSprite, SetTrackSprite, SetBuildingState, SetMapName>;

[[nodiscard]] std::string_view name(const Command& c) noexcept;
// "set_height x=3 y=4 height=16" for logs, the History panel and crash reports.
[[nodiscard]] std::string to_string(const Command& c);

// JSON object {"cmd": name, field: value, ...}; sim commands use their own names and fields (command.hpp).
[[nodiscard]] save::Json to_json(const Command& c);
// nullopt with `error` naming the problem (unknown name, missing or ill-typed field, value outside i32).
[[nodiscard]] std::optional<Command> from_json(const save::Json& json, std::string& error);

// Player commands the editor refuses: they change pace, money or the market, not the map (bank, shares, speed,
// pause, fast forward, view level).
[[nodiscard]] bool allowed_in_editor(const sim::cmd::Command& c) noexcept;

}  // namespace oa4::editor
