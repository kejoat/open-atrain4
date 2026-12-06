// AV.DAT words of the airport planes (transport.md 4.13, saves.md 4.2): decode and encode at the original offsets.
#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "oa4/save/av_codec.hpp"

using namespace oa4;

TEST_CASE("AV: the two plane records of 24 words", "[save][planes]") {
    std::vector<std::uint8_t> bytes(save::kAvSize, 0);
    const auto put = [&bytes](std::size_t off, int v) {
        bytes[off] = static_cast<std::uint8_t>(v & 0xFF);
        bytes[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    };
    // Wien's map file: a plane cruising far beyond the map (positions wrap) and one away (phase 4) after its climb-out.
    const std::vector<int> a{1, 7,  5,   0,  5512, -10696, 15,  5511, -10695, 15,  107, 114,
                             3, 92, 143, 15, 5,    109,    110, 92,   143,    833, 0,   0};
    const std::vector<int> b{1, 7,  4,   241, 129, 72,  15,  128, 73,  15, 107, 115,
                             3, 93, 143, 14,  6,   109, 111, 93,  144, 77, 0,   0};
    for (std::size_t k = 0; k < a.size(); ++k) {
        put(0x192C + 2 * k, a[k]);
        put(0x195C + 2 * k, b[k]);
    }
    save::AvImage img = save::decode_av(bytes);
    const sim::PlaneRecord& p = img.state.planes.records[0];
    CHECK((p.active == 1 && p.dir == 7 && p.phase == 5 && p.counter == 0));
    CHECK((p.pos == sim::PlaneCell{5512, -10696, 15} && p.prev == sim::PlaneCell{5511, -10695, 15}));
    CHECK((p.home_x == 107 && p.home_y == 114 && p.ground == 3 && p.entry == sim::PlaneCell{92, 143, 15}));
    CHECK((p.approach == 5 && p.liftoff_x == 109 && p.liftoff_y == 110 && p.descent_x == 92 && p.descent_y == 143));
    CHECK(p.steps == 833);
    const sim::PlaneRecord& q = img.state.planes.records[1];
    CHECK((q.phase == 4 && q.counter == 241 && q.pos == sim::PlaneCell{129, 72, 15} && q.approach == 6));
    CHECK(img.state.planes.countdown == 0);  // not saved
    CHECK(save::encode_av(img, save::AvWriteMode::preserve) == bytes);
    img.state.planes.records[1].steps = -2;
    img.state.planes.records[0].spare[1] = 0x1234;
    const std::vector<std::uint8_t> out = save::encode_av(img, save::AvWriteMode::preserve);
    CHECK((out[0x195C + 0x2A] == 0xFE && out[0x195C + 0x2B] == 0xFF));
    CHECK((out[0x192C + 0x2E] == 0x34 && out[0x192C + 0x2F] == 0x12));
}
