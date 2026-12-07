// City growth (city-and-market.md 1): growth tick, the growth step with its random draws in order, building types,
// materials, towers, the scrambled scans, city blocks, land class and track statistics. Synthetic tables; expected
// draws come from a replica of the generator.
#include <catch2/catch_test_macros.hpp>
#include <set>

#include "city_test_util.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/transport/movement.hpp"

using namespace oa4::sim;
using namespace oa4::sim::city;
using oa4::sim::test::CityFixture;
namespace tr = oa4::sim::transport;

namespace {

struct Predicted {
    int x = 0;
    int y = 0;
    bool ok = false;
};

// The candidate rule of 1.3 on a replica generator.
Predicted predict(Rng& r, std::uint16_t term, int x0, int y0, int d) {
    const auto draw = [&](int lo, int hi) {
        return r.random_range(static_cast<std::int16_t>(lo), static_cast<std::int16_t>(hi), term);
    };
    int x = x0 - 100 + draw(95 - d, 105 + d);
    if (x < 0 || x > 127) {
        return {};
    }
    int y = y0 - 100 + draw(90 - 2 * d, 110 + 2 * d);
    if (y < 0 || y > 127) {
        return {};
    }
    y += draw(8, 12) - 10;
    x += draw(8, 12) - 10;
    return {.x = x, .y = y, .ok = true};
}

// Walks `tries` failing tries of the candidate rule through the recorded draws from `pos`; returns the new position.
std::size_t walk_failing_tries(const std::vector<RngDraw>& t, std::size_t pos, int x0, int y0, int tries, int div,
                               bool off_buffer_ends = true) {
    for (int i = 0; i < tries; ++i) {
        const int d = i / div;
        REQUIRE(pos < t.size());
        CHECK(t[pos].lo == 95 - d);
        CHECK(t[pos].hi == 105 + d);
        const int x = x0 - 100 + t[pos++].result;
        if (x < 0 || x > 127) {
            continue;
        }
        REQUIRE(pos < t.size());
        CHECK(t[pos].lo == 90 - 2 * d);
        CHECK(t[pos].hi == 110 + 2 * d);
        const int y = y0 - 100 + t[pos++].result;
        if (y < 0 || y > 127) {
            continue;
        }
        REQUIRE(pos + 1 < t.size());
        CHECK((t[pos].lo == 8 && t[pos].hi == 12 && t[pos + 1].lo == 8 && t[pos + 1].hi == 12));
        const int jy = y + t[pos].result - 10;
        const int jx = x + t[pos + 1].result - 10;
        pos += 2;
        // Before the buffer (rows -1/-2) the MR word comes from beyond the frame (0: entry 0, which has the fixture's
        // track piece, so the try fails like one on the map). Past its end it comes from MH: no track there, the
        // clearance test ends the loop.
        if (off_buffer_ends && jy * 128 + jx >= 16384) {
            return pos;
        }
    }
    return pos;
}

}  // namespace

TEST_CASE("growth tick: 101 slots, site 100 idle, index reset outside 0..100", "[sim][city]") {
    CityFixture f;
    f.station(0, 64, 64, 3, 50);
    for (int i = 0; i < 99; ++i) {
        town_growth_tick(f.c, f.state);
    }
    CHECK(f.c.state.growth_index == 99);
    CHECK(f.net.stations.stat(0, tr::kStatGrowth) == 50);  // site 0 not visited yet
    town_growth_tick(f.c, f.state);
    CHECK(f.c.state.growth_index == 100);  // idle slot
    town_growth_tick(f.c, f.state);
    CHECK(f.c.state.growth_index == 0);
    CHECK(f.net.stations.stat(0, tr::kStatGrowth) == 49);  // budget 50 -> 49, no draw (1..99)
    CHECK(f.trace.empty());
    f.c.state.growth_index = -7;
    town_growth_tick(f.c, f.state);
    CHECK(f.c.state.growth_index == 0);
}

