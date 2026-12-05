#pragma once
// Office tower commands of the map editor (roadmap M9.6, docs/design/map-editor.md 4.4). Plain value types like the
// other editor commands (commands.hpp); Document::execute runs them through tower.hpp. Each checks every precondition
// before it changes anything, so a refusal leaves the document as it was.

#include <cstdint>
#include <string_view>

namespace oa4::editor {

// An office tower on cell (x, y): sprite 0x96..0xA7 (not 0xA2..0xA6, whose extra cells belong to the building tool) at
// the cell's ground level L plus the MA byte: bit 7 growing, bits 4-6 target storeys - 1, bits 0-2 storeys built - 1
// (drawn storeys = built + 1), bit 3 protected. The subsidiary table follows: a protected tower has the entry of its
// category (12, 13, 18 or 19, from the sprite), an unprotected one has none. Replaces a tower already on the cell.
// Refused: built above target (rule B-TOWER-GROWTH), a roof above level 15 (F-TOWER-RANGE), anything else on the cell
// or in its stack, track levels on the cell.
struct SetTower {
    static constexpr std::string_view kName = "set_tower";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t sprite = 0x98;
    std::int32_t built = 0;    // 0..7
    std::int32_t target = 0;   // 0..7
    std::int32_t growing = 1;  // MA bit 7
    std::int32_t protect = 0;  // MA bit 3
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("sprite", s.sprite);
        f("built", s.built);
        f("target", s.target);
        f("growing", s.growing);
        f("protect", s.protect);
    }
};

// Removes the tower of cell (x, y): its sprite goes (own land 0x01 when it was protected, else the bare lot 0x00 as
// tower_remove writes it), MA becomes 0 and its subsidiary entries go.
struct RemoveTower {
    static constexpr std::string_view kName = "remove_tower";
    std::int32_t x = 0;
    std::int32_t y = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
    }
};

}  // namespace oa4::editor
