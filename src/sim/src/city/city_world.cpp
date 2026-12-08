#include "oa4/sim/city/city_world.hpp"

#include <algorithm>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/land.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/city/planes.hpp"
#include "oa4/sim/city/ships.hpp"
#include "oa4/sim/city/subsidiaries.hpp"
#include "oa4/sim/mod_hooks.hpp"

namespace oa4::sim::city {
namespace {

const GameState& bound(const GameState* state) {
    if (state == nullptr) {
        static const GameState fallback{};
        OA4_LOG_ERROR("city", "CityWorld: a valuation hook ran before any GameState was bound; using defaults");
        return fallback;
    }
    return *state;
}

}  // namespace

void CityWorld::on_new_game_list(GameState& state) {
    last_state_ = &state;
    (void)subsidiary_market_list(*city_, state);
}

void CityWorld::on_new_game_prices(GameState& state) {
    last_state_ = &state;
    stock_prices_daily(*city_, state);
}

void CityWorld::on_new_game_shares(GameState& state) {
    last_state_ = &state;
    City& c = *city_;
    c.state.market.outside_holder = scenario_outside_holder(c.state.scenario, c.net->rules.params);
    stock_weekly(c, state);  // already moves the outside holder in phase 0..1 (Como starts with 190)
    stock_on_load(c);
    OA4_LOG_DEBUG("city", "new game: outside holder {} A-IV volume {} (scenario {})", c.state.market.outside_holder,
                  c.state.market.volume[0], c.state.scenario);
}

std::int32_t CityWorld::land_row_value(unsigned row) {
    return city::land_row_value(*city_, row);
}

std::int32_t CityWorld::subsidiary_value_total() {
    return value_total(*city_, bound(last_state_));
}

void CityWorld::subsidiary_month_results(std::vector<SubsidiaryMonth>& out) {
    month_results(*city_, bound(last_state_), out);
}

void CityWorld::on_weekly(GameState& state) {
    last_state_ = &state;
    OA4_LOG_SCOPE("city_weekly", "date={}-{}-{}", state.year, state.month, state.day);
    inner_->on_weekly(state);  // transport's weekly part (e.g. the repeat mark of news 3, transport.md 4.7)
    stock_weekly(*city_, state);
    hooks::emit(city_->net->rules, HookId::market_weekly, {});
    news_countdown(*city_, state);
    news_random(*city_, state);
}

void CityWorld::on_new_month(GameState& state) {
    last_state_ = &state;
    news_new_month(*city_, state);
}

void CityWorld::on_year_frozen(GameState& state) {
    last_state_ = &state;
    inner_->on_year_frozen(state);
    // News 0x28 waits for June of the year after news 0x27 (city-and-market.md 6); keep it one year ahead.
    if (std::uint16_t& june = city_->state.news.june_year; june > 999) {
        --june;
        OA4_LOG_DEBUG("city", "year frozen at 999: news 0x28 now due in June of year {}", june);
    }
}

bool CityWorld::learning_mode() const noexcept {
    return oa4::sim::city::learning_mode(*city_);
}

void CityWorld::on_win_news(GameState& state) {
    last_state_ = &state;
    inner_->on_win_news(state);
    (void)news_event(*city_, state, 0x3A);  // English floppy: shown once (the event's used bit), no ending (#280)
}

void CityWorld::on_season_changed(GameState& state) {
    last_state_ = &state;  // the palette (stock bases) follows the season through BasePriceSource
}

void CityWorld::on_hour(GameState& state) {
    last_state_ = &state;
    City& c = *city_;
    if (state.hour == 4 && state.day_type == 0) {
        stock_prices_daily(c, state);
    }
    tower_storeys_hourly(c);
    const bool odd = (state.hour & 1U) != 0;
    if (odd) {
        stage_odd_hour(c);
    }
    city_block_update_hourly(c, state);
    if (odd && state.hour >= 9 && state.hour <= 19) {
        factory_production(c, state);
    }
    news_hourly(c, state);
}

void CityWorld::on_market_event(GameState& state) {
    last_state_ = &state;
    stock_broker_event(*city_, state);
}

void CityWorld::on_weekday5(GameState& state) {
    last_state_ = &state;
    stock_history_shift(state);
}

void CityWorld::on_fiscal_year_close(GameState& state) {
    last_state_ = &state;
    City& c = *city_;
    fiscal_year_close(c);
    // Annual report news (economy.md 7): loss -> 0x74, profit >= expenses / 10 -> 0x36.
    const std::int32_t profit = wrap_sub(state.revenue_col[11], state.expenses_col[11]);
    if (profit < 0) {
        (void)news_event(c, state, 0x74);
    } else if (profit >= state.expenses_col[11] / 10) {
        (void)news_event(c, state, 0x36);
    }
    inner_->on_fiscal_year_close(state);
}

void CityWorld::on_vehicle_step(GameState& state, unsigned slot) {
    last_state_ = &state;
    inner_->on_vehicle_step(state, slot);
    // News raised by vehicles (transport.md 4.7) run through news_event right away, like the original's call.
    Events& raised = city_->net->news;
    if (raised.empty()) {
        return;
    }
    const Events pending = std::exchange(raised, {});
    for (const Event& e : pending) {
        city_->events.push_back(e);
        if (e.kind == EventKind::transport_news && e.a > 0) {
            (void)news_event(*city_, state, static_cast<unsigned>(e.a));
        }
    }
}

void CityWorld::on_planes(GameState& state) {
    last_state_ = &state;
    planes_tick(*city_, state);
    inner_->on_planes(state);
}

void CityWorld::on_ships(GameState& state) {
    last_state_ = &state;
    ships_tick(*city_, state);
    inner_->on_ships(state);
}

void CityWorld::on_town_growth(GameState& state) {
    last_state_ = &state;
    town_growth_tick(*city_, state);
}

}  // namespace oa4::sim::city