TEST_CASE("growth site: budget written back and clamped to 0..500", "[sim][city]") {
    CityFixture f;
    f.net.map.dr[3] = 0x40;  // every cell has a rail piece at level 3: no try can build
    f.station(1, 64, 64, 3, 1000);
    town_growth_site(f.c, f.state, 1);
    CHECK(f.net.stations.stat(1, tr::kStatGrowth) == 500);
    f.net.stations.set_stat(1, tr::kStatGrowth, 0);
    f.trace.clear();
    town_growth_site(f.c, f.state, 1);
    CHECK(f.net.stations.stat(1, tr::kStatGrowth) == 0);
    CHECK_FALSE(f.trace.empty());  // decline mode draws
    // Bus stops are sites 60..99; byte 0 = 0 means no site.
    f.trace.clear();
    town_growth_site(f.c, f.state, 61);
    CHECK(f.trace.empty());
}

TEST_CASE("growth site: candidate draws per try (1 off-map x, 2 off-map y, else 4), 61 tries", "[sim][city]") {
    CityFixture f;
    f.net.map.dr[3] = 0x40;  // no candidate passes the track test
    f.station(0, 2, 3, 3, 200);
    town_growth_site(f.c, f.state, 0);
    const std::size_t end = walk_failing_tries(f.trace, 0, 2, 3, 61, 7);
    CHECK(end == f.trace.size());
    CHECK(f.net.stations.stat(0, tr::kStatGrowth) == 199);
}

TEST_CASE("growth site underground: loop A (31 tries, d = i/10) then loop B (21 tries, d = i/7)", "[sim][city]") {
    CityFixture f;
    f.net.map.dr[1] = 0x40;  // passage test fails at level 1
    f.net.map.dr[3] = 0x40;  // building test fails at the ground level
    f.station(0, 126, 5, 1, 0);
    town_growth_site(f.c, f.state, 0);
    std::size_t pos = walk_failing_tries(f.trace, 0, 126, 5, 31, 10, false);
    pos = walk_failing_tries(f.trace, pos, 126, 5, 21, 7);
    CHECK(pos == f.trace.size());
}

// Lock-step regression (Paris, 30 April year 1, station 23 at (75, 6)): a loop-B candidate jittered to row -1 reads
// its MR word beyond the EMS page frame, which is 0 in the reference DOSBox (1.12): no track, type bits 0, so the
// original goes on to choose_type with the MB byte read from the end of MH.
TEST_CASE("loop B: a candidate in row -1 reads MR word 0 beyond the frame and reaches choose_type", "[sim][city]") {
    constexpr int kX0 = 75;
    constexpr int kY0 = 6;
    std::uint32_t seed = 0;
    int cx = 0;
    for (std::uint32_t s = 1; s < 20'000 && seed == 0; ++s) {
        Rng rep;
        rep.set_state(s);
        const std::uint16_t term = Rng::game_clock_term(10, 0);
        for (int i = 0; i <= 30; ++i) {
            (void)predict(rep, term, kX0, kY0, i / 10);  // loop A: every try fails (track at level 1)
        }
        const Predicted b = predict(rep, term, kX0, kY0, 0);
        if (b.ok && b.y == -1 && b.x >= 0 && b.x <= 127) {
            seed = s;
            cx = b.x;
        }
    }
    REQUIRE(seed != 0);
    CityFixture f;
    f.net.map.dr[1] = 0x40;               // loop A: entry 0 has a track piece at level 1 -> no passage
    f.net.map.dr[0x3FF * 12 + 3] = 0x40;  // a non-zero MR word (entry 0x3FF) would reject the cell
    f.net.map.mh[0x3F80 + static_cast<std::size_t>(cx)] = 2;  // MB byte of (cx, -1) = MH offset 0x3F80 + x: type 2
    f.station(0, kX0, kY0, 1, 151);                           // e = 150
    f.rng.set_state(seed);
    town_growth_site(f.c, f.state, 0);
    std::size_t pos = walk_failing_tries(f.trace, 0, kX0, kY0, 31, 10, false);
    pos += 4;  // loop B try 0: the candidate (cx, -1)
    REQUIRE(pos + 1 < f.trace.size());
    CHECK(f.trace[pos].lo == 0);  // choose_type(150 / 50 + 0 + 0) for sprite 0xB3: j = rr(0, 7), r = rr(0, 99)
    CHECK(f.trace[pos].hi == 7);
    CHECK(f.trace[pos + 1].hi == 99);
}

