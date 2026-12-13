// Map generator skeleton (#409): PRNG and sub-seeds, parameter JSON and validation, determinism by seed, and that the
// result saves as a map folder that opens again and validates. Synthetic data only.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor/scenario.hpp"
#include "oa4/editor/tower.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/editor/vehicle_tools.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/heightfield.hpp"
#include "oa4/mapgen/network.hpp"
#include "oa4/mapgen/params.hpp"
#include "oa4/mapgen/preview.hpp"
#include "oa4/mapgen/random.hpp"
#include "oa4/mapgen/scenario.hpp"
#include "oa4/mapgen/towns.hpp"
#include "oa4/mapgen/vegetation.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/transport_world.hpp"
#include "oa4/world/exe_tables.hpp"

using namespace oa4::mapgen;
namespace fs = std::filesystem;

namespace {

Params with_seed(std::uint64_t seed) {
    Params p;
    p.seed = seed;
    return p;
}

bool has_error_for(const std::vector<std::string>& errors, const std::string& field) {
    for (const auto& e : errors) {
        if (e.starts_with(field + ":")) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("mapgen: splitmix64 and xoshiro256** are the reference algorithms", "[mapgen]") {
    std::uint64_t state = 0;
    CHECK(splitmix64_next(state) == 0xE220A8397B1DCDAFULL);  // published splitmix64 vector for seed 0
    CHECK(splitmix64_next(state) == 0x6E789E6AA1B965F4ULL);

    Rng a(42);
    Rng b(42);
    for (int i = 0; i < 100; ++i) {
        CHECK(a.next() == b.next());
    }
    Rng c(43);
    CHECK(Rng(42).next() != c.next());
}

TEST_CASE("mapgen: helpers stay in range", "[mapgen]") {
    Rng rng(7);
    for (int i = 0; i < 1000; ++i) {
        CHECK(rng.below(10) < 10);
        const auto v = rng.range(-5, 5);
        CHECK(v >= -5);
        CHECK(v <= 5);
    }
    CHECK(rng.below(0) == 0);
    CHECK(rng.range(3, 3) == 3);
    CHECK_FALSE(rng.chance(0, 10));
    CHECK(rng.chance(10, 10));
    CHECK_FALSE(rng.chance(1, 0));
}

TEST_CASE("mapgen: every stage and attempt has its own sub-seed", "[mapgen]") {
    std::set<std::uint64_t> seen;
    for (const Stage s : {Stage::blank, Stage::heights, Stage::water, Stage::vegetation, Stage::towns, Stage::network,
                          Stage::scenario}) {
        for (std::uint32_t attempt = 0; attempt < 3; ++attempt) {
            seen.insert(sub_seed(123, s, attempt));
        }
    }
    CHECK(seen.size() == 21);
    CHECK(sub_seed(123, Stage::heights) == sub_seed(123, Stage::heights));  // stable
    CHECK(sub_seed(123, Stage::heights) != sub_seed(124, Stage::heights));
}

TEST_CASE("mapgen: parameters round-trip through JSON", "[mapgen]") {
    Params p = with_seed(18446744073709551615ULL);  // above 2^53: needs the string form
    p.region = Region::archipelago;
    p.water_share = 40;
    p.hills = Hills::steep;
    p.opt_network = true;
    p.name = "TEST";
    const ParseResult r = from_json_text(to_json(p).dump());
    REQUIRE(r.ok());
    CHECK(r.params.seed == p.seed);
    CHECK(r.params.region == Region::archipelago);
    CHECK(r.params.water_share == 40);
    CHECK(r.params.hills == Hills::steep);
    CHECK(r.params.opt_network);
    CHECK(r.params.name == "TEST");
    CHECK(to_json(r.params) == to_json(p));
}

TEST_CASE("mapgen: missing keys keep the defaults", "[mapgen]") {
    const ParseResult r = from_json_text("{\"seed\": 5}");
    REQUIRE(r.ok());
    CHECK(r.params.seed == 5);
    CHECK(r.params.towns == 6);
    CHECK(r.params.region == Region::coast);
    CHECK(r.params.version == kGeneratorVersion);
}

TEST_CASE("mapgen: parameter validation names every problem", "[mapgen]") {
    const ParseResult r = from_json_text(
        "{\"extent\": 10, \"water_share\": 90, \"rivers\": 7, \"forest_share\": 41, \"towns\": 1, \"slot\": 11,"
        " \"name\": \"THIS NAME IS FAR TOO LONG\", \"region\": \"desert\", \"colour\": 1, \"version\": 99}");
    CHECK_FALSE(r.ok());
    for (const char* field :
         {"extent", "water_share", "rivers", "forest_share", "towns", "slot", "name", "region", "colour", "version"}) {
        INFO(field);
        CHECK(has_error_for(r.errors, field));
    }
    CHECK_FALSE(from_json_text("{\"towns\": \"six\"}").ok());
    CHECK_FALSE(from_json_text("{\"seed\": \"abc\"}").ok());
    CHECK_FALSE(from_json_text("{\"opt_towns\": 1}").ok());
    CHECK_FALSE(from_json_text("[1]").ok());
    CHECK_FALSE(from_json_text("{not json").ok());
    CHECK(from_json_text("{}").ok());
    CHECK(validate(Params{}).empty());
}

TEST_CASE("mapgen: the default name is cut to 16 characters", "[mapgen]") {
    CHECK(effective_name(with_seed(5)) == "RANDOM 5");
    CHECK(effective_name(with_seed(18446744073709551615ULL)).size() == 16);
    Params named = with_seed(5);
    named.name = "MINE";
    CHECK(effective_name(named) == "MINE");
}

TEST_CASE("mapgen: a lower-case name is stored in the game's capitals, no replacement characters (#433)", "[mapgen]") {
    const oa4::editor::Tables tables{};
    Params p = with_seed(5);
    p.name = "mein plan";
    const auto doc = generate(p, tables);
    CHECK(doc->display_name() == "MEIN PLAN");
}

TEST_CASE("mapgen: generate refuses a missing seed and invalid parameters", "[mapgen]") {
    const oa4::editor::Tables tables{};
    CHECK_THROWS_AS(generate(Params{}, tables), MapgenError);
    Params bad = with_seed(1);
    bad.towns = 99;
    CHECK_THROWS_WITH(generate(bad, tables), Catch::Matchers::ContainsSubstring("towns"));
}

TEST_CASE("mapgen: same seed and parameters give the same map", "[mapgen]") {
    const oa4::editor::Tables tables{};
    const auto a = generate(with_seed(1234), tables);
    const auto b = generate(with_seed(1234), tables);
    CHECK(a->state_hash() == b->state_hash());
    CHECK(a->files() == b->files());
    CHECK(a->name() == "RANDOM 1234");

    // Another seed: another name, another terrain.
    const auto c = generate(with_seed(1235), tables);
    CHECK(a->state_hash() != c->state_hash());

    Params other = with_seed(1234);
    other.region = Region::island;
    const auto d = generate(other, tables);
    CHECK(d->map_info() != a->map_info());      // the stored parameters differ
    CHECK(d->state_hash() != a->state_hash());  // and so does the terrain
}

TEST_CASE("mapgen: the result saves, opens again and validates", "[mapgen]") {
    const oa4::editor::Tables tables{};
    const auto doc = generate(with_seed(77), tables);
    const fs::path dir = oa4::test::unique_root("oa4-mapgen-test") / "out";
    REQUIRE(doc->save(dir).ok());

    oa4::save::IoReport io;
    const auto reopened = oa4::editor::Document::open(dir, tables, io);
    CHECK(reopened->name() == doc->name());
    CHECK(reopened->state_hash() == doc->state_hash());
    CHECK(oa4::editor::count_severity(oa4::editor::validate(*reopened), oa4::editor::Severity::error) == 0);

    // The parameters are stored so the map can be regenerated.
    const oa4::save::Json* generator = reopened->map_info().find("generator");
    REQUIRE(generator != nullptr);
    const oa4::save::Json* stored = generator->find("parameters");
    REQUIRE(stored != nullptr);
    CHECK(from_json(*stored).params.seed == 77);
}

// --- G2 (#410): heightfield, water, rivers, empty map ---

namespace {

Params make(std::uint64_t seed, Region region, unsigned water, Hills hills = Hills::medium, unsigned rivers = 2) {
    Params p = with_seed(seed);
    p.region = region;
    p.water_share = water;
    p.hills = hills;
    p.rivers = rivers;
    return p;
}

// The game's tables when the player's unpatched _.EXE is named by A4_TEST_EXE (local only), else empty ones.
oa4::editor::Tables test_tables() {
    std::string path;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, "A4_TEST_EXE") == 0 && raw != nullptr) {
        path = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv("A4_TEST_EXE")) {  // NOLINT(concurrency-mt-unsafe)
        path = v;
    }
#endif
    if (path.empty()) {
        return {};
    }
    return oa4::editor::tables_from_game(oa4::world::read_exe_tables(oa4::formats::FileSource(path)));
}

}  // namespace

TEST_CASE("mapgen: the heightfield is a pure function of parameters and seed", "[mapgen]") {
    const Heightfield a = make_heightfield(with_seed(9), 9);
    const Heightfield b = make_heightfield(with_seed(9), 9);
    CHECK(a.heights == b.heights);
    CHECK(make_heightfield(with_seed(9), 10).heights != a.heights);
    CHECK(make_heightfield(make(9, Region::island, 25), 9).heights != a.heights);
}

TEST_CASE("mapgen: every region keeps the original's height rules", "[mapgen]") {
    for (const Region region :
         {Region::island, Region::coast, Region::inland, Region::archipelago, Region::river_valley}) {
        for (const Hills hills : {Hills::flat, Hills::steep}) {
            for (const std::uint64_t seed : {1ULL, 2ULL, 3ULL}) {
                const Params p = make(seed, region, 30, hills, 3);
                INFO(to_string(region) << " " << to_string(hills) << " seed " << seed);
                const Heightfield hf = make_heightfield(p, seed);
                CHECK(spread_violations(hf) == 0);  // corners of a cell at most 4 quarters apart
                for (const std::uint8_t h : hf.heights) {
                    CHECK(h <= 63);
                }
                // The ground level is 12: land corners never fall below it by accident, open water stays below it.
                int water = 0;
                for (int y = 0; y < kGridSize; ++y) {
                    for (int x = 0; x < kGridSize; ++x) {
                        water += hf.open_water_cell(x, y) ? 1 : 0;
                    }
                }
                CHECK(water > 0);
                if (hills == Hills::flat) {
                    for (const std::uint8_t h : hf.heights) {
                        CHECK((h <= 11 || h == 12));  // no hills: land is level ground
                    }
                }
            }
        }
    }
}

TEST_CASE("mapgen: the water share is met within 3 points", "[mapgen]") {
    for (const unsigned water : {0U, 10U, 25U, 40U, 60U}) {
        for (const Region region : {Region::island, Region::coast, Region::inland, Region::river_valley}) {
            if (water == 0 && region == Region::island) {
                continue;  // an island is surrounded by sea: the edge falloff makes water
            }
            const Params p = make(7, region, water);
            INFO(to_string(region) << " water " << water);
            const Heightfield hf = make_heightfield(p, 7);
            const int permille = static_cast<int>(hf.water_permille());
            CHECK(std::abs(permille - static_cast<int>(water) * 10) <= 30);
        }
    }
}

TEST_CASE("mapgen: rivers reach the water and can be switched off", "[mapgen]") {
    const Heightfield with = make_heightfield(make(11, Region::coast, 25, Hills::medium, 4), 11);
    CHECK(with.rivers >= 1);
    const Heightfield none = make_heightfield(make(11, Region::coast, 25, Hills::medium, 0), 11);
    CHECK(none.rivers == 0);
    CHECK(none.heights != with.heights);
}

TEST_CASE("mapgen: generated maps pass the validator in every region", "[mapgen]") {
    const oa4::editor::Tables tables = test_tables();  // the game's tables when A4_TEST_EXE is set, else empty
    for (const Region region :
         {Region::island, Region::coast, Region::inland, Region::archipelago, Region::river_valley}) {
        Params p = make(21, region, 30);
        p.opt_towns = false;
        p.opt_vegetation = false;  // the empty map: terrain and water only
        p.opt_network = false;
        INFO(to_string(region));
        const auto doc = generate(p, tables);
        const auto findings = oa4::editor::validate(*doc);
        CHECK(oa4::editor::count_severity(findings, oa4::editor::Severity::error) == 0);
        CHECK(oa4::editor::count_severity(findings, oa4::editor::Severity::warning) == 0);
        CHECK(doc->provenance().origin == oa4::editor::Origin::generated);
        CHECK_FALSE(doc->provenance().derived_from_original());  // shareable: no original byte inside
    }
}

TEST_CASE("mapgen: golden state hashes of three seeds", "[mapgen]") {
    // A change that alters these values is intentional: bump kGeneratorVersion and update the table in review.
    const oa4::editor::Tables tables{};
    // Vegetation and towns off: the empty map (terrain and water only).
    Params empty = with_seed(1);
    empty.opt_vegetation = false;
    empty.opt_towns = false;
    CHECK(generate(empty, tables)->state_hash() == "5e09b236e03f3a0e6d73a42391f8fa58cd23f17b92a0cb6b69c8f73ae461cf9d");
    CHECK(generate(with_seed(1), tables)->state_hash() ==
          "580790464594c51cef8ade6e0e2bd8763a6a8d6fd34b89a057b737d17ad91592");
    CHECK(generate(make(2, Region::island, 40, Hills::steep), tables)->state_hash() ==
          "e45639c490faa3cf61cba70f7ef900f2f9b2f80d06e9cc64e6a86b08a2af02c1");
    CHECK(generate(make(3, Region::archipelago, 50, Hills::medium, 0), tables)->state_hash() ==
          "85f28f29919108afde544d37d12314b347516a7bee2993101526d0e9d709464b");
}

TEST_CASE("mapgen: the generated provenance survives save and open", "[mapgen]") {
    const oa4::editor::Tables tables{};
    const auto doc = generate(with_seed(31), tables);
    const fs::path dir = oa4::test::unique_root("oa4-mapgen-prov") / "out";
    REQUIRE(doc->save(dir).ok());
    oa4::save::IoReport io;
    const auto reopened = oa4::editor::Document::open(dir, tables, io);
    CHECK(reopened->provenance().origin == oa4::editor::Origin::generated);
    CHECK_FALSE(reopened->provenance().derived_from_original());
}

// --- G3 (#411): vegetation ---

namespace {

struct Counts {
    unsigned forest = 0;
    unsigned field = 0;
    unsigned misplaced = 0;  // forest or field on a cell that is not flat
};

Counts count_vegetation(const oa4::editor::Document& doc) {
    Counts c;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const auto info = oa4::editor::describe_cell(doc.map(), x, y);
            if (info.kind == oa4::editor::CellKind::forest || info.kind == oa4::editor::CellKind::field) {
                (info.kind == oa4::editor::CellKind::forest ? c.forest : c.field) += 1;
                c.misplaced += info.flat ? 0 : 1;
            }
        }
    }
    return c;
}

