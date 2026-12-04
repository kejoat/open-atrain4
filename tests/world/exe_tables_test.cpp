#include "oa4/world/exe_tables.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdlib>
#include <iostream>

#include "oa4/formats/error.hpp"
#include "oa4/world/sprite_resolver.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::world;

TEST_CASE("exe tables reject foreign files", "[world][exe]") {
    std::vector<std::uint8_t> not_exe(100, 0);
    CHECK_THROWS_WITH(read_exe_tables(not_exe, "x.exe"), ContainsSubstring("x.exe: not a DOS executable"));
    std::vector<std::uint8_t> other(1000, 0);
    other[0] = 'M';
    other[1] = 'Z';
    CHECK_THROWS_WITH(read_exe_tables(other, "x.exe"), ContainsSubstring("unknown _.EXE build (size 1000, SHA-256 "));
}

// Optional check against the user's own unpatched German _.EXE: A4_TEST_EXE=<path>.
TEST_CASE("real exe tables (A4_TEST_EXE)", "[world][real]") {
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
    for (const std::uint16_t m : t.modes) {
        CHECK(m <= 2);
    }
    CHECK(!t.pieces.empty());
    const SpriteResolver r(t, {});  // validates the footprints against the piece table
    CHECK(r.variant(0x31, 3, 3, 0, 0) >= 0x30);
}
