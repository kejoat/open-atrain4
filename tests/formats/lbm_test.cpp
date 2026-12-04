#include "oa4/formats/lbm.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;

namespace {
using Bytes = std::vector<std::uint8_t>;

void be32(Bytes& v, std::uint32_t x) {
    for (int s = 24; s >= 0; s -= 8) {
        v.push_back(static_cast<std::uint8_t>(x >> s));
    }
}
void tag(Bytes& v, const char* t) {
    v.insert(v.end(), t, t + 4);
}
void chunk(Bytes& v, const char* id, const Bytes& data) {
    tag(v, id);
    be32(v, static_cast<std::uint32_t>(data.size()));
    v.insert(v.end(), data.begin(), data.end());
    if ((data.size() & 1U) != 0) {
        v.push_back(0);
    }
}
Bytes bmhd(std::uint16_t w, std::uint16_t h, std::uint8_t planes, std::uint8_t masking, std::uint8_t compression) {
    Bytes b;
    b.insert(b.end(), {static_cast<std::uint8_t>(w >> 8U),
                       static_cast<std::uint8_t>(w),
                       static_cast<std::uint8_t>(h >> 8U),
                       static_cast<std::uint8_t>(h),
                       0,
                       0,
                       0,
                       0,
                       planes,
                       masking,
                       compression,
                       0,
                       0,
                       0,
                       1,
                       1,
                       0,
                       0,
                       0,
                       0});
    return b;
}
Bytes form(const char* type, const std::vector<std::pair<const char*, Bytes>>& chunks) {
    Bytes body;
    tag(body, type);
    for (const auto& [id, data] : chunks) {
        chunk(body, id, data);
    }
    Bytes v;
    tag(v, "FORM");
    be32(v, static_cast<std::uint32_t>(body.size()));
    v.insert(v.end(), body.begin(), body.end());
    return v;
}
// ByteRun1 encoder for tests: only literal runs of <= 128 bytes (enough to test decoding of literals); repeats are
// written by hand where needed.
Bytes literal_run(const Bytes& data) {
    Bytes out{static_cast<std::uint8_t>(data.size() - 1)};
    out.insert(out.end(), data.begin(), data.end());
    return out;
}
}  // namespace

TEST_CASE("PBM chunky, uncompressed, odd width padded", "[formats][lbm]") {
    // 3x2: rows padded to 4 bytes
    const Bytes body{1, 2, 3, 0, 4, 5, 6, 0};
    const Bytes cmap{10, 20, 30, 40, 50, 60};
    const Lbm l =
        read_lbm(MemorySource("t.lbm", form("PBM ", {{"BMHD", bmhd(3, 2, 8, 0, 0)}, {"CMAP", cmap}, {"BODY", body}})));
    CHECK(l.form_type == "PBM ");
    CHECK(l.image.pixels == Bytes{1, 2, 3, 4, 5, 6});
    CHECK(l.has_palette);
    CHECK(l.palette_entries == 2);
    CHECK(l.palette.colors[1] == Rgb{40, 50, 60});
    CHECK(l.palette.colors[2] == Rgb{0, 0, 0});
}

TEST_CASE("PBM with ByteRun1 (repeat and literal runs)", "[formats][lbm]") {
    // 4x2 = rows of 4: row 0 is "7 7 7 7" as repeat (257-253 = 4), row 1 literal 1 2 3 4
    const Bytes body{253, 7, 3, 1, 2, 3, 4, 128};
    const Lbm l = read_lbm(MemorySource("t.lbm", form("PBM ", {{"BMHD", bmhd(4, 2, 8, 0, 1)}, {"BODY", body}})));
    CHECK(l.image.pixels == Bytes{7, 7, 7, 7, 1, 2, 3, 4});
    CHECK(l.compression == 1);
    CHECK_FALSE(l.has_palette);
}

TEST_CASE("ILBM planar: 2 planes, 8x1", "[formats][lbm]") {
    // plane0 = 10101010, plane1 = 11110000 -> pixel x = bit0 | bit1<<1
    const Bytes body{0xAA, 0x00, 0xF0, 0x00};  // rows padded to 2 bytes
    const Lbm l = read_lbm(MemorySource("t.lbm", form("ILBM", {{"BMHD", bmhd(8, 1, 2, 0, 0)}, {"BODY", body}})));
    CHECK(l.image.pixels == Bytes{3, 2, 3, 2, 1, 0, 1, 0});
}

TEST_CASE("ILBM compressed with a mask plane that is skipped", "[formats][lbm]") {
    // 8x1, 1 plane + mask: plane row (2 bytes) then mask row (2 bytes), as one literal run
    const Bytes body = literal_run({0x81, 0x00, 0xFF, 0x00});
    const Lbm l = read_lbm(MemorySource("t.lbm", form("ILBM", {{"BMHD", bmhd(8, 1, 1, 1, 1)}, {"BODY", body}})));
    CHECK(l.image.pixels == Bytes{1, 0, 0, 0, 0, 0, 0, 1});
}

TEST_CASE("LBM errors", "[formats][lbm]") {
    CHECK_THROWS_WITH(read_lbm(MemorySource("x.lbm", Bytes(20, 'A'))), ContainsSubstring("FORM"));
    CHECK_THROWS_WITH(read_lbm(MemorySource("x.lbm", form("ILBM", {{"BODY", {0}}}))), ContainsSubstring("BMHD"));
    CHECK_THROWS_WITH(read_lbm(MemorySource("x.lbm", form("ILBM", {{"BMHD", bmhd(8, 1, 1, 0, 0)}}))),
                      ContainsSubstring("BODY"));
    CHECK_THROWS_WITH(read_lbm(MemorySource("x.lbm", form("ILBM", {{"BMHD", bmhd(8, 1, 1, 0, 0)}, {"BODY", {0}}}))),
                      ContainsSubstring("expected 2"));
    CHECK_THROWS_WITH(read_lbm(MemorySource("x.lbm", form("ILBM", {{"BMHD", bmhd(8, 1, 1, 0, 1)}, {"BODY", {5, 1}}}))),
                      ContainsSubstring("literal run"));
    CHECK_THROWS_WITH(read_lbm(MemorySource("x.lbm", form("ILBM", {{"BMHD", bmhd(8, 1, 1, 0, 2)}, {"BODY", {0}}}))),
                      ContainsSubstring("compression 2"));
    Bytes cut = form("PBM ", {{"BMHD", bmhd(2, 1, 8, 0, 0)}, {"BODY", {1, 2}}});
    cut.resize(cut.size() - 1);
    CHECK_THROWS_WITH(read_lbm(MemorySource("cut.lbm", cut)), ContainsSubstring("BODY"));
}