Params with_vegetation(std::uint64_t seed, bool on, unsigned forest_share = 15) {
    Params p = make(seed, Region::inland, 15, Hills::gentle);
    p.opt_towns = false;
    p.opt_vegetation = on;
    p.forest_share = forest_share;
    return p;
}

}  // namespace

TEST_CASE("mapgen: vegetation lies only on flat land and follows forest_share", "[mapgen]") {
    const oa4::editor::Tables tables{};
    const auto doc = generate(with_vegetation(5, true, 20), tables);
    const Counts c = count_vegetation(*doc);
    CHECK(c.forest > 0);
    CHECK(c.field > 0);
    CHECK(c.misplaced == 0);
    unsigned land = 0;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            land += oa4::editor::describe_cell(doc->map(), x, y).kind != oa4::editor::CellKind::water ? 1U : 0U;
        }
    }
    CHECK(c.forest * 100 >= land * 19);  // 20 % of the land, unless the flat land is too small
    CHECK(c.forest * 100 <= land * 21);
    // Growth stages are used (young and tall forest).
    std::set<int> stages;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const auto info = oa4::editor::describe_cell(doc->map(), x, y);
            if (info.kind == oa4::editor::CellKind::forest) {
                stages.insert(info.stage);
            }
        }
    }
    CHECK(stages.size() >= 3);
    CHECK(oa4::editor::catalogue_usage(doc->map()).db_used <= kVegetationStackBudget + 2);
}

