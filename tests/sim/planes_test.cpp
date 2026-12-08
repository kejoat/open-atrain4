// Airport planes (docs/spec/transport.md 4.13) on the synthetic city fixture (flat ground at level 3): the records of
// a new airport, the approach, the landing income, the pieces a plane draws (DB in the air, DR on the ground, rows
// from 127 on folded up), take-off and climb-out, a blocked approach lane and the removal. The exact original
// behaviour is checked by the oracle lock-step (docs/spec/transport.md 4.13, "Verified").
#include "oa4/sim/city/planes.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <optional>

#include "city_test_util.hpp"

using namespace oa4::sim;
using oa4::sim::test::CityFixture;
namespace ct = oa4::sim::city;
namespace tr = oa4::sim::transport;

namespace {

constexpr int kAirportX = 64;
constexpr int kAirportY = 40;
constexpr int kGround = 3;

struct Airfield : CityFixture {
    Airfield() {
        c.state.stats.airport = 1;
        ct::planes_place(c, state, kAirportX, kAirportY);
    }
    [[nodiscard]] PlaneCell nb(PlaneCell p, int d, int n = 1) const {
        for (int k = 0; k < n; ++k) {
            const tr::Cell q = tr::neighbour(net.tables, p.x, p.y, d);
            p.x = static_cast<std::int16_t>(q.x);
            p.y = static_cast<std::int16_t>(q.y);
        }
        return p;
    }
    // 11 ticks: every record takes exactly one step.
    void cycle() {
        for (int k = 0; k < ct::kPlaneTicks; ++k) {
            ct::planes_tick(c, state);
        }
    }
    [[nodiscard]] const PlaneRecord& rec(std::size_t i) const { return state.planes.records[i]; }
    // Where 4fa9:0a02 draws a plane cell; nullopt when it is not drawn.
    [[nodiscard]] static std::optional<PlaneCell> drawn(PlaneCell p) {
        if (p.y >= 127) {
            const int d = (p.y - 126) / 2;
            p.level = static_cast<std::int16_t>(p.level - d);
            p.y = static_cast<std::int16_t>(p.y - 2 * d);
        }
        if (p.level < 1 || p.x < 0 || p.y < 0 || p.x > 127 || p.y > 127) {
            return std::nullopt;
        }
        return p;
    }
    [[nodiscard]] std::uint8_t piece(PlaneCell p) const {
        return p.level > kGround ? net.map.cell_sprite(p.x, p.y, p.level) : net.map.track_sprite(p.x, p.y, p.level);
    }
    [[nodiscard]] int pieces() const {
        int n = 0;
        for (int y = 0; y < tr::kMapSize; ++y) {
            for (int x = 0; x < tr::kMapSize; ++x) {
                for (int l = 0; l < 16; ++l) {
                    n += net.map.cell_sprite(x, y, l) == ct::kPlaneSprite ? 1 : 0;
                    n += net.map.track_sprite(x, y, l) == ct::kPlaneSprite ? 1 : 0;
                }
            }
        }
        return n;
    }
    [[nodiscard]] bool counts_consistent() const {
        tr::MapLayers copy = net.map;
        copy.recount();
        return copy.dc == net.map.dc;
    }
};

}  // namespace

TEST_CASE("planes: a new airport sets up both records away, ready to approach", "[sim][planes]") {
    Airfield f;
    const PlaneCell home0 = f.nb(f.nb(PlaneCell{kAirportX, kAirportY, 0}, 5, 2), 3, 7);
    const PlaneCell home1 = f.nb(home0, 5);
    for (std::size_t i = 0; i < 2; ++i) {
        const PlaneRecord& r = f.rec(i);
        const PlaneCell home = i == 0 ? home0 : home1;
        CHECK((r.active == 1 && r.dir == 7 && r.phase == 4 && r.counter == 0));
        CHECK((r.home_x == home.x && r.home_y == home.y && r.ground == kGround));
        const PlaneCell lift = f.nb(home, 7, 4);
        CHECK((r.liftoff_x == lift.x && r.liftoff_y == lift.y));
        const PlaneCell desc = f.nb(home, 3, 35 - 2 * kGround);
        CHECK((r.descent_x == desc.x && r.descent_y == desc.y));
        CHECK((r.entry.x <= 0 || r.entry.y > 142));
        CHECK(r.entry.level == 15);
        CHECK(r.approach == (r.descent_y > r.entry.y ? 6 : 5));
        CHECK((r.pos == r.entry && r.prev == r.entry));
    }
    CHECK(f.state.planes.last == 1);
    CHECK(f.pieces() == 0);  // nothing drawn before the first move
}

