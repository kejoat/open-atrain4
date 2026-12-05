// Fast-forward speed of the tick driver (hidden: run with `oa4_tests "[bench]"`). Two synthetic workloads: one year of
// the city/market/news world, and two years of one train shuttling between two stations (the most frequent hook point,
// vehicle.arrived). Each prints the best of three runs in ticks per second; compare builds of the same preset.
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>

#include "city_test_util.hpp"
#include "oa4/sim/city/city_world.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/mod_hooks.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/transport_world.hpp"
#include "sim_test_util.hpp"
#include "transport_test_util.hpp"

using namespace oa4::sim;
namespace tr = oa4::sim::transport;

namespace {

// Hooks with a fixed subscriber set and empty bodies: the cost of the dispatch itself.
class EmptyHooks final : public ModHooks {
public:
    explicit EmptyHooks(std::initializer_list<HookId> ids) {
        for (const HookId id : ids) {
            subscribe(id);
        }
    }
    std::int64_t run_filter(HookId /*id*/, std::int64_t value, std::span<const std::int64_t> /*args*/,
                            const GameState& /*state*/) override {
        return value;
    }
    void run_event(const HookEvent& /*event*/, const GameState& /*state*/, EffectSink& /*sink*/) override {}
};

using Setup = std::function<void(Simulation&)>;

double best_of_three(const std::function<std::uint64_t(const Setup&)>& run, const Setup& setup) {
    double best = 0;
    for (int i = 0; i < 3; ++i) {
        const auto start = std::chrono::steady_clock::now();
        const std::uint64_t ticks = run(setup);
        const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
        best = std::max(best, static_cast<double>(ticks) / took.count());
    }
    return best;
}

std::uint64_t city_year(const Setup& setup) {
    test::CityFixture f;
    tr::TransportWorld transport{f.net};
    city::CityWorld world{f.c, transport};
    f.state.hour = 0;
    f.state.cash = 12'500'000;
    f.state.share_price.fill(300);
    f.state.share_price2.fill(300);
    f.state.shares_held[0] = 6000;
    world.bind_state(f.state);
    city::stock_prices_daily(f.c, f.state);
    Simulation sim{f.state, world};
    sim.attach(&f.net, &f.c);
    f.rng.set_trace(nullptr);
    f.c.rng = &sim.rng();
    if (setup) {
        setup(sim);
    }
    const std::array<std::array<int, 2>, 4> sites{{{30, 30}, {90, 40}, {50, 90}, {100, 100}}};
    for (std::size_t k = 0; k < sites.size(); ++k) {
        f.station(k, sites[k][0], sites[k][1], 3, 30'000);
        for (int dy = -12; dy <= 12; dy += 4) {
            for (int dx = -6; dx <= 6; dx += 3) {
                f.pile(sites[k][0] + dx, sites[k][1] + dy, 4);
            }
        }
    }
    city::rebuild_on_load(f.c, sim.state());
    constexpr std::uint64_t kTicks = 365ULL * kTicksPerDay;
    REQUIRE(sim.run_ticks(kTicks) == Outcome::running);
    return kTicks;
}

std::uint64_t train_days(const Setup& setup) {
    test::Line l;
    l.station(0, 1);
    l.station(1, 8);
    tr::Vehicle& v = l.vehicle(0, test::kTrainModel, {5});
    v.last_x = static_cast<std::uint8_t>(l.c[1].x);
    v.last_y = static_cast<std::uint8_t>(l.c[1].y);
    l.state = GameState{};
    tr::sync_economy(l.net, l.state);
    tr::TransportWorld world{l.net};
    Simulation sim{l.state, world};
    sim.attach(&l.net, nullptr);
    if (setup) {
        setup(sim);
    }
    constexpr std::uint64_t kTicks = 730ULL * kTicksPerDay;
    REQUIRE(sim.run_ticks(kTicks) == Outcome::running);
    return kTicks;
}

}  // namespace

TEST_CASE("benchmark: fast-forward speed with and without mod hooks", "[.][bench][sim][hooks]") {
    // On the heap like the game's LuaModHooks.
    const auto none = std::make_unique<EmptyHooks>(std::initializer_list<HookId>{});
    const auto arrived = std::make_unique<EmptyHooks>(std::initializer_list<HookId>{HookId::vehicle_arrived});
    const Setup attach_none = [&none](Simulation& sim) { sim.set_hooks(none.get()); };
    const Setup attach_arrived = [&arrived](Simulation& sim) { sim.set_hooks(arrived.get()); };
    // Workloads of one kind back to back: alternating them made single runs bimodal on the test machine.
    std::printf("train days, no hooks:              %10.0f ticks/s\n", best_of_three(train_days, {}));
    std::printf("train days, hooks, no subscriber:  %10.0f ticks/s\n", best_of_three(train_days, attach_none));
    std::printf("train days, empty vehicle.arrived: %10.0f ticks/s\n", best_of_three(train_days, attach_arrived));
    std::printf("city year,  no hooks:              %10.0f ticks/s\n", best_of_three(city_year, {}));
    std::printf("city year,  hooks, no subscriber:  %10.0f ticks/s\n", best_of_three(city_year, attach_none));
}
