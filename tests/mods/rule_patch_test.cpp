// Rule patches of data mods (M8.6): rules/*.json merged over the RuleSet in load order, range checks, rejected files,
// conflicts, the effective rules hash. The behaviour of the patched values is tested in tests/sim/rule_patch_test.cpp.
#include "oa4/mods/rule_patch.hpp"

#include <catch2/catch_test_macros.hpp>
#include <format>
#include <string>
#include <vector>

#include "mod_test_util.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/tables.hpp"

using oa4::mods::RulePatcher;
using oa4::sim::RuleOptions;
using oa4::sim::RuleSet;

namespace {

struct Tables {
    oa4::sim::transport::Tables transport;
    oa4::sim::city::CityTables city;
    [[nodiscard]] RuleSet vanilla() const { return RuleSet::vanilla(&transport, &city); }
};

}  // namespace

TEST_CASE("rule patch: values are merged and the rules hash changes; without a patch it is the vanilla hash",
          "[mods][rules][patch]") {
    const Tables t;
    RuleSet set = t.vanilla();
    const std::string vanilla_hash = set.hash(RuleOptions{});
    CHECK(vanilla_hash == oa4::sim::vanilla_rules_hash(&t.transport, &t.city));

    RulePatcher patcher(set);
    CHECK(patcher.apply_file("a 1.0.0", "rules/a.json",
                             R"({"set": {"economy.tax.income_divisor": 3, "transport.model.40.price": 111}})"));
    CHECK(set.get("economy.tax.income_divisor") == 3);
    CHECK(set.get("transport.model.40.price") == 111);
    CHECK(set.hash(RuleOptions{}) != vanilla_hash);
    CHECK(patcher.report().files_applied == 1);
    CHECK(patcher.report().keys_set == 2);
    CHECK(patcher.report().clean());

    // An empty patch and a patch with the vanilla values change nothing.
    RuleSet same = t.vanilla();
    RulePatcher none(same);
    CHECK(none.apply_file("b 1.0.0", "rules/b.json", R"({"set": {}})"));
    CHECK(none.apply_file("b 1.0.0", "rules/c.json", R"({"set": {"economy.tax.income_divisor": 2}})"));
    CHECK(same.hash(RuleOptions{}) == vanilla_hash);
}

TEST_CASE("rule patch: unknown keys, out-of-range values and bad shapes reject the whole file",
          "[mods][rules][patch]") {
    const Tables t;
    const std::string vanilla_hash = t.vanilla().hash(RuleOptions{});
    const auto rejected = [&](std::string_view json, std::string_view expect_pointer, std::string_view expect_text) {
        RuleSet set = t.vanilla();
        RulePatcher patcher(set);
        INFO(json);
        CHECK_FALSE(patcher.apply_file("bad 2.1.0", "rules/bad.json", json));
        CHECK(set.hash(RuleOptions{}) == vanilla_hash);  // nothing of the file was applied
        REQUIRE_FALSE(patcher.report().problems.empty());
        const auto& p = patcher.report().problems.front();
        CHECK(p.mod == "bad 2.1.0");
        CHECK(p.file == "rules/bad.json");
        CHECK(p.pointer == expect_pointer);
        CHECK(p.message.find(expect_text) != std::string::npos);
        CHECK(patcher.report().rejected_files.size() == 1);
        CHECK(patcher.report().files_applied == 0);
    };
    rejected(R"({"set": {"economy.no_such_key": 5}})", "/set/economy.no_such_key", "unknown rule key");
    // The valid first value must not be applied when the second is out of range.
    rejected(R"({"set": {"economy.tax.income_divisor": 3, "transport.model.40.fare": 70000}})",
             "/set/transport.model.40.fare", "70000 is outside 0..65535");
    rejected(R"({"set": {"economy.tax.income_divisor": 0}})", "/set/economy.tax.income_divisor", "outside 1..32767");
    rejected(R"({"set": {"news.random.cooldown.1": 64}})", "/set/news.random.cooldown.1", "outside 0..63");
    rejected(R"({"set": {"economy.win_cash": 1.5}})", "/set/economy.win_cash", "must be an integer");
    rejected(R"({"set": {"economy.win_cash": "lots"}})", "/set/economy.win_cash", "must be an integer");
    rejected(R"({"set": {"economy.win_cash": 5}, "extra": 1})", "/extra", "unknown property");
    rejected(R"({"rules": {}})", "/rules", "unknown property");
    rejected(R"({})", "", "no \"set\"");
    rejected(R"([1, 2])", "", "JSON object");
    rejected(R"({"set": )", "", "not valid JSON");
    rejected(R"({"set": [1]})", "/set", "must be an object");
}