TEST_CASE("growth step: bare lot -> small houses with one material unit", "[sim][city]") {
    CityFixture f;
    f.set_prob(0);
    f.c.tables.set_u8(kDsGrowthProb + 8 * 4 + 2, 10);  // n = 4: only j = 2 (0xBD) is accepted
    f.station(0, 64, 64, 3, 151);                      // e = 150 -> n = 150 / 50 + 1 = 4
    Rng rep = f.replica();
    const Predicted cand = predict(rep, f.term(), 64, 64, 0);
    REQUIRE(cand.ok);
    const tr::Cell p = tr::neighbour(f.net.tables, cand.x, cand.y, 1);  // first cell of the material spiral
    f.pile(p.x, p.y, 4);
    REQUIRE(f.sprite(cand.x, cand.y) == 0);
    int rounds = 0;
    bool found = false;
    while (rounds < 10 && !found) {
        ++rounds;
        const int j = rep.random_range(0, 7, f.term());
        (void)rep.random_range(0, 99, f.term());
        found = j == 2;
    }
    town_growth_site(f.c, f.state, 0);
    if (found) {
        CHECK(f.sprite(cand.x, cand.y) == 0xBD);
        CHECK(f.net.stations.stat(0, tr::kStatGrowth) == 100);
        CHECK(f.units_at(p.x, p.y) == 3);  // dry run for 1, then the cost of 0xBD (1)
        CHECK(f.trace.size() == 4 + 2 * static_cast<std::size_t>(rounds));
        CHECK(f.c.state.counters.growth_steps == 1);
    } else {
        CHECK(f.sprite(cand.x, cand.y) == 0);
        CHECK(f.net.stations.stat(0, tr::kStatGrowth) == 150);
        CHECK(f.trace.size() == 4 + 20);
    }
    CHECK(f.rng.state() == rep.state());
}

TEST_CASE("underground view: surface sites stop growing, decline goes on (#233, quirk 1.11.6)", "[sim][city]") {
    // The original (Unicorn, Berlin, 12 surface stations with G = 500): growth steps in the normal view (15) and the
    // cut view of level 3, none with the view on level 2 or 0 - loop C's clearance test finds the empty level above
    // the ground "occupied". Decline does not test the clearance.
    const auto grows = [](int view, bool fix) {
        CityFixture f;
        f.set_prob(10);  // every round accepts: choose_type gives a type on the first round
        f.c.view_level = view;
        f.c.net->rules.fix.growth_view_independent = fix;
        for (int y = 52; y < 78; ++y) {  // material everywhere near the site
            for (int x = 58; x < 71; x += 3) {
                f.pile(x, y, 4);
            }
        }
        for (int visit = 0; visit < 20; ++visit) {
            f.station(0, 64, 64, 3, 500);
            town_growth_site(f.c, f.state, 0);
        }
        return f.c.state.counters.growth_steps;
    };
    CHECK(grows(15, false) > 0);
    CHECK(grows(3, false) > 0);
    CHECK(grows(2, false) == 0);
    CHECK(grows(0, false) == 0);
    CHECK(grows(2, true) > 0);  // fix.city.growth_view_independent
    const auto declines = [](int view) {
        CityFixture f;
        f.c.view_level = view;
        for (int visit = 0; visit < 20; ++visit) {
            f.station(0, 64, 64, 3, 0);
            town_growth_site(f.c, f.state, 0);
        }
        return f.c.state.counters.declines;
    };
    CHECK(declines(2) == declines(15));
    CHECK(declines(2) > 0);
}

