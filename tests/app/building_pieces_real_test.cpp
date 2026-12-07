// Issues #118 / #139 on the player's own data (local only): A4_TEST_EXE = the unpatched _.EXE, A4_TEST_MAPS = map
// folders MAPnn separated by ';' (each a new game; the CD's ten maps hold flat land, slopes and shores for every
// building). The multi-cell buildings (3 x 3 park, 2 x 4 / 4 x 2 leisure, the landmark 0xB2, the city parks 0xBE /
// 0xBF, the 2 x 2 park and the airport) are built at cursor cells on flat land, next to a slope and at a water edge,
// each through the building tool's cursor snap
// (1e54:0818, ui.md 16.3). Checked: the ghost (the command on a copy, the game's preview_map) is the map the click
// leaves, and every cell of the building shows the piece the original draws there: class 0 (every cell the id) through
// the map view's position rule (152e:2b36, maps.md), so the building's first piece sits on its anchor and the picture
// is whole; class 7 (airport) the piece table in the order 2282:236c writes it. The original's renderer draws the same
// pixels from the same map (verified 2026-12-07, headless DOSBox: a remake save with these buildings loaded in the
// original and captured, identical to `map render` but for the runway lights).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "oa4/app/session.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/map_alias.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/world/exe_tables.hpp"
#include "oa4/world/sprite_resolver.hpp"

namespace {

using namespace oa4;
namespace ct = sim::city;
namespace tr = sim::transport;

std::string env(const char* name) {
    std::string out;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, name) == 0 && raw != nullptr) {
        out = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv(name)) {  // NOLINT(concurrency-mt-unsafe)
        out = v;
    }
#endif
    return out;
}

enum class Site : std::uint8_t { flat, slope, water };

struct Kind {
    int tool = 0;
    int variant = 0;
};

// The footprint cells of id at anchor (x, y), in the order 2282:236c visits them (rows in direction 5, cells in 3).
std::vector<tr::Cell> footprint(const tr::Tables& t, tr::Cell anchor, int rows, int cells) {
    std::vector<tr::Cell> out;
    tr::Cell row = anchor;
    for (int r = 0; r < rows; ++r) {
        if (r != 0) {
            row = tr::neighbour(t, row.x, row.y, 5);
        }
        tr::Cell c = row;
        for (int k = 0; k < cells; ++k) {
            if (k != 0) {
                c = tr::neighbour(t, c.x, c.y, 3);
            }
            out.push_back(c);
        }
    }
    return out;
}

// The terrain around the footprint: water (sprite 0x34) on a neighbour, else a slope (another ground level or uneven
// corners), else flat.
Site site_of(const tr::Network& net, const std::vector<tr::Cell>& cells, int level) {
    const tr::MapLayers& map = net.map;
    bool slope = false;
    for (const tr::Cell c : cells) {
        for (int d = 0; d < 8; ++d) {
            const tr::Cell n = tr::neighbour(net.tables, c.x, c.y, d);
            if (!tr::MapLayers::inside(n.x, n.y)) {
                continue;
            }
            const int g = map.ground_level(n.x, n.y);
            if (ct::sprite_at(map, n.x, n.y, std::max(g, 0)) == 0x34 || ct::sprite_at(map, n.x, n.y, level) == 0x34) {
                return Site::water;
            }
            slope = slope || g != level || map.max_corner(n.x, n.y) != 4 * g;  // uneven corners: a slope
        }
    }
    return slope ? Site::slope : Site::flat;
}

bool same_layers(const world::MapData& a, const world::MapData& b) {
    const world::MapFiles& x = a.files();
    const world::MapFiles& y = b.files();
    return x.mb == y.mb && x.mr == y.mr && x.mh == y.mh && x.ma == y.ma && x.db == y.db && x.dr == y.dr;
}

