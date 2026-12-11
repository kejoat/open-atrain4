// Display effect keys of openA4.json (#406): off by default, stored and read back, bad values ignored.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>

#include "../test_tmp.hpp"
#include "oa4/app/user_data.hpp"

namespace {
namespace fs = std::filesystem;
using namespace oa4;
}  // namespace

TEST_CASE("display effect settings: off by default, round trip", "[app][settings][i406]") {
    const fs::path dir = oa4::test::unique_root("i406-settings");
    fs::create_directories(dir);
    bool found = false;
    const app::Settings none = app::load_settings(dir / "none.json", found);
    CHECK_FALSE(none.display_effect.requests_effect());
    CHECK(none.display_effect.preset == "off");

    app::Settings s;
    s.display_effect.preset = "crt-curved";
    s.display_effect.strength = 70;
    s.display_effect.scanlines = 35;
    s.display_effect.budget_ms = 0;
    std::string error;
    REQUIRE(app::save_settings(dir / "openA4.json", s, &error));
    const app::Settings back = app::load_settings(dir / "openA4.json", found);
    CHECK(back.display_effect == s.display_effect);
    CHECK_FALSE(back.display_effect.mask.has_value());
}

TEST_CASE("display effect settings: bad values fall back to off", "[app][settings][i406]") {
    const fs::path dir = oa4::test::unique_root("i406-bad");
    fs::create_directories(dir);
    {
        std::ofstream out(dir / "openA4.json");
        out << R"({"display_effect":"neon","display_effect_strength":500,"display_scanlines":-3,"display_mask":40})";
    }
    bool found = false;
    const app::Settings s = app::load_settings(dir / "openA4.json", found);
    CHECK(found);
    CHECK(s.display_effect.preset == "off");
    CHECK(s.display_effect.strength == 100);
    CHECK_FALSE(s.display_effect.scanlines.has_value());
    CHECK(s.display_effect.mask == 40);
}
