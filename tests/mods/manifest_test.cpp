#include "oa4/mods/manifest.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "oa4/mods/json_value.hpp"
#include "oa4_test_paths.hpp"

namespace fs = std::filesystem;
using oa4::mods::ManifestResult;
using oa4::mods::parse_manifest;

namespace {

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<fs::path> samples(const char* folder) {
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(fs::path(OA4_MOD_SAMPLES_DIR) / folder)) {
        if (entry.path().extension() == ".json") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    REQUIRE_FALSE(files.empty());
    return files;
}

bool has_error_at(const ManifestResult& r, const std::string& pointer) {
    return std::ranges::any_of(r.errors, [&](const auto& e) { return e.pointer == pointer; });
}

std::string describe(const ManifestResult& r) {
    std::string out;
    for (const auto& e : r.errors) {
        out += e.to_string() + "\n";
    }
    return out;
}

// The "x-expect" member of a sample names the JSON pointer of the intended error.
std::string expected_pointer(const std::string& text) {
    const auto parsed = oa4::mods::parse_json(text);
    if (parsed.value) {
        if (const auto* e = parsed.value->find("x-expect"); e != nullptr && e->is_string()) {
            return e->string;
        }
    }
    return "";
}

constexpr const char* kMinimal =
    R"({"manifest":1,"id":"sample_mod","name":"Sample","version":"1.0.0","authors":["A"],"license":"MIT","game":"*"})";

}  // namespace

TEST_CASE("every good sample manifest is accepted", "[mods][manifest]") {
    for (const auto& path : samples("good")) {
        CAPTURE(path.filename().string());
        const auto result = parse_manifest(read_file(path));
        INFO(describe(result));
        CHECK(result.ok());
        CHECK(result.manifest.has_value());
    }
}

TEST_CASE("every bad sample manifest is rejected with its pointer", "[mods][manifest]") {
    for (const char* folder : {"bad", "bad-semantic"}) {
        for (const auto& path : samples(folder)) {
            CAPTURE(folder, path.filename().string());
            const auto text = read_file(path);
            const auto result = parse_manifest(text);
            REQUIRE_FALSE(result.ok());
            CHECK_FALSE(result.manifest.has_value());
            const auto pointer = expected_pointer(text);
            if (!pointer.empty()) {
                INFO("expected an error at " << pointer << ", got:\n" << describe(result));
                CHECK(has_error_at(result, pointer));
            }
        }
    }
}

TEST_CASE("the full sample is parsed into typed values", "[mods][manifest]") {
    const auto result = parse_manifest(read_file(fs::path(OA4_MOD_SAMPLES_DIR) / "good" / "full.json"));
    REQUIRE(result.ok());
    const auto& m = *result.manifest;
    CHECK(m.manifest == 1);
    CHECK(m.id == "sample_mod");
    CHECK(m.name.get("de") == "Beispiel");
    CHECK(m.name.get("fr") == "Sample");  // falls back to English
    CHECK(m.description.get("de") == "Beschreibung");
    CHECK(m.version.to_string() == "1.0.0");
    CHECK(m.authors == std::vector<std::string>{"Test Author"});
    CHECK(m.license == "MIT");
    CHECK(m.homepage == "https://example.org/mods/sample");
    CHECK(m.game.any());
    REQUIRE(m.api.has_value());
    CHECK(*m.api == oa4::mods::ApiVersion{.major = 1, .revision = 0});
    CHECK(m.editions == std::vector<std::string>{"de-cd", "us-cd-ceo"});
    REQUIRE(m.dependencies.size() == 2);
    CHECK(m.dependencies[0].id == "base_lib");
    CHECK_FALSE(m.dependencies[0].optional);
    CHECK(m.dependencies[0].range.contains(*oa4::mods::parse_semver("1.5.0")));
    CHECK_FALSE(m.dependencies[0].range.contains(*oa4::mods::parse_semver("2.0.0")));
    CHECK(m.dependencies[1].id == "extra_art");
    CHECK(m.dependencies[1].optional);
    REQUIRE(m.conflicts.size() == 1);
    CHECK(m.conflicts[0].id == "old_sample");
    CHECK(m.load_after == std::vector<std::string>{"base_lib"});
    CHECK(m.load_before == std::vector<std::string>{"zzz_last"});
    CHECK(m.contents.rules == std::vector<std::string>{"rules/a.json"});
    CHECK(m.contents.texts == "texts.json");
    CHECK(m.contents.maps == std::vector<std::string>{"maps/m1"});
    REQUIRE(m.contents.scripts.has_value());
    CHECK(m.contents.scripts->sim == "lua/sim.lua");
    CHECK(m.contents.scripts->ui == "lua/ui.lua");
    REQUIRE(m.settings.size() == 1);
    CHECK(m.settings[0].id == "amount");
    CHECK(m.settings[0].type == oa4::mods::Setting::Type::integer);
    CHECK(m.settings[0].default_int == 5);
    CHECK(m.settings[0].min == 0);
    CHECK(m.settings[0].max == 10);
    CHECK(m.recommends_options.size() == 2);
    CHECK(m.remake_only);
    CHECK(m.tags == std::vector<std::string>{"rules", "scripts"});
}