// Builds the kind at the first two cursor cells of each site (flat, slope, shore) whose validation passes; counts them.
void build_kind(app::GameSession& s, ct::City& city, const world::GameTables& tables,
                const world::SpriteResolver& resolver, Kind kind, std::array<int, 3>& sites) {
    const ct::BuildingKind k = ct::building_kind(city, kind.tool, kind.variant, 0);
    REQUIRE(k.id >= 0xA8);
    const ct::CursorSnap snap = ct::cursor_snap(city, kind.tool, kind.variant);
    const std::size_t ki = static_cast<std::size_t>(k.id) - world::kBuildingFirstId;
    const auto side = [](int n) { return n == 15 ? 16 : n; };
    const int rows = side(tables.footprints[ki] & 15);  // low nibble: rows in direction 5 (2282:236c)
    const int cells = side(tables.footprints[ki] >> 4);
    std::size_t start = 0;
    for (std::size_t i = 0; i < ki; ++i) {
        start += static_cast<std::size_t>(side(tables.footprints[i] & 15) * side(tables.footprints[i] >> 4));
    }
    if (k.cls == ct::BuildingClass::footprint) {
        CHECK(snap == ct::CursorSnap{.u = rows, .v = cells});  // the cursor steps by the footprint
    } else {
        CHECK(snap == ct::CursorSnap{});
    }
    int refused = 0;
    for (int ys = 0; ys < 230; ++ys) {
        for (int x = 0; x < 128; ++x) {
            const tr::Cell at = ct::snap_cursor(x, ys, snap);
            if (at.x != x || at.y != ys) {
                continue;  // every cell of the block gives this cursor cell; test it once
            }
            sim::GameState& gs = s.state();
            const ct::BuildingResult v = ct::building_tool(
                city, gs, {.tool = kind.tool, .variant = kind.variant, .x = x, .ys = ys, .view_level = 11}, true,
                false);
            if (!v.valid || v.code != 0) {
                continue;
            }
            const std::vector<tr::Cell> area = footprint(s.network()->tables, {v.x, v.y}, rows, cells);
            if (std::ranges::any_of(area, [](tr::Cell c) { return !tr::MapLayers::inside(c.x, c.y); })) {
                continue;  // the map edge (the original's aliased cells, city-and-market.md 1.12)
            }
            const Site site = site_of(*s.network(), area, v.level);
            int& n = sites[static_cast<std::size_t>(site)];
            if (n >= 2) {
                continue;
            }
            INFO(std::format("tool {} / {} at screen cell ({}, {}), map ({}, {}) L{}, site {}", kind.tool, kind.variant,
                             x, ys, v.x, v.y, v.level, static_cast<int>(site)));
            const sim::cmd::BuildingPlace place{
                .tool = kind.tool, .variant = kind.variant, .x = x, .ys = ys, .view_level = 11};
            const app::GameSession::MapAfter ghost = s.preview_map(place, true);
            if (!ghost.result.ok()) {
                if (++refused > 20) {
                    return;  // a later step of the click refuses here (e.g. the catalogue test 2142:135e)
                }
                continue;
            }
            REQUIRE(ghost.after);
            REQUIRE(s.simulation().execute_now(place, true).ok());
            const world::MapData built = s.map_data();
            CHECK(same_layers(*ghost.after, built));
            for (std::size_t i = 0; i < area.size(); ++i) {
                const tr::Cell c = area[i];
                const int r = static_cast<int>(i) / cells;  // row (u) and cell (v) of the footprint
                const int q = static_cast<int>(i) % cells;
                bool found = false;
                for (const world::ResolvedCellSprite& rs : built.resolved_sprites_at(c.x, c.y, resolver)) {
                    if (rs.level != v.level || rs.source != world::SpriteSource::cell_type) {
                        continue;
                    }
                    found = true;
                    // class 0: the position rule's piece w x q + p with (p, q) = (row, cell) from the anchor
                    // on piece 0; class 7: the piece written there.
                    const std::size_t want = k.cls == ct::BuildingClass::footprint
                                                 ? start + static_cast<std::size_t>(rows * q + r)
                                                 : start + i;
                    INFO(std::format("cell ({}, {}) row {} cell {}", c.x, c.y, r, q));
                    CHECK(rs.sprite.id == tables.pieces[want]);
                }
                CHECK(found);
            }
            ++n;
        }
    }
}

}  // namespace

