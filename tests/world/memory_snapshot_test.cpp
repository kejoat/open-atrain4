#include "oa4/world/memory_snapshot.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::world;

namespace {

constexpr std::size_t kDgroup = 0x65E70;  // DGROUP of the German CD build under DOSBox (load segment 0x1A3)
constexpr std::size_t kHigh = 0xA0000;

MapFiles test_files() {
    MapFiles f;
    f.mb.assign(16384, 0);
    f.mr.assign(32768, 0);
    f.mh.assign(16384, 12);
    f.ma.assign(16384, 0);
    f.db.assign(8192, 0xFF);
    f.dr.assign(12288, 0xFF);
    f.dc.assign(3072, 0);
    f.av.assign(7168, 0);
    for (std::size_t i = 0; i < f.mb.size(); ++i) {
        f.mb[i] = static_cast<std::uint8_t>(i % 7);
    }
    return f;
}

struct Memory {
    std::vector<std::uint8_t> low = std::vector<std::uint8_t>(kHigh, 0);
    std::vector<std::uint8_t> high = std::vector<std::uint8_t>(0x110000 - kHigh, 0);

    void put(std::size_t linear, const std::vector<std::uint8_t>& bytes) {
        std::vector<std::uint8_t>& m = linear >= kHigh ? high : low;
        const std::size_t off = linear >= kHigh ? linear - kHigh : linear;
        std::copy(bytes.begin(), bytes.end(), m.begin() + static_cast<std::ptrdiff_t>(off));
    }
    // Ghidra segment:offset with the load segment of kDgroup.
    static std::size_t ghidra(std::size_t seg, std::size_t off) {
        return (seg - 0x1000 + kDgroup / 16 - 0x6444) * 16 + off;
    }
    void far_pointer(std::size_t off, std::uint16_t segment) {
        put(ghidra(0x5C31, off),
            {0, 0, static_cast<std::uint8_t>(segment & 0xFFU), static_cast<std::uint8_t>(segment >> 8U)});
    }
};

// The layout the game uses at the Berlin start (saves.md 3): MB E000, MR E400, MH EC00, the rest in segment 5c31.
Memory memory_with(const MapFiles& f) {
    Memory m;
    m.far_pointer(0xD71C, 0xE000);
    m.far_pointer(0x9718, 0xE400);
    m.far_pointer(0xD720, 0xEC00);
    m.put(0xE0000, f.mb);
    m.put(0xE4000, f.mr);
    m.put(0xEC000, f.mh);
    m.put(Memory::ghidra(0x5C31, 0x971C), f.ma);
    m.put(Memory::ghidra(0x5C31, 0x1D46), f.db);
    m.put(Memory::ghidra(0x5C31, 0x4946), f.dr);
    return m;
}

}  // namespace

TEST_CASE("memory snapshot: addresses of DGROUP, Ghidra segments and far pointers", "[world][snapshot]") {
    Memory m;
    m.put(kDgroup + 0x0E94, {0x22, 0x00});
    m.far_pointer(0xD71C, 0xE000);
    const MemorySnapshot snap(std::move(m.low), std::move(m.high), kDgroup, "test");
    CHECK(snap.ds_word(0x0E94) == 0x22);
    CHECK(snap.ghidra(0x7444, 0) == kDgroup);  // DGROUP: image segment 0x6444, Ghidra loads the image at 0x1000
    CHECK(snap.far_pointer(0x5C31, 0xD71C) == 0xE0000);
    CHECK_THROWS_WITH(snap.bytes(0x10FFF0, 32), ContainsSubstring("outside the snapshot"));
    CHECK_THROWS_AS(MemorySnapshot({}, {}, 0x65E71, "odd"), oa4::formats::FormatError);
}

TEST_CASE("memory snapshot: runtime layers replace the file layers", "[world][snapshot]") {
    const MapFiles files = test_files();
    MapFiles changed = files;
    changed.mb[100] = 0x3B;  // a building the game placed
    changed.mh[5] = 13;      // terrain work
    changed.db[16 * 2 + 3] = 0x10;
    Memory m = memory_with(changed);
    m.put(Memory::ghidra(0x5C31, 0x8A18), {1, 2, 40, 41, 3});  // vehicle record 0
    const MemorySnapshot snap(std::move(m.low), std::move(m.high), kDgroup, "test");
    std::vector<SnapshotLayerReport> report;
    const MapFiles out = snapshot_map_files(files, snap, true, &report);
    CHECK(out.mb == changed.mb);
    CHECK(out.mh == changed.mh);
    CHECK(out.db == changed.db);
    REQUIRE(out.at.size() == kVehicleSlots * kVehicleRecordSize);
    CHECK(out.at[2] == 40);
    REQUIRE(report.size() == 7);
    CHECK(report[0].layer == "MB");
    CHECK(report[0].differing == 1);
    CHECK(report[2].layer == "MH");
    CHECK(report[2].differing == 1);
}

TEST_CASE("memory snapshot: a page frame holding other EMS pages is refused", "[world][snapshot]") {
    // The finding of M9.13: snapshots taken while the game draws or loads hold sprite or picture pages at E000.
    const MapFiles files = test_files();
    Memory m = memory_with(files);
    std::vector<std::uint8_t> other(16384);
    for (std::size_t i = 0; i < other.size(); ++i) {
        other[i] = static_cast<std::uint8_t>(0x80 + i % 61);
    }
    m.put(0xE0000, other);  // MB's page replaced
    const MemorySnapshot snap(std::move(m.low), std::move(m.high), kDgroup, "snapA2");
    CHECK_THROWS_WITH(
        snapshot_map_files(files, snap, true),
        ContainsSubstring("MB at 0xe0000 differs from the map file in") && ContainsSubstring("tick gate"));
    // Without the check the page is taken as it is (for maps that really changed that much).
    const MapFiles out = snapshot_map_files(files, snap, false);
    CHECK(out.mb == other);
}
