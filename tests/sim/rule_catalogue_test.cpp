// Rule catalogue (sim/rule_set.hpp) and rule-option catalogue (sim/rules.hpp): stable ids, ranges, the effective
// rules hash and the vanilla hash (roadmap M8.1).
#include <catch2/catch_test_macros.hpp>
#include <set>
#include <string>

#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/tables.hpp"

using namespace oa4::sim;

TEST_CASE("option catalogue: unique stable ids, every switch reachable, parameters follow their switch",
          "[sim][rules]") {
    std::set<std::string_view> ids;
    std::string_view last_switch;
    std::size_t fixes = 0;
    std::size_t tweaks = 0;
    for (const OptionInfo& o : option_catalogue()) {
        CHECK(ids.insert(o.id).second);
        CHECK_FALSE(o.spec.empty());
        CHECK_FALSE(o.summary.empty());
        if (o.is_switch()) {
            CHECK(o.id.starts_with(o.kind == OptionKind::fix ? "fix." : "tweak."));
            (o.kind == OptionKind::fix ? fixes : tweaks) += 1;
            last_switch = o.id;
            RuleOptions r;
            CHECK(r.vanilla());
            o.flag(r) = true;
            CHECK_FALSE(r.vanilla());
            CHECK(option_flag(r, o));
            CHECK(active_options(r).front() == o.id);
        } else {
            CHECK(o.parent == last_switch);
            CHECK(o.id.starts_with(std::string(o.parent) + "."));
            CHECK(o.min <= o.max);
            RuleOptions r;
            CHECK((option_number(r, o) >= o.min && option_number(r, o) <= o.max));
        }
    }
    CHECK(fixes == 46);
    CHECK(tweaks == 22);
    // Every member of FixOptions has an entry: switching all of them on equals a struct with all members true.
    RuleOptions all;
    for (const OptionInfo& o : option_catalogue()) {
        if (o.is_switch() && o.kind == OptionKind::fix) {
            o.flag(all) = true;
        }
    }
    CHECK(active_options(all).size() == fixes);
}

TEST_CASE("parse_option and set_option check ids, kinds and ranges", "[sim][rules]") {
    RuleOptions r;
    std::string error;
    CHECK(parse_option(r, "fix.city.growth_period", &error));
    CHECK(r.fix.growth_period);
    CHECK(parse_option(r, "fix.city.growth_period=off", &error));
    CHECK_FALSE(r.fix.growth_period);
    CHECK(parse_option(r, "tweak.monthly_payment.amount=42", &error));
    CHECK(r.tweak.monthly_payment_amount == 42);
    CHECK_FALSE(parse_option(r, "tweak.monthly_payment.amount=0", &error));
    CHECK(error.find("outside") != std::string::npos);
    CHECK_FALSE(parse_option(r, "fix.nothing", &error));
    CHECK_FALSE(parse_option(r, "tweak.no_tax=maybe", &error));
    CHECK_FALSE(parse_option(r, "tweak.start_capital.amount=x", &error));
    CHECK_FALSE(set_option(r, "tweak.start_capital.amount", true, &error));
    CHECK_FALSE(set_option_number(r, "tweak.start_capital", 5, &error));
    // A parameter counts only while its switch is on.
    CHECK(r.vanilla());
    r.tweak.monthly_payment = true;
    CHECK(active_options(r) == std::vector<std::string>{"tweak.monthly_payment", "tweak.monthly_payment.amount=42"});
}

TEST_CASE("rule catalogue: unique keys, ranges hold the vanilla constants, EXE fields inside the table windows",
          "[sim][rules]") {
    std::set<std::string_view> keys;
    for (const RuleDef& d : RuleSet::catalogue()) {
        CHECK(keys.insert(d.key).second);
        CHECK(d.min <= d.max);
        CHECK_FALSE(d.spec.empty());
        CHECK_FALSE(d.where.empty());
        if (d.source == RuleSource::spec) {
            INFO(d.key);
            CHECK((d.constant >= d.min && d.constant <= d.max));
        }
    }
    CHECK(keys.size() > 1000);
    CHECK(RuleSet::find("transport.model.18.fare") != nullptr);
    CHECK(RuleSet::find("transport.model.18.fare")->where == "DS:0x0158 + 2m");
    CHECK(RuleSet::find("city.growth.chance.2.3")->ds == 0x3998 + 8 * 2 + 3);
    CHECK(RuleSet::find("news.1.follow_up_weeks")->ds == 0x54DA);
    CHECK(RuleSet::find("news.1.follow_up_weeks")->max == 31);
    CHECK(RuleSet::find("no.such.key") == nullptr);
    // Every EXE key lies in the windows the tables load (a read outside logs an error and returns 0).
    transport::Tables tt;
    city::CityTables ct;
    for (const RuleDef& d : RuleSet::catalogue()) {
        if (d.source == RuleSource::exe_transport) {
            tt.set_u8(d.ds, 1);
            CHECK(tt.u8(d.ds) == 1);
        } else if (d.source == RuleSource::exe_city) {
            ct.set_u8(d.ds, 1);
            CHECK(ct.u8(d.ds) == 1);
        }
    }
}

