#pragma once
// Validation and execution of player commands (command.hpp) on the simulation state. apply() is the only place that
// changes state; validate() runs apply() on a copy, so both always agree ("same validity").

#include <cstdint>
#include <functional>
#include <string_view>

#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/rules.hpp"

namespace oa4::sim::transport {
struct Network;
}
namespace oa4::sim::city {
struct City;
}

namespace oa4::sim::cmd {

// Player controls that change only the pace, not the results; kept with the simulation so replays carry them.
struct Controls {
    std::int32_t speed = 40;  // 0..80
    bool paused = false;
    bool operator==(const Controls&) const = default;
};

// What a command acts on. `net` and `city` may be null (economy-only runs); commands that need them are refused with
// Reason::unavailable.
struct Target {
    GameState* state = nullptr;
    const RuleOptions* rules = nullptr;
    transport::Network* net = nullptr;
    city::City* city = nullptr;
    Controls* controls = nullptr;
    // The running game's options that set_rule changes (the Simulation's; usually the same object as `rules`). Null
    // (the editor, economy-only tools): set_rule is refused as unavailable.
    RuleOptions* edit_rules = nullptr;
};

enum class Reason : std::uint8_t {
    none,
    invalid_argument,  // outside what the original's dialogs allow (no message in the original)
    unavailable,       // the model the command needs (transport, city) is not attached
    not_specified,     // the original's rule is not in docs/spec yet
    no_early_repayment,
    // bank (economy.md 9)
    bank_closed,   // message (speaker, text): day type, 8 before 9:00, 7 from 17:00; 0x404 closed by a news event
    rich,          // text 0x5A
    amount_zero,   // text 0x59
    no_loan_slot,  // message 0x404
    over_limit,    // text 0x58
    // vehicles and construction (transport.md 3.8, 6)
    cannot_afford,  // message 0x0C (cash_check_afford)
    slot_occupied,
    slot_empty,
    on_map,
    slope_or_switch,
    wrong_piece,
    cell_occupied,
    layout_failed,
    no_vehicle,
    bus_in_train_tool,
    train_in_bus_tool,
    project_train,
    stage_refused,
    catalogue_full,
    rebuild_failed,
    start_refused,     // track drag start check (message pair)
    position_refused,  // station tool status code (Result::code)
    record_failed,     // (0x14, 0x26): station / stop record not created (the money is booked, quirk 23)
    // stock market (city-and-market.md 4.6)
    market_closed,
    over_volume,
    no_cash,
    over_held,
    // building and land tools (transport.md 3.8.5)
    building_refused,  // status code (Result::code) with its message; refused after the booking keeps it (quirk)
    no_materials,      // message (0x14, 0x25): not enough material units within 32 rings
    no_ground,         // land tool: message (0x23, 0x39), no ground at the start cell
    // subsidiary trading (city-and-market.md 3.5); no_cash and slot_empty (entry beyond the list) are shared
    subsidiary_table_full,  // message (0x1F, 0x0F): 512 subsidiaries
    category_refused,       // message (0x23, 0xCF): categories 11 and 20 are not on the market
    none_owned,             // message (0x1F, 0x10): no subsidiary of the category to sell
    sales_limit,            // message (0x23, 0x13): economy index / 3 + 10 < DS:0x15FC
    under_construction,     // message (0x23, 0xCE): the checked cell is still being built
    // schedule windows (transport.md 4.10)
    no_effect,         // the button does nothing in this state (empty row, no other platform, same station)
    schedule_refused,  // message (0x17 / 0x1A, 0x7F + error) or (.., 0x84): router or list rebuild failed
    // set_rule (issue #148); no_effect = the option has that value already
    rules_classic,   // a Classic game keeps the rules it started with, as the original does
    unknown_option,  // no option has the command's key
    option_value,    // a switch's value is not 0 / 1, a number's is outside its range
    rule_locked,     // the option cannot change now; Result::code = the RuleLock
    no_track,        // message 0x3F: train tool, no track piece at all on the cell (issue #275)
    replay_locked,   // the simulation plays a replay (Simulation::set_input_locked): no player input changes it (#266)
    no_goods_room,   // demolish_goods: no free cell for the material pile within city::kGoodsMoveRadius (#365)
};
[[nodiscard]] std::string_view reason_name(Reason r) noexcept;

struct Result {
    Reason reason = Reason::none;
    // The original's message for the refusal, as the specs write it: show_message(a, b), or a = 0 and b = a single
    // message id; for the banker a = speaker portrait (0x1C + size class) and b = text id. 0/0 = no message.
    std::int32_t message_a = 0;
    std::int32_t message_b = 0;
    std::int32_t code = 0;    // station tool status code (DS:0x47EA) or stage result
    std::int32_t amount = 0;  // money booked (expense, income, interest, fee)
    std::int32_t index = -1;  // slot, record or station concerned; track_drag: the drag's level L
    // track_drag: the price its preview shows (454e:22f8: cost + land of the whole line, also when not every cell will
    // be built or the cash is short; the one cell's price for a line ending on its start).
    std::int32_t price = 0;
    bool news = false;  // the command raised a news (big loan 0x32, majority 8)
    [[nodiscard]] bool ok() const noexcept { return reason == Reason::none; }
    bool operator==(const Result&) const = default;
};

// Why a running game cannot take set_rule `c` now (issue #148; docs/modding/rules.md "Changing rules in a running
// game"). Checks the option's MidGame class and the states its `unless_*` classes name; not the Classic test, the key
// or the value (run() refuses those first).
enum class RuleLock : std::uint8_t {
    none,
    new_game_only,       // sim::MidGame::new_game_only
    random_source,       // MidGame::random_source
    price_base,          // MidGame::price_base
    catalogue_extended,  // unlimited catalogue off while more than 511 stacks are in use (transport::MapLayers)
    project_planned,     // super_project_cost while a Super Project is picked but not accepted (state 0, level >= 0)
    money_over_cap,      // the change lowers the cash cap below the money held, or ends 64-bit money that needs it
    free_placed,         // free building placement off while a freely placed building stands (MapLayers::pieces)
    over_limit,          // more_ports / more_airports off while more ports / airports stand than the original allows
};
[[nodiscard]] RuleLock rule_lock(const SetRule& c, const Target& t);
[[nodiscard]] std::string_view rule_lock_name(RuleLock l) noexcept;

// Executes `c` (step 6 of the tick). Refusals change nothing unless the original changes something on that path
// (documented quirks: a station whose record fails keeps the booking). Logs the command and result at DEBUG.
Result apply(const Command& c, const Target& t, bool free = false);
// The result apply() would give, computed on a copy of the state (nothing changes).
[[nodiscard]] Result validate(const Command& c, const Target& t, bool free = false);
// validate() that also hands the copy, as the command left it, to `inspect` (called once, also after a refusal). The
// remake's ghost preview (docs/design/ghost-preview.md) draws the map of the copy. Nothing of `t` changes.
Result preview(const Command& c, const Target& t, bool free, const std::function<void(const Target& after)>& inspect);

}  // namespace oa4::sim::cmd
