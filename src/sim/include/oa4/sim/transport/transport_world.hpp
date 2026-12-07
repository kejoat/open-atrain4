#pragma once
// World hooks of the transport model: the vehicle step of every tick, the 0:00 and day-1 resets and the vehicle
// price table for the monthly valuation. Every other hook is passed on to `next` (the city/market world of M7, or
// the null world), so worlds can be chained.

#include "oa4/sim/transport/network.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim::transport {

class TransportWorld final : public World {
public:
    explicit TransportWorld(Network& net, World& next = null_world()) : net_(&net), next_(&next) {}

    [[nodiscard]] Network& network() noexcept { return *net_; }

    std::int32_t land_row_value(unsigned row) override { return next_->land_row_value(row); }
    std::uint16_t vehicle_price(std::uint8_t model) override { return net_->tables.price(model); }
    std::int32_t subsidiary_value_total() override { return next_->subsidiary_value_total(); }
    void subsidiary_month_results(std::vector<SubsidiaryMonth>& out) override { next_->subsidiary_month_results(out); }
    void on_weekly(GameState& state) override;
    void on_new_month(GameState& state) override { next_->on_new_month(state); }
    void on_season_changed(GameState& state) override { next_->on_season_changed(state); }
    void on_year_frozen(GameState& state) override { next_->on_year_frozen(state); }
    void on_hour(GameState& state) override { next_->on_hour(state); }
    void on_market_event(GameState& state) override { next_->on_market_event(state); }
    void on_daily_start(GameState& state) override;
    void on_weekday5(GameState& state) override { next_->on_weekday5(state); }
    void on_month_start(GameState& state) override;
    void on_fiscal_year_close(GameState& state) override { next_->on_fiscal_year_close(state); }
    void on_vehicle_step(GameState& state, unsigned slot) override;
    void on_super_projects(GameState& state) override;
    void on_town_growth(GameState& state) override { next_->on_town_growth(state); }

private:
    Network* net_;
    World* next_;
};

}  // namespace oa4::sim::transport
