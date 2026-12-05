#include "oa4/mods/semver.hpp"

#include <catch2/catch_test_macros.hpp>
#include <iterator>

using oa4::mods::parse_semver;
using oa4::mods::VersionRange;

namespace {
// Plain int: Catch2 cannot decompose std::strong_ordering against a literal 0 on MSVC.
int order(const oa4::mods::Semver& a, const oa4::mods::Semver& b) {
    const auto c = oa4::mods::compare_versions(a, b);
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
}
oa4::mods::Semver v(std::string_view text) {
    const auto parsed = parse_semver(text);
    REQUIRE(parsed.has_value());
    return *parsed;
}
bool in_range(std::string_view range, std::string_view version) {
    const auto r = VersionRange::parse(range);
    REQUIRE(r.has_value());
    return r->contains(v(version));
}
}  // namespace

TEST_CASE("semver parsing accepts the documented form", "[mods][semver]") {
    CHECK(v("0.0.0").to_string() == "0.0.0");
    CHECK(v("1.20.300").minor == 20);
    CHECK(v("1.2.3-beta.1").prerelease == "beta.1");
    CHECK(v("999999999.0.0").major == 999999999U);
    CHECK(v("1.0.0--").prerelease == "-");
}

TEST_CASE("semver parsing rejects everything else", "[mods][semver]") {
    for (const char* bad : {"", "1", "1.0", "1.0.0.0", "01.0.0", "1.00.0", "1.0.00", "v1.0.0", "1.0.0+meta", "1.0.0-",
                            "1.0.0-a_b", "1.0.0 ", " 1.0.0", "1.0.-1", "1.a.0", "1234567890.0.0", "1..0", "-1.0.0"}) {
        CAPTURE(bad);
        CHECK_FALSE(parse_semver(bad).has_value());
    }
}

TEST_CASE("semver precedence", "[mods][semver]") {
    CHECK(order(v("1.0.0"), v("1.0.0")) == 0);
    CHECK(order(v("1.0.0"), v("2.0.0")) < 0);
    CHECK(order(v("1.10.0"), v("1.9.0")) > 0);
    CHECK(order(v("1.0.10"), v("1.0.9")) > 0);
    // semver.org 2.0.0 section 11 example chain
    const char* chain[] = {"1.0.0-alpha",  "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta",
                           "1.0.0-beta.2", "1.0.0-beta.11", "1.0.0-rc.1",       "1.0.0"};
    for (std::size_t i = 0; i + 1 < std::size(chain); ++i) {
        CAPTURE(chain[i], chain[i + 1]);
        CHECK(order(v(chain[i]), v(chain[i + 1])) < 0);
        CHECK(order(v(chain[i + 1]), v(chain[i])) > 0);
    }
}

TEST_CASE("range parsing", "[mods][semver]") {
    for (const char* good : {"*", "1.2.3", "^1.2.3", "~1.2.3", "=1.2.3", ">1.2.3", "<1.2.3", ">=1.2.3", "<=1.2.3",
                             ">=1.0.0 <2.0.0", ">0.0.0 <=9.9.9 =1.0.0", "^0.0.0"}) {
        CAPTURE(good);
        CHECK(VersionRange::parse(good).has_value());
    }
    for (const char* bad : {"",
                            "**",
                            "1.x",
                            "1.2",
                            "^1.2",
                            "~1",
                            "^^1.2.3",
                            "^ 1.2.3",
                            ">= 1.2.3",
                            ">=1.2.3  <2.0.0",
                            ">=1.2.3 ",
                            " >=1.2.3",
                            ">=1.2.3 || <1.0.0",
                            "^1.2.3 <2.0.0",
                            ">=",
                            "=>1.2.3",
                            "!1.2.3",
                            "1.2.3 - 2.0.0",
                            "^1.2.3-beta",
                            "latest",
                            "01.2.3"}) {
        CAPTURE(bad);
        CHECK_FALSE(VersionRange::parse(bad).has_value());
    }
    CHECK(VersionRange::parse("*")->any());
    CHECK(VersionRange::parse(">=1.0.0 <2.0.0")->comparators().size() == 2);
}

TEST_CASE("range matching", "[mods][semver]") {
    CHECK(in_range("*", "0.0.1"));
    CHECK(in_range("*", "5.0.0-rc.1"));
    CHECK(in_range("1.2.3", "1.2.3"));
    CHECK_FALSE(in_range("1.2.3", "1.2.4"));
    CHECK(in_range("=1.2.3", "1.2.3"));

    CHECK(in_range("^1.2.3", "1.2.3"));
    CHECK(in_range("^1.2.3", "1.99.0"));
    CHECK_FALSE(in_range("^1.2.3", "1.2.2"));
    CHECK_FALSE(in_range("^1.2.3", "2.0.0"));
    CHECK(in_range("^0.2.3", "0.2.9"));
    CHECK_FALSE(in_range("^0.2.3", "0.3.0"));
    CHECK(in_range("^0.0.3", "0.0.3"));
    CHECK_FALSE(in_range("^0.0.3", "0.0.4"));
    CHECK(in_range("^0.0.0", "0.0.0"));
    CHECK_FALSE(in_range("^0.0.0", "0.0.1"));

    CHECK(in_range("~1.2.3", "1.2.99"));
    CHECK_FALSE(in_range("~1.2.3", "1.3.0"));
    CHECK_FALSE(in_range("~1.2.3", "1.2.2"));

    CHECK(in_range(">=1.0.0 <2.0.0", "1.0.0"));
    CHECK(in_range(">=1.0.0 <2.0.0", "1.9.9"));
    CHECK_FALSE(in_range(">=1.0.0 <2.0.0", "2.0.0"));
    CHECK_FALSE(in_range(">=1.0.0 <2.0.0", "0.9.9"));
    CHECK(in_range(">1.0.0", "1.0.1"));
    CHECK_FALSE(in_range(">1.0.0", "1.0.0"));
    CHECK(in_range("<=1.0.0", "1.0.0"));
    CHECK_FALSE(in_range("<=1.0.0", "1.0.1"));
    CHECK_FALSE(in_range(">=2.0.0 <1.0.0", "1.5.0"));  // empty range matches nothing

    // The prerelease tag is ignored in range checks (documented in semver.hpp).
    CHECK(in_range("^1.2.0", "1.3.0-beta"));
    CHECK_FALSE(in_range("^1.2.0", "2.0.0-beta"));
    CHECK(in_range(">=1.0.0", "1.0.0-alpha"));
}

TEST_CASE("range stays valid at the largest supported numbers", "[mods][semver]") {
    CHECK(in_range("^999999999.0.0", "999999999.5.0"));
    CHECK(in_range("~999999999.999999999.0", "999999999.999999999.5"));
}
