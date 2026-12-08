// Port ships (docs/spec/transport.md 4.12) on the synthetic city fixture turned into open sea: the record of a new
// port, a full trip (approach, docking, trade, undocking, leaving), the pieces it leaves on the map, both trades and
// the removal of the port. The exact original behaviour is checked by the oracle lock-step (docs/re).
#include "oa4/sim/city/ships.hpp"

#include <catch2/catch_test_macros.hpp>
#include <optional>

#include "city_test_util.hpp"

using namespace oa4::sim;
using oa4::sim::test::CityFixture;
namespace ct = oa4::sim::city;
namespace tr = oa4::sim::transport;

namespace {

constexpr int kDockX = 64;
constexpr int kDockY = 64;

struct Harbour : CityFixture {
    int shore = -1;  // the dock's sea side (a direction whose way out does not cross the top edge); land the other way
    int top = -1;    // a sea side whose way out crosses the top edge (no trip, 4.12 quirk)
    tr::Cell land1{};
    tr::Cell land2{};
    Harbour() {
        net.map.db[3] = ct::kSeaSprite;  // cell type 0 (every cell) is water at level 3
        for (const int d : {5, 3, 7, 1}) {
            ShipRecord r{.dock = {kDockX, kDockY}, .dir = static_cast<std::int16_t>(d)};
            const int row = ct::ship_plan(c, r);
            if (row >= 0 && shore < 0) {
                shore = d;
            } else if (row < 0 && top < 0) {
                top = d;
            }
        }
        // Two land cells (sprite 0x01) behind the dock, away from the ship's cells.
        land1 = tr::neighbour(net.tables, kDockX, kDockY, (shore + 4) & 7);
        land2 = tr::neighbour(net.tables, land1.x, land1.y, (shore + 4) & 7);
        type(land1.x, land1.y, 1);
        type(land2.x, land2.y, 1);
    }
    // One ship step at sub-tick 7 of the given hour.
    void hour(int h) {
        state.hour = static_cast<std::uint16_t>(h);
        state.sub_tick = 7;
        ct::ships_tick(c, state);
    }
    // Runs hours (never 14:00) until the phase is `phase`; false after `limit` hours.
    bool until(int phase, int limit = 400) {
        for (int i = 0; i < limit; ++i) {
            if (state.ships.phase == phase) {
                return true;
            }
            hour(10);
        }
        return state.ships.phase == phase;
    }
    [[nodiscard]] int pieces() const {
        int n = 0;
        for (int y = 0; y < tr::kMapSize; ++y) {
            for (int x = 0; x < tr::kMapSize; ++x) {
                const std::uint8_t t = net.map.track_sprite(x, y, ct::kShipLevel);
                n += t >= 0x12 && t <= 0x1D ? 1 : 0;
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

TEST_CASE("ships: a port on open sea gets a record with a route to the map edge", "[sim][ships]") {
    Harbour f;
    REQUIRE(ct::ship_route(f.c, kDockX, kDockY, f.shore) >= 0);
    REQUIRE(ct::ship_add(f.c, f.state, kDockX, kDockY, f.shore) == 0);
    const ShipRecord& r = f.state.ships.records[0];
    CHECK((r.active == 1 && r.dock == ShipCell{kDockX, kDockY} && r.dir == f.shore && r.cargo == 1));
    CHECK(r.in_dir % 2 == 1);
    const bool outside = r.edge.x < 0 || r.edge.y < 0 || r.edge.x > 127 || r.edge.y > 127;
    CHECK(outside);
    // Five records at most.
    for (int i = 1; i < 5; ++i) {
        CHECK(ct::ship_add(f.c, f.state, 10 + 4 * i, 20, f.shore) == i);
    }
    CHECK(ct::ship_add(f.c, f.state, 50, 20, f.shore) == -1);
}

TEST_CASE("ships: a trip unloads 2 units, a later empty trip buys them back", "[sim][ships]") {
    Harbour f;
    REQUIRE(ct::ship_add(f.c, f.state, kDockX, kDockY, f.shore) == 0);
    f.state.ships.phase = 0;
    f.state.ships.current = 4;  // the search starts behind the current record
    f.hour(13);
    CHECK(f.state.ships.phase == 0);  // trips start at 14:00 only
    f.hour(14);
    REQUIRE(f.state.ships.phase == 1);
    CHECK(f.state.ships.current == 0);
    CHECK(f.state.ships.mid == f.state.ships.records[0].edge);
    CHECK(f.state.ships.cargo == 2);

    const std::int64_t cash = f.state.cash;
    REQUIRE(f.until(3));
    CHECK(f.state.ships.mid == ShipCell{kDockX, kDockY});
    CHECK(f.state.cash == cash);  // the trade comes in the first hour at the dock
    f.hour(10);
    CHECK(f.pieces() == 3);
    CHECK(f.state.cash == cash - 60);  // 30 per unit of the 2
    CHECK(f.units_at(f.land1.x, f.land1.y) + f.units_at(f.land2.x, f.land2.y) == 2);
    CHECK(f.state.ships.cargo == 0);
    CHECK(f.state.ships.records[0].cargo == 1);
    CHECK(f.counts_consistent());

    REQUIRE(f.until(4, 30));
    REQUIRE(f.until(0));
    CHECK(f.pieces() == 0);
    CHECK(f.counts_consistent());

    // An empty ship takes the 2 units back at 90 each.
    f.state.ships.records[0].cargo = 0;
    f.hour(14);
    REQUIRE(f.state.ships.phase == 1);
    CHECK(f.state.ships.cargo == 0);
    REQUIRE(f.until(3));
    f.hour(10);
    CHECK(f.state.cash == cash - 60 + 180);
    CHECK(f.units_at(f.land1.x, f.land1.y) + f.units_at(f.land2.x, f.land2.y) == 0);
    CHECK(f.state.ships.cargo == 2);
    CHECK(f.state.ships.records[0].cargo == 0);
}

TEST_CASE("ships: removing the port sends its ship away, the other records stay", "[sim][ships]") {
    Harbour f;
    REQUIRE(ct::ship_add(f.c, f.state, kDockX, kDockY, f.shore) == 0);
    REQUIRE(ct::ship_add(f.c, f.state, 20, 30, f.shore) == 1);
    f.state.ships.current = 1;
    f.hour(14);
    REQUIRE(f.state.ships.current == 0);
    f.hour(15);
    f.hour(16);
    REQUIRE(f.state.ships.phase == 1);
    ct::ships_remove(f.state, kDockX, kDockY);
    CHECK(f.state.ships.records[0].active == 0);
    CHECK(f.state.ships.records[1].active == 1);
    CHECK(f.state.ships.phase == 5);
    CHECK(f.state.ships.dir == ((f.state.ships.records[0].in_dir + 4) & 7));
    REQUIRE(f.until(0));
    CHECK(f.pieces() == 0);
    // The next trip is the other port's.
    f.hour(14);
    CHECK((f.state.ships.phase == 1 && f.state.ships.current == 1));
}

TEST_CASE("ships: a way out across the top edge never starts a trip (quirk)", "[sim][ships]") {
    Harbour f;
    REQUIRE(f.top >= 0);
    REQUIRE(ct::ship_add(f.c, f.state, kDockX, kDockY, f.top) == 0);
    CHECK(f.state.ships.records[0].edge.y < 0);
    f.state.ships.phase = 0;
    f.hour(14);
    CHECK(f.state.ships.phase == 0);  // the record was found, its plan answered a negative row
    CHECK(f.state.ships.current == 0);
}

TEST_CASE("ships: no record in use leaves the machine idle (-1)", "[sim][ships]") {
    Harbour f;
    f.state.ships.phase = 0;
    f.hour(14);
    CHECK(f.state.ships.phase == -1);
    f.state.sub_tick = 8;
    f.state.ships.records[2].active = 1;
    ct::ships_tick(f.c, f.state);
    CHECK(f.state.ships.phase == -1);  // only sub-tick 7 counts
}

// --- tweak.more_ports (issue #363, transport.md 3.8.5j) ---

TEST_CASE("ships: a sixth port gets no record without the switch, its own with tweak.more_ports",
          "[sim][ships][limits]") {
    Harbour f;
    for (int k = 0; k < 5; ++k) {
        REQUIRE(ct::ship_add(f.c, f.state, 20 + 8 * k, 30, f.shore) == k);
    }
    CHECK(ct::ship_add(f.c, f.state, kDockX, kDockY, f.shore) == -1);  // the original's five records
    CHECK(f.state.ships.records.size() == kShipRecords);

    f.net.rules.tweak.more_ports = true;
    REQUIRE(ct::ship_add(f.c, f.state, kDockX, kDockY, f.shore) == 5);
    REQUIRE(ct::ship_add(f.c, f.state, kDockX + 8, kDockY, f.shore) == 6);
    CHECK(f.state.ships.records.size() == 7);
    // The trips go round all seven records: after record 4 come 5 and 6, then 0 again.
    f.state.ships.current = 4;
    f.state.ships.phase = 0;
    f.hour(14);
    CHECK(f.state.ships.current == 5);
    REQUIRE(f.until(0, 2000));
    f.hour(14);
    CHECK(f.state.ships.current == 6);
    REQUIRE(f.until(0, 2000));
    f.hour(14);
    CHECK(f.state.ships.current == 0);
    // Removing the last port drops its record; record 5 stays while its port stands.
    ct::ships_remove(f.state, kDockX + 8, kDockY);
    CHECK(f.state.ships.records.size() == 6);
    ct::ships_remove(f.state, kDockX, kDockY);
    CHECK(f.state.ships.records.size() == kShipRecords);
    CHECK(f.state.validate() == std::nullopt);
}