TEST_CASE("mapgen: vegetation is deterministic, validates and can be switched off", "[mapgen]") {
    const oa4::editor::Tables tables = test_tables();
    const auto a = generate(with_vegetation(6, true), tables);
    const auto b = generate(with_vegetation(6, true), tables);
    CHECK(a->files() == b->files());
    const auto findings = oa4::editor::validate(*a);
    CHECK(oa4::editor::count_severity(findings, oa4::editor::Severity::error) == 0);
    CHECK(oa4::editor::count_severity(findings, oa4::editor::Severity::warning) == 0);

    const auto off = generate(with_vegetation(6, false), tables);
    const Counts none = count_vegetation(*off);
    CHECK(none.forest == 0);
    CHECK(none.field == 0);
    CHECK(off->state_hash() != a->state_hash());
    // The terrain is the same with and without the option.
    CHECK(off->map().mh == a->map().mh);
}

TEST_CASE("mapgen: the catalogue budget guard caps the stack variety", "[mapgen]") {
    // Steep hills give many plateau levels; the stage must stay within its budget and never fail.
    const oa4::editor::Tables tables{};
    Params p = make(8, Region::inland, 10, Hills::steep);
    p.opt_vegetation = true;
    p.forest_share = 40;
    const auto doc = generate(p, tables);
    CHECK(oa4::editor::catalogue_usage(doc->map()).db_used <= 511);
}

// --- G4 (#412): towns or villages ---

namespace {

struct TownCounts {
    unsigned houses = 0;
    unsigned apartments = 0;
    unsigned towers = 0;
    unsigned misplaced = 0;  // town cells on a slope or in water
    unsigned bad_tower = 0;  // a tower with built above target, or an MA byte without a tower
};

TownCounts count_towns(const oa4::editor::Document& doc) {
    using oa4::editor::CellKind;
    TownCounts c;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const auto info = oa4::editor::describe_cell(doc.map(), x, y);
            const bool town =
                info.kind == CellKind::houses || info.kind == CellKind::apartments || info.kind == CellKind::tower;
            c.houses += info.kind == CellKind::houses ? 1 : 0;
            c.apartments += info.kind == CellKind::apartments ? 1 : 0;
            c.towers += info.kind == CellKind::tower ? 1 : 0;
            c.misplaced += town && !info.flat ? 1 : 0;
            const auto ma = doc.map().ma[static_cast<std::size_t>(y) * kGridSize + static_cast<std::size_t>(x)];
            if (info.kind == CellKind::tower) {
                const auto st = oa4::editor::tower_state(ma);
                c.bad_tower += st.built > st.target ? 1 : 0;
            } else {
                c.bad_tower += ma != 0 ? 1 : 0;
            }
        }
    }
    return c;
}

Params with_towns(std::uint64_t seed, bool on, unsigned towns = 6, Region region = Region::coast) {
    Params p = make(seed, region, 25);
    p.opt_towns = on;
    p.towns = towns;
    return p;
}

}  // namespace

