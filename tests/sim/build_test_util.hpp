#pragma once
// Synthetic construction fixture for the command and construction tests: the transport test tables plus the tables
// the construction rules read (transport.md 3.8.2-3.8.4a), filled with the values the spec names where it names them
// (direction sets of 0x40, 0x41, 0x48, 0x50, 0x8C, 0x8E, 0x8F, drag pieces, station directions, stages, removal masks)
// and invented but consistent values elsewhere (the other sets, templates, land classes, route entries). The map is
// flat ground at level 3 (sprite 0 on top of soil 0x36), with a low valley (ground level 1, water) for bridges.

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/rng.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/network.hpp"
#include "transport_test_util.hpp"

namespace oa4::sim::test {

// Direction set of rail piece index i (0x40 + i) and road index 32..38 (0x8C ..).
inline std::array<int, 3> direction_set(int i) {
    std::array<int, 3> v{-1, -1, -1};
    auto set = [&v](std::initializer_list<int> dirs) {
        std::array<int, 3> s{-1, -1, -1};
        std::size_t k = 3 - dirs.size();
        for (const int d : dirs) {
            s[k++] = d & 7;
        }
        std::sort(s.begin(), s.end());
        v = s;
    };
    if (i >= 0 && i < 8) {
        set({i & 3, (i & 3) + 4});  // straights 0x40..0x43 and the half pieces 0x44..0x47 (0x45 / 0x47: kind 5)
    } else if (i >= 8 && i < 16) {
        set({i - 8, i - 8 + 5});  // curves 0x48..0x4F: 0x48 = {0, 5}
    } else if (i >= 16 && i < 32) {
        const int s = (i - 16) / 4;  // switches 0x50..0x5F: a straight plus one adjacent branch; 0x50 = {0, 4, 5}
        const std::array<int, 4> branch{s + 5, s + 3, s + 1, s + 7};
        set({s, s + 4, branch[static_cast<std::size_t>((i - 16) % 4)]});
    } else if (i >= 32 && i <= 38) {
        static constexpr std::array<std::array<int, 3>, 7> kRoadSets{
            {{-1, 1, 5}, {-1, 3, 7}, {1, 3, 5}, {-1, 3, 5}, {-1, 5, 7}, {-1, 1, 7}, {-1, 1, 3}}};
        v = kRoadSets[static_cast<std::size_t>(i - 32)];
    }
    return v;
}

inline bool set_contains(const std::array<int, 3>& s, int d) {
    return std::find(s.begin(), s.end(), d & 7) != s.end();
}

inline tr::Tables make_build_tables() {
    tr::Tables t = make_tables();
    // Land classes (DS:0x1C32, 3.8.2b).
    for (unsigned s = 0; s < 256; ++s) {
        std::uint8_t c = 0;
        if (s <= 3) {
            c = 0x80;
        } else if (s == 0x34 || s == 0x35) {
            c = 0x81;
        } else if (s == 0x36) {
            c = 0x82;
        } else if (s == 0xB3) {
            c = 0x83;
        } else if (s == 0xBC) {
            c = 0x84;
        } else if (s == 0xBD) {
            c = 0x85;
        } else if (s >= 0x96 && s <= 0xA7) {
            c = 0xFD;
        } else if ((s >= 0xC8 && s <= 0xD5) || s == 0x1E || s == 0x1F) {
            c = 0xF0;
        } else if (s >= 0xD8 && s <= 0xDF) {
            c = 0xF1;
        }
        t.set_u8(0x1C32 + s, c);
    }
    // Support pieces: kinds -2 / -3.
    for (unsigned s = 0x28; s <= 0x3F; ++s) {
        t.set_u8(0x1D32 + s, static_cast<std::uint8_t>(-2));
    }
    t.set_u8(0x1D32 + 0x0F, static_cast<std::uint8_t>(-3));
    // Direction sets and route entries consistent with them: a piece connects direction d if d + 4 is in its set.
    for (int i = 0; i < 64; ++i) {
        const auto s = direction_set(i);
        for (int j = 0; j < 3; ++j) {
            t.set_u8(static_cast<std::uint32_t>(0x4B4E + 3 * i + j),
                     static_cast<std::uint8_t>(s[static_cast<std::size_t>(j)]));
        }
    }
    const auto route = [&t](std::uint32_t base, unsigned piece, const std::array<int, 3>& s) {
        for (int d = 0; d < 8; ++d) {
            const bool in = set_contains(s, d + 4);
            t.set_u8(base + 8 * piece + static_cast<std::uint32_t>(d), in ? static_cast<std::uint8_t>(d) : 0xFF);
        }
    };
    for (unsigned p = 0x40; p <= 0x5F; ++p) {
        route(0x37D8, p, direction_set(static_cast<int>(p - 0x40)));
    }
    for (unsigned p = 0x8C; p <= 0x92; ++p) {
        route(0x3688, p, direction_set(static_cast<int>(p - 0x6C)));
    }
    route(0x35F8, 0x80, {-1, 1, 5});
    route(0x35F8, 0x81, {-1, 1, 5});
    route(0x35F8, 0x82, {-1, 3, 7});
    route(0x35F8, 0x83, {-1, 3, 7});
    route(0x3B20, 0, {1, 3, 5});  // open crossings 0x84/0x85: both axes
    route(0x3B20, 1, {1, 3, 7});
    // Drag pieces (3.8.2 per cell, step 2).
    for (unsigned d = 0; d < 8; ++d) {
        t.set_u8(0x4B2E + d, static_cast<std::uint8_t>(0x40 + (d & 3)));
        t.set_u8(0x4B36 + d,
                 static_cast<std::uint8_t>((d & 1) != 0 ? ((d == 1 || d == 5) ? 0x7D : 0x7F) : 0x40 + (d & 2)));
        t.set_u8(0x4B3E + d, static_cast<std::uint8_t>((d & 1) == 0 ? 0xFF : ((d == 1 || d == 5) ? 0x8C : 0x8D)));
        t.set_u8(0x4B46 + d, static_cast<std::uint8_t>(0x60 + (d & 3)));
    }
    // Station geometry and templates (3.8.4a).
    const std::array<std::uint8_t, 4> c{1, 7, 3, 5};
    const std::array<std::uint8_t, 4> a{3, 5, 5, 3};
    for (unsigned o = 0; o < 4; ++o) {
        const bool long_rows = o == 0 || o == 3;
        t.set_u8(0x47C2 + o, c[o]);
        t.set_u8(0x47C6 + o, a[o]);
        // Word tables (transport.md 3.8.4a): rail straights [o], road straights [4 + o], monorail straights [o].
        t.set_u16(0x47CA + 2 * o, long_rows ? 0x43 : 0x41);
        t.set_u16(0x47CA + 2 * (4 + o), long_rows ? 0x8D : 0x8C);
        t.set_u16(0x47DA + 2 * o, long_rows ? 0x63 : 0x61);
    }
    for (unsigned type = 0; type < 8; ++type) {
        const bool long_rows = (type & 3) == 0 || (type & 3) == 3;
        t.set_u8(0x47E2 + type, static_cast<std::uint8_t>(0xD8 + type));
        const std::array<std::uint8_t, 5> building{0xD2, 0xCA, 0xC8, 0xCB, 0xD2};
        for (unsigned j = 0; j < 5; ++j) {
            t.set_u8(0x47EE + 5 * type + j, building[j]);
        }
        t.set_u16(0x482A + 2 * type, a[type & 3]);
        t.set_u16(0x483A + 2 * type, 10);
        t.set_u16(0x484A + 2 * type, long_rows ? 8 : 9);
        t.set_u16(0x485A + 2 * type, long_rows ? 2 : 4);
    }
    // Tool prices (3.8.4): 8 words for tool 3 (stations 480 / 960), then 8 for tool 8 (bus stops 2 / 10).
    t.set_u16(tr::kDsToolPriceCounts + 2 * 3, 8);
    t.set_u16(tr::kDsToolPriceCounts + 2 * 8, 8);
    for (unsigned type = 0; type < 8; ++type) {
        t.set_u16(tr::kDsToolPrices + 2 * type, type < 4 ? 480 : 960);
        t.set_u16(tr::kDsToolPrices + 2 * (8 + type), type < 4 ? 2 : 10);
    }
    for (unsigned j = 0; j < 5; ++j) {
        t.set_u8(0x47EE + 5 * 8 + j, 0x82);
        t.set_u8(0x47EE + 5 * 9 + j, 0x80);
        t.set_u8(0x47EE + 5 * 10 + j, 0xD3);
    }
    t.set_u8(0x486A + 2, 0xFF);
    t.set_u8(0x486A + 5, 0xE0);
    t.set_u8(0x486A + 6, 0x1C);
    return t;
}

// Flat map at level 3 (corners 12): cell type 0 = soil 0x36 on levels 0..2, ground sprite 0 on level 3; cell type 1 =
// valley: soil on level 0, water 0x34 on level 1 (corners 4) for the cells of `valley_x`.
struct BuildWorld {
    tr::Network net;
    city::City c{net};
    GameState state;
    RuleOptions rules;
    Rng rng;

