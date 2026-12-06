#pragma once
// Synthetic city fixture: the transport test tables (directions, track kinds), a flat map at level 3 whose cell type
// 0 is a bare lot (sprite 0) above soil (0x36), city tables with the growth types the spec names and invented
// probabilities, weights and news records, and a recording RNG.

#include <array>
#include <cstdint>
#include <vector>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/rng.hpp"
#include "transport_test_util.hpp"

namespace oa4::sim::test {

namespace city = oa4::sim::city;

// Cell types of the synthetic catalogue: type t has sprite kTypeSprite[t] at level 3, soil below.
inline constexpr std::array<std::uint8_t, 8> kTypeSprite{0x00, 0x01, 0xB3, 0xBD, 0xBC, 0xE8, 0x98, 0x0B};

struct CityFixture {
    tr::Network net;
    city::City c{net};
    GameState state;
    Rng rng;
    std::vector<RngDraw> trace;

    CityFixture() {
        net.tables = make_tables();
        for (std::size_t t = 0; t < kTypeSprite.size(); ++t) {
            for (std::size_t lv = 0; lv < 3; ++lv) {
                net.map.db[t * 16 + lv] = 0x36;
            }
            net.map.db[t * 16 + 3] = kTypeSprite[t];
        }
        net.map.recount();
        // Growth types T (the values city-and-market.md 1.4 names) and P = 10 everywhere: the first round accepts.
        const std::array<std::uint8_t, 8> types{0xB3, 0x00, 0xBD, 0xBC, 0x98, 0x9D, 0xFE, 0xFF};
        for (std::uint32_t j = 0; j < 8; ++j) {
            c.tables.set_u8(city::kDsGrowthTypes + j, types[j]);
        }
        set_prob(10);
        for (std::uint32_t k = 0; k < 18; ++k) {
            c.tables.set_u8(city::kDsTowers + 9 * k, 4);
        }
        for (std::uint32_t s = 0; s < 256; ++s) {
            c.tables.set_u8(city::kDsTrackKind + s, static_cast<std::uint8_t>(synthetic_kind(s)));
        }
        for (std::uint32_t i = 0; i < kCompanyCount; ++i) {
            c.tables.set_u16(city::kDsOutstanding + 2 * i, 10'000);
        }
        c.init_from_tables();
        c.rng = &rng;
        rng.set_trace(&trace);
        state.hour = 10;
        state.cash = 1'000'000;
    }
    CityFixture(const CityFixture&) = delete;
    CityFixture& operator=(const CityFixture&) = delete;
    CityFixture(CityFixture&&) = delete;
    CityFixture& operator=(CityFixture&&) = delete;
    ~CityFixture() { rng.set_trace(nullptr); }

    void set_prob(int p) {
        for (std::uint32_t i = 0; i < 64; ++i) {
            c.tables.set_u8(city::kDsGrowthProb + i, static_cast<std::uint8_t>(p));
        }
    }
    // Changes the cell type (catalogue entry t of kTypeSprite) of (x, y) and keeps DC.
    void type(int x, int y, unsigned t) {
        const std::size_t i = tr::MapLayers::index(x, y);
        const std::size_t old = net.map.cell_type(x, y);
        --net.map.dc[old];
        net.map.mb[i] = static_cast<std::uint8_t>(t);
        net.map.mr[i] = static_cast<std::uint16_t>(net.map.mr[i] & ~0x3000U);
        ++net.map.dc[t];
    }
    // Material pile of `units` (1..4) on a sprite-0x01 cell.
    void pile(int x, int y, int units) {
        type(x, y, 1);
        (void)net.map.set_track_sprite(x, y, 3, static_cast<std::uint8_t>(0xFA + units));
    }
    [[nodiscard]] int units_at(int x, int y) const {
        const std::uint8_t p = net.map.track_sprite(x, y, 3);
        return p >= 0xFB && p <= 0xFE ? p - 0xFA : 0;
    }
    // Railway station k at (x, y, level) with growth budget g.
    void station(std::size_t k, int x, int y, int level, std::uint16_t g) {
        net.stations.set_byte(k, tr::kStopX, static_cast<std::uint8_t>(x));
        net.stations.set_byte(k, tr::kStopY, static_cast<std::uint8_t>(y));
        net.stations.set_byte(k, tr::kStopLevel, static_cast<std::uint8_t>(level));
        net.stations.set_stat(k, tr::kStatGrowth, g);
    }
    [[nodiscard]] std::uint8_t sprite(int x, int y, int level = 3) const { return net.map.cell_sprite(x, y, level); }
    // A reference generator in the same state as `rng` (to compute expected draws).
    [[nodiscard]] Rng replica() const {
        Rng r;
        r.set_state(rng.state());
        r.set_action_counter(rng.action_counter());
        return r;
    }
    [[nodiscard]] std::uint16_t term() const { return Rng::game_clock_term(state.hour, state.sub_tick); }
    // Switches `rng` to the nominal clock at the session tick count whose term makes draw n (0 = the next) hit the
    // 16-bit sum -32768 (rng.md "Out-of-range results"); the term stays the same for the draws after it.
    void force_edge(unsigned n) {
        Rng r = replica();
        int v = 0;
        for (unsigned i = 0; i <= n; ++i) {
            v = r.rand();
        }
        const auto t = static_cast<std::uint16_t>(32768 - rng.action_counter() % 100 - v % 100);
        rng.set_source(TermSource::nominal_clock);
        rng.set_session_ticks((std::uint64_t{t} * kNominalPerGameTicks + kNominalBiosTicks - 1) / kNominalBiosTicks);
    }
};

}  // namespace oa4::sim::test