TEST_CASE("mapgen: towns stand on flat land, as many as asked, spaced apart", "[mapgen]") {
    const oa4::editor::Tables tables{};
    for (const Region region : {Region::coast, Region::inland, Region::river_valley}) {
        INFO(to_string(region));
        const auto doc = generate(with_towns(12, true, 6, region), tables);
        const TownCounts c = count_towns(*doc);
        CHECK(c.houses > 20);
        CHECK(c.apartments > 0);
        CHECK(c.towers > 0);
        CHECK(c.misplaced == 0);
        CHECK(c.bad_tower == 0);
    }
    // The stage reports its sites: count, spacing and distance to water.
    const auto doc = oa4::editor::Document::create_blank(tables, 10, "T");
    Params p = with_towns(12, true, 6, Region::coast);
    const Heightfield field = make_heightfield(p, 12);
    apply_heightfield(*doc, field);
    const TownReport r = apply_towns(*doc, p, 12, field.cities);
    CHECK(r.towns.size() == 6);
    for (std::size_t i = 0; i < r.towns.size(); ++i) {
        for (std::size_t j = i + 1; j < r.towns.size(); ++j) {
            CHECK(std::abs(r.towns[i].x - r.towns[j].x) + std::abs(r.towns[i].y - r.towns[j].y) >= 8);
        }
    }
    CHECK(r.stacks_in_use <= kTownStackBudget + 3);
}

TEST_CASE("mapgen: towns are deterministic, validate and can be switched off", "[mapgen]") {
    const oa4::editor::Tables tables = test_tables();
    for (const std::uint64_t seed : {3U, 4U, 5U, 6U}) {
        INFO(seed);
        const auto a = generate(with_towns(seed, true), tables);
        const auto b = generate(with_towns(seed, true), tables);
        CHECK(a->files() == b->files());
        const auto findings = oa4::editor::validate(*a);
        CHECK(oa4::editor::count_severity(findings, oa4::editor::Severity::error) == 0);
        CHECK(oa4::editor::count_severity(findings, oa4::editor::Severity::warning) == 0);
    }
    const auto on = generate(with_towns(3, true), tables);
    const auto off = generate(with_towns(3, false), tables);
    const TownCounts none = count_towns(*off);
    CHECK(none.houses == 0);
    CHECK(none.apartments == 0);
    CHECK(none.towers == 0);
    CHECK(off->state_hash() != on->state_hash());
    CHECK(off->map().mh == on->map().mh);  // the terrain is the same with and without the option
}

TEST_CASE("mapgen: with the options off nothing is built", "[mapgen]") {
    const oa4::editor::Tables tables{};
    Params p = with_towns(9, false);
    p.opt_vegetation = false;
    const auto doc = generate(p, tables);
    const TownCounts t = count_towns(*doc);
    const Counts v = count_vegetation(*doc);
    CHECK(t.houses + t.apartments + t.towers == 0);
    CHECK(v.forest + v.field == 0);
}

TEST_CASE("mapgen: groves grow near towns only with vegetation on", "[mapgen]") {
    const oa4::editor::Tables tables{};
    Params p = with_towns(14, true);
    p.opt_vegetation = true;
    p.forest_share = 5;
    const auto with_trees = generate(p, tables);
    p.opt_vegetation = false;
    const auto without = generate(p, tables);
    CHECK(count_vegetation(*with_trees).forest > 0);
    CHECK(count_vegetation(*without).forest == 0);
    CHECK(count_towns(*without).houses > 0);  // towns do not need vegetation
}

TEST_CASE("mapgen: town sizes follow the town_size parameter", "[mapgen]") {
    const oa4::editor::Tables tables{};
    Params small = with_towns(15, true, 4);
    small.town_size = TownSize::small;
    Params large = small;
    large.town_size = TownSize::large;
    const TownCounts s = count_towns(*generate(small, tables));
    const TownCounts l = count_towns(*generate(large, tables));
    CHECK(l.houses + l.apartments + l.towers > s.houses + s.apartments + s.towers);
}

TEST_CASE("mapgen: the town stage respects the catalogue budget on steep land", "[mapgen]") {
    const oa4::editor::Tables tables{};
    Params p = make(8, Region::inland, 10, Hills::steep);
    p.towns = 16;
    p.town_size = TownSize::large;
    const auto doc = generate(p, tables);
    CHECK(oa4::editor::catalogue_usage(doc->map()).db_used <= 511);
}

namespace {

// Synthetic game tables (tests/sim/build_test_util.hpp): the construction rules of transport.md 3.8 on invented but
// consistent values, enough for the network stage without the player's EXE.
oa4::editor::Tables network_tables() {
    oa4::editor::Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

// Flat open country, six towns: the land the network stage can always cross.
Params network_params(std::uint64_t seed, bool network) {
    Params p = make(seed, Region::inland, 0, Hills::flat, 0);
    p.opt_towns = true;
    p.opt_vegetation = false;
    p.towns = 6;
    p.opt_network = network;
    return p;
}

struct TrackCount {
    unsigned cells = 0;
};

TrackCount count_tracks(const oa4::editor::Document& doc) {
    TrackCount c;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            if (oa4::editor::describe_cell(doc.map(), x, y).track) {
                ++c.cells;
            }
        }
    }
    return c;
}

}  // namespace

TEST_CASE("mapgen: the network joins the towns by road and builds a rail line with stations", "[mapgen]") {
    const oa4::editor::Tables tables = network_tables();
    const auto doc = oa4::editor::Document::create_blank(tables, 10, "T");
    const Params p = network_params(7, true);
    const Heightfield field = make_heightfield(p, 7);
    apply_heightfield(*doc, field);
    const TownReport towns = apply_towns(*doc, p, 7, field.cities);
    REQUIRE(towns.towns.size() == 6);
    const NetworkReport r = apply_network(*doc, p, 7, towns.towns);
    CHECK(r.towns_connected == 6);  // flat land: every town is on the one road tree
    CHECK(r.links_dropped == 0);
    CHECK(r.road_cells > 40);
    CHECK(r.rail_cells > 5);
    CHECK(r.stations == 2);
    CHECK(r.bus_stops == 6);
    CHECK(r.db_used <= kNetworkDbBudget);
    CHECK(r.dr_used <= kNetworkDrBudget);
    // The game's own station records: 2 stations, 6 bus stops, none at x = 0.
    CHECK(doc->network().stations.active(0));
    const auto findings = oa4::editor::validate(*doc);
    CHECK(oa4::editor::count_severity(findings, oa4::editor::Severity::error) == 0);
    CHECK(oa4::editor::count_severity(findings, oa4::editor::Severity::warning) == 0);
}

