// Mod resolver (design 8.2, M8.4): dependencies, optional dependencies, conflicts, cycles, version-range edges and the
// deterministic load order. The order rules are documented in src/mods/include/oa4/mods/resolver.hpp.
#include "oa4/mods/resolver.hpp"

#include <catch2/catch_test_macros.hpp>
#include <deque>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "mod_test_util.hpp"
#include "oa4/core/log.hpp"

using oa4::mods::ExclusionReason;
using oa4::mods::Package;
using oa4::mods::ResolveRequest;
using oa4::test::mod_json;

namespace {

class Mods {
public:
    Mods& add(std::string_view id, std::string_view version = "1.0.0", std::string_view extra = {}) {
        auto result = oa4::mods::parse_manifest(mod_json(id, version, extra));
        INFO(id << ": " << (result.errors.empty() ? "" : result.errors.front().to_string()));
        REQUIRE(result.ok());
        Package p;
        p.location = std::format("mods/{}.zip", id);
        p.kind = oa4::mods::PackageKind::zip;
        p.manifest = std::move(result.manifest);
        packages_.push_back(std::move(p));
        return *this;
    }

    [[nodiscard]] oa4::mods::Resolution resolve(std::optional<std::vector<std::string>> enabled = std::nullopt,
                                                std::string edition = {}) const {
        std::vector<const Package*> list;
        for (const auto& p : packages_) {
            list.push_back(&p);
        }
        return oa4::mods::resolve(list, {.game_version = {.major = 0, .minor = 5, .patch = 0, .prerelease = {}},
                                         .api = {.major = 1, .revision = 2},
                                         .edition = std::move(edition),
                                         .enabled = std::move(enabled)});
    }

private:
    std::deque<Package> packages_;
};

using Ids = std::vector<std::string>;

ExclusionReason reason_of(const oa4::mods::Resolution& r, std::string_view id) {
    const auto* ex = r.find_excluded(id);
    INFO("mod " << id << " is not excluded");
    REQUIRE(ex != nullptr);
    return ex->reason;
}

std::string detail_of(const oa4::mods::Resolution& r, std::string_view id) {
    const auto* ex = r.find_excluded(id);
    REQUIRE(ex != nullptr);
    return ex->detail;
}

}  // namespace

TEST_CASE("without dependencies the order is the player's order, else the id", "[mods][resolver]") {
    Mods mods;
    mods.add("mod_c").add("mod_a").add("mod_b");
    CHECK(mods.resolve().load_order_ids() == Ids{"mod_a", "mod_b", "mod_c"});
    CHECK(mods.resolve(Ids{"mod_c", "mod_a", "mod_b"}).load_order_ids() == Ids{"mod_c", "mod_a", "mod_b"});
}

TEST_CASE("dependencies load first; hints order the rest", "[mods][resolver]") {
    Mods mods;
    mods.add("mod_a", "1.0.0", R"("dependencies":{"mod_b":"*"})")
        .add("mod_b", "1.0.0", R"("dependencies":{"mod_c":"^1.0.0"})")
        .add("mod_c")
        .add("mod_d", "1.0.0", R"("load_before":["mod_c"])")
        .add("mod_e", "1.0.0", R"("load_after":["mod_a"])");
    // Player order e, a, b, c, d: d must precede c, c precedes b precedes a, e follows a.
    CHECK(mods.resolve(Ids{"mod_e", "mod_a", "mod_b", "mod_c", "mod_d"}).load_order_ids() ==
          Ids{"mod_d", "mod_c", "mod_b", "mod_a", "mod_e"});
    // Same input, same result.
    CHECK(mods.resolve().load_order_ids() == mods.resolve().load_order_ids());
}