TEST_CASE("growth step: no material unit within 16 rings -> next try", "[sim][city]") {
    CityFixture f;
    f.set_prob(0);
    f.c.tables.set_u8(kDsGrowthProb + 8 * 4 + 2, 10);
    f.station(0, 64, 64, 3, 151);
    town_growth_site(f.c, f.state, 0);
    CHECK(f.c.state.counters.growth_steps == 0);
    CHECK(f.net.stations.stat(0, tr::kStatGrowth) == 150);
}

TEST_CASE("decline: the first acceptable cell is demolished, then the loop ends", "[sim][city]") {
    CityFixture f;
    f.net.map.db[3] = 0xBD;  // cell type 0 (every cell): small houses
    f.station(0, 64, 64, 3, 0);
    Rng rep = f.replica();
    const Predicted cand = predict(rep, f.term(), 64, 64, 0);
    REQUIRE(cand.ok);
    town_growth_site(f.c, f.state, 0);
    CHECK(f.sprite(cand.x, cand.y) == 0);
    CHECK(f.trace.size() == 4);
    CHECK(f.c.state.counters.declines == 1);
    // A protected tower is kept, an unprotected one removed.
    CityFixture g;
    g.net.map.db[3] = 0x98;
    g.station(0, 64, 64, 3, 0);
    Rng rep2 = g.replica();
    const Predicted c2 = predict(rep2, g.term(), 64, 64, 0);
    g.net.map.ma[tr::MapLayers::index(c2.x, c2.y)] = 0x88;
    town_growth_site(g.c, g.state, 0);
    CHECK(g.sprite(c2.x, c2.y) == 0x98);
    g.net.map.ma[tr::MapLayers::index(c2.x, c2.y)] = 0x80;
    g.c.state.growth_index = 0;
    g.net.stations.set_stat(0, tr::kStatGrowth, 0);
    Rng rep3 = g.replica();
    const Predicted c3 = predict(rep3, g.term(), 64, 64, 0);
    g.net.map.ma[tr::MapLayers::index(c3.x, c3.y)] = 0x80;
    town_growth_site(g.c, g.state, 0);
    CHECK(g.sprite(c3.x, c3.y) == 0);
    CHECK(g.net.map.ma[tr::MapLayers::index(c3.x, c3.y)] == 0);
}

TEST_CASE("no field appears or changes under rails: loop C skips cells with track (#234)", "[sim][city]") {
    // The original (Unicorn, Berlin station 21, 400 visits in growth and decline mode): 57 of 821 flat cells changed
    // (bare lots became fields, fields and houses bare lots); with a rail piece on each of them, none.
    const auto fields_after = [](bool rails, std::uint8_t ground) {
        CityFixture f;
        f.net.map.db[3] = ground;  // cell type 0 (every cell)
        if (rails) {
            for (int y = 40; y < 90; ++y) {
                for (int x = 40; x < 90; ++x) {
                    REQUIRE(f.net.map.set_track_sprite(x, y, 3, 0x41));
                }
            }
        }
        int changed = 0;
        for (int visit = 0; visit < 40; ++visit) {
            f.station(0, 64, 64, 3, 0);  // decline mode: a bare lot becomes a field, a field stays
            town_growth_site(f.c, f.state, 0);
        }
        for (int y = 40; y < 90; ++y) {
            for (int x = 40; x < 90; ++x) {
                changed += f.sprite(x, y) != ground ? 1 : 0;
            }
        }
        return changed;
    };
    CHECK(fields_after(false, 0x00) > 0);  // bare lots become fields
    CHECK(fields_after(true, 0x00) == 0);  // not under rails
    CHECK(fields_after(false, 0xBD) > 0);  // houses become bare lots
    CHECK(fields_after(true, 0xBD) == 0);  // not under rails
}