TEST_CASE("mapgen: the network is deterministic and validates over several seeds", "[mapgen]") {
    const oa4::editor::Tables tables = network_tables();
    for (const std::uint64_t seed : {1U, 2U, 3U}) {
        INFO(seed);
        const auto a = generate(network_params(seed, true), tables);
        const auto b = generate(network_params(seed, true), tables);
        CHECK(a->files() == b->files());
        CHECK(count_tracks(*a).cells > 20);
        const auto findings = oa4::editor::validate(*a);
        CHECK(oa4::editor::count_severity(findings, oa4::editor::Severity::error) == 0);
        CHECK(oa4::editor::count_severity(findings, oa4::editor::Severity::warning) == 0);
    }
    // With the game's real tables (A4_TEST_EXE, local only) the result must validate as well.
    const oa4::editor::Tables real = test_tables();
    if (oa4::sim::transport::neighbour(real.transport, 64, 64, 5).x != 64 ||
        oa4::sim::transport::neighbour(real.transport, 64, 64, 5).y != 64) {
        const auto doc = generate(network_params(4, true), real);
        CHECK(oa4::editor::count_severity(oa4::editor::validate(*doc), oa4::editor::Severity::error) == 0);
        CHECK(count_tracks(*doc).cells > 20);
    }
}

TEST_CASE("mapgen: with the network option off there is no track at all", "[mapgen]") {
    const oa4::editor::Tables tables = network_tables();
    const auto off = generate(network_params(5, false), tables);
    const auto on = generate(network_params(5, true), tables);
    CHECK(count_tracks(*off).cells == 0);
    CHECK(off->network().stations.active(0) == false);
    CHECK(off->network().bus_stops.active(0) == false);
    CHECK(count_tracks(*on).cells > 20);
    CHECK(off->map().mh == on->map().mh);  // terrain unchanged by the option
    CHECK(off->state_hash() != on->state_hash());
    // Without towns there is nothing to connect, with or without the box.
    Params no_towns = network_params(5, true);
    no_towns.opt_towns = false;
    CHECK(count_tracks(*generate(no_towns, tables)).cells == 0);
    // Empty tables (no game data loaded) build nothing and do not fail.
    CHECK(count_tracks(*generate(network_params(5, true), oa4::editor::Tables{})).cells == 0);
}

namespace {

// Towns on a road tree of two or more towns, over river and hilly maps built stage by stage (needs a report, which
// generate() does not return).
struct ShareRun {
    unsigned connected = 0;
    unsigned towns = 0;
    std::string hash{};
    unsigned stations = 0;
    unsigned missing = 0;  // stations and bus stops the network step found no room for
    unsigned broken = 0;   // links with a step no vehicle can drive (#459)
};

// Walks every built rail link cell by cell on the finished map: some level of the next cell holds a piece of the link's
// class that a vehicle can enter along the step, and some level of this cell one that it can leave back by. Bridges
// (ramp on the ground level, deck on level 4) pass because levels are tried freely, a lost piece does not.
unsigned count_broken_links(const oa4::editor::Document& doc, const oa4::mapgen::NetworkReport& report) {
    namespace tr = oa4::sim::transport;
    const tr::Tables& tables = doc.network().tables;
    const auto enters = [&](int cls, int x, int y, int heading) {
        for (int l = 0; l < tr::kDrLevels; ++l) {
            const std::uint8_t p = doc.map().track_sprite(x, y, l);
            if (p != tr::kNoSprite && tr::route_next(tables, cls, p, heading) != -1) {
                return true;
            }
        }
        return false;
    };
    // The synthetic tables know no slope pieces: a ramp cannot be walked there, so maps with bridges are only checked
    // with the game's own tables.
    const oa4::editor::Tables game = test_tables();  // empty without A4_TEST_EXE
    const bool real_tables =
        tr::neighbour(game.transport, 64, 64, 5).x != 64 || tr::neighbour(game.transport, 64, 64, 5).y != 64;
    for (int y = 0; y < 128 && !real_tables; ++y) {
        for (int x = 0; x < 128; ++x) {
            if (doc.map().track_sprite(x, y, 4) != tr::kNoSprite) {
                return 0;
            }
        }
    }
    unsigned broken = 0;
    for (const oa4::mapgen::NetworkLink& link : report.links) {
        if (!link.rail) {
            continue;  // road links start and end on junctions of the tree, the rail line is one piece end to end
        }
        const int cls = link.rail ? tr::kClassRail : tr::kClassRoad;
        for (std::size_t i = 0; i + 1 < link.path.size(); ++i) {
            const auto [x1, y1] = link.path[i];
            const auto [x2, y2] = link.path[i + 1];
            int heading = -1;
            for (int d = 0; d < 8 && heading < 0; ++d) {
                const tr::Cell n = tr::neighbour(tables, x1, y1, d);
                heading = (n.x == x2 && n.y == y2) ? d : -1;
            }
            if (heading < 0 || !enters(cls, x2, y2, heading) || !enters(cls, x1, y1, (heading + 4) & 7)) {
                INFO("rail link " << link.from << " -> " << link.to << " breaks at step " << i << " (" << x1 << ", "
                                  << y1 << ") -> (" << x2 << ", " << y2 << ")");
                CHECK(false);
                ++broken;
                break;
            }
        }
    }
    return broken;
}

ShareRun network_share(const oa4::editor::Tables& tables, Region region, std::uint64_t seed) {
    Params p = make(seed, region, region == Region::archipelago ? 55 : 20, Hills::medium, 3);  // islands need sea
    p.opt_towns = true;
    p.opt_vegetation = true;
    p.opt_network = true;
    p.towns = 8;
    p.forest_share = 15;
    const auto doc = oa4::editor::Document::create_blank(tables, 10, "T");
    const Heightfield field = make_heightfield(p, seed);
    apply_heightfield(*doc, field);
    apply_vegetation(*doc, p, seed, field.cities);
    const TownReport towns = apply_towns(*doc, p, seed, field.cities);
    const NetworkReport r = apply_network(*doc, p, seed, towns.towns);
    CHECK(oa4::editor::count_severity(oa4::editor::validate(*doc), oa4::editor::Severity::error) == 0);
    unsigned black = 0;  // soil left on slopes by the levelling renders black
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 128; ++x) {
            if (black_cell(doc->map(), x, y)) {
                if (black++ == 0) {
                    INFO("first black cell (" << x << ", " << y << ")");
                    CHECK(false);
                }
            }
        }
    }
    const unsigned broken = count_broken_links(*doc, r);
    return {r.towns_connected,  static_cast<unsigned>(towns.towns.size()),
            doc->state_hash(),  r.stations,
            r.stations_missing, broken};
}

}  // namespace

