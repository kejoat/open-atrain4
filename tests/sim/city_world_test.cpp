// CityWorld hooks in the simulation: the jobs run at the hours the spec names, transport news go through news_event,
// a hostile takeover ends the game, and a multi-year synthetic run stays consistent.
#include "oa4/sim/city/city_world.hpp"

#include <catch2/catch_test_macros.hpp>
#include <numeric>

#include "city_test_util.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/transport_world.hpp"
#include "sim_test_util.hpp"

using namespace oa4::sim;
using namespace oa4::sim::city;
using oa4::sim::test::CityFixture;
namespace tr = oa4::sim::transport;

namespace {

struct Run {
    CityFixture f;
    tr::TransportWorld transport{f.net};
    CityWorld world{f.c, transport};
    std::unique_ptr<Simulation> sim;

    Run() {
        f.state.hour = 0;
        f.state.cash = 12'500'000;
        f.state.share_price.fill(300);
        f.state.share_price2.fill(300);
        f.state.shares_held[0] = 6000;  // scenario 1: the outside holder can never own more than half
        world.bind_state(f.state);
        stock_prices_daily(f.c, f.state);
        sim = std::make_unique<Simulation>(f.state, world);
        f.rng.set_trace(nullptr);
        f.c.rng = &sim->rng();
    }
};

std::uint32_t sum(const std::vector<std::uint16_t>& v, std::size_t from, std::size_t to) {
    return std::accumulate(v.begin() + static_cast<std::ptrdiff_t>(from), v.begin() + static_cast<std::ptrdiff_t>(to),
                           0U);
}

}  // namespace

TEST_CASE("CityWorld: stock prices at 04:00 on working days, history on Saturday", "[sim][city][world]") {
    Run r;
    std::vector<RngDraw> trace;
    r.sim->rng().set_trace(&trace);
    REQUIRE(test::run_to(*r.sim, 4, 1, 3));  // Tuesday 1 April
    trace.clear();
    REQUIRE(test::run_to(*r.sim, 4, 1, 4));
    CHECK(trace.size() >= 3 * kCompanyCount);  // the daily model ran
    REQUIRE(test::run_to(*r.sim, 4, 5, 1));    // Saturday 0:00 shifted the history
    CHECK(r.sim->state().share_price2 == r.sim->state().share_price);
    r.sim->rng().set_trace(nullptr);
}

TEST_CASE("CityWorld: a blocked vehicle's news 3 runs through news_event", "[sim][city][world]") {
    Run r;
    r.f.net.news.push_back({EventKind::transport_news, 3, 0});
    const std::int64_t cash = r.sim->state().cash;
    (void)r.sim->tick();
    CHECK(r.sim->state().cash == cash - 500'000);  // news 3: cash -500,000 (6.3)
    const Events ev = r.f.c.take_events();
    bool news3 = false;
    for (const Event& e : ev) {
        news3 = news3 || (e.kind == EventKind::news && e.a == 3);
    }
    CHECK(news3);
    CHECK(r.f.net.news.empty());
}

TEST_CASE("CityWorld: hostile takeover on Monday 0:00 ends the game", "[sim][city][world]") {
    Run r;
    r.sim->state().economy_phase = 0;
    r.sim->state().shares_held[0] = 0;
    r.f.c.state.market.outside_holder = 5000;
    std::uint64_t ticks = 0;
    while (r.sim->tick() == Outcome::running && ticks < 8 * kTicksPerDay) {
        ++ticks;
    }
    CHECK(r.sim->outcome() == Outcome::lost);
    CHECK(r.sim->state().takeover);
    CHECK(r.sim->state().weekday == 0);
}

TEST_CASE("multi-year synthetic run: growth, market and news stay consistent", "[sim][city][world][slow]") {
    Run r;
    CityFixture& f = r.f;
    // Four sites with full budgets, material piles around them, a factory with a yard.
    const std::array<std::array<int, 2>, 4> sites{{{30, 30}, {90, 40}, {50, 90}, {100, 100}}};
    for (std::size_t k = 0; k < sites.size(); ++k) {
        f.station(k, sites[k][0], sites[k][1], 3, 30'000);
        for (int dy = -12; dy <= 12; dy += 4) {
            for (int dx = -6; dx <= 6; dx += 3) {
                f.pile(sites[k][0] + dx, sites[k][1] + dy, 4);
            }
        }
    }
    f.net.map.db[5 * 16 + 3] = 0x38;
    f.type(64, 64, 5);
    REQUIRE(f.c.state.subs.alloc(0, 64, 64) == 0);
    tr::Cell yard = tr::neighbour(f.net.tables, 64, 64, 3);
    yard = tr::neighbour(f.net.tables, yard.x, yard.y, 3);
    f.type(yard.x, yard.y, 7);
    rebuild_on_load(f.c, r.sim->state());

    constexpr unsigned kYears = 2;
    for (unsigned month = 0; month < 12 * kYears; ++month) {
        for (std::uint64_t t = 0; t < 30ULL * kTicksPerDay; ++t) {
            REQUIRE(r.sim->tick() == Outcome::running);
        }
        const GameState& s = r.sim->state();
        REQUIRE_FALSE(s.validate().has_value());
        REQUIRE(sum(f.net.map.dc, 0, tr::kCellTypes) == 16384);
        REQUIRE(sum(f.net.map.dc, tr::kCellTypes, f.net.map.dc.size()) == 16384);
        REQUIRE(f.c.state.growth_index >= 0);
        REQUIRE(f.c.state.growth_index <= 100);
        REQUIRE(f.c.state.block_index <= 255);
        for (std::size_t k = 0; k < sites.size(); ++k) {
            REQUIRE(f.net.stations.stat(k, tr::kStatGrowth) <= 500);
        }
        REQUIRE(f.c.state.market.trend <= 10);
        REQUIRE(s.economy_phase <= 5);
        (void)f.c.take_events();
    }
    const Counters& c = f.c.state.counters;
    CHECK(c.sites > 0);
    CHECK(c.growth_steps + c.towers_started + c.business > 0);
    CHECK(c.factory_units > 0);
    CHECK(r.sim->state().year >= 2);
}
