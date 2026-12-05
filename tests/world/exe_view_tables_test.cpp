// The half-size, 180 degree and satellite tables read from the user's own unpatched German _.EXE
// (A4_TEST_EXE=<path>); skipped without it. Expected values are the ones maps.md states.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <string>

#include "oa4/formats/byte_source.hpp"
#include "oa4/world/exe_tables.hpp"

using namespace oa4::world;

TEST_CASE("real exe: satellite and view-mode tables (A4_TEST_EXE)", "[world][real]") {
    std::string path;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, "A4_TEST_EXE") == 0 && raw != nullptr) {
        path = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv("A4_TEST_EXE")) {  // NOLINT(concurrency-mt-unsafe)
        path = v;
    }
#endif
    if (path.empty()) {
        SKIP("A4_TEST_EXE not set");
    }
    const GameTables t = read_exe_tables(oa4::formats::FileSource(path));
    CHECK(t.satellite.panel_width == std::array<std::uint8_t, 3>{48, 96, 160});
    CHECK(t.satellite.thumb_step == std::array<std::uint8_t, 3>{12, 4, 2});
    CHECK(t.satellite.thumb_left == std::array<std::uint8_t, 3>{1, 7, 31});
    CHECK(t.satellite.thumb_right == std::array<std::uint8_t, 3>{3, 7, 31});
    CHECK(t.satellite.colour[0x34] == 0xD3);  // water
    CHECK(t.satellite.colour[0x35] == 0xD3);
    CHECK(t.satellite.colour[0] == 0x94);  // grass
    CHECK(t.satellite.colour[2] == 0x94);
    CHECK(t.view.season_shift == 4);  // the mesh option's start value
}
