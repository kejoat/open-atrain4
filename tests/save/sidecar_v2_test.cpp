// OPENA4.JSON version 2 (roadmap M8.10, design docs/design/mod-api.md 9.1): mod records, pending events, remake_only,
// migration from version 1 and the load-time comparison with the installed mods.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "oa4/save/sidecar.hpp"

using namespace oa4;
using save::Json;
using save::Sidecar;
using save::SidecarMod;

namespace {

SidecarMod record(std::string id, std::string version, std::string package) {
    SidecarMod m;
    m.id = std::move(id);
    m.version = std::move(version);
    m.package = std::move(package);
    return m;
}

}  // namespace

TEST_CASE("sidecar v2: mod records, pending events and remake_only round-trip", "[save][sidecar][mods]") {
    Sidecar s;
    s.vanilla = false;
    s.remake_only = true;
    s.rules_hash = "sha256:1234";
    SidecarMod a = record("monthly_subsidy", "1.1.0", "sha256:aa");
    a.api = "1.0";
    a.settings.set("amount", Json::number(100000));
    a.settings.set("loud", Json::boolean(true));
    a.settings.set("mode", Json::string("fast"));
    // Canonical storage with an escaped byte and a quote: kept as a string, byte for byte.
    a.storage = R"({"s:name":"a\u0080\"b","s:paid":3})";
    a.rng = 0xFEDC'BA98'7654'3210ULL;
    a.unknown.set("future_field", Json::number(7));
    SidecarMod b = record("tax_free", "2.0.0", "sha256:bb");
    b.remake_only = true;
    b.suspended = "budget_exceeded in 'time.month'";
    b.suspended_at = "002-05-01 00:00";
    s.mods = {a, b};
    s.pending_events.push_back(
        {.id = sim::HookId::economy_loan_taken, .args = {1, 50000, 120, 0}, .name = {}, .depth = 0});
    s.pending_events.push_back(
        {.id = sim::HookId::mod_event, .args = {4, 0, 0, -1}, .name = "tax_free.done", .depth = 2});

    const std::string text = s.to_json_text();
    CHECK(text.find(R"("version": 2)") != std::string::npos);
    CHECK(text.find(R"("rng": "fedcba9876543210")") != std::string::npos);
    const Sidecar back = Sidecar::from_json_text(text);
    CHECK(back.problems.empty());
    CHECK(back.version == 2);
    CHECK(back.read_version == 2);
    CHECK_FALSE(back.vanilla);
    CHECK(back.remake_only);
    REQUIRE(back.mods.size() == 2);
    CHECK(back.mods[0] == a);
    CHECK(back.mods[1] == b);
    REQUIRE(back.pending_events.size() == 2);
    CHECK(back.pending_events[0].id == sim::HookId::economy_loan_taken);
    CHECK(back.pending_events[0].args == std::array<std::int64_t, 4>{1, 50000, 120, 0});
    CHECK(back.pending_events[1].name == "tax_free.done");
    CHECK(back.pending_events[1].depth == 2);
    CHECK(back.pending_events[1].args[3] == -1);
    CHECK(back.to_json_text() == text);  // stable
    CHECK(back.find_mod("tax_free") != nullptr);
    CHECK(back.find_mod("nope") == nullptr);
}

TEST_CASE("sidecar v2: a vanilla game has an empty mods array and no pending events", "[save][sidecar][mods]") {
    const std::string text = Sidecar{}.to_json_text();
    CHECK(text.find(R"("vanilla": true)") != std::string::npos);
    CHECK(text.find(R"("mods": [])") != std::string::npos);
    CHECK(text.find("pending_events") == std::string::npos);
    CHECK(text.find("remake_only") == std::string::npos);
}

TEST_CASE("sidecar v1 is migrated to v2", "[save][sidecar][mods][compat]") {
    // As release 0.x wrote it: version 1, placeholder mods array, version-1 option names, the game's generator.
    const std::string v1 = R"({
  "format": "openA4-save",
  "version": 1,
  "release": "0.6.0",
  "vanilla": false,
  "options": { "bank_always_open": true },
  "mods": [ "placeholder" ],
  "rules_hash": "sha256:old",
  "rng": { "state": 12345, "actions": 3 }
})";
    const Sidecar s = Sidecar::from_json_text(v1);
    CHECK(s.read_version == 1);
    CHECK(s.version == save::kSidecarVersion);
    CHECK_FALSE(s.newer_than_supported());
    CHECK(s.release == "0.6.0");
    CHECK(s.mods.empty());  // the placeholder entry is not a record
    CHECK(s.problems.empty());
    CHECK(s.rules_hash == "sha256:old");
    CHECK(save::options_from_json(s.options).tweak.bank_always_open);
    REQUIRE(s.unknown.find("rng") != nullptr);
    const std::string written = s.to_json_text();
    CHECK(written.find(R"("version": 2)") != std::string::npos);
    CHECK(written.find(R"("state": 12345)") != std::string::npos);

    // The very first sidecars had no "version" at all.
    const Sidecar none = Sidecar::from_json_text(R"({"release": "0.1.0"})");
    CHECK(none.read_version == 1);
    CHECK(none.version == 2);
}

