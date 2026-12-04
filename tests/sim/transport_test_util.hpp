#pragma once
// Synthetic transport fixture: tables with the values the spec states (directions, track kinds) plus invented route
// entries, model data and profiles; a straight line of rail along direction 5 with up to two stations.

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>

#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::test {

namespace tr = oa4::sim::transport;

inline constexpr std::uint8_t kRail = 0x40;       // kind 1, axis 1/5
inline constexpr std::uint8_t kRailAxis3 = 0x41;  // kind 1, axis 3/7
inline constexpr std::uint8_t kSlope = 0x70;      // kind 4, climbing in direction 5
inline constexpr std::uint8_t kStationPiece = 0x80;
inline constexpr std::uint8_t kRoad = 0x8C;
inline constexpr std::uint8_t kCrossingOpen = 0x85;
inline constexpr std::uint8_t kCrossingClosed = 0x89;
inline constexpr std::uint8_t kPortalPiece = 0x08;
inline constexpr unsigned kTrainModel = 18;  // price 6000, fare 990, capacity 220 (transport.md 2.3 example)
inline constexpr unsigned kFreightModel = 33;
inline constexpr unsigned kBusModel = 43;  // price 500, fare 120, capacity 50

inline int synthetic_kind(unsigned s) {
    if ((s >= 0x40 && s <= 0x43) || (s >= 0x48 && s <= 0x5F)) {
        return 1;
    }
    if ((s >= 0x60 && s <= 0x63) || (s >= 0x68 && s <= 0x6F)) {
        return 2;
    }
    if (s >= 0x64 && s <= 0x67) {
        return 3;
    }
    if (s >= 0x70 && s <= 0x73) {
        return 4;
    }
    if (s == 0x45 || s == 0x47) {
        return 5;
    }
    if (s >= 0x8C && s <= 0x92) {
        return 6;
    }
    if (s >= 0x78 && s <= 0x7B) {
        return 7;
    }
    if (s >= 0x74 && s <= 0x77) {
        return 8;
    }
    if (s >= 0x7C && s <= 0x7F) {
        return 9;
    }
    if (s == 0x80 || s == 0x81) {
        return 10;
    }
    if (s == 0x82 || s == 0x83) {
        return 11;
    }
    if (s == 0x85 || s == 0x87) {
        return 12;
    }
    if (s == 0x89 || s == 0x8B) {
        return 13;
    }
    if (s == 0x08) {
        return -1;
    }
    return 0;
}

inline tr::Tables make_tables() {
    tr::Tables t;
    constexpr std::array<int, 8> kDxEven{0, -1, -1, -1, 0, 0, 1, 0};
    constexpr std::array<int, 8> kDxOdd{0, 0, -1, 0, 0, 1, 1, 1};
    constexpr std::array<int, 8> kDy{-2, -1, 0, 1, 2, 1, 0, -1};
    for (unsigned d = 0; d < 8; ++d) {
        t.set_u16(0x02A2 + 2 * d, static_cast<std::uint16_t>(kDxEven[d]));
        t.set_u16(0x02A2 + 2 * (9 + d), static_cast<std::uint16_t>(kDxOdd[d]));
        t.set_u16(0x02C6 + 2 * d, static_cast<std::uint16_t>(kDy[d]));
    }
    for (unsigned s = 0; s < 256; ++s) {
        t.set_u8(0x1D32 + s, static_cast<std::uint8_t>(synthetic_kind(s)));
    }
    for (std::uint32_t a = 0x39D8; a < 0x3B40; ++a) {
        t.set_u8(a, 0xFF);  // every route entry "no connection"
    }
    const auto axis = [&t](std::uint32_t base, int d1, int d2) {
        t.set_u8(base + static_cast<std::uint32_t>(d1), static_cast<std::uint8_t>(d1));
        t.set_u8(base + static_cast<std::uint32_t>(d2), static_cast<std::uint8_t>(d2));
    };
    axis(0x37D8 + 8 * kRail, 1, 5);
    axis(0x37D8 + 8 * kRailAxis3, 3, 7);
    axis(0x35F8 + 8 * kStationPiece, 1, 5);
    axis(0x3688 + 8 * kRoad, 1, 5);
    axis(0x3AD8, 1, 5);                       // slope pieces 0x70/0x71
    axis(0x3B20, 1, 5);                       // open crossings 0x84/0x85
    axis(0x3B30, 1, 5);                       // closed crossings 0x88/0x89
    t.set_u8(0x495E + 4 * kSlope + 0, 0xFF);  // directions 0, 1: descending
    t.set_u8(0x495E + 4 * kSlope + 2, 1);     // directions 4, 5: climbing
    for (unsigned d = 0; d <= 24; ++d) {
        t.set_u8(0x4B04 + d, static_cast<std::uint8_t>(d == 0 ? 1 : std::min(255U, 10 + 10 * d)));
    }
    for (unsigned h = 0; h < 24; ++h) {
        t.set_u8(0x395E + h, 100);
        t.set_u8(0x3976 + h, 50);
    }
    const auto model = [&t](unsigned m, std::uint16_t price, std::uint16_t fare, std::uint8_t cap, std::uint8_t delay) {
        t.set_u16(0x00EA + 2 * m, price);
        t.set_u16(0x0158 + 2 * m, fare);
        t.set_u8(0x01C6 + m, cap);
        t.set_u8(0x007A + m, delay);
    };
    model(kTrainModel, 6000, 990, 220, 0);
    model(kFreightModel, 8000, 500, 0, 1);
    model(kBusModel, 500, 120, 50, 0);
    for (unsigned s = 1; s < 30; ++s) {
        t.set_u8(0x00B2 + s, 1);
    }
    const std::array<std::array<std::uint8_t, 2>, 7> stages{
        {{0, 0}, {1, 0}, {0, 0}, {0x75, 0}, {0x75, 0x1D}, {0x75, 0}, {0x01, 0}}};
    for (unsigned s = 0; s < stages.size(); ++s) {
        t.set_u8(0x4872 + 2 * s, stages[s][0]);
        t.set_u8(0x4880 + 2 * s, stages[s][1]);
    }
    return t;
}

