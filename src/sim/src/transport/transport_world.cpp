#include "oa4/sim/transport/transport_world.hpp"

#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::sim::transport {

void TransportWorld::on_daily_start(GameState& state) {
    daily_reset(*net_);
    next_->on_daily_start(state);
}

void TransportWorld::on_weekly(GameState& state) {
    news_weekly(*net_);
    next_->on_weekly(state);
}

void TransportWorld::on_month_start(GameState& state) {
    monthly_reset(*net_);
    next_->on_month_start(state);
}

void TransportWorld::on_vehicle_step(GameState& state, unsigned slot) {
    vehicle_step(*net_, state, slot);
}

void TransportWorld::on_super_projects(GameState& state) {
    (void)project_tick(*net_, state);
}

}  // namespace oa4::sim::transport