TEST_CASE("defaults of the minimal manifest", "[mods][manifest]") {
    const auto result = parse_manifest(kMinimal);
    REQUIRE(result.ok());
    const auto& m = *result.manifest;
    CHECK(m.editions == std::vector<std::string>{"any"});
    CHECK_FALSE(m.remake_only);
    CHECK_FALSE(m.api.has_value());
    CHECK(m.description.empty());
    CHECK(m.name.get("de") == "Sample");
}

TEST_CASE("errors name the pointer and the offending value", "[mods][manifest]") {
    const auto result = parse_manifest(
        R"({"manifest":1,"id":"sample_mod","name":"S","version":"1.0.0","authors":["A"],"license":"MIT","game":"*",)"
        R"("dependencies":{"foo":"1.x"}})");
    REQUIRE(result.errors.size() == 1);
    const auto& e = result.errors[0];
    CHECK(e.pointer == "/dependencies/foo");
    CHECK(e.value == "\"1.x\"");
    CHECK(e.to_string().starts_with("/dependencies/foo: \"1.x\" is not a version range"));
}

TEST_CASE("missing properties are listed without a value", "[mods][manifest]") {
    const auto result = parse_manifest("{}");
    CHECK(result.errors.size() == 7);
    for (const auto& e : result.errors) {
        CHECK(e.value.empty());
        CHECK(e.message.starts_with("required property is missing"));
    }
    CHECK(has_error_at(result, "/game"));
}

TEST_CASE("all errors are reported, not just the first", "[mods][manifest]") {
    const auto result = parse_manifest(
        R"({"manifest":2,"id":"X","name":"","version":"1","authors":[],"license":"","game":"1.x","extra":1})");
    for (const char* p : {"/manifest", "/id", "/name", "/version", "/authors", "/license", "/game", "/extra"}) {
        CAPTURE(p);
        CHECK(has_error_at(result, p));
    }
}

TEST_CASE("pointer tokens are escaped (RFC 6901)", "[mods][manifest]") {
    const auto result = parse_manifest(
        R"({"manifest":1,"id":"sample_mod","name":"S","version":"1.0.0","authors":["A"],"license":"MIT","game":"*",)"
        R"("dependencies":{"a/b~c":"*"}})");
    CHECK(has_error_at(result, "/dependencies/a~1b~0c"));
}

TEST_CASE("a newer manifest format is called out", "[mods][manifest]") {
    const auto result = parse_manifest(
        R"({"manifest":2,"id":"sample_mod","name":"S","version":"1.0.0","authors":["A"],"license":"MIT","game":"*"})");
    REQUIRE(result.errors.size() == 1);
    CHECK(result.errors[0].message.find("newer OpenA4") != std::string::npos);
}

TEST_CASE("manifest 1.0 counts as the number 1 like in JSON Schema", "[mods][manifest]") {
    CHECK(
        parse_manifest(
            R"({"manifest":1.0,"id":"sample_mod","name":"S","version":"1.0.0","authors":["A"],"license":"MIT","game":"*"})")
            .ok());
}

TEST_CASE("invalid JSON is one error with the position", "[mods][manifest]") {
    for (const char* text : {"", "{", "{\"a\":}", "[1,]", "{\"a\":1}x", "nul", "{'a':1}", "{\"a\":01}", "{\"a\":1.}",
                             "{\"a\":\"\\x\"}", "{\"a\":\"\n\"}", "{\"a\":\"\\ud800\"}", "\xFF"}) {
        CAPTURE(text);
        const auto result = parse_manifest(text);
        REQUIRE(result.errors.size() == 1);
        CHECK(result.errors[0].pointer.empty());
        CHECK(result.errors[0].message.starts_with("invalid JSON, "));
    }
    const auto result = parse_manifest("{\n  \"manifest\": 1,\n  oops\n}");
    CHECK(result.errors[0].message.find("line 3, column 3") != std::string::npos);
}

