// Measurement tool of #426 (hidden test, run with the tag [.mapstats]): prints the terrain statistics of the player's
// own maps (folder named by A4_SHIPPED_MAPS holding MAPnn folders; local only, never committed) and of generated maps
// of every region and several seeds, so the generator can be tuned toward the shipped character.
#include "map_stats.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/params.hpp"

namespace fs = std::filesystem;
using namespace oa4;

namespace {

std::string env(const char* name) {
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    std::string out;
    if (_dupenv_s(&raw, &len, name) == 0 && raw != nullptr) {
        out = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
    return out;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe)
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

}  // namespace

TEST_CASE("mapstats: terrain statistics of the shipped maps", "[.mapstats]") {
    const std::string dir = env("A4_SHIPPED_MAPS");
    if (dir.empty()) {
        SKIP("A4_SHIPPED_MAPS not set");
    }
    std::vector<fs::path> folders;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.is_directory()) {
            folders.push_back(e.path());
        }
    }
    std::ranges::sort(folders);
    for (const fs::path& f : folders) {
        save::IoReport report;
        try {
            const auto doc = editor::Document::open(f, editor::Tables{}, report);
            std::cout << "SHIPPED " << f.filename().string() << " " << test::format_stats(test::measure_map(doc->map()))
                      << "\n";
            std::cout << "SHIPTOWN " << f.filename().string() << " "
                      << test::format_towns(test::measure_towns(doc->map())) << "\n";
        } catch (const std::exception& e) {
            std::cout << "SHIPPED " << f.filename().string() << " unreadable: " << e.what() << "\n";
        }
    }
}

TEST_CASE("mapstats: terrain statistics of generated maps", "[.mapstats]") {
    struct Row {
        mapgen::Region region;
        unsigned water;
        unsigned rivers;
    };
    const std::vector<Row> rows{{mapgen::Region::island, 50, 2},
                                {mapgen::Region::coast, 30, 2},
                                {mapgen::Region::inland, 10, 2},
                                {mapgen::Region::archipelago, 55, 0},
                                {mapgen::Region::river_valley, 15, 2}};
    for (const Row& r : rows) {
        for (const std::uint64_t seed : {1ULL, 2ULL, 3ULL, 4ULL}) {
            mapgen::Params p;
            p.seed = seed;
            p.region = r.region;
            p.water_share = r.water;
            p.rivers = r.rivers;
            const auto doc = mapgen::generate(p, editor::Tables{});
            std::cout << "GEN " << mapgen::to_string(r.region) << " " << seed << " "
                      << test::format_stats(test::measure_map(doc->map())) << "\n";
            std::cout << "GENTOWN " << mapgen::to_string(r.region) << " " << seed << " "
                      << test::format_towns(test::measure_towns(doc->map())) << "\n";
        }
    }
}

namespace {

struct Measured {
    test::MapStats terrain;
    test::TownStats towns;
};

Measured generated_stats(mapgen::Region region, unsigned water, std::uint64_t seed, unsigned rivers = 2) {
    mapgen::Params p;
    p.seed = seed;
    p.region = region;
    p.water_share = water;
    p.rivers = rivers;
    p.opt_network = true;  // roads and rails on the new terrain must not break the character
    editor::Tables tables;
    tables.transport = sim::test::make_build_tables();
    const auto doc = mapgen::generate(p, tables);
    return {test::measure_map(doc->map()), test::measure_towns(doc->map())};
}

}  // namespace