TEST_CASE("mapgen: the network crosses forest, water and gentle slopes on river, hilly and island maps (#430, #451)",
          "[mapgen][network]") {
    const oa4::editor::Tables real = test_tables();
    const bool have_exe = oa4::sim::transport::neighbour(real.transport, 64, 64, 5).x != 64 ||
                          oa4::sim::transport::neighbour(real.transport, 64, 64, 5).y != 64;
    const oa4::editor::Tables tables = have_exe ? real : network_tables();
    unsigned connected = 0;
    unsigned total = 0;
    for (const Region region : {Region::river_valley, Region::coast, Region::archipelago}) {
        for (const std::uint64_t seed : {1U, 2U}) {
            INFO(to_string(region) << " " << seed);
            const ShareRun a = network_share(tables, region, seed);
            if (total == 0) {
                CHECK(a.hash == network_share(tables, region, seed).hash);  // deterministic
            }
            connected += a.connected;
            total += a.towns;
        }
    }
    INFO(connected << " of " << total << " towns connected");
    // Measured (seeds 1-2, river, coast and archipelago): 40 of 48 with the game's tables (archipelago 5 of 16 before
    // #451); the synthetic tables pass the lower bound. Margin for generator tweaks.
    CHECK(connected * 100 >= total * (have_exe ? 75U : 70U));
}

TEST_CASE("mapgen: every rail station and bus stop finds its place on all five regions (#456)", "[mapgen][network]") {
    const oa4::editor::Tables real = test_tables();
    const bool have_exe = oa4::sim::transport::neighbour(real.transport, 64, 64, 5).x != 64 ||
                          oa4::sim::transport::neighbour(real.transport, 64, 64, 5).y != 64;
    const oa4::editor::Tables tables = have_exe ? real : network_tables();
    unsigned missing = 0;
    unsigned stations = 0;
    unsigned maps = 0;
    for (const Region region :
         {Region::island, Region::coast, Region::inland, Region::archipelago, Region::river_valley}) {
        for (const std::uint64_t seed : {1U, 2U, 3U}) {
            INFO(to_string(region) << " " << seed);
            const ShareRun a = network_share(tables, region, seed);
            CHECK(a.missing == 0);
            missing += a.missing;
            stations += a.stations;
            ++maps;
        }
    }
    INFO(missing << " placement failures, " << stations << " rail stations on " << maps << " maps");
    CHECK(missing == 0);
    CHECK(stations > 0);
}

TEST_CASE("mapgen: river valley lakes stay narrow, no lake-wide basin at 15 percent water (#460)",
          "[mapgen][heightfield]") {
    for (const std::uint64_t seed : {1U, 2U, 3U, 22U}) {
        INFO("seed " << seed);
        const Params p = make(seed, Region::river_valley, 15, Hills::medium, 3);
        const Heightfield hf = make_heightfield(p, seed);
        // No 15 x 15 block of open water: the river and its lakes are at most about a dozen cells wide.
        int widest = 0;
        for (int y = 0; y + 15 <= 128; ++y) {
            for (int x = 0; x + 15 <= 128; ++x) {
                bool all = true;
                for (int dy = 0; dy < 15 && all; dy += 2) {
                    for (int dx = 0; dx < 15 && all; dx += 2) {
                        all = hf.open_water_cell(x + dx, y + dy);
                    }
                }
                widest += all ? 1 : 0;
            }
        }
        CHECK(widest == 0);
    }
}

TEST_CASE("mapgen: river valley water is river-wide, not basin-wide, on seeds 1-3 at 15 percent (#460)",
          "[mapgen][heightfield]") {
    for (const std::uint64_t seed : {1U, 2U, 3U}) {
        INFO("seed " << seed);
        const Params p = make(seed, Region::river_valley, 15, Hills::medium, 3);
        const Heightfield hf = make_heightfield(p, seed);
        // Depth of every open-water cell below the shore (steps over the cell grid); twice it is the water's width.
        std::vector<int> depth(128 * 128, -1);
        std::vector<std::pair<int, int>> todo;
        for (int y = 0; y < 128; ++y) {
            for (int x = 0; x < 128; ++x) {
                if (!hf.open_water_cell(x, y)) {
                    depth[static_cast<std::size_t>(y * 128 + x)] = 0;
                    todo.emplace_back(x, y);
                }
            }
        }
        int deepest = 0;
        for (std::size_t i = 0; i < todo.size(); ++i) {
            const auto [x, y] = todo[i];
            const int d = depth[static_cast<std::size_t>(y * 128 + x)];
            deepest = std::max(deepest, d);
            for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                const int nx = x + dx;
                const int ny = y + dy;
                if (nx >= 0 && ny >= 0 && nx < 128 && ny < 128 && depth[static_cast<std::size_t>(ny * 128 + nx)] < 0) {
                    depth[static_cast<std::size_t>(ny * 128 + nx)] = d + 1;
                    todo.emplace_back(nx, ny);
                }
            }
        }
        INFO("deepest water cell is " << deepest << " steps from the shore");
        CHECK(deepest <= 4);  // at most about 9 cells across (v16 lakes reached 5-6 steps): a river with bends, no lake
    }
}

TEST_CASE("mapgen: golden state hash of a map with network", "[mapgen]") {
    const oa4::editor::Tables tables = network_tables();
    CHECK(generate(network_params(1, true), tables)->state_hash() ==
          "4fdacdee4e21cc6d8d11af3507fd501f7243fbdc2fd6d70b45722192ab33fe11");
}

TEST_CASE("mapgen: golden state hash of a hilly map with network, towns and forests", "[mapgen]") {
    const oa4::editor::Tables tables = network_tables();
    Params p = make(1, Region::coast, 30, Hills::medium, 2);
    p.opt_network = true;
    CHECK(generate(p, tables)->state_hash() == "eeeebeb2f6c0262b6b8c0347a78bb2739d24561d0bb338f9bef6e665181c0e2b");
}

// --- G6 (#414): scenario fields, seed, camera, preview thumbnail ---

namespace {

// The camera's top-left cell of window w as the generator stored it (AV 0x003E, 0x0042).
std::pair<int, int> camera_of(const oa4::editor::Document& doc, std::size_t w) {
    return {static_cast<int>(doc.av().word(0x003E + 2 * w)), static_cast<int>(doc.av().word(0x0042 + 2 * w))};
}

}  // namespace

TEST_CASE("mapgen: camera_centred_on keeps the view inside the camera limits", "[mapgen][scenario]") {
    CHECK(camera_centred_on(64, 64).x == 57);
    CHECK(camera_centred_on(64, 64).y == 36);
    CHECK(camera_centred_on(0, 0).x == 1);  // column 0 is never the left column
    CHECK(camera_centred_on(0, 0).y == 0);
    CHECK(camera_centred_on(127, 127).x == 111);
    CHECK(camera_centred_on(127, 127).y == 60);
    for (int y = 0; y < 128; ++y) {
        CHECK(camera_centred_on(50, y).y % 2 == 0);  // the stagger of the view never changes
    }
}

