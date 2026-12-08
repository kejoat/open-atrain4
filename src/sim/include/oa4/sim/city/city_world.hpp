#pragma once
// World hooks of the city, land, subsidiary, stock-market and news rules (M7). CityWorld is the outermost world:
// the transport hooks (vehicle step, daily/monthly resets, vehicle prices) go to `inner` (normally a
// transport::TransportWorld), everything else is handled here in the original's order (city-and-market.md 0).
//
// Usage: Network net; City city{net}; TransportWorld tw{net}; CityWorld world{city, tw};
//        Simulation sim{state, world}; city.rng = &sim.rng();

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim::city {

class CityWorld final : public World {
public:
    explicit CityWorld(City& city, World& inner = null_world()) : city_(&city), inner_(&inner) {}

    [[nodiscard]] City& city() noexcept { return *city_; }
    // The valuation hooks (land rows, subsidiary values and results) receive no GameState; they read the state of
    // the latest hook call or the one bound here (e.g. before economy::start_new_game runs).
    void bind_state(const GameState& state) noexcept { last_state_ = &state; }

    std::int32_t land_row_value(unsigned row) override;
    std::uint16_t vehicle_price(std::uint8_t model) override { return inner_->vehicle_price(model); }
    std::int32_t subsidiary_value_total() override;
    void subsidiary_month_results(std::vector<SubsidiaryMonth>& out) override;
    void on_weekly(GameState& state) override;
    void on_new_month(GameState& state) override;
    void on_season_changed(GameState& state) override;
    void on_year_frozen(GameState& state) override;
    void on_win_news(GameState& state) override;
    [[nodiscard]] bool learning_mode() const noexcept override;
    void on_hour(GameState& state) override;
    void on_market_event(GameState& state) override;
    void on_daily_start(GameState& state) override { inner_->on_daily_start(state); }
    void on_weekday5(GameState& state) override;
    void on_month_start(GameState& state) override { inner_->on_month_start(state); }
    void on_fiscal_year_close(GameState& state) override;
    void on_vehicle_step(GameState& state, unsigned slot) override;
    void on_planes(GameState& state) override;
    void on_ships(GameState& state) override;
    void on_super_projects(GameState& state) override { inner_->on_super_projects(state); }
    void on_town_growth(GameState& state) override;
    // New game (economy.md 12): the subsidiary market list (step 4), the first stock prices (step 6), and the
    // scenario's outside holder, one stock_weekly volume step and the scenario divisor (steps 7-8).
    void on_new_game_list(GameState& state) override;
    void on_new_game_prices(GameState& state) override;
    void on_new_game_shares(GameState& state) override;

private:
    City* city_;
    World* inner_;
    const GameState* last_state_ = nullptr;
};

}  // namespace oa4::sim::city