// Fixed ranges (plain numbers, not game data) for the character of generated maps (#426). They were set from
// measurements of the player's shipped maps and of generated ones (tests/mapgen/map_stats.hpp, tag [.mapstats]).
TEST_CASE("mapgen: generated terrain and forest character stays in range", "[mapgen]") {
    using mapgen::Region;
    const std::vector<std::uint64_t> seeds{1, 2, 3};
    unsigned forest_near = 0;
    unsigned land_near = 0;
    unsigned archipelago_multi = 0;
    for (const std::uint64_t seed : seeds) {
        for (const Region region :
             {Region::island, Region::coast, Region::inland, Region::archipelago, Region::river_valley}) {
            const unsigned water = region == Region::island        ? 50
                                   : region == Region::coast       ? 30
                                   : region == Region::inland      ? 10
                                   : region == Region::archipelago ? 55
                                                                   : 10;
            const Measured m = generated_stats(region, water, seed, region == Region::archipelago ? 0 : 2);
            const test::MapStats& s = m.terrain;
            const test::TownStats& t = m.towns;
            INFO(mapgen::to_string(region)
                 << " seed " << seed << ": " << test::format_stats(s) << " | " << test::format_towns(t));
            // Towns (#429): one large dense city with towers, parks and a few protected towers among medium towns
            // and villages (the shipped maps: a few big cities, towers 10-25 % of the cells, parks in the cities).
            CHECK(t.groups >= 3);
            REQUIRE(!t.sizes.empty());
            CHECK(t.sizes.front() >=
                  (region == Region::archipelago
                       ? 500U
                       : 1200U));  // #449: one very large city, as in the shipped maps (thousands of cells)
            CHECK(t.sizes.front() <= 6000);
            CHECK((t.sizes.size() < 2 || t.sizes[1] * 2 <= t.sizes.front()));  // the city stands out
            CHECK(t.towers >= 40);
            CHECK((t.towers * 100 >= 7 * (t.houses + t.apartments + t.towers + t.other)));  // at least ~7 % towers
            CHECK(t.protected_towers >= 1);
            CHECK(t.protected_towers <= 3);
            CHECK(t.parks >= 8);
            CHECK(t.other >= 30);  // business buildings
            CHECK(t.dense_share >= 350);
            CHECK(t.dense_share <= 700);
            // Heights: hills stay within what the shipped maps reach, almost nothing above 40 quarters.
            CHECK(s.height_hist[5] <= 100);
            CHECK(s.elevated <= 750);
            // Forest: ragged and in many patches (the shipped forests: edge ratio about 2, half-filled boxes).
            CHECK(s.patch_count >= 15);
            CHECK(s.patch_median <= 30);
            CHECK(s.patch_max <= 650);  // groves next to a big city join the natural forest
            CHECK(s.patch_edge >= 1500);
            CHECK(s.patch_edge <=
                  3600);  // groves around the larger cities add border (archipelago seed 2: 3091, river_valley 2: 3435)
            CHECK(s.patch_fill >= 320);  // river_valley seed 2: 331 (lakes of #435 split the forest)
            CHECK(s.patch_fill <= 700);
            forest_near += s.forest_near_town;
            land_near += s.land_near_town;
            switch (region) {
                case Region::island:  // one landmass in the sea: no land at the border, not a ring plateau
                    CHECK(s.land_islands >= 1);
                    CHECK(s.largest_land >= 900);
                    CHECK(s.border_land <= 100);
                    CHECK(s.elevated <= 550);
                    break;
                case Region::archipelago:
                    CHECK(s.border_land <= 200);
                    CHECK(s.largest_land <= 995);
                    archipelago_multi += s.land_islands >= 2 ? 1U : 0U;
                    break;
                case Region::inland:
                    CHECK(s.water <= 150);
                    CHECK(s.border_land >= 800);
                    break;
                case Region::coast:
                    CHECK(s.border_land >= 350);
                    break;
                case Region::river_valley:
                    CHECK(s.river_count >= 1);
                    CHECK(s.border_land >= 750);
                    CHECK(s.core_water <= 650);  // a river, not one big lake
                    CHECK(s.river_sinuosity >= 1030);
                    break;
            }
        }
    }
    CHECK(archipelago_multi >= 2);             // several islands, not one landmass
    CHECK(forest_near * 10 >= land_near * 7);  // forests gather near towns (the big city plateau stays clear, #449)
}

// City size (#449): small / medium / large give a compact town, the default city and a city near the shipped maps'.
TEST_CASE("mapgen: the city size parameter sets the main city's area", "[mapgen]") {
    using mapgen::CitySize;
    editor::Tables tables;
    tables.transport = sim::test::make_build_tables();
    const auto build = [&](CitySize size, mapgen::Region region, std::uint64_t seed, bool network) {
        mapgen::Params p;
        p.seed = seed;
        p.region = region;
        p.water_share = region == mapgen::Region::coast ? 30 : 10;
        p.city_size = size;
        p.opt_network = network;
        return mapgen::generate(p, tables);
    };
    for (const mapgen::Region region : {mapgen::Region::coast, mapgen::Region::inland}) {
        for (const std::uint64_t seed : {1ULL, 2ULL}) {
            const auto area = [&](CitySize size) {
                const auto doc = build(size, region, seed, false);
                const auto findings = editor::validate(*doc);
                CHECK(editor::count_severity(findings, editor::Severity::error) == 0);
                return test::measure_towns(doc->map()).sizes.front();
            };
            const unsigned small = area(CitySize::small);
            const unsigned medium = area(CitySize::medium);
            const unsigned large = area(CitySize::large);
            INFO(mapgen::to_string(region) << " seed " << seed << ": " << small << " / " << medium << " / " << large);
            CHECK((small >= 300 && small <= 1500));
            CHECK((medium >= 1200 && medium <= 6000));
            CHECK((large >= 3000 && large <= 9000));
            CHECK(small * 2 < medium);
            CHECK(medium * 12 < large * 10);
        }
    }
    // Monotone on every region and seed (#464): water must not make "large" smaller than "medium".
    for (const mapgen::Region region : {mapgen::Region::island, mapgen::Region::archipelago, mapgen::Region::inland,
                                        mapgen::Region::coast, mapgen::Region::river_valley}) {
        for (const std::uint64_t seed : {1ULL, 2ULL, 3ULL}) {
            const auto area = [&](CitySize size) {
                return test::measure_towns(build(size, region, seed, false)->map()).sizes.front();
            };
            const unsigned small = area(CitySize::small);
            const unsigned medium = area(CitySize::medium);
            const unsigned large = area(CitySize::large);
            INFO(mapgen::to_string(region) << " seed " << seed << ": " << small << " / " << medium << " / " << large);
            CHECK(small <= medium);
            CHECK(medium <= large);
        }
    }
    // Deterministic, and the network on the large city still validates.
    const auto a = build(CitySize::large, mapgen::Region::coast, 2, true);
    const auto b = build(CitySize::large, mapgen::Region::coast, 2, true);
    CHECK(a->state_hash() == b->state_hash());
    CHECK(editor::count_severity(editor::validate(*a), editor::Severity::error) == 0);
    // Old parameter files without the key mean medium.
    mapgen::Params old = mapgen::from_json_text("{\"seed\": 5}").params;
    CHECK(old.city_size == CitySize::medium);
}
