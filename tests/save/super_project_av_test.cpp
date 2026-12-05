// AV.DAT words of the Super Projects (super-projects.md 2, saves.md 4.2): decode and encode at the original offsets.
#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "oa4/save/av_codec.hpp"

using namespace oa4;

TEST_CASE("AV: the 24 Super Project words", "[save][project]") {
    std::vector<std::uint8_t> bytes(save::kAvSize, 0);
    const auto put = [&bytes](std::size_t off, int v) {
        bytes[off] = static_cast<std::uint8_t>(v & 0xFF);
        bytes[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    };
    // HGV as the Berlin map file ships it: state 0, flag 0, L -1, P (15, 0), H (15, 6), lines 60, 450, 2400, 2730, 558.
    put(0x12CA, 0);
    put(0x12CC, 0);
    put(0x12CE, -1);
    put(0x12D0, 15);
    put(0x12D2, 0);
    put(0x12D4, 15);
    put(0x12D6, 6);
    put(0x12F6, 60);
    put(0x12D8, 450);
    put(0x12DA, 2400);
    put(0x12DC, 2730);
    put(0x12DE, 558);
    put(0x12E0, 2);  // Schwebebahn finished
    put(0x12E4, 4);
    put(0x12F8, -5);
    put(0x12F4, 7);
    save::AvImage img = save::decode_av(bytes);
    const sim::SuperProject& h = img.state.super_projects[0];
    CHECK((h.state == 0 && h.level == -1 && h.px == 15 && h.hy == 6));
    CHECK(h.lines == std::array<std::int16_t, 5>{60, 450, 2400, 2730, 558});
    const sim::SuperProject& s = img.state.super_projects[1];
    CHECK((s.state == 2 && s.level == 4 && s.lines[0] == -5 && s.lines[4] == 7));
    CHECK(save::encode_av(img, save::AvWriteMode::preserve) == bytes);
    img.state.super_projects[1].hx = 127;
    img.state.super_projects[1].lines[1] = 1234;
    const std::vector<std::uint8_t> out = save::encode_av(img, save::AvWriteMode::preserve);
    CHECK((out[0x12EA] == 127 && out[0x12EB] == 0));
    CHECK((out[0x12EE] == (1234 & 0xFF) && out[0x12EF] == (1234 >> 8)));
}
