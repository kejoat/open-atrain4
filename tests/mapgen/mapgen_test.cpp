// Map generator skeleton (#409): PRNG and sub-seeds, parameter JSON and validation, determinism by seed, and that the
// result saves as a map folder that opens again and validates. Synthetic data only.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>

#include "../test_tmp.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/heightfield.hpp"
#include "oa4/mapgen/params.hpp"
#include "oa4/mapgen/random.hpp"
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
    CHECK(generate(with_seed(1), tables)->state_hash() ==
          "d0537a0b41ba5256a7ac61aeae20d3155546f6280c947fb66990a1657097238c");
    CHECK(generate(make(2, Region::island, 40, Hills::steep), tables)->state_hash() ==
          "4d1db19ea73da3026af65fcbca1a9138cc46c1babb164c244202602fd66ab126");
    CHECK(generate(make(3, Region::archipelago, 50, Hills::medium, 0), tables)->state_hash() ==
          "13d7641d47fbf5e51d924d6656811f474e907bd7d7dac866edc33cc728322f06");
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
