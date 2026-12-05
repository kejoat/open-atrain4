// City/market tables read from the user's own unpatched German _.EXE (A4_TEST_EXE=<path>); values the spec states.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <string>

#include "oa4/formats/byte_source.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/world/exe_tables.hpp"

namespace {

std::string test_exe_path() {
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
    return path;
}

}  // namespace

TEST_CASE("real exe city tables (A4_TEST_EXE)", "[world][real][city]") {
    const std::string path = test_exe_path();
    if (path.empty()) {
        SKIP("A4_TEST_EXE not set");
    }
    const oa4::world::GameTables exe = oa4::world::read_exe_tables(oa4::formats::FileSource(path));
    oa4::sim::city::CityTables t;
    for (const oa4::world::DgroupWindow& w : exe.city_windows) {
        t.load(w.ds, w.bytes);
    }
    CHECK(t.fully_loaded());
    // Growth types T (city-and-market.md 1.4).
    const std::array<std::uint8_t, 8> types{0xB3, 0x00, 0xBD, 0xBC, 0x98, 0x9D, 0xFE, 0xFF};
    for (unsigned j = 0; j < types.size(); ++j) {
        CHECK(t.growth_type(j) == types[j]);
    }
    CHECK(t.track_kind(0x40) == 1);  // same table as transport (transport.md 3.1)
}