// c[0..11]: cells from (20, 20) along direction 5; rail at level 3 on c[2..9].
struct Line {
    tr::Network net;
    std::array<tr::Cell, 12> c{};
    GameState state;

    Line() {
        net.tables = make_tables();
        net.map.recount();
        net.city.a.fill(0xFF);
        net.city.b.fill(0xFF);
        net.city.size_class = 4;
        c[0] = {.x = 20, .y = 20};
        for (std::size_t i = 1; i < c.size(); ++i) {
            c[i] = tr::neighbour(net.tables, c[i - 1].x, c[i - 1].y, 5);
        }
        for (std::size_t i = 2; i <= 9; ++i) {
            lay(i, kRail);
        }
        state.hour = 10;
        state.cash = 1'000'000;
    }
    void lay(std::size_t i, std::uint8_t piece, int level = 3) {
        (void)net.map.set_track_sprite(c[i].x, c[i].y, level, piece);
    }

    // Station i with anchor c[anchor], orientation 5, level 3, default schedule 0xEE.
    void station(std::size_t i, std::size_t anchor, std::uint8_t track_a = 0x01, std::uint8_t track_b = 0) {
        tr::StopTable& s = net.stations;
        s.set_byte(i, tr::kStopX, static_cast<std::uint8_t>(c[anchor].x));
        s.set_byte(i, tr::kStopY, static_cast<std::uint8_t>(c[anchor].y));
        s.set_byte(i, tr::kStopLevel, 3);
        s.set_byte(i, tr::kStopKind, 5);
        for (std::size_t k = 0; k < 16; ++k) {
            s.set_byte(i, tr::kStopNibbles + k, 0xEE);
        }
        s.set_byte(i, tr::kStationTrack, track_a);
        s.set_byte(i, tr::kStationTrack + 1, track_b);
    }

    // Vehicle on the map: head at c[cells[0]], all cars travelling in direction d.
    tr::Vehicle& vehicle(unsigned slot, unsigned model, std::initializer_list<std::size_t> cells, int d = 5) {
        tr::Vehicle& v = net.vehicles[slot];
        v = tr::Vehicle{};
        v.flags = tr::kFlagOnMap | (tr::is_freight_model(model) ? tr::kFlagFreight : 0);
        v.model = static_cast<std::uint8_t>(model);
        v.cars_n = static_cast<std::uint8_t>(cells.size());
        v.state = 2;
        std::size_t j = 0;
        for (const std::size_t i : cells) {
            v.cars[j++] = {.x = static_cast<std::uint8_t>(c[i].x), .y = static_cast<std::uint8_t>(c[i].y), .level = 3};
        }
        v.dirs.fill(static_cast<std::uint8_t>(d));
        return v;
    }
    void step(unsigned slot = 0) { tr::vehicle_step(net, state, slot); }
    [[nodiscard]] bool head_at(unsigned slot, std::size_t i) const {
        return net.vehicles[slot].cars[0].x == c[i].x && net.vehicles[slot].cars[0].y == c[i].y;
    }
};

}  // namespace oa4::sim::test
