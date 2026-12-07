// The embedded app icon (issue #153): decodes to 128x128 RGBA, the corners outside the rounded frame are transparent
// and the middle is opaque.
#include "oa4/app/app_icon.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>

TEST_CASE("app icon: embedded PNG decodes to a 128x128 picture with transparent corners", "[app][icon]") {
    const oa4::render::Rgba32Image icon = oa4::app::app_icon();
    REQUIRE(icon.size.w == 128);
    REQUIRE(icon.size.h == 128);
    REQUIRE(icon.bytes.size() == std::size_t{128} * 128 * 4);
    const auto alpha = [&icon](int x, int y) {
        return icon.bytes[(static_cast<std::size_t>(y) * 128 + static_cast<std::size_t>(x)) * 4 + 3];
    };
    CHECK(alpha(0, 0) == 0);
    CHECK(alpha(127, 0) == 0);
    CHECK(alpha(0, 127) == 0);
    CHECK(alpha(127, 127) == 0);
    CHECK(alpha(64, 64) == 255);
    CHECK(alpha(0, 64) == 255);  // the frame's straight sides reach the border
}
