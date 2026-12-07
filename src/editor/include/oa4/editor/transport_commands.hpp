#pragma once
// Track, road and station commands of the map editor that the game has no tool for (roadmap M9.7,
// docs/design/map-editor.md 4.5-4.7). The game's own tools (drag, slope, station, stage, demolish) are sim commands in
// free mode (SimCommand); these are the editor-only additions: map-edge portals and raw track pieces (format tier, E3),
// AP/PB record maintenance and station / stop names. Each checks every precondition before it changes anything, so a
// refusal leaves the document as it was.

#include <cstdint>
#include <string>
#include <string_view>

namespace oa4::editor {

// A map cell (x, y), 0..127 each.
struct MapCell {
    std::int32_t x = 0;
    std::int32_t y = 0;
    bool operator==(const MapCell&) const = default;
};

// A map-edge portal, track piece 0x08 (kind -1, transport.md 4.5), at `level` of a cell of the portal band (the two
// outermost columns and rows, or the last two screen rows of the level as in the game's own portal tool,
// sim::transport::in_portal_band) that belongs to no station. Build needs an empty track level; remove
// only takes a portal. Format tier: the shipped maps have portals, a player cannot build them.
struct SetPortal {
    static constexpr std::string_view kName = "set_portal";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 3;  // 0..11
    std::int32_t remove = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
        f("remove", s.remove);
    }
};

// One track piece through the track setter 1f6e:037e with the junction records kept in step: a rail switch
// (0x50..0x5F) gets an AP record, the road junction 0x8E a PB record (choices 0), and the record goes when the piece
// stops being one (as the drag does, transport.md 3.8.2a). Only sprites of a known kind (-99, -98, -8..13) or 0xFF,
// never on a station's cells (they follow its stage), no junction at x = 0 (no record possible). Format tier.
struct SetTrackPiece {
    static constexpr std::string_view kName = "set_track_piece";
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

// The name of a station (AS +0x10) or bus stop (SB +0x10): UTF-8, converted to the game font's encoding (upper case,
// umlauts as f/g/h, sharp s as i; formats::utf8_to_game_text); 1..16 characters, the rest of the field NUL.
// Characters the font cannot show are refused.
struct SetStopName {
    static constexpr std::string_view kName = "set_stop_name";
    std::int32_t bus = 0;
    std::int32_t record = 0;
    std::string name{};
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("bus", s.bus);
        f("record", s.record);
        f("name", s.name);
    }
};

// AP/PB maintenance (map-editor.md 4.7): records not on a junction piece of their table (AP: rail switch 0x50..0x5F,
// PB: road junction 0x8E at the record's level) and duplicates are removed, junction pieces without a record get one
// (choices 0) while the table has room. Records that stay keep their order and choices.
struct RepairJunctions {
    static constexpr std::string_view kName = "repair_junctions";
    template <class Self, class F>
    static void fields(Self& /*s*/, F&& /*f*/) {}
};

}  // namespace oa4::editor