TEST_CASE("loop A: a passage (track 0x30) under an underground station", "[sim][city]") {
    CityFixture f;
    for (std::uint16_t& w : f.net.map.mr) {
        w = static_cast<std::uint16_t>(w | 0x0400U);  // land class 1 everywhere
    }
    f.station(0, 64, 64, 1, 151);
    Rng rep = f.replica();
    const Predicted cand = predict(rep, f.term(), 64, 64, 0);
    REQUIRE(cand.ok);
    town_growth_site(f.c, f.state, 0);
    CHECK(f.net.map.track_sprite(cand.x, cand.y, 1) == 0x30);
    CHECK(f.c.state.counters.passages == 1);
    CHECK(f.net.stations.stat(0, tr::kStatGrowth) <= 100);
}

TEST_CASE("choose_type: two draws per round, -1 after 10 failed rounds", "[sim][city]") {
    CityFixture f;
    f.set_prob(0);
    CHECK(choose_type(f.c, f.state, 3) == -1);
    CHECK(f.trace.size() == 20);
    for (std::size_t i = 0; i < 20; i += 2) {
        CHECK((f.trace[i].lo == 0 && f.trace[i].hi == 7 && f.trace[i + 1].lo == 0 && f.trace[i + 1].hi == 99));
    }
    f.set_prob(10);
    f.trace.clear();
    const int t = choose_type(f.c, f.state, 99);  // n clamped to 7
    REQUIRE(f.trace.size() == 2);
    const std::array<int, 8> types{0xB3, 0x00, 0xBD, 0xBC, 0x98, 0x9D, 0xFE, 0xFF};
    CHECK(t == types[static_cast<std::size_t>(f.trace[0].result)]);
}

TEST_CASE("material_check: dry run for one unit, then the full cost (partial allowed)", "[sim][city]") {
    CityFixture f;
    CHECK(material_cost(0x98) == 6);
    CHECK(material_cost(0x9D) == 10);
    CHECK(material_cost(0xBD) == 1);
    CHECK(material_cost(0xBC) == 3);
    CHECK(material_cost(0xEB) == 3);
    CHECK(material_cost(0xF3) == 4);
    CHECK(material_cost(0xFA) == 4);
    CHECK(material_cost(0xB3) == 0);
    CHECK(material_check(f.c, 40, 40, 3, 0xBC) == -1);
    const tr::Cell p = tr::neighbour(f.net.tables, 40, 40, 1);
    f.pile(p.x, p.y, 2);
    CHECK(material_check(f.c, 40, 40, 3, 0x9D) == 0);  // costs 10, only 2 there: both taken, still ok (quirk 5)
    CHECK(f.units_at(p.x, p.y) == 0);
    CHECK(f.net.map.track_sprite(p.x, p.y, 3) == tr::kNoSprite);
    CHECK(f.trace.empty());
}

TEST_CASE("tower_start: two draws, MA = 0x80 | h << 4, sprite 0x98 + k", "[sim][city]") {
    CityFixture f;
    f.c.tables.set_u8(kDsTowers + 9 * 0, 4);  // F[k] = 4 for every k: h = rr(0, A)
    Rng rep = f.replica();
    const int k = rep.random_range(0, 8, f.term());
    const int h = rep.random_range(0, 2, f.term());  // A = 2
    tower_start(f.c, f.state, 30, 30, 3, 2);
    CHECK(f.trace.size() == 2);
    CHECK(f.net.map.ma[tr::MapLayers::index(30, 30)] == (0x80 | (h << 4)));
    CHECK(f.sprite(30, 30) == 0x98 + k);
}

TEST_CASE("cell_free in town growth depends on the view mode (quirk 6, rule option)", "[sim][city]") {
    CityFixture f;
    CHECK(growth_cell_free(f.c, 31, 31, 3, 1) > 0);
    CHECK(growth_cell_free(f.c, 31, 31, 4, 1) > 0);  // empty level above ground
    f.c.view_level = 2;                              // the active window shows the underground
    CHECK(growth_cell_free(f.c, 31, 31, 3, 1) > 0);
    CHECK(growth_cell_free(f.c, 31, 31, 4, 1) == 0);
    f.c.net->rules.fix.growth_view_independent = true;
    CHECK(growth_cell_free(f.c, 31, 31, 4, 1) > 0);
}