TEST_CASE("missing, disabled and excluded dependencies", "[mods][resolver]") {
    Mods mods;
    mods.add("needs_ghost", "1.0.0", R"("dependencies":{"ghost":">=1.0.0"})")
        .add("needs_off", "1.0.0", R"("dependencies":{"off_mod":"*"})")
        .add("off_mod")
        .add("needs_needs", "1.0.0", R"("dependencies":{"needs_ghost":"*"})");
    const auto r = mods.resolve(Ids{"needs_ghost", "needs_off", "needs_needs", "not_there"});
    CHECK(r.load_order.empty());
    CHECK(reason_of(r, "needs_ghost") == ExclusionReason::missing_dependency);
    CHECK(detail_of(r, "needs_ghost") == "needs 'ghost' >=1.0.0, which is not installed");
    CHECK(reason_of(r, "needs_off") == ExclusionReason::dependency_disabled);
    CHECK(reason_of(r, "off_mod") == ExclusionReason::disabled);
    CHECK(reason_of(r, "needs_needs") == ExclusionReason::dependency_excluded);
    CHECK(detail_of(r, "needs_needs").find("missing dependency: needs 'ghost'") != std::string::npos);
    CHECK(reason_of(r, "not_there") == ExclusionReason::not_installed);
    const auto* ex = r.find_excluded("needs_ghost");
    CHECK(ex->version == "1.0.0");
    CHECK(ex->file == "mods/needs_ghost.zip");
}

TEST_CASE("optional dependencies", "[mods][resolver]") {
    Mods mods;
    mods.add("opt_user", "1.0.0", R"("dependencies":{"helper":{"version":"^1.0.0","optional":true}})");
    SECTION("missing: loads anyway") {
        const auto r = mods.resolve();
        REQUIRE(r.load_order_ids() == Ids{"opt_user"});
        CHECK(r.load_order[0].missing_optional == Ids{"helper"});
    }
    SECTION("present: loads first") {
        mods.add("helper", "1.4.0");
        const auto r = mods.resolve(Ids{"opt_user", "helper"});
        CHECK(r.load_order_ids() == Ids{"helper", "opt_user"});
        CHECK(r.load_order[1].missing_optional.empty());
    }
    SECTION("present but outside the range: the user is excluded") {
        mods.add("helper", "2.0.0");
        const auto r = mods.resolve();
        CHECK(r.load_order_ids() == Ids{"helper"});
        CHECK(reason_of(r, "opt_user") == ExclusionReason::dependency_version);
        CHECK(detail_of(r, "opt_user") == "needs 'helper' ^1.0.0 (optional), but 2.0.0 is installed");
    }
    SECTION("installed but disabled: loads anyway") {
        mods.add("helper", "2.0.0");
        CHECK(mods.resolve(Ids{"opt_user"}).load_order_ids() == Ids{"opt_user"});
    }
}

TEST_CASE("version range edges", "[mods][resolver]") {
    auto loads_with = [](std::string_view version) {
        Mods mods;
        mods.add("user_mod", "1.0.0", R"("dependencies":{"lib_mod":">=1.2.0 <2.0.0"})").add("lib_mod", version);
        return mods.resolve().find_excluded("user_mod") == nullptr;
    };
    CHECK(loads_with("1.2.0"));  // lower bound included
    CHECK(loads_with("1.9.99"));
    CHECK_FALSE(loads_with("1.1.9"));       // below
    CHECK_FALSE(loads_with("2.0.0"));       // upper bound excluded
    CHECK_FALSE(loads_with("2.0.0-rc.1"));  // ranges compare MAJOR.MINOR.PATCH only (semver.hpp)
    CHECK(loads_with("1.2.0-beta"));        // counts as 1.2.0

    Mods caret;
    caret.add("user_mod", "1.0.0", R"("dependencies":{"lib_mod":"^0.2.3"})").add("lib_mod", "0.3.0");
    const auto r = caret.resolve();
    CHECK(reason_of(r, "user_mod") == ExclusionReason::dependency_version);
    CHECK(detail_of(r, "user_mod") == "needs 'lib_mod' ^0.2.3, but 0.3.0 is installed");
}

TEST_CASE("conflicts exclude the declaring mod", "[mods][resolver]") {
    Mods mods;
    mods.add("picky_mod", "1.0.0", R"("conflicts":{"other_mod":">=1.0.0"})")
        .add("other_mod", "1.5.0")
        .add("fine_mod", "1.0.0", R"("conflicts":{"other_mod":"<1.0.0"})")
        .add("needs_picky", "1.0.0", R"("dependencies":{"picky_mod":"*"})");
    const auto r = mods.resolve();
    CHECK(r.load_order_ids() == Ids{"fine_mod", "other_mod"});
    CHECK(reason_of(r, "picky_mod") == ExclusionReason::conflict);
    CHECK(detail_of(r, "picky_mod") == "declares a conflict with 'other_mod' 1.5.0 (conflict range >=1.0.0)");
    CHECK(reason_of(r, "needs_picky") == ExclusionReason::dependency_excluded);
}

