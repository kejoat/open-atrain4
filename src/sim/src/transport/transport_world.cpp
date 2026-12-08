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
    // tweak.more_buses (#377): bus 21 + k (slot 52 + k) steps right after bus 1 + k (slot 30 + k) in the same tick, so
    // it keeps the 52-tick cadence and the original slots their order. An empty slot does nothing (vehicle_step
    // returns at model 0), so a game without the extra buses runs exactly as before.
    if (slot >= kFirstBusSlot && slot < kFirstBusSlot + kExtraBusSlots) {
        const unsigned extra = kFirstExtraBusSlot + (slot - kFirstBusSlot);
        if (net_->vehicles[extra].model != 0) {
            vehicle_step(*net_, state, extra);
        }
    }
}

void TransportWorld::on_super_projects(GameState& state) {
    (void)project_tick(*net_, state);
}

}  // namespace oa4::sim::transport