TEST_CASE("mapgen: difficulty sets the remake-only start cash and date", "[mapgen][scenario]") {
    const oa4::editor::Tables tables{};
    Params p = with_seed(5);
    p.difficulty = Difficulty::easy;
    const auto easy = generate(p, tables);
    p.difficulty = Difficulty::hard;
    const auto hard = generate(p, tables);
    const auto oe = oa4::editor::scenario_options_from_json(easy->map_info());
    const auto oh = oa4::editor::scenario_options_from_json(hard->map_info());
    REQUIRE(oe.start_cash);
    REQUIRE(oh.start_cash);
    CHECK(*oe.start_cash > *oh.start_cash);
    REQUIRE(oe.start_date);
    CHECK((*oe.start_date)[0] == 1);
    CHECK_FALSE(oa4::editor::check_scenario_options(oe).has_value());
    CHECK_FALSE(oa4::editor::check_scenario_options(oh).has_value());
    // The original's own start is the normal difficulty.
    CHECK(*scenario_options(Difficulty::normal).start_cash == 12'500'000);
    // The fields survive save and open (OPENA4.JSON map.remake_only).
    const fs::path dir = oa4::test::unique_root("oa4-mapgen-scenario") / "out";
    REQUIRE(easy->save(dir).ok());
    oa4::save::IoReport io;
    const auto reopened = oa4::editor::Document::open(dir, tables, io);
    CHECK(oa4::editor::scenario_options_from_json(reopened->map_info()) == oe);
}

TEST_CASE("mapgen: name, slot and seed are stored in the map", "[mapgen][scenario]") {
    const oa4::editor::Tables tables{};
    Params p = with_seed(18446744073709551615ULL);  // the largest seed: JSON numbers could not hold it
    p.slot = 4;
    p.name = "DELTA";
    const auto doc = generate(p, tables);
    CHECK(doc->name() == "DELTA");
    CHECK(doc->av().scenario() == 4);
    const fs::path dir = oa4::test::unique_root("oa4-mapgen-seed") / "out";
    REQUIRE(doc->save(dir).ok());
    oa4::save::IoReport io;
    const auto reopened = oa4::editor::Document::open(dir, tables, io);
    const auto stored = params_from_map_info(reopened->map_info());
    REQUIRE(stored.has_value());
    CHECK(stored->seed == 18446744073709551615ULL);
    CHECK(stored->slot == 4);
    // Regenerating from the stored parameters gives the same map.
    CHECK(generate(*stored, tables)->state_hash() == doc->state_hash());
    // A map that was not generated has no parameters.
    CHECK_FALSE(params_from_map_info(oa4::save::Json::object()).has_value());
}

TEST_CASE("mapgen: the start camera looks at a town, never at open water", "[mapgen][scenario]") {
    const oa4::editor::Tables tables{};
    for (const std::uint64_t seed : {1ULL, 2ULL}) {
        for (const Region region : {Region::island, Region::coast}) {
            Params p = make(seed, region, 40);
            p.opt_vegetation = false;  // the replay below runs the same stages: heights, towns
            const auto doc = generate(p, tables);
            const std::pair<int, int> cam = camera_of(*doc, 0);
            // The town the camera was set for lies inside the 14 x 54 view (modulo the camera limits).
            const auto centre = camera_centred_on(cam.first + 7, cam.second + 27);
            CHECK(centre.x == cam.first);
            CHECK(centre.y == cam.second);
            const auto towns_doc = oa4::editor::Document::create_blank(tables, 10, "T");
            const Heightfield field = make_heightfield(p, seed);
            apply_heightfield(*towns_doc, field);
            const TownReport towns = apply_towns(*towns_doc, p, seed, field.cities);
            if (!towns.towns.empty()) {
                const CameraCell expect = camera_centred_on(towns.towns[0].x, towns.towns[0].y);
                CHECK(cam.first == expect.x);
                CHECK(cam.second == expect.y);
                // ... and the town itself stands on land.
                CHECK(oa4::editor::describe_cell(doc->map(), towns.towns[0].x, towns.towns[0].y).kind !=
                      oa4::editor::CellKind::water);
            }
        }
    }
}

TEST_CASE("mapgen: without towns the camera goes to land near the middle", "[mapgen][scenario]") {
    const oa4::editor::Tables tables{};
    Params p = make(9, Region::archipelago, 60);
    p.opt_towns = false;
    p.opt_vegetation = false;
    const auto doc = generate(p, tables);
    // Look at the cell in the middle of the view: it must be land.
    const auto cam = camera_of(*doc, 0);
    const auto info = oa4::editor::describe_cell(doc->map(), cam.first + 7, cam.second + 27);
    CHECK(info.kind != oa4::editor::CellKind::water);
    // The scenario stage reports where it looked.
    const auto d2 = oa4::editor::Document::create_blank(tables, 10, "T");
    apply_heightfield(*d2, make_heightfield(p, 9));
    const ScenarioReport r = apply_scenario(*d2, p, {});
    CHECK_FALSE(r.on_town);
    CHECK(oa4::editor::describe_cell(d2->map(), r.focus_x, r.focus_y).kind != oa4::editor::CellKind::water);
}

TEST_CASE("mapgen: the preview is 256 x 256, shows water and land and is deterministic", "[mapgen][preview]") {
    const oa4::editor::Tables tables{};
    const auto doc = generate(make(11, Region::coast, 40), tables);
    const std::vector<std::uint8_t> px = render_preview(*doc);
    REQUIRE(px.size() == 256U * 256U * 4U);
    CHECK(px == render_preview(*doc));
    // One cell is a 2 x 2 block; every pixel is opaque; both a blue (water) and a green-ish (land) pixel exist.
    bool water = false;
    bool land = false;
    for (std::size_t i = 0; i < px.size(); i += 4) {
        CHECK(px[i + 3] == 255);
        water = water || (px[i + 2] > px[i + 1] && px[i + 2] > px[i]);
        land = land || (px[i + 1] > px[i + 2] && px[i] < px[i + 1] + 60);
    }
    CHECK(water);
    CHECK(land);
    for (const int y : {0, 50, 127}) {
        for (const int x : {0, 63, 127}) {
            const auto at = [&](int dx, int dy) {
                const auto i = (static_cast<std::size_t>(y * 2 + dy) * 256 + static_cast<std::size_t>(x * 2 + dx)) * 4;
                return std::array<std::uint8_t, 3>{px[i], px[i + 1], px[i + 2]};
            };
            CHECK(at(0, 0) == at(1, 0));
            CHECK(at(0, 0) == at(0, 1));
            CHECK(at(0, 0) == at(1, 1));
        }
    }
    // A map with more water looks bluer: the water cells are blue and, at 70 percent, there are more of them.
    const auto wet = render_preview(*generate(make(11, Region::coast, 70), tables));
    const auto count_blue = [](const std::vector<std::uint8_t>& v) {
        std::size_t n = 0;
        for (std::size_t i = 0; i < v.size(); i += 4) {
            n += v[i + 2] > v[i + 1] ? 1U : 0U;
        }
        return n;
    };
    CHECK(count_blue(wet) > count_blue(px));
}

