#include "oa4/sim/world.hpp"

#include "oa4/core/log.hpp"

namespace oa4::sim {

// Every default logs once per call at TRACE so a trace shows which later-milestone jobs are not modelled yet.
#define OA4_WORLD_TODO(what) OA4_LOG_TRACE("sim", "World: TODO({}) not modelled yet", what)

std::int32_t World::land_row_value(unsigned row) {
    OA4_WORLD_TODO("land_row_value M3");
    (void)row;
    return 0;
}
std::uint16_t World::vehicle_price(std::uint8_t model) {
    OA4_WORLD_TODO("vehicle_price M6");
    (void)model;
    return 0;
}
std::int32_t World::subsidiary_value_total() {
    OA4_WORLD_TODO("subsidiary_value_total M7");
    return 0;
}
void World::subsidiary_month_results(std::vector<SubsidiaryMonth>& out) {
    OA4_WORLD_TODO("subsidiary_month_results M7");
    out.clear();
}
void World::on_weekly(GameState& /*state*/) {
    OA4_WORLD_TODO("weekly jobs M7");
}
void World::on_new_month(GameState& /*state*/) {
    OA4_WORLD_TODO("new month news M7");
}
void World::on_year_frozen(GameState& /*state*/) {}
void World::on_win_news(GameState& /*state*/) {}
bool World::learning_mode() const noexcept {
    return false;
}
void World::on_season_changed(GameState& /*state*/) {
    OA4_WORLD_TODO("season change M3");
}
void World::on_hour(GameState& /*state*/) {
    OA4_WORLD_TODO("hourly map/city/stock jobs M3/M7");
}
void World::on_market_event(GameState& /*state*/) {
    OA4_WORLD_TODO("market event M7");
}
void World::on_daily_start(GameState& /*state*/) {
    OA4_WORLD_TODO("clear vehicle daily counters M6");
}
void World::on_weekday5(GameState& /*state*/) {
    OA4_WORLD_TODO("stock weekly job M7");
}
void World::on_month_start(GameState& /*state*/) {
    OA4_WORLD_TODO("clear monthly station counters M6");
}
void World::on_fiscal_year_close(GameState& /*state*/) {
    OA4_WORLD_TODO("subsidiary year counters M7");
}
void World::on_vehicle_step(GameState& /*state*/, unsigned /*slot*/) {
    OA4_WORLD_TODO("vehicle_step M6");
}
void World::on_planes(GameState& /*state*/) {}
void World::on_ships(GameState& /*state*/) {}
void World::on_super_projects(GameState& /*state*/) {}
void World::on_town_growth(GameState& /*state*/) {
    OA4_WORLD_TODO("town growth M3");
}
void World::on_new_game_list(GameState& /*state*/) {
    OA4_WORLD_TODO("new game: subsidiary market list M7");
}
void World::on_new_game_prices(GameState& /*state*/) {
    OA4_WORLD_TODO("new game: first stock prices M7");
}
void World::on_new_game_shares(GameState& /*state*/) {
    OA4_WORLD_TODO("new game: outside holder and volume step M7");
}

World& null_world() {
    static World world;
    return world;
}

}  // namespace oa4::sim