TEST_CASE("sidecar v2: bad mod records and unknown pending hooks are dropped with a reason", "[save][sidecar][mods]") {
    const Sidecar s = Sidecar::from_json_text(R"({"version": 2, "mods": [
        {"id": "ok", "version": "1.0.0"},
        {"version": "1.0.0"},
        {"id": "bad_rng", "rng": "xyz"},
        {"id": "ok", "version": "2.0.0"},
        17
      ], "pending_events": [
        {"hook": "time.month", "args": [1, 2]},
        {"hook": "no.such.hook"},
        {"hook": "economy.bank.rate"},
        {"hook": "mod.event"}
      ]})");
    REQUIRE(s.mods.size() == 1);
    CHECK(s.mods[0].id == "ok");
    CHECK(s.mods[0].storage == "{}");
    CHECK(s.mods[0].rng == 0);
    REQUIRE(s.pending_events.size() == 1);
    CHECK(s.pending_events[0].id == sim::HookId::time_month);
    CHECK(s.pending_events[0].args[1] == 2);
    CHECK(s.problems.size() == 7);  // 3 bad records, 1 duplicate, 3 events (unknown, a filter, a nameless mod event)
}

TEST_CASE("sidecar: a newer version keeps its number and is reported", "[save][sidecar][mods]") {
    const Sidecar s = Sidecar::from_json_text(R"({"version": 3, "mods": [], "new_thing": {"a": 1}})");
    CHECK(s.newer_than_supported());
    CHECK(s.version == 3);
    CHECK(s.to_json_text().find(R"("new_thing")") != std::string::npos);
}

TEST_CASE("compare_mods: missing, other version, other package, not in the save", "[save][sidecar][mods]") {
    const std::vector<SidecarMod> saved{record("a", "1.0.0", "sha256:1"), record("b", "1.0.0", "sha256:2"),
                                        record("c", "1.0.0", "sha256:3"), record("d", "1.0.0", "sha256:4")};
    const std::vector<SidecarMod> installed{record("b", "1.1.0", "sha256:9"), record("c", "1.0.0", "sha256:8"),
                                            record("d", "1.0.0", "sha256:4"), record("e", "1.0.0", "sha256:5")};
    const save::ModComparison c = save::compare_mods(saved, installed);
    REQUIRE(c.differences.size() == 3);
    CHECK(c.differences[0].change == save::ModChange::missing);
    CHECK(c.differences[0].id == "a");
    CHECK(c.differences[0].to_string() == "a: missing (saved with 1.0.0)");
    CHECK(c.differences[1].change == save::ModChange::version);
    CHECK(c.differences[1].to_string() == "b: other version (saved 1.0.0, installed 1.1.0)");
    CHECK(c.differences[2].change == save::ModChange::package);
    CHECK(c.differences[2].installed == "sha256:8");
    CHECK(c.not_in_save == std::vector<std::string>{"e"});
    CHECK(save::compare_mods(saved, saved).empty());
}

TEST_CASE("sidecar v2: a mod's error count is kept only when there were errors (D5)", "[save][sidecar][mods]") {
    SidecarMod clean = record("clean", "1.0.0", "sha256:cc");
    CHECK(clean.to_json().find("errors") == nullptr);  // the M8.10 layout of saves without mod errors
    SidecarMod flaky = record("flaky", "1.0.0", "sha256:dd");
    flaky.errors = 2;
    REQUIRE(flaky.to_json().find("errors") != nullptr);
    CHECK(flaky.to_json().find("errors")->as_int() == 2);
    CHECK(SidecarMod::from_json(flaky.to_json()) == flaky);

    Json odd = flaky.to_json();
    odd.set("errors", Json::number(-5));
    CHECK(SidecarMod::from_json(odd)->errors == 0);
    odd.set("errors", Json::number(1'000'000));
    CHECK(SidecarMod::from_json(odd)->errors == 1000);
    odd.set("errors", Json::string("2"));
    CHECK(SidecarMod::from_json(odd)->errors == 0);
    CHECK(SidecarMod::from_json(odd)->unknown.find("errors") == nullptr);  // a known key, not kept as unknown
}