TEST_CASE("planes: approach, landing for 700, take-off and climb-out", "[sim][planes]") {
    Airfield f;
    const std::int64_t cash = f.state.cash;
    int landings = 0;
    bool seen_air = false;
    bool seen_fold = false;
    for (int n = 0; n < 2000 && landings < 1; ++n) {
        const std::int16_t before = f.rec(0).phase;
        f.cycle();
        const PlaneRecord& r = f.rec(0);
        if (r.pos != r.prev && r.phase != 4) {
            const auto d = Airfield::drawn(r.pos);
            if (d) {
                CHECK(f.piece(*d) == ct::kPlaneSprite);
                seen_air = seen_air || d->level > kGround;
                seen_fold = seen_fold || r.pos.y >= 127;
            }
        }
        landings += before == 6 && r.phase == 1 ? 1 : 0;
    }
    REQUIRE(landings == 1);
    CHECK((seen_air && seen_fold));
    const PlaneRecord& r = f.rec(0);
    CHECK((r.pos.x == r.home_x && r.pos.y == r.home_y && r.pos.level == kGround && r.counter == 300));
    CHECK(f.net.map.track_sprite(r.home_x, r.home_y, kGround) == ct::kPlaneSprite);  // parked: a DR piece
    CHECK(f.state.cash - cash == 700 * (1 + (f.rec(1).phase == 1 ? 1 : 0)));
    CHECK(f.counts_consistent());

    // 300 steps parked, then the run to the lift-off cell and the climb until the plane leaves the map.
    for (int n = 0; n < 301; ++n) {
        f.cycle();
    }
    CHECK(f.rec(0).phase == 2);
    for (int n = 0; n < 400 && f.rec(0).phase != 4; ++n) {
        f.cycle();
    }
    REQUIRE(f.rec(0).phase == 4);
    CHECK(f.net.map.track_sprite(r.home_x, r.home_y, kGround) == tr::kNoSprite);
    CHECK(f.rec(0).counter == 700);  // city size 0, record 0 steps at countdown 0
    // Quirk: the last cell drawn on the climb-out keeps its piece.
    if (const auto last = Airfield::drawn(f.rec(0).prev)) {
        CHECK(f.piece(*last) == ct::kPlaneSprite);
    }
    CHECK(f.counts_consistent());
}

TEST_CASE("planes: a blocked approach lane makes the plane wait 100 steps", "[sim][planes]") {
    Airfield f;
    const PlaneRecord& r = f.rec(0);
    // The first tested lane cell: 7 cells behind home, one level above its ground.
    const PlaneCell lane = f.nb(PlaneCell{r.home_x, r.home_y, 0}, 3, 7);
    REQUIRE(f.net.map.set_cell_sprite(lane.x, lane.y, kGround + 1, 0x01));
    f.cycle();  // record 1 steps in the first cycle, record 0 at the start of the second
    f.cycle();
    CHECK((r.phase == 4 && r.counter == 100));
    REQUIRE(f.net.map.set_cell_sprite(lane.x, lane.y, kGround + 1, tr::kNoSprite));
    for (int n = 0; n < 101; ++n) {
        f.cycle();
    }
    CHECK(r.phase == r.approach);
}

TEST_CASE("planes: removing the airport switches both records off and erases the planes", "[sim][planes]") {
    Airfield f;
    for (int n = 0; n < 60; ++n) {
        f.cycle();
    }
    REQUIRE(f.pieces() > 0);
    f.c.state.stats.airport = 0;
    ct::planes_tick(f.c, f.state);
    CHECK((f.rec(0).active == 0 && f.rec(1).active == 0));
    CHECK(f.pieces() == 0);
    CHECK(f.counts_consistent());
    const Planes before = f.state.planes;
    f.cycle();
    CHECK(f.state.planes == before);  // switched off: no step, the countdown stands
}

TEST_CASE("planes: record 0 steps at countdown 0, record 1 at 6", "[sim][planes]") {
    Airfield f;
    ct::planes_tick(f.c, f.state);  // 0 -> -1 -> 11, no step
    CHECK(f.state.planes.countdown == 11);
    CHECK((f.rec(0).phase == 4 && f.rec(1).phase == 4));
    for (int k = 0; k < 5; ++k) {
        ct::planes_tick(f.c, f.state);
    }
    CHECK(f.state.planes.countdown == 6);
    CHECK((f.rec(0).phase == 4 && f.rec(1).phase != 4 && f.state.planes.last == 1));
    for (int k = 0; k < 6; ++k) {
        ct::planes_tick(f.c, f.state);
    }
    CHECK(f.state.planes.countdown == 11);
    CHECK((f.rec(0).phase != 4 && f.state.planes.last == 0));
}

