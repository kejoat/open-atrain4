#pragma once
// Seam between the economy core and the models of later milestones (map/city M3, transport M6, companies and stock
// market M7). The core calls these hooks at the points the specs name; the default implementations (world.cpp) are
// no-ops that return 0 and log a TODO at TRACE level. Hooks must not use another random generator than the Rng
// passed in (determinism).

#include <cstdint>
#include <vector>

#include "oa4/sim/game_state.hpp"

namespace oa4::sim {

enum class EventKind : std::uint8_t {
    loan_reminder,   // a = loan slot, b = due date (packed)
    loan_repaid,     // a = amount, b = slot
    tax_paid,        // a = amount
    interest_paid,   // a = amount
    dividends_paid,  // a = amount
    annual_report,   // a = last year's profit, b = advisor text id (0x6D, 0x6E, 0x6F)
    milestone,       // a = billions of DM reached (1, 5, 10, 15, 17)
    season_changed,  // a = new season
    game_won,
    game_lost,
    transport_news,    // a = news id (3 = blocked vehicle at 8:00, transport.md 4.7), b = vehicle slot
    news,              // a = news id fired by news_event (city-and-market.md 6.2)
    market_message,    // a = broker text id (city-and-market.md 4.7), b = portrait
    takeover_warning,  // a = outside holder's A-IV shares, b = half of the A-IV shares (4.5)
    milestone2,        // a = new level of the track-length milestone machine (economy.md 11)
    holiday_greeting,  // a = 2 Christmas / 3 New Year (the dialog passed to 403b:04d6, ui.md 3.3), b = portrait flags
};

struct Event {
    EventKind kind;
    std::int32_t a = 0;
    std::int32_t b = 0;
};
using Events = std::vector<Event>;

struct SubsidiaryMonth {  // one subsidiary object's monthly result (economy.md section 4)
    std::int32_t m = 0;   // monthly turnover T / 12
    std::int32_t r = 0;   // margin m * pct / 100
};

class World {
public:
    World() = default;
    World(const World&) = default;
    World& operator=(const World&) = default;
    World(World&&) = default;
    World& operator=(World&&) = default;
    virtual ~World() = default;

    // --- valuation inputs (M3/M7) ---
    // Land price sum of one map row (flat player-owned cells), row 0..127.
    [[nodiscard]] virtual std::int32_t land_row_value(unsigned row);
    // Vehicle price table (u16 at DS:0x00EA + 2 model).
    [[nodiscard]] virtual std::uint16_t vehicle_price(std::uint8_t model);
    // Sum over subsidiary objects of 25 x V (already adjusted by the economy phase).
    [[nodiscard]] virtual std::int32_t subsidiary_value_total();
    // Monthly results of all subsidiary objects (day 1, 0:00).
    virtual void subsidiary_month_results(std::vector<SubsidiaryMonth>& out);

    // --- jobs of later milestones, called in the original's order ---
    virtual void on_weekly(GameState& state);     // weekday wrap: stock volume, news timers
    virtual void on_new_month(GameState& state);  // month jump table news
    virtual void on_season_changed(GameState& state);
    // tweak.no_year_limit kept the year at 999 at the turn of the year (#58): dates after 999 move one year closer.
    virtual void on_year_frozen(GameState& state);
    // check_game_end of the English floppy reached the win cash (#280): news 0x3A, the game goes on.
    virtual void on_win_news(GameState& state);
    // The English floppy's learning mode is on (#281): its rules, the scenario word is 1. Only the city world knows.
    [[nodiscard]] virtual bool learning_mode() const noexcept;
    virtual void on_hour(GameState& state);                         // hour 4 stock prices, tiles, city blocks, ...
    virtual void on_market_event(GameState& state);                 // Tuesday 10:00
    virtual void on_daily_start(GameState& state);                  // clear per-vehicle daily counters
    virtual void on_weekday5(GameState& state);                     // stock market weekly job
    virtual void on_month_start(GameState& state);                  // clear monthly station/stop counters
    virtual void on_fiscal_year_close(GameState& state);            // copy subsidiary counters, then clear
    virtual void on_vehicle_step(GameState& state, unsigned slot);  // every tick (M6)
    // Main-loop step 12: the airport planes (transport.md 4.13), every tick after the vehicle.
    virtual void on_planes(GameState& state);
    // Main-loop step 13: the port ship (transport.md 4.12), every tick after the vehicle; it acts at sub-tick 7.
    virtual void on_ships(GameState& state);
    // Main-loop steps 14 / 15: the Super Project build ticks (super-projects.md 5.1), every tick after the vehicle.
    virtual void on_super_projects(GameState& state);
    virtual void on_town_growth(GameState& state);  // every 78 sub-ticks (M3)

    // --- new game from a map (economy.md 12), called by economy::start_new_game ---
    virtual void on_new_game_list(GameState& state);    // step 4: subsidiary market list (draws; clock = AV clock)
    virtual void on_new_game_prices(GameState& state);  // step 6: first stock prices (1 April year 1, 0:00)
    virtual void on_new_game_shares(GameState& state);  // steps 7-8: outside holder by scenario, volume step
};

// Shared do-nothing world for tests and as the default.
[[nodiscard]] World& null_world();

}  // namespace oa4::sim