TEST_CASE("duplicate keys and a non-object document are errors", "[mods][manifest]") {
    const auto dup = parse_manifest(R"({"manifest":1,"manifest":1})");
    REQUIRE(dup.errors.size() == 1);
    CHECK(dup.errors[0].message.find("duplicate property \"manifest\"") != std::string::npos);
    const auto array = parse_manifest("[]");
    REQUIRE(array.errors.size() == 1);
    CHECK(array.errors[0].pointer.empty());
    CHECK(array.errors[0].to_string().starts_with("(document): [] is not an object"));
}

TEST_CASE("nesting depth and file size are limited", "[mods][manifest]") {
    const std::string deep = std::string(200, '[') + std::string(200, ']');
    CHECK_FALSE(parse_manifest(deep).ok());
    std::string big = kMinimal;
    big.insert(big.size() - 1, std::string(oa4::mods::kMaxManifestBytes, ' '));
    const auto result = parse_manifest(big);
    REQUIRE(result.errors.size() == 1);
    CHECK(result.errors[0].message.find("larger than the limit") != std::string::npos);
}

TEST_CASE("a UTF-8 byte order mark and escapes are accepted", "[mods][manifest]") {
    CHECK(parse_manifest(std::string("\xEF\xBB\xBF") + kMinimal).ok());
    const auto result = parse_manifest(
        R"({"manifest":1,"id":"sample_mod","name":"Gr\u00fc\u00dfe \ud83d\ude00","version":"1.0.0","authors":["A"],)"
        R"("license":"MIT","game":"*"})");
    REQUIRE(result.ok());
    CHECK(result.manifest->name.get("de") ==
          "Gr\xC3\xBC\xC3\x9F"
          "e \xF0\x9F\x98\x80");
}

TEST_CASE("string lengths count code points", "[mods][manifest]") {
    // 48 two-byte characters are fine, 49 are too long.
    const auto make = [](int n) {
        std::string name;
        for (int i = 0; i < n; ++i) {
            name += "\xC3\xA4";
        }
        return std::string(R"({"manifest":1,"id":"sample_mod","name":")") + name +
               R"(","version":"1.0.0","authors":["A"],"license":"MIT","game":"*"})";
    };
    CHECK(parse_manifest(make(48)).ok());
    CHECK_FALSE(parse_manifest(make(49)).ok());
}

TEST_CASE("load_manifest_file reads a folder or a file and reports problems", "[mods][manifest]") {
    const auto good = fs::path(OA4_MOD_SAMPLES_DIR) / "good" / "minimal.json";
    CHECK(oa4::mods::load_manifest_file(good).ok());
    const auto missing = oa4::mods::load_manifest_file(fs::path(OA4_MOD_SAMPLES_DIR) / "no-such-folder");
    REQUIRE(missing.errors.size() == 1);
    CHECK(missing.errors[0].message.find("cannot open") != std::string::npos);
    // A folder without mod.json
    CHECK_FALSE(oa4::mods::load_manifest_file(fs::path(OA4_MOD_SAMPLES_DIR) / "good").ok());
}

TEST_CASE("JSON parser basics", "[mods][json]") {
    const auto parsed = oa4::mods::parse_json(R"( {"a":[1,-2,3.5,1e2,true,false,null,"x"],"b":{}} )");
    REQUIRE(parsed.value.has_value());
    const auto* a = parsed.value->find("a");
    REQUIRE(a != nullptr);
    REQUIRE(a->items.size() == 8);
    CHECK(a->items[1].integer == -2);
    CHECK(a->items[2].number == 3.5);
    CHECK(a->items[3].is_integer());  // 1e2 == 100
    CHECK(a->items[3].as_integer() == 100);
    CHECK_FALSE(a->items[2].is_integer());
    CHECK(oa4::mods::json_excerpt(*a, 12) == "[1,-2,3.5,10...");
    CHECK(oa4::mods::utf8_length("a\xC3\xA4\xF0\x9F\x98\x80") == 3);
    // Integers beyond int64 fall back to double instead of overflowing.
    const auto big = oa4::mods::parse_json("123456789012345678901234567890");
    REQUIRE(big.value.has_value());
    CHECK(big.value->type == oa4::mods::JsonValue::Type::number);
}
