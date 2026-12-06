#pragma once
// Catalogue and painting commands of the map editor (roadmap M9.5, docs/design/map-editor.md 4.2, 4.3). Plain value
// types like the other editor commands (commands.hpp); Document::execute runs them through catalogue.hpp. Each checks
// every precondition before it changes anything, so a refusal leaves the document as it was.

#include <cstdint>
#include <string>
#include <string_view>

namespace oa4::editor {

// The whole DB stack of a cell through the 1f6e:00aa semantics: the row with the same 16 sprites among row 0 and the
// used rows is reused, else the lowest free row >= 1 is taken; the old row is released. `stack` = 32 hex digits,
// level 0 first (stack_to_hex / stack_from_hex in catalogue.hpp).
struct SetCellStack {
    static constexpr std::string_view kName = "set_cell_stack";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::string stack{};
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("stack", s.stack);
    }
};

// MR bits 14-15 of a cell: the growth stage of the forest 0xB8 (city-and-market.md 1.7) and the variant of scatter kind
// 6. The journal name stays "set_crop_stage" (stable command names; 0xB8 was first read as crops).
struct SetCropStage {
    static constexpr std::string_view kName = "set_crop_stage";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t stage = 0;  // 0..3
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("stage", s.stage);
    }
};

// A material pile (city-and-market.md 1.8): DR sprite 0xFA + units at `level`, 0 units = no pile (0xFF). Only on cell
// levels whose DB sprite is 0x01 (own land) or 0x0B (factory yard).
struct SetMaterialPile {
    static constexpr std::string_view kName = "set_material_pile";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 3;  // 0..11
    std::int32_t units = 4;  // 0..4
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
        f("units", s.units);
    }
};

// A factory (sprite 0x38 small / 0x3B large at the cell's ground level L0) plus its category-0 subsidiary entry, the
// input of factory production (city-and-market.md 1.8). No building tool builds factories.
struct PlaceFactory {
    static constexpr std::string_view kName = "place_factory";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t large = 0;  // 0 = 0x38, 1 = 0x3B
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("large", s.large);
    }
};

// A subsidiary table entry (city-and-market.md 3.1) through subsidiary_alloc 1177:27f4: appended to category c, the
// table stays sorted by category; refused when 512 entries are in use or (x, y) already has an entry of c.
struct AddSubsidiary {
    static constexpr std::string_view kName = "add_subsidiary";
    std::int32_t category = 0;  // 0..20
    std::int32_t x = 0;
    std::int32_t y = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("category", s.category);
        f("x", s.x);
        f("y", s.y);
    }
};

// Removes the entry of category c at (x, y) through subsidiary_free 1177:28da (towers 18..20 clear MA bit 3).
struct RemoveSubsidiary {
    static constexpr std::string_view kName = "remove_subsidiary";
    std::int32_t category = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("category", s.category);
        f("x", s.x);
        f("y", s.y);
    }
};

}  // namespace oa4::editor
