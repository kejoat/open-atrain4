// The piece layer of freely placed buildings (tweak.free_building_placement, issue #195, saves.md 15): MapLayers keeps
// one entry per cell, OPENA4.JSON "piece_layer" stores them (format 1) beside the original's files and marks the set
// remake-only; entries that no longer fit the map are dropped. Synthetic data only.
#include "oa4/core/piece_layer.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/transport/map_layers.hpp"
#include "oa4/sim/transport/movement.hpp"

using namespace oa4;
namespace pc = core::pieces;
namespace tr = sim::transport;
using Catch::Matchers::ContainsSubstring;

namespace {

constexpr int kLevel = 3;

// A 2 x 2 park (id 0xAA) at diagonal (u, v) .. (u + 1, v + 1) on level 3 with the entries the building tool writes.
std::vector<tr::Cell> park(tr::MapLayers& m, int u, int v) {
    const pc::ScreenCell a = pc::from_diagonal(u, v);
    const pc::Entry e = pc::anchor_entry(a.x, a.ys, kLevel, 2, 2);
    std::vector<tr::Cell> cells;
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 2; ++j) {
            const pc::ScreenCell s = pc::from_diagonal(u + i, v + j);
            const tr::Cell c{.x = s.x, .y = s.ys + 2 * kLevel};
            REQUIRE(m.set_cell_sprite(c.x, c.y, kLevel, 0xAA));
            REQUIRE(m.set_piece_entry(c.x, c.y, e));
            cells.push_back(c);
        }
    }
    return cells;
}

bool lists_extra(const save::Sidecar& sc) {
    const save::Json* extras = sc.unknown.find("remake_extras");
    return extras != nullptr && extras->is_array() && std::ranges::any_of(extras->items(), [](const save::Json& j) {
               return j.kind() == save::Json::Kind::string && j.as_string() == save::kFreePlacementExtra;
           });
}

}  // namespace

TEST_CASE("piece layer: entries, the setter drop and the undo bytes", "[save][pieces][free_placement]") {
    STATIC_REQUIRE(pc::anchor_entry(0, 0, 3, 2, 2) == pc::kNone);  // the original's grid needs no entry
    STATIC_REQUIRE(pc::rule_cell(10, 20, 3, pc::kNone) == pc::MapCell{10, 20});
    for (int ys = -9; ys < 40; ++ys) {
        for (int x = 0; x < 20; ++x) {
            const pc::Diagonal d = pc::diagonal(x, ys);
            const pc::ScreenCell s = pc::from_diagonal(d.u, d.v);
            REQUIRE(s.x == x);
            REQUIRE(s.ys == ys);
        }
    }
    tr::MapLayers m;
    m.recount();
    CHECK_FALSE(m.has_piece_entries());
    CHECK(m.piece_bytes().empty());
    const std::vector<tr::Cell> cells = park(m, 61, -21);
    REQUIRE(m.has_piece_entries());
    CHECK(m.piece_entry(cells[0].x, cells[0].y) == pc::make_entry(kLevel, 1, 1));
    CHECK(m.piece_entry(cells[0].x, cells[0].y, kLevel + 1) == 0);  // another level: no entry
    const std::vector<std::uint8_t> bytes = m.piece_bytes();
    CHECK(bytes.size() == 2 * tr::kMapCells);
    tr::MapLayers copy;
    REQUIRE(copy.load_piece_bytes(bytes));
    CHECK(copy.pieces == m.pieces);
    CHECK_FALSE(copy.load_piece_bytes(std::vector<std::uint8_t>(3, 0)));
    // The same sprite again keeps the entry; another sprite on that level drops it; the last one frees the layer.
    REQUIRE(m.set_cell_sprite(cells[0].x, cells[0].y, kLevel, 0xAA));
    CHECK(m.piece_entry(cells[0].x, cells[0].y) != 0);
    REQUIRE(m.set_cell_sprite(cells[0].x, cells[0].y, kLevel + 2, 0x10));  // another level: kept
    CHECK(m.piece_entry(cells[0].x, cells[0].y) != 0);
    for (const tr::Cell c : cells) {
        REQUIRE(m.set_cell_sprite(c.x, c.y, kLevel, 1));
        CHECK(m.piece_entry(c.x, c.y) == 0);
    }
    CHECK_FALSE(m.has_piece_entries());
    CHECK(m.pieces.empty());
}

