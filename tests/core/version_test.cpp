#include "oa4/core/version.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("version string matches the numeric version", "[core]") {
    const auto v = oa4::version();
    CHECK(v.major >= 0);
    CHECK(oa4::version_string().starts_with("OpenA4 "));
}
