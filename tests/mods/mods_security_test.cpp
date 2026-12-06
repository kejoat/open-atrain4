// Security review M8.13: regression tests for the mod file parsers (JSON, zip names, rule patches, texts), synthetic
// data only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../content/memory_layer.hpp"
#include "mod_test_util.hpp"
#include "oa4/mods/json_value.hpp"
#include "oa4/mods/mod_texts.hpp"
#include "oa4/mods/rule_patch.hpp"
#include "oa4/mods/zip_reader.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/tables.hpp"

namespace {

using namespace oa4;
using Bytes = std::vector<std::uint8_t>;
using Catch::Matchers::ContainsSubstring;

bool has_control(std::string_view s) {
    return std::ranges::any_of(s, [](char c) { return static_cast<unsigned char>(c) < 0x20; });
}

}  // namespace

TEST_CASE("JSON: the number of values is capped (memory amplification)", "[mods][json][security]") {
    const auto array_of = [](std::size_t items) {
        std::string text = "[0";
        for (std::size_t i = 1; i < items; ++i) {
            text += ",0";
        }
        return text + "]";
    };
    CHECK(mods::parse_json(array_of(mods::kMaxJsonValues - 1)).value.has_value());  // the array + its items fit
    const auto parsed = mods::parse_json(array_of(mods::kMaxJsonValues));
    CHECK_FALSE(parsed.value.has_value());
    CHECK_THAT(parsed.error, ContainsSubstring("more than"));
}

TEST_CASE("JSON: duplicate keys in a large object are found without quadratic work", "[mods][json][security]") {
    std::string object = "{";
    for (int i = 0; i < 100'000; ++i) {
        object += std::format("\"k{}\":{},", i, i);
    }
    const std::string ok = object.substr(0, object.size() - 1) + "}";
    const auto parsed = mods::parse_json(ok);
    REQUIRE(parsed.value.has_value());
    CHECK(parsed.value->members.size() == 100'000);
    const auto twice = mods::parse_json(object + "\"k99999\":1}");
    CHECK_FALSE(twice.value.has_value());
    CHECK_THAT(twice.error, ContainsSubstring("duplicate property \"k99999\""));
    // A duplicate among the first few keys (linear check) is found too.
    CHECK_FALSE(mods::parse_json(R"({"a":1,"b":2,"a":3})").value.has_value());
}

TEST_CASE("JSON: error messages carry no raw control characters", "[mods][json][security]") {
    const auto dup = mods::parse_json("{\"a\\u001b[31m\":1,\"a\\u001b[31m\":2}");
    REQUIRE_FALSE(dup.value.has_value());
    CHECK_FALSE(has_control(dup.error));
    CHECK_THAT(dup.error, ContainsSubstring("\\u001b"));
    const auto stray = mods::parse_json(std::string("[\x1b]"));
    REQUIRE_FALSE(stray.value.has_value());
    CHECK_FALSE(has_control(stray.error));
    CHECK_THAT(stray.error, ContainsSubstring("0x1b"));
}

TEST_CASE("zip: entry names with control characters are escaped in messages", "[mods][zip][security]") {
    const auto bytes = test::ZipBuilder()
                           .add("mod.json", test::mod_json("evil_names"))
                           .add("texts/\x1b[2J\nFAKE LOG LINE.txt", "x")
                           .build();
    const auto package = mods::read_zip_package(bytes, "evil.zip", {});
    REQUIRE_FALSE(package.ok());
    for (const auto& e : package.errors) {
        INFO(e.to_string());
        CHECK_FALSE(has_control(e.to_string()));
    }
    CHECK_THAT(test::errors_text(package), ContainsSubstring("texts/\\x1b[2J\\x0aFAKE"));
    CHECK(mods::printable_path(std::string(300, 'a')).size() == 258);  // 255 + "..."
}

TEST_CASE("rule patch: oversized files and floods of problems are bounded", "[mods][rules][security]") {
    const sim::transport::Tables transport;
    const sim::city::CityTables city;
    sim::RuleSet set = sim::RuleSet::vanilla(&transport, &city);
    mods::RulePatcher patcher(set);

    std::string huge = R"({"set": {"economy.tax.income_divisor": 3}, "x": ")";
    huge += std::string(mods::kMaxDataFileBytes, ' ');
    huge += "\"}";
    CHECK_FALSE(patcher.apply_file("big 1.0.0", "rules/big.json", huge));
    REQUIRE_FALSE(patcher.report().problems.empty());
    CHECK_THAT(patcher.report().problems.back().message, ContainsSubstring("more than the limit"));

    std::string flood = R"({"set": {)";
    for (int i = 0; i < 1000; ++i) {
        flood += std::format("\"no.such.key.{}\": 1,", i);
    }
    flood += R"("economy.tax.income_divisor": 3}})";
    mods::RulePatcher second(set);
    CHECK_FALSE(second.apply_file("flood 1.0.0", "rules/flood.json", flood));
    CHECK(second.report().problems.size() == 51);  // 50 listed + "and 950 more problems"
    CHECK_THAT(second.report().problems.back().message, ContainsSubstring("950 more"));
}