TEST_CASE("piece layer: OPENA4.JSON round trip, remake-only mark, stale cells and newer formats",
          "[save][pieces][free_placement]") {
    tr::MapLayers m;
    m.recount();
    const std::vector<tr::Cell> a = park(m, 61, -21);
    const std::vector<tr::Cell> b = park(m, 63, -20);  // a neighbour of the same id with another shift
    save::SaveSet set(save::SetKind::save);
    CHECK_FALSE(save::store_map_layers(m, set));
    const save::Sidecar& sc = set.sidecar();
    const save::Json* layer = sc.unknown.find(save::kPieceLayerKey);
    REQUIRE(layer != nullptr);
    CHECK(layer->find("format")->as_int() == 1);
    CHECK(layer->find("cells")->items().size() == 8);
    CHECK(sc.remake_only);
    CHECK_FALSE(sc.vanilla);
    CHECK(lists_extra(sc));

    // Through the files on disk: hidden from the original (AV.DAT scenario word 0, the number in the layer object),
    // restored for the remake.
    const std::filesystem::path root = test::unique_root("oa4-piece-layer");
    std::filesystem::remove_all(root);
    set.file(save::SaveFile::av)[0] = 7;  // scenario 7
    save::IoReport report;
    set.write(root / "SAV01", save::WriteKind::save_folder, report);
    REQUIRE(report.ok());
    const auto scenario_on_disk = [](const std::filesystem::path& folder) {
        std::ifstream in(folder / "AV.DAT", std::ios::binary);
        std::array<char, 2> head{};
        in.read(head.data(), 2);
        return static_cast<unsigned>(static_cast<unsigned char>(head[0])) |
               (static_cast<unsigned>(static_cast<unsigned char>(head[1])) << 8U);
    };
    CHECK(scenario_on_disk(root / "SAV01") == 0);  // the original lists the slot as empty
    const save::SaveSet back = save::SaveSet::read(root / "SAV01", save::SetKind::save, report);
    CHECK(back.file(save::SaveFile::av)[0] == 7);
    REQUIRE(back.sidecar_opt().has_value());
    CHECK(save::hides_scenario(*back.sidecar_opt()));
    CHECK(save::hidden_scenario(*back.sidecar_opt()) == 7);
    tr::MapLayers loaded;
    REQUIRE_FALSE(save::load_map_layers(back, loaded, false).has_value());
    CHECK(loaded.pieces == m.pieces);
    CHECK(loaded.cell_sprite(b[3].x, b[3].y, kLevel) == 0xAA);
    // Without an off-grid building nothing is hidden.
    save::SaveSet plain(save::SetKind::save);
    tr::MapLayers aligned;
    aligned.recount();
    CHECK_FALSE(save::store_map_layers(aligned, plain));
    plain.file(save::SaveFile::av)[0] = 7;
    plain.write(root / "SAV02", save::WriteKind::save_folder, report);
    REQUIRE(report.ok());
    CHECK(scenario_on_disk(root / "SAV02") == 7);
    CHECK_FALSE((plain.has_sidecar() && save::hides_scenario(*plain.sidecar_opt())));

    // A cell that no longer holds a multi-cell building is dropped with a message; bad cells too.
    save::Json edited = *layer;
    save::Json cells = *edited.find("cells");
    save::Json bad = save::Json::array();
    for (const int v : {200, 5, 3, 1, 1}) {
        bad.push_back(save::Json::number(v));
    }
    cells.push_back(std::move(bad));
    save::Json stale = save::Json::array();
    for (const int v : {5, 30, 3, 1, 0}) {  // ground there, no building
        stale.push_back(save::Json::number(v));
    }
    cells.push_back(std::move(stale));
    edited.set("cells", std::move(cells));
    std::vector<std::string> problems;
    tr::MapLayers again = loaded;
    REQUIRE_FALSE(save::piece_layer_from_json(edited, again, &problems).has_value());
    CHECK(again.pieces == m.pieces);
    CHECK(problems.size() == 2);

    // A newer format or no format is refused with the reason (the load stops; nothing is guessed).
    edited.set("format", save::Json::number(2));
    save::SaveSet newer = set;
    newer.sidecar().unknown.set(std::string{save::kPieceLayerKey}, edited);
    const auto why = save::load_map_layers(newer, again, false);
    REQUIRE(why.has_value());
    CHECK_THAT(*why, ContainsSubstring("newer release"));
    edited.erase("format");
    CHECK(save::piece_layer_from_json(edited, again).has_value());

    // All gone: the key goes, the remake_extras mark stays (the game used the extra).
    for (const std::vector<tr::Cell>* p : {&a, &b}) {
        for (const tr::Cell c : *p) {
            REQUIRE(m.set_cell_sprite(c.x, c.y, kLevel, 1));
        }
    }
    CHECK_FALSE(save::store_map_layers(m, set));
    CHECK(set.sidecar().unknown.find(save::kPieceLayerKey) == nullptr);
    CHECK(lists_extra(set.sidecar()));
}
