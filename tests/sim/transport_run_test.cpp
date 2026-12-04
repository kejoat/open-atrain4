// Multi-day runs of the transport model inside the full tick driver (clock, economy, resets).
#include <catch2/catch_test_macros.hpp>

#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/transport_world.hpp"
#include "sim_test_util.hpp"
#include "transport_test_util.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::Line;

namespace {

// One train shuttling between station 0 (stop cell c2) and station 1 (c9), starting at c5 towards c9.
void setup(Line& l) {
    l.station(0, 1);
    l.station(1, 8);
    Vehicle& v = l.vehicle(0, test::kTrainModel, {5});
    v.last_x = static_cast<std::uint8_t>(l.c[1].x);
    v.last_y = static_cast<std::uint8_t>(l.c[1].y);
    l.state = GameState{};  // 1 April year 1, 0:00, Tuesday (working day)
    sync_economy(l.net, l.state);
}

}  // namespace

TEST_CASE("three days of one train between two stations", "[transport][sim]") {
    Line l;
    setup(l);
    TransportWorld world{l.net};
    Simulation sim{l.state, world};
    REQUIRE(sim.run_ticks(3ULL * kTicksPerDay) == Outcome::running);

    // Slot 0 moves on ticks 1 + 52 k: 432 turns. Arrivals every 13 turns from turn 3 (7 moves + 6 waiting turns),
    // boardings 3 turns after each arrival: 33 each.
    const Counters& c = l.net.counters;
    CHECK(c.arrivals == 33);
    CHECK(c.boardings == 33);
    CHECK(c.blocked_turns == 0);
    const std::uint32_t growth = l.net.stations.stat(0, kStatGrowth) + l.net.stations.stat(1, kStatGrowth);
    const std::uint32_t passengers = l.net.stations.stat(0, kStatPassengers) + l.net.stations.stat(1, kStatPassengers);
    const std::uint32_t revenue = l.net.stations.stat(0, kStatRevenue) + l.net.stations.stat(1, kStatRevenue);
    // stat 6 = boarded + arrived, stat 4 = 2 x arrived, arrived = boarded - load on board
    CHECK(growth == passengers - l.net.vehicles[0].load);
    CHECK(passengers > 0);
    // trains book R / 4 per arrival while stat 8 adds the undivided R
    const std::int32_t income = sim.state().income[0][2][0];
    CHECK(static_cast<std::uint32_t>(income) * 4 <= revenue);
    CHECK(revenue < static_cast<std::uint32_t>(income) * 4 + 4 * 33);
    CHECK(sim.state().income[1][2][0] == 0);
    // vehicle day counters are cleared at 0:00 and count only today
    CHECK(l.net.vehicles[0].income_today <= income);
    // station upkeep (2 x 3 units a day) reaches the economy through the GameState mirror
    CHECK(sim.state().stations[0].active);
    CHECK(sim.state().expense[0][2][0] >= 3 * 6);
}

TEST_CASE("transport draws no random numbers", "[transport][sim]") {
    Line l;
    setup(l);
    TransportWorld world{l.net};
    Simulation with_transport{l.state, world};
    test::CountingWorld counting;
    Simulation without{l.state, counting};
    REQUIRE(with_transport.run_ticks(2ULL * kTicksPerDay) == Outcome::running);
    REQUIRE(without.run_ticks(2ULL * kTicksPerDay) == Outcome::running);
    CHECK(l.net.counters.arrivals > 0);
    CHECK(with_transport.rng().state() == without.rng().state());
    CHECK(with_transport.rng().action_counter() == without.rng().action_counter());
}

TEST_CASE("TransportWorld supplies the vehicle prices of the valuation", "[transport]") {
    Line l;
    TransportWorld world{l.net};
    CHECK(world.vehicle_price(test::kTrainModel) == 6000);
    CHECK(world.vehicle_price(test::kBusModel) == 500);
}