    BuildWorld() {
        net.tables = make_build_tables();
        for (std::size_t lv = 0; lv < 3; ++lv) {
            net.map.db[lv] = 0x36;
        }
        net.map.db[3] = 0x00;
        net.map.db[16 + 0] = 0x36;
        net.map.db[16 + 1] = 0x34;
        net.map.recount();
        net.city.a.fill(0);
        net.city.b.fill(0);
        c.rng = &rng;
        for (std::uint32_t i = 0; i < kCompanyCount; ++i) {
            c.tables.set_u16(city::kDsOutstanding + 2 * i, 10'000);
        }
        state.hour = 10;
        state.office_hours = 0;
        state.day_type = 0;
        state.cash = 10'000'000;
        state.economy_index = 100;
        tr::sync_economy(net, state);
    }
    BuildWorld(const BuildWorld&) = delete;
    BuildWorld& operator=(const BuildWorld&) = delete;
    BuildWorld(BuildWorld&&) = delete;
    BuildWorld& operator=(BuildWorld&&) = delete;
    ~BuildWorld() = default;

    // Columns x0..x1 of rows y0..y1 become a valley (ground level 1, water on level 1).
    void valley(int x0, int x1, int y0, int y1) {
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const std::size_t i = tr::MapLayers::index(x, y);
                net.map.mh[i] = 4;
                net.map.mb[i] = 1;
            }
        }
        net.map.recount();
    }
    [[nodiscard]] std::uint8_t piece(int x, int y, int level = 3) const { return net.map.track_sprite(x, y, level); }
    [[nodiscard]] std::uint8_t sprite(int x, int y, int level = 3) const { return net.map.cell_sprite(x, y, level); }
    [[nodiscard]] tr::Cell step(tr::Cell p, int d, int n = 1) const {
        for (int k = 0; k < n; ++k) {
            p = tr::neighbour(net.tables, p.x, p.y, d);
        }
        return p;
    }
    // A straight row of `n` pieces from `from` in direction d at level 3.
    void lay(tr::Cell from, int d, int n, std::uint8_t piece_id) {
        for (int k = 0; k < n; ++k) {
            REQUIRE(net.map.set_track_sprite(from.x, from.y, 3, piece_id));
            from = step(from, d);
        }
    }
    // Every byte of the state a command can change (map layers, records, money).
    [[nodiscard]] std::vector<std::uint8_t> snapshot() const {
        std::vector<std::uint8_t> out;
        const auto add = [&out](const auto& v) {
            for (const auto x : v) {
                const auto u = static_cast<std::uint32_t>(x);
                out.push_back(static_cast<std::uint8_t>(u & 0xFFU));
                out.push_back(static_cast<std::uint8_t>((u >> 8U) & 0xFFU));
            }
        };
        add(net.map.mb);
        add(net.map.mr);
        add(net.map.mh);
        add(net.map.ma);
        add(net.map.db);
        add(net.map.dr);
        add(net.map.dc);
        add(net.map.pieces);  // #195: the piece layer (empty without freely placed buildings)
        add(net.ap);
        add(net.pb);
        const auto as = net.stations.raw();
        out.insert(out.end(), as.begin(), as.end());
        const auto sb = net.bus_stops.raw();
        out.insert(out.end(), sb.begin(), sb.end());
        const auto at = net.at_bytes();
        out.insert(out.end(), at.begin(), at.end());
        for (const std::int32_t v :
             {oa4::sim::clamp_i32(state.cash), state.loans, state.expense_fees, state.expense_loan_interest}) {
            for (int k = 0; k < 4; ++k) {
                out.push_back(static_cast<std::uint8_t>((static_cast<std::uint32_t>(v) >> (8 * k)) & 0xFFU));
            }
        }
        for (const auto& cat : state.expense) {
            for (const auto& period : cat) {
                for (const std::int32_t v : period) {
                    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
                }
            }
        }
        return out;
    }
};

}  // namespace oa4::sim::test
