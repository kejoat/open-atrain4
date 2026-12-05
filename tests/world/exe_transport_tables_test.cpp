// Transport tables read from the user's own unpatched German _.EXE (A4_TEST_EXE=<path>); values transport.md states.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <string>

#include "oa4/formats/byte_source.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/world/exe_tables.hpp"

namespace {

std::string test_exe() {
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

TEST_CASE("real exe transport tables (A4_TEST_EXE)", "[world][real][transport]") {
    const std::string path = test_exe();
    if (path.empty()) {
        SKIP("A4_TEST_EXE not set");
    }
    const oa4::world::GameTables exe = oa4::world::read_exe_tables(oa4::formats::FileSource(path));
    oa4::sim::transport::Tables t;
    for (const oa4::world::DgroupWindow& w : exe.transport.windows) {
        t.load(w.ds, w.bytes);
    }
    CHECK(t.fully_loaded());
    CHECK(exe.transport.train_name_template == "ZUG   00");
    CHECK(exe.transport.station_name_template == "BAHNHOF  00");
    CHECK(exe.transport.stop_name_template == "BUSSTAT. 00");
    CHECK(t.price(18) == 6000);
    CHECK(t.fare(18) == 990);
    CHECK(t.capacity(18) == 220);
    CHECK(t.speed_delay(18) == 0);
    CHECK(t.price(43) == 500);
    CHECK(t.fare(43) == 120);
    CHECK(t.capacity(43) == 50);
    CHECK(t.slot_flag(0) == 0);
    CHECK(t.slot_flag(1) == 1);
    CHECK(oa4::sim::transport::neighbour(t, 10, 10, 1) == oa4::sim::transport::Cell{9, 9});
    CHECK(oa4::sim::transport::neighbour(t, 10, 11, 5) == oa4::sim::transport::Cell{11, 12});
    CHECK(t.track_kind(0x08) == -1);
    CHECK(t.track_kind(0x40) == 1);
    CHECK(t.track_kind(0x85) == 12);
    CHECK(t.track_kind(0x89) == 13);
    CHECK(t.track_kind(0xFF) == 0);
    CHECK(t.u8(0x4B04) == 1);
    CHECK(t.u8(0x4B04 + 1) == 20);
    CHECK(t.u8(0x4B04 + 2) == 30);
    CHECK(t.u8(0x4B04 + 24) == 255);
    CHECK(t.u8(0x4872 + 2 * 3) == 0x75);
    CHECK(t.u8(0x4880 + 2 * 4) == 0x1D);
}