TEST_CASE("scrambled scan: a permutation of all cells", "[sim][city]") {
    std::set<std::pair<int, int>> seen;
    for (unsigned i = 0; i < 16384; ++i) {
        const tr::Cell c = scan_cell(i);
        REQUIRE(tr::MapLayers::inside(c.x, c.y));
        seen.insert({c.x, c.y});
    }
    CHECK(seen.size() == 16384);
    CHECK(scan_cell(0) == tr::Cell{0x14, 0x28});
    // i = 129: q = 1, r = 1 -> x = 0 ^ 0x14, y = (1 - 2) & 127 = 127 ^ 0x28
    CHECK(scan_cell(129) == tr::Cell{0x14, 127 ^ 0x28});
}

TEST_CASE("tower storeys: 50 cells per hour, 6 units within 32 rings per storey", "[sim][city]") {
    CityFixture f;
    const tr::Cell t = scan_cell(60);  // scan_index 0 -> cells 50..99
    f.type(t.x, t.y, 6);               // sprite 0x98
    std::uint8_t& ma = f.net.map.ma[tr::MapLayers::index(t.x, t.y)];
    ma = 0x88 | (2 << 4);  // protected, target 2, built 0
    const tr::Cell p1 = tr::neighbour(f.net.tables, t.x, t.y, 1);
    const tr::Cell p2 = tr::neighbour(f.net.tables, p1.x, p1.y, 3);
    f.pile(p1.x, p1.y, 4);
    f.pile(p2.x, p2.y, 3);
    tower_storeys_hourly(f.c);
    CHECK(f.c.state.scan_index == 50);
    CHECK(ma == (0x88 | (2 << 4) | 1));
    CHECK(f.units_at(p1.x, p1.y) + f.units_at(p2.x, p2.y) == 1);
    f.c.state.scan_index = 0;
    tower_storeys_hourly(f.c);  // only 1 unit left: no storey
    CHECK((ma & 7) == 1);
    f.c.state.scan_index = 16340;  // p = 16390 >= 16384 -> 0
    tower_storeys_hourly(f.c);
    CHECK(f.c.state.scan_index == 0);
}

TEST_CASE("odd hours: sprite 0xB8 cells advance their stage up to 3", "[sim][city]") {
    CityFixture f;
    f.net.map.db[8 * 16 + 3] = 0xB8;
    const tr::Cell t = scan_cell(1);
    f.type(t.x, t.y, 8);
    for (int i = 0; i < 4; ++i) {
        f.c.state.stage_index = 0;
        stage_odd_hour(f.c);
    }
    CHECK((f.net.map.mr[tr::MapLayers::index(t.x, t.y)] >> 14) == 3);
    CHECK(f.c.state.counters.stage_ups == 3);
    f.c.state.stage_index = 16383;
    stage_odd_hour(f.c);
    CHECK(f.c.state.stage_index == 0);
}

TEST_CASE("city blocks: weights per band, /6 capped at 15, c5 from c0..c3", "[sim][city]") {
    CityFixture f;
    std::array<std::uint8_t, 256> w{};
    w[0x00] = 25;  // bare lot: c1 += 5
    w[0x01] = 82;  // c4 += 2
    // Block 17 (bx 1, by 1) scans y = 4..19, x = 6..17: 16 x 12 = 192 cells of sprite 0 -> c1 = 960 / 6 -> 15
    const auto all = block_sums(f.net.map, w, 17);
    CHECK(all[1] == 15);
    CHECK(all[5] == 7);  // (0 + 15 + 0 + 0) / 2
    // Scan limits: block 0 covers x = -2..9, y = -4..11 (negatives skipped); block 255 x = 118..127, y = 116..127.
    w[0x00] = 0;
    w[0x01] = 18;  // one such cell: c0 = 18 / 6 = 3
    f.type(9, 11, 1);
    f.type(10, 11, 1);  // outside block 0's scan
    f.type(118, 116, 1);
    f.type(117, 116, 1);  // outside block 255's scan
    CHECK(block_sums(f.net.map, w, 0)[0] == 3);
    CHECK(block_sums(f.net.map, w, 255)[0] == 3);
    // A passage track at L0 replaces the cell sprite.
    (void)f.net.map.set_track_sprite(10, 10, 3, 0x30);
    w[0x30] = 52;
    CHECK(block_sums(f.net.map, w, 17)[2] == 2);  // 12 / 6
}

