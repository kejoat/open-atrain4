// AV.DAT words of the port ships (transport.md 4.12, saves.md 4.2): decode and encode at the original offsets.
#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "oa4/save/av_codec.hpp"

using namespace oa4;

TEST_CASE("AV: the 20 ship state words and the five ship records", "[save][ships]") {
    std::vector<std::uint8_t> bytes(save::kAvSize, 0);
    const auto put = [&bytes](std::size_t off, int v) {
        bytes[off] = static_cast<std::uint8_t>(v & 0xFF);
        bytes[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    };
    // A ship at its dock (phase 3, heading 1, 20 hours there) and the record of a second port, invented values.
    const std::vector<int> state{3, 4, 76, 1, 0, 20, 3, 75, 4, 77, 4, 76, 4, 77, 3, 75, 1, 0, 0, 0};
    for (std::size_t k = 0; k < state.size(); ++k) {
        put(0x198C + 2 * k, state[k]);
    }
    const std::vector<int> rec{1, 4, 76, 3, 3, 78, 5, -1, 71, 1};
    for (std::size_t k = 0; k < rec.size(); ++k) {
        put(0x19B4 + 0x14 + 2 * k, rec[k]);
    }
    save::AvImage img = save::decode_av(bytes);
    const sim::Ships& s = img.state.ships;
    CHECK((s.phase == 3 && s.mid == sim::ShipCell{4, 76} && s.dir == 1 && s.cargo == 0 && s.hours == 20));
    CHECK((s.head == sim::ShipCell{3, 75} && s.tail == sim::ShipCell{4, 77} && s.prev_tail == sim::ShipCell{3, 75}));
    CHECK(s.current == 1);
    CHECK(s.records[0] == sim::ShipRecord{.cargo = 0});
    const sim::ShipRecord& r = s.records[1];
    CHECK((r.active == 1 && r.dock == sim::ShipCell{4, 76} && r.dir == 3 && r.entry == sim::ShipCell{3, 78}));
    CHECK((r.in_dir == 5 && r.edge == sim::ShipCell{-1, 71} && r.cargo == 1));
    CHECK(save::encode_av(img, save::AvWriteMode::preserve) == bytes);
    img.state.ships.phase = -1;
    img.state.ships.records[4].edge.y = 129;
    const std::vector<std::uint8_t> out = save::encode_av(img, save::AvWriteMode::preserve);
    CHECK((out[0x198C] == 0xFF && out[0x198D] == 0xFF));
    CHECK((out[0x19B4 + 4 * 0x14 + 0x10] == 129 && out[0x19B4 + 4 * 0x14 + 0x11] == 0));
}