TEST_CASE("multi-cell buildings: ghost = built = the original's pieces on flat land, slopes and shores (#118, #139)",
          "[app][real][buildings][snap]") {
    const std::string exe = env("A4_TEST_EXE");
    const std::string maps = env("A4_TEST_MAPS");
    if (exe.empty() || maps.empty()) {
        SKIP("A4_TEST_EXE or A4_TEST_MAPS not set");
    }
    const world::GameTables tables = world::read_exe_tables(formats::FileSource(exe));
    const world::SpriteResolver resolver(tables, {});
    const std::array<Kind, 8> kinds{{{11, 1}, {14, 0}, {14, 1}, {16, 2}, {15, 6}, {15, 7}, {11, 0}, {22, 0}}};
    std::array<std::array<int, 3>, kinds.size()> sites{};  // per kind: buildings on flat land, at slopes, at shores
    std::istringstream list(maps);
    for (std::string folder; std::getline(list, folder, ';');) {
        if (folder.empty()) {
            continue;
        }
        INFO(folder);
        auto s = app::GameSession::new_game(folder, save::scenario_from_folder_name(folder), &tables);
        REQUIRE(s->city() != nullptr);
        // The validation alone (apply = false changes nothing) on the session's own city, for the scan.
        auto& city = const_cast<ct::City&>(*s->city());  // NOLINT(cppcoreguidelines-pro-type-const-cast)
        for (std::size_t kn = 0; kn < kinds.size(); ++kn) {
            build_kind(*s, city, tables, resolver, kinds[kn], sites[kn]);
        }
    }
    int built_total = 0;
    for (std::size_t kn = 0; kn < kinds.size(); ++kn) {
        const auto& n = sites[kn];
        INFO(std::format("tool {} / {}: flat {}, slope {}, water {}", kinds[kn].tool, kinds[kn].variant, n[0], n[1],
                         n[2]));
        if (kinds[kn].tool != ct::kAirportTool) {  // the start maps may have no free 8 x 16 site
            CHECK(n[0] > 0);
            CHECK(n[1] > 0);
            CHECK(n[2] > 0);
        }
        built_total += n[0] + n[1] + n[2];
    }
    CHECK(built_total >= 14);
}

// Issue #22 (build over P1b) on the maps' own town buildings: footprint_cells gives every cell of a whole multi-cell
// building with a market category the same cells, from whichever cell it starts; the maps' buildings stand on the
// cursor grid (on MAP01 / MAP02 all but one: a leisure building 0xAE of MAP02 at (75..76, 78..81) has lost two of its
// eight cells and stays protected, as a broken building must).
TEST_CASE("multi-cell town buildings of the maps are found whole from every cell (#22)",
          "[app][real][buildings][p1b]") {
    const std::string exe = env("A4_TEST_EXE");
    const std::string maps = env("A4_TEST_MAPS");
    if (exe.empty() || maps.empty()) {
        SKIP("A4_TEST_EXE or A4_TEST_MAPS not set");
    }
    const world::GameTables tables = world::read_exe_tables(formats::FileSource(exe));
    std::istringstream list(maps);
    int whole = 0;
    int broken = 0;
    for (std::string folder; std::getline(list, folder, ';');) {
        if (folder.empty()) {
            continue;
        }
        INFO(folder);
        auto s = app::GameSession::new_game(folder, save::scenario_from_folder_name(folder), &tables);
        REQUIRE(s->city() != nullptr);
        const ct::City& city = *s->city();
        const tr::MapLayers& map = city.net->map;
        for (int y = 0; y < tr::kMapSize; ++y) {
            for (int x = 0; x < tr::kMapSize; ++x) {
                for (int l = 0; l < tr::kDbLevels; ++l) {
                    const std::uint8_t id = ct::sprite_at(map, x, y, l);
                    if (!ct::replaceable_multi_sprite(id)) {
                        continue;
                    }
                    INFO(std::format("cell ({}, {}) L{} sprite {:#04x}", x, y, l, id));
                    const std::vector<tr::Cell> cells = ct::footprint_cells(city, x, y, l);
                    if (cells.empty()) {
                        ++broken;
                        continue;
                    }
                    ++whole;
                    CHECK(std::ranges::find(cells, tr::Cell{x, y}) != cells.end());
                    for (const tr::Cell c : cells) {
                        CHECK(ct::sprite_at(map, c.x, c.y, l) == id);
                        CHECK(ct::footprint_cells(city, c.x, c.y, l) == cells);
                    }
                }
            }
        }
    }
    CHECK(whole > 0);
    WARN(std::format("{} cells of multi-cell town buildings found whole, {} in broken ones", whole, broken));
}