TEST_CASE("planes: placement gives the records of the original's Wien and Vancouver map files", "[sim][planes]") {
    // Words the original's 4fa9:0000 left in the AV.DAT of both maps (the parking cells have ground level 3 there, as
    // on the fixture; the setup reads nothing else of the map).
    struct Expect {
        PlaneCell home;
        PlaneCell entry;
        int approach;
        PlaneCell lift;
        PlaneCell descent;
    };
    const std::array<std::array<Expect, 2>, 2> maps{{
        {{{{107, 114}, {92, 143, 15}, 5, {109, 110}, {92, 143}},
          {{107, 115}, {93, 143, 14}, 6, {109, 111}, {93, 144}}}},
        {{{{61, 79}, {29, 143, 15}, 5, {63, 75}, {47, 108}}, {{62, 80}, {30, 143, 15}, 5, {64, 76}, {47, 109}}}},
    }};
    for (const auto& m : maps) {
        CityFixture f;
        // The cursor cell: back from the first parking cell (7 steps of direction 3, then 2 of direction 5).
        tr::Cell c{m[0].home.x, m[0].home.y};
        for (int k = 0; k < 7; ++k) {
            c = tr::neighbour(f.net.tables, c.x, c.y, 7);
        }
        for (int k = 0; k < 2; ++k) {
            c = tr::neighbour(f.net.tables, c.x, c.y, 1);
        }
        ct::planes_place(f.c, f.state, c.x, c.y);
        for (std::size_t i = 0; i < 2; ++i) {
            const PlaneRecord& r = f.state.planes.records[i];
            const Expect& e = m[i];
            CHECK((r.home_x == e.home.x && r.home_y == e.home.y && r.ground == kGround));
            CHECK(r.entry == e.entry);
            CHECK(r.approach == e.approach);
            CHECK((r.liftoff_x == e.lift.x && r.liftoff_y == e.lift.y));
            CHECK((r.descent_x == e.descent.x && r.descent_y == e.descent.y));
        }
    }
}

// --- tweak.more_airports (issue #363, transport.md 3.8.5j) ---

TEST_CASE("planes: a further airport gets its own pair, stepping with records 0 and 1", "[sim][planes][limits]") {
    Airfield f;
    f.net.rules.tweak.more_airports = true;
    f.c.state.stats.airport = 2;  // the building tool counts the new airport first
    ct::planes_place(f.c, f.state, kAirportX - 30, kAirportY);
    REQUIRE(f.state.planes.records.size() == 4);
    CHECK(f.rec(2).home_x != f.rec(0).home_x);
    CHECK((f.rec(2).active == 1 && f.rec(3).active == 1));
    // Countdown 6: the odd records step (1 and 3), at 0 the even ones (0 and 2).
    for (int k = 0; k < 6; ++k) {
        ct::planes_tick(f.c, f.state);
    }
    CHECK((f.rec(1).phase != 4 && f.rec(3).phase != 4 && f.rec(0).phase == 4 && f.rec(2).phase == 4));
    for (int k = 0; k < 6; ++k) {
        ct::planes_tick(f.c, f.state);
    }
    CHECK((f.rec(0).phase != 4 && f.rec(2).phase != 4));
    for (int n = 0; n < 60; ++n) {
        f.cycle();
    }
    // Removing the first airport erases only its planes; the second's pair moves up.
    const std::int16_t second = f.rec(2).home_x;
    REQUIRE(ct::planes_remove_airport(f.c, f.state, kAirportX, kAirportY));
    REQUIRE(f.state.planes.records.size() == 2);
    CHECK(f.rec(0).home_x == second);
    CHECK(f.counts_consistent());
    CHECK_FALSE(ct::planes_remove_airport(f.c, f.state, kAirportX, kAirportY));  // no pair parks there any more
    // Without an airport the original's removal: every record off, the list back to two.
    f.c.state.stats.airport = 0;
    ct::planes_tick(f.c, f.state);
    CHECK((f.rec(0).active == 0 && f.rec(1).active == 0));
    CHECK(f.pieces() == 0);
}