TEST_CASE("a conflict with a mod that is excluded anyway does not count", "[mods][resolver]") {
    Mods mods;
    mods.add("picky_mod", "1.0.0", R"("conflicts":{"broken_mod":"*"})")
        .add("broken_mod", "1.0.0", R"("dependencies":{"ghost":"*"})");
    const auto r = mods.resolve();
    CHECK(r.load_order_ids() == Ids{"picky_mod"});
    CHECK(reason_of(r, "broken_mod") == ExclusionReason::missing_dependency);
}

TEST_CASE("cycles are errors naming the cycle", "[mods][resolver]") {
    Mods mods;
    mods.add("cyc_a", "1.0.0", R"("dependencies":{"cyc_b":"*"})")
        .add("cyc_b", "1.0.0", R"("dependencies":{"cyc_c":"*"})")
        .add("cyc_c", "1.0.0", R"("load_after":["cyc_a"])")
        .add("on_top", "1.0.0", R"("dependencies":{"cyc_a":"*"})")
        .add("free_mod", "1.0.0", R"("load_after":["cyc_c"])");
    const auto r = mods.resolve();
    CHECK(r.load_order_ids() == Ids{"free_mod"});
    CHECK(reason_of(r, "cyc_a") == ExclusionReason::cycle);
    CHECK(detail_of(r, "cyc_a").starts_with("load-order cycle cyc_a -> cyc_c -> cyc_b -> cyc_a"));
    CHECK(reason_of(r, "cyc_b") == ExclusionReason::cycle);
    CHECK(reason_of(r, "cyc_c") == ExclusionReason::cycle);
    CHECK(reason_of(r, "on_top") == ExclusionReason::dependency_excluded);
}

TEST_CASE("game version, Lua API and edition", "[mods][resolver]") {
    Mods mods;
    mods.add("future_mod", "1.0.0", R"("game":">=1.0.0")")
        .add("api_new_rev", "1.0.0", R"("api":"1.3")")
        .add("api_ok", "1.0.0", R"("api":"1.2")")
        .add("api_major", "1.0.0", R"("api":"2.0")")
        .add("de_only", "1.0.0", R"("editions":["de-cd"])")
        .add("any_edition", "1.0.0", R"("editions":["any"])");
    const auto r = mods.resolve(std::nullopt, "us-cd-ceo");
    CHECK(r.load_order_ids() == Ids{"any_edition", "api_ok"});
    CHECK(reason_of(r, "api_new_rev") == ExclusionReason::incompatible_api);
    CHECK(detail_of(r, "api_new_rev") == "needs Lua API 1.3, this OpenA4 provides 1.2");
    CHECK(reason_of(r, "api_major") == ExclusionReason::incompatible_api);
    CHECK(reason_of(r, "de_only") == ExclusionReason::wrong_edition);
    CHECK(detail_of(r, "de_only") == "made for edition(s) de-cd, the installed edition is us-cd-ceo");
    CHECK(reason_of(r, "future_mod") == ExclusionReason::incompatible_game);
    CHECK(detail_of(r, "future_mod") == "needs OpenA4 >=1.0.0, this is 0.5.0");
}

TEST_CASE("excluded mods are logged at WARN with id, version, file and reason (D5)", "[mods][resolver]") {
    Mods mods;
    mods.add("logged_mod", "2.3.4", R"("dependencies":{"ghost":"*"})");
    (void)mods.resolve();
    bool logged = false;
    for (const auto& line : oa4::log::recent_lines()) {
        logged = logged || (line.find("WARN") != std::string::npos &&
                            line.find("'logged_mod' 2.3.4 (mods/logged_mod.zip) not loaded: missing dependency: "
                                      "needs 'ghost' *, which is not installed") != std::string::npos);
    }
    CHECK(logged);
}
