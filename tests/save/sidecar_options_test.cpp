// Rule options by id in OPENA4.JSON (roadmap M8.1): writing, reading, version-1 names, bad entries, rules hash.
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "oa4/save/sidecar.hpp"

using namespace oa4;

TEST_CASE("sidecar options: only active options by id, round trip", "[save][rules]") {
    sim::RuleOptions r;
    CHECK(save::options_to_json(r).keys().empty());  // vanilla: {}
    r.fix.growth_period = true;
    r.tweak.cash_floor = true;
    r.tweak.cash_floor_amount = 777;
    r.tweak.monthly_payment_amount = 5;  // its switch is off: not written
    const save::Json json = save::options_to_json(r);
    CHECK(json.keys() ==
          std::vector<std::string>{"fix.city.growth_period", "tweak.cash_floor", "tweak.cash_floor.amount"});
    save::Sidecar sc;
    sc.options = json;
    sc.rules_hash = "sha256:abc";
    const save::Sidecar back = save::Sidecar::from_json_text(sc.to_json_text());
    CHECK(back.rules_hash == "sha256:abc");
    CHECK(back.unknown.keys().empty());
    const sim::RuleOptions read = save::options_from_json(back.options);
    CHECK(read.fix.growth_period);
    CHECK(read.tweak.cash_floor);
    CHECK(read.tweak.cash_floor_amount == 777);
    CHECK(read.tweak.monthly_payment_amount == sim::RuleOptions{}.tweak.monthly_payment_amount);
}

TEST_CASE("sidecar options: version-1 names, unknown ids and bad values", "[save][rules]") {
    const save::Json json =
        save::Json::parse(R"({"bank_always_open": true, "no_tax": false, "fix.future.thing": true, "tweak.no_tax": 1,)"
                          R"( "tweak.cash_floor.amount": 0, "tweak.monthly_payment.amount": "x"})");
    std::vector<std::string> problems;
    const sim::RuleOptions r = save::options_from_json(json, &problems);
    CHECK(r.tweak.bank_always_open);
    CHECK_FALSE(r.tweak.no_tax);
    CHECK(r.tweak.cash_floor_amount == sim::RuleOptions{}.tweak.cash_floor_amount);
    CHECK(problems.size() == 4);  // unknown id, number for a switch, out of range, string for a number
    CHECK(save::options_from_json(save::Json::array(), &problems) == sim::RuleOptions{});
}