TEST_CASE("rule patch: EXE keys need the EXE tables", "[mods][rules][patch]") {
    RuleSet spec_only = RuleSet::vanilla(nullptr, nullptr);
    RulePatcher patcher(spec_only);
    CHECK_FALSE(patcher.apply_file("a 1.0.0", "rules/a.json", R"({"set": {"transport.model.40.price": 100}})"));
    REQUIRE_FALSE(patcher.report().problems.empty());
    CHECK(patcher.report().problems.front().message.find("not loaded") != std::string::npos);
    CHECK(patcher.apply_file("a 1.0.0", "rules/b.json", R"({"set": {"economy.win_cash": 5}})"));
}

TEST_CASE("rule patch: the same key from two files is a conflict, the later one wins", "[mods][rules][patch]") {
    const Tables t;
    RuleSet set = t.vanilla();
    RulePatcher patcher(set);
    CHECK(
        patcher.apply_file("a 1.0.0", "rules/a.json", R"({"set": {"economy.win_cash": 1000, "economy.cash.max": 5}})"));
    CHECK(patcher.report().conflicts.empty());
    CHECK(patcher.apply_file("b 2.0.0", "rules/b.json", R"({"set": {"economy.win_cash": 2000}})"));
    REQUIRE(patcher.report().conflicts.size() == 1);
    const auto& c = patcher.report().conflicts.front();
    CHECK(c.key == "economy.win_cash");
    CHECK(c.first_mod == "a 1.0.0");
    CHECK(c.first_value == 1000);
    CHECK(c.second_mod == "b 2.0.0");
    CHECK(c.second_value == 2000);
    CHECK(c.to_string().find("the later one wins") != std::string::npos);
    CHECK(set.get("economy.win_cash") == 2000);
    CHECK(set.get("economy.cash.max") == 5);
    CHECK_FALSE(patcher.report().clean());
    // The same value again is not a conflict.
    CHECK(patcher.apply_file("c 1.0.0", "rules/c.json", R"({"set": {"economy.win_cash": 2000}})"));
    CHECK(patcher.report().conflicts.size() == 1);
}

TEST_CASE("rule patch: mods of the load order are applied in order from their packages", "[mods][rules][patch]") {
    const oa4::test::ModTempDir dir("rule-patch");
    const auto make = [&](std::string_view id, std::string_view file, std::string_view rules_json) {
        const auto folder = dir.path() / id;
        oa4::test::write_text(
            folder / "mod.json",
            oa4::test::mod_json(id, "1.0.0", std::format(R"("contents":{{"rules":["rules/{}"]}})", file)));
        oa4::test::write_text(folder / "rules" / file, rules_json);
    };
    // The D11 sample: cheaper buses.
    make("cheaper_buses", "buses.json",
         R"({"set": {"transport.model.40.price": 250, "transport.running_cost.bus": 2}})");
    make("dear_buses", "buses.json", R"({"set": {"transport.running_cost.bus": 8}})");
    make("broken", "x.json", R"({"set": {"economy.nope": 1}})");

    const auto catalog = oa4::mods::scan_mods_dir(dir.path(), {.limits = {}, .originals = nullptr});
    const auto available = catalog.available();
    REQUIRE(available.size() == 3);
    const auto resolution =
        oa4::mods::resolve(available, {.game_version = {.major = 0, .minor = 5, .patch = 0, .prerelease = {}},
                                       .api = oa4::mods::kSupportedApi,
                                       .edition = {},
                                       .enabled = std::vector<std::string>{"cheaper_buses", "broken", "dear_buses"}});
    REQUIRE(resolution.load_order.size() == 3);

    const Tables t;
    RuleSet set = t.vanilla();
    const auto report = oa4::mods::apply_rule_patches(set, resolution.load_order);
    CHECK(report.files_applied == 2);
    CHECK(report.rejected_files.size() == 1);
    REQUIRE(report.problems.size() == 1);
    CHECK(report.problems.front().mod == "broken 1.0.0");
    CHECK(report.problems.front().file == "rules/x.json");
    REQUIRE(report.conflicts.size() == 1);
    CHECK(report.conflicts.front().key == "transport.running_cost.bus");
    CHECK(set.get("transport.model.40.price") == 250);
    CHECK(set.get("transport.running_cost.bus") == 8);  // dear_buses is later in the load order
    const RuleSet vanilla = t.vanilla();
    const auto changed = set.changed_keys(vanilla);
    CHECK(changed == std::vector<std::string>{"transport.model.40.price", "transport.running_cost.bus"});
    CHECK(set.params().running_cost_bus == 8);
}