TEST_CASE("land class: neighbourhood sum of sprite and track kinds, levels 0..L0", "[sim][city]") {
    CityFixture f;
    f.c.tables.set_u8(kDsSpriteKind + 0x36, static_cast<std::uint8_t>(-16));  // soil: +5 per level 0..2
    // 15 cells x 3 levels x 5 = 225 -> class min(225 / 16, 3) = 3
    CHECK(landclass_sum(f.c, 50, 50) == 225);
    f.c.tables.set_u8(kDsSpriteKind + 0x36, 0);
    CHECK(landclass_sum(f.c, 50, 50) == 0);
    (void)f.net.map.set_track_sprite(50, 50, 3, 0x8C);  // road kind 6: +2
    (void)f.net.map.set_track_sprite(51, 50, 2, 0x8E);  // 0x8E: +4
    (void)f.net.map.set_track_sprite(49, 52, 3, 0x30);  // passage: +3
    CHECK(landclass_sum(f.c, 50, 50) == 9);
    landclass_update(f.c, (50 / 8) * 16 + 50 / 8);
    CHECK(f.net.map.landclass(50, 50) == 0);                                  // 9 / 16
    f.c.tables.set_u8(kDsSpriteKind + 0x36, static_cast<std::uint8_t>(-15));  // +4 per level
    landclass_update(f.c, (50 / 8) * 16 + 50 / 8);
    CHECK(f.net.map.landclass(50, 50) == 3);  // (180 + 9) / 16
}

TEST_CASE("track statistics: per DR entry with a positive count, 16-bit sums", "[sim][city]") {
    CityFixture f;
    // Entry 5: rail (kind 1) at levels 3 and 4, a tunnel piece (kind 5) at level 0; level 2 empty -> level 4 also
    // counts as bridge. Used by 3 cells.
    f.net.map.dr[5 * 12 + 0] = 0x45;
    f.net.map.dr[5 * 12 + 3] = 0x40;
    f.net.map.dr[5 * 12 + 4] = 0x40;
    f.net.map.dc[tr::kCellTypes + 5] = 3;
    f.net.map.dr[6 * 12 + 3] = 0x40;
    f.net.map.dc[tr::kCellTypes + 6] = 0xFFFF;  // negative count: ignored
    track_stats(f.c, f.state);
    CHECK(f.state.track_length == 6);
    CHECK(f.c.state.stats.tunnels == 3);
    CHECK(f.c.state.stats.bridges == 3);
}

TEST_CASE("hourly block update: wrap after 255, statistics with sums starting at 1", "[sim][city]") {
    CityFixture f;
    for (std::uint32_t s = 0; s < 256; ++s) {
        f.c.tables.set_u8(kDsBlockWeights + s, 0);
    }
    f.c.state.block_index = 255;
    city_block_update_hourly(f.c, f.state);
    CHECK(f.c.state.block_index == 0);
    CHECK(f.net.city.size_class == 0);       // (1 + 0) / 300
    CHECK(f.c.state.stats.population == 1);  // ((1 + 1 + 1) / 2 + 1) / 2
    rebuild_on_load(f.c, f.state);
    CHECK(f.c.state.stats.population == 0);        // load: sums from 0 (quirk 7)
    CHECK(f.c.state.stats.type == 4);              // all sums 0
    f.c.tables.set_u8(kDsBlockWeights + 0x00, 1);  // every cell c0 += 1
    rebuild_on_load(f.c, f.state);
    CHECK(f.c.state.stats.type == 0);
    CHECK(f.c.state.stats.population > 0);
}
