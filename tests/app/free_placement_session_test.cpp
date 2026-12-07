// Free building placement in a game (tweak.free_building_placement, issue #195, saves.md 15): a map whose park stands
// off the grid with its piece layer starts a game, the save keeps the layer and is remake-only (Classic refuses such a
// slot, #87), and it loads back with the same layer and the switch on. Synthetic data only.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/piece_layer.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/world/game_tables.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
namespace pc = core::pieces;

world::GameTables zero_tables() {
    world::GameTables t;
    for (const auto& r : sim::transport::kDsRanges) {
        t.transport.windows.push_back({r.begin, std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    for (const auto& r : sim::city::kCityDsRanges) {
        t.city_windows.push_back({r.begin, std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    return t;
}

// A blank map with a 2 x 2 park (0xAA on level 3) whose anchor is diagonal (61, -21), off the grid, and its layer.
fs::path write_map(const fs::path& dir, std::vector<sim::transport::Cell>& cells) {
    editor::Tables tables;
    tables.transport = sim::test::make_build_tables();
    auto doc = editor::Document::create_blank(tables, 1, "PARKS");
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 2; ++j) {
            const pc::ScreenCell s = pc::from_diagonal(61 + i, -21 + j);
            const sim::transport::Cell c{.x = s.x, .y = s.ys + 6};
            editor::Stack st{};
            for (int l = 0; l < 16; ++l) {
                st[static_cast<std::size_t>(l)] = doc->map().cell_sprite(c.x, c.y, l);
            }
            st[3] = 0xAA;
            REQUIRE(doc->execute(editor::SetCellStack{.x = c.x, .y = c.y, .stack = editor::stack_to_hex(st)}).ok());
            cells.push_back(c);
        }
    }
    const fs::path folder = dir / "MAP01";
    REQUIRE(doc->save(folder).ok());
    save::IoReport report;
    save::SaveSet set = save::SaveSet::read(folder, save::SetKind::map, report);
    sim::transport::MapLayers m;
    REQUIRE_FALSE(save::load_map_layers(set, m, false).has_value());
    const pc::ScreenCell a = pc::from_diagonal(61, -21);
    const pc::Entry e = pc::anchor_entry(a.x, a.ys, 3, 2, 2);
    REQUIRE(e != 0);
    for (const sim::transport::Cell c : cells) {
        REQUIRE(m.set_piece_entry(c.x, c.y, e));
    }
    save::store_map_layers(m, set);
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    return folder;
}

}  // namespace

TEST_CASE("session: a freely placed building's piece layer survives new game, save and load",
          "[app][session][free_placement]") {
    const fs::path root = oa4::test::unique_root("oa4-free-placement-session");
    fs::remove_all(root);
    std::vector<sim::transport::Cell> cells;
    const fs::path map = write_map(root, cells);
    const world::GameTables tables = zero_tables();
    sim::RuleOptions rules;
    rules.tweak.free_building_placement = true;
    auto s = app::GameSession::new_game(map, 1, &tables, rules);
    REQUIRE(s != nullptr);
    s->simulation().set_modern_construction(true);
    REQUIRE(s->network() != nullptr);
    const std::vector<std::uint16_t> layer = s->network()->map.pieces;
    REQUIRE(s->network()->map.has_piece_entries());
    // The view takes the pieces through the layer: the anchor's rule cell is the aligned anchor (60, -22).
    const world::MapData shown = s->map_data();
    const pc::ScreenCell aligned = pc::from_diagonal(60, -22);
    CHECK(shown.piece_rule_cell(cells[0].x, cells[0].y, 3) == std::pair{aligned.x, aligned.ys + 6});
    CHECK(shown.piece_rule_cell(cells[0].x, cells[0].y, 4) == std::pair{cells[0].x, cells[0].y});

    for (int i = 0; i < 30; ++i) {
        REQUIRE(s->tick() == sim::Outcome::running);
    }
    REQUIRE(s->save(root / "SAV01").ok());
    const app::SlotInfo info = app::read_slot_info(root / "SAV01");
    CHECK(info.used);
    CHECK(info.remake_only);
    CHECK_FALSE(info.vanilla);  // Classic refuses the slot (#87)
    CHECK(info.scenario == 1);  // the remake still lists it ...
    {
        std::ifstream av(root / "SAV01" / "AV.DAT", std::ios::binary);
        std::array<char, 2> head{};
        av.read(head.data(), 2);
        CHECK(head[0] == 0);  // ... the original lists it as empty
        CHECK(head[1] == 0);
    }

    auto loaded = app::GameSession::load(root / "SAV01", &tables);
    REQUIRE(loaded->network() != nullptr);
    CHECK(loaded->network()->map.pieces == layer);
    CHECK(loaded->simulation().rules().tweak.free_building_placement);
    loaded.reset();
    s.reset();
    std::error_code ec;
    fs::remove_all(root, ec);  // best effort (a scanner may hold a file a moment longer)
}