TEST_CASE("vanilla values: spec constants always, EXE values only with tables", "[sim][rules]") {
    const RuleSet none = RuleSet::vanilla(nullptr, nullptr);
    CHECK_FALSE(none.exe_loaded());
    CHECK(none.get("economy.newgame.cash") == 12'500'000);
    CHECK(none.get("economy.milestone.4.up") == 1'700'000'000);
    CHECK(none.get("construction.station.tool_price.5") == 960);
    CHECK_FALSE(none.get("transport.model.18.fare").has_value());

    transport::Tables tt;
    city::CityTables ct;
    tt.set_u16(0x0158 + 2 * 18, 990);
    tt.set_u8(0x395E + 3, 0xF6);             // profile A, hour 3: -10
    ct.set_u8(0x54D9 + 7, 0xC5);             // A[7]: flags 0xC0, follow-up 5 weeks
    ct.set_u8(0x5605 + 7, 0x80 | 0x40 | 3);  // CJ[7]: used, price op 2, phase op 3
    const RuleSet set = RuleSet::vanilla(&tt, &ct);
    CHECK(set.exe_loaded());
    CHECK(set.get("transport.model.18.fare") == 990);
    CHECK(set.get("transport.demand.profile_a.3") == -10);
    CHECK(set.get("news.7.follow_up_weeks") == 5);
    CHECK(set.get("news.7.price_op") == 2);
    CHECK(set.get("news.7.phase_op") == 3);
}

TEST_CASE("set: range = the original field's range", "[sim][rules]") {
    transport::Tables tt;
    city::CityTables ct;
    RuleSet set = RuleSet::vanilla(&tt, &ct);
    std::string error;
    CHECK(set.set("transport.model.18.capacity", 255, &error));
    CHECK_FALSE(set.set("transport.model.18.capacity", 256, &error));
    CHECK(error.find("0..255") != std::string::npos);
    CHECK_FALSE(set.set("news.7.follow_up_weeks", 32, &error));
    CHECK_FALSE(set.set("economy.tax.wealth_divisor", 0, &error));  // a divisor
    CHECK_FALSE(set.set("no.such.key", 1, &error));
    RuleSet none = RuleSet::vanilla(nullptr, nullptr);
    CHECK_FALSE(none.set("transport.model.18.capacity", 1, &error));  // EXE value without tables
    CHECK(none.set("economy.newgame.cash", 1, &error));
}

TEST_CASE("effective rules hash: vanilla with no options, changed by options and values", "[sim][rules]") {
    transport::Tables tt;
    city::CityTables ct;
    tt.set_u16(0x0158 + 2 * 18, 990);
    const std::string vanilla = vanilla_rules_hash(&tt, &ct);
    RuleSet set = RuleSet::vanilla(&tt, &ct);
    CHECK(set.hash({}) == vanilla);
    CHECK(vanilla.starts_with("sha256:"));
    CHECK(vanilla.size() == 7 + 64);

    // Every switch changes the hash; a parameter of a tweak that is off does not.
    std::set<std::string> seen{vanilla};
    for (const OptionInfo& o : option_catalogue()) {
        if (o.is_switch()) {
            RuleOptions r;
            o.flag(r) = true;
            CHECK(seen.insert(set.hash(r)).second);
        }
    }
    RuleOptions param;
    param.tweak.monthly_payment_amount = 1;
    CHECK(set.hash(param) == vanilla);
    param.tweak.monthly_payment = true;
    const std::string with_param = set.hash(param);
    param.tweak.monthly_payment_amount = 2;
    CHECK(set.hash(param) != with_param);

    // A changed value changes it; changing it back restores the vanilla hash (canonical, no history).
    REQUIRE(set.set("transport.model.18.fare", 991));
    CHECK(set.hash({}) != vanilla);
    REQUIRE(set.set("transport.model.18.fare", 990));
    CHECK(set.hash({}) == vanilla);
    // Other EXE data give another vanilla hash; no EXE at all yet another.
    tt.set_u16(0x0158 + 2 * 18, 1000);
    CHECK(vanilla_rules_hash(&tt, &ct) != vanilla);
    CHECK(vanilla_rules_hash(nullptr, nullptr) != vanilla);
}

TEST_CASE("vanilla rules hash of zero tables is pinned (bump kRulesCatalogueVersion on catalogue changes)",
          "[sim][rules]") {
    transport::Tables tt;
    city::CityTables ct;
    const RuleSet set = RuleSet::vanilla(&tt, &ct);
    const std::string text = set.canonical({});
    CHECK(text.starts_with("openA4-rules 2\nexe=1\neconomy.newgame.cash=12500000\n"));
    // Pinned value: a change here means every recorded rules hash changes. Update together with the version.
    CHECK(set.hash({}) == "sha256:22c564580bac15b51c8b7bd3b15d2438b193db03d6a0760991961269716aa2d4");
}