TEST_CASE("mapgen: write_preview puts THUMB.PNG next to the map and the map still validates", "[mapgen][preview]") {
    const oa4::editor::Tables tables{};
    const auto doc = generate(with_seed(21), tables);
    const fs::path dir = oa4::test::unique_root("oa4-mapgen-preview") / "out";
    REQUIRE(doc->save(dir).ok());
    write_preview(*doc, dir);
    const fs::path png = dir / "THUMB.PNG";
    REQUIRE(fs::exists(png));
    std::ifstream in(png, std::ios::binary);
    char magic[8]{};
    in.read(magic, 8);
    CHECK(std::string(magic + 1, 3) == "PNG");
    // The extra file does not disturb opening, the validator or the state hash.
    oa4::save::IoReport io;
    const auto reopened = oa4::editor::Document::open(dir, tables, io);
    CHECK(reopened->state_hash() == doc->state_hash());
    CHECK(oa4::editor::count_severity(oa4::editor::validate_folder(dir), oa4::editor::Severity::error) == 0);
    // A missing folder is a clear error.
    CHECK_THROWS_AS(write_preview(*doc, dir / "does-not-exist"), MapgenError);
}

TEST_CASE("mapgen: a train drives the generated rail line, over its bridge, from one station to the other (#459)",
          "[mapgen][network][train]") {
    namespace tr = oa4::sim::transport;
    namespace sc = oa4::sim::cmd;
    const oa4::editor::Tables real = test_tables();
    const bool have_exe =
        tr::neighbour(real.transport, 64, 64, 5).x != 64 || tr::neighbour(real.transport, 64, 64, 5).y != 64;
    if (!have_exe) {
        SKIP("needs the game's tables (A4_TEST_EXE): the synthetic ones build no bridges and no slopes");
    }
    const oa4::editor::Tables tables = real;
    struct Case {
        Region region;
        std::uint64_t seed;
    };
    unsigned with_deck = 0;
    unsigned driven = 0;
    // archipelago 3 and river_valley 2 once missed the second station or got no line at all (#466): a line is a must
    // there
    for (const Case c : {Case{Region::archipelago, 1}, Case{Region::river_valley, 1}, Case{Region::river_valley, 4},
                         Case{Region::archipelago, 3}, Case{Region::river_valley, 2}, Case{Region::archipelago, 4},
                         Case{Region::river_valley, 3}}) {
        INFO(to_string(c.region) << " " << c.seed);
        Params p = make(c.seed, c.region, c.region == Region::archipelago ? 55 : 20, Hills::medium, 3);
        p.opt_towns = true;
        p.opt_vegetation = true;
        p.opt_network = true;
        p.towns = 8;
        p.forest_share = 15;
        const auto doc = generate(p, tables);
        const tr::Network& stations = doc->network();
        std::vector<std::size_t> active;
        for (std::size_t i = 0; i < 60; ++i) {
            if (stations.stations.active(i)) {
                active.push_back(i);
            }
        }
        if (c.seed == 3 || (c.region == Region::river_valley && c.seed == 2)) {
            REQUIRE(active.size() >= 2);
        }
        if (active.size() < 2) {
            continue;  // no rail line on this map: nothing to drive
        }
        ++driven;
        const std::size_t first = active[0];
        const std::size_t last = active[1];
        // A rail piece on level 4 is a deck (or elevated line) of the rail line.
        bool rail_deck = false;
        for (int y = 0; y < 128 && !rail_deck; ++y) {
            for (int x = 0; x < 128 && !rail_deck; ++x) {
                const std::uint8_t piece = doc->map().track_sprite(x, y, 4);
                for (int h = 0; piece != tr::kNoSprite && h < 8 && !rail_deck; ++h) {
                    rail_deck = tr::route_next(tables.transport, tr::kClassRail, piece, h) != -1;
                }
            }
        }
        with_deck += rail_deck ? 1U : 0U;

        const int level = stations.stations.level(first);
        const auto run = [&](const sc::Command& cmd) { return doc->execute(oa4::editor::SimCommand{cmd}); };
        REQUIRE(run(sc::VehicleBuy{.slot = 0, .model = 18, .cars = 2}).ok());
        bool placed = false;  // on a track cell next to the first station
        for (int dy = -3; dy <= 3 && !placed; ++dy) {
            for (int dx = -3; dx <= 3 && !placed; ++dx) {
                const int x = stations.stations.x(first) + dx;
                const int y = stations.stations.y(first) + dy;
                placed = tr::MapLayers::inside(x, y) && doc->map().track_sprite(x, y, level) != tr::kNoSprite &&
                         run(oa4::editor::place_command(0, {x, y}, level)).ok();
            }
        }
        REQUIRE(placed);
        REQUIRE(
            run(sc::ScheduleSet{.slot = 0, .stop = static_cast<int>(first), .departure = 14, .pm = 0, .turn = 0}).ok());
        REQUIRE(
            run(sc::ScheduleSet{.slot = 0, .stop = static_cast<int>(last), .departure = 14, .pm = 0, .turn = 0}).ok());

        tr::Network net = doc->network();
        oa4::sim::GameState state = doc->av().state;
        state.cash = 12'500'000;
        tr::TransportWorld world{net};
        oa4::sim::Simulation sim{state, world};
        bool on_deck = false;
        bool at_first = false;
        bool at_last = false;
        for (int step = 0; step < 6000 && !((on_deck || !rail_deck) && at_first && at_last); ++step) {
            REQUIRE(sim.run_ticks(4) == oa4::sim::Outcome::running);
            const tr::Vehicle& v = net.vehicles[0];
            REQUIRE(v.on_map());
            for (const tr::Car& car : v.cars) {
                on_deck = on_deck || (car.level & 0x0FU) == 4U;
            }
            // The last stopping place of the train is the station it called at.
            const auto called = [&](std::size_t s) {
                return std::abs(v.last_x - net.stations.x(s)) + std::abs(v.last_y - net.stations.y(s)) <= 4;
            };
            at_first = at_first || (v.countdown != 0 && called(first));
            at_last = at_last || (v.countdown != 0 && called(last));
        }
        CHECK(at_first);
        CHECK(at_last);
        if (rail_deck) {
            CHECK(on_deck);
        }
    }
    CHECK(driven >= 6);
    CHECK(with_deck >= 1);  // river_valley 4 carries a rail bridge
}