TEST_CASE("mod texts: oversized files and floods of bad entries are bounded", "[mods][texts][security]") {
    std::string flood = R"({"fmt": {)";
    for (int i = 0; i < 1000; ++i) {
        flood += std::format("\"bad{}\": \"X\",", i);
    }
    flood += R"("0/0": "X"}})";
    std::string huge = R"({"mod": {"k": ")" + std::string(mods::kMaxDataFileBytes, 'A') + "\"}}";
    content::Vfs vfs;
    vfs.mount(std::make_shared<test::MemoryLayer>("base"));
    vfs.mount(std::make_shared<test::MemoryLayer>(
        "flood", std::map<std::string, Bytes>{{"texts/en.json", test::bytes_of(flood)}}));
    vfs.mount(std::make_shared<test::MemoryLayer>(
        "huge", std::map<std::string, Bytes>{{"texts/en.json", test::bytes_of(huge)}}));
    const mods::ModTexts texts = mods::ModTexts::load(vfs, "en");
    std::size_t from_flood = 0;
    bool huge_rejected = false;
    for (const auto& r : texts.rejections()) {
        from_flood += r.layer.find("flood") != std::string::npos ? 1U : 0U;
        huge_rejected = huge_rejected || r.reason.find("more than the limit") != std::string::npos;
    }
    CHECK(from_flood == 50);
    CHECK(huge_rejected);
    CHECK(texts.mod_text("huge", "k") == nullptr);
}

// --- Security re-review (M8.13): R4 log injection through keys and values, I3 package names, I4 device names ------

TEST_CASE("rule patch: keys with control characters are escaped in problems", "[mods][rules][security]") {
    // poc/loginj, rules/r.json: a key that would forge a log line.
    const sim::transport::Tables transport;
    const sim::city::CityTables city;
    sim::RuleSet set = sim::RuleSet::vanilla(&transport, &city);
    mods::RulePatcher patcher(set);
    const std::string forged = R"({"set": {"bogus\n2026-12-06 12:00:00.000Z ERROR [core] forged": 1},)"
                               R"( "x\r\u001b[31m": 1})";
    CHECK_FALSE(patcher.apply_file("loginj 1.0.0", "rules/r.json", forged));
    REQUIRE(patcher.report().problems.size() == 2);
    for (const auto& p : patcher.report().problems) {
        INFO(p.to_string());
        CHECK_FALSE(has_control(p.to_string()));
    }
    CHECK_THAT(patcher.report().problems[1].message, ContainsSubstring("bogus\\x0a2026"));
    const std::string long_key = R"({"set": {")" + std::string(10'000, 'k') + R"(": 1}})";
    mods::RulePatcher second(set);
    CHECK_FALSE(second.apply_file("long 1.0.0", "rules/r.json", long_key));
    CHECK(second.report().problems.front().to_string().size() < 800);
}

TEST_CASE("mod texts: keys and values with control characters are escaped in rejections", "[mods][texts][security]") {
    // poc/loginj, texts/en.json: a value with a newline (rejected by the font round trip, quoted in the reason).
    const std::string text = R"({"mod": {"k": "line1\n2026-12-06 12:00:00.000Z ERROR [core] forged"}, "bad\nkey": {}})";
    content::Vfs vfs;
    vfs.mount(std::make_shared<test::MemoryLayer>("base"));
    vfs.mount(std::make_shared<test::MemoryLayer>(
        "loginj", std::map<std::string, Bytes>{{"texts/en.json", test::bytes_of(text)}}));
    const mods::ModTexts texts = mods::ModTexts::load(vfs, "en");
    REQUIRE(texts.rejections().size() == 2);
    for (const auto& r : texts.rejections()) {
        INFO(r.key << ": " << r.reason);
        CHECK_FALSE(has_control(r.key));
        CHECK_FALSE(has_control(r.reason));
    }
}

TEST_CASE("packages: locations in labels are printable, console device names are refused",
          "[mods][package][security]") {
    const std::string label = mods::printable_location(std::filesystem::path("mods") / "evil\nname\x1b.zip");
    CHECK_FALSE(has_control(label));
    CHECK_THAT(label, ContainsSubstring("evil\\x0aname\\x1b.zip"));
    for (const char* path : {"CONIN$", "conout$.txt", "scripts/CONIN$.lua"}) {
        INFO(path);
        CHECK(mods::check_package_path(path).has_value());
    }
    CHECK_FALSE(mods::check_package_path("scripts/console.lua").has_value());
}
