// Map generator skeleton (#409): PRNG and sub-seeds, parameter JSON and validation, determinism by seed, and that the
// result saves as a map folder that opens again and validates. Synthetic data only.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <filesystem>
#include <set>
#include <string>

#include "../test_tmp.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/params.hpp"
#include "oa4/mapgen/random.hpp"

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
    for (const char* field : {"extent", "water_share", "rivers", "forest_share", "towns", "slot", "name", "region",
                              "colour", "version"}) {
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

    // The seed is part of the name and of the stored parameters, so another seed differs even while G1 makes a flat map.
    const auto c = generate(with_seed(1235), tables);
    CHECK(a->state_hash() != c->state_hash());

    Params other = with_seed(1234);
    other.region = Region::island;
    // The 13 files are still the flat template (G2 makes the region matter); the stored parameters differ.
    CHECK(generate(other, tables)->map_info() != a->map_info());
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
